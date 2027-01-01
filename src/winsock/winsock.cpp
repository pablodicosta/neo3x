// SPDX-License-Identifier: GPL-2.0-or-later
#include "winsock/winsock.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <functional>
#include <memory>
#include <poll.h>
#include <string_view>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "kernel/global_heap.h"
#include "kernel/kernel.h"
#include "kernel/task.h"
#include "winsock/network.h"

namespace neo3x
{

namespace
{

// USER's functions by their numbers
constexpr unsigned PostQuitMessage = 6, IsWindow = 47, PeekMessage = 109, PostMessage = 110, TranslateMessage = 113, DispatchMessage = 114;

// Those events that come again only after the program has asked for what they tell
constexpr uint16_t ComeAgain = Winsock::Read | Winsock::Urgent | Winsock::Accept;

unsigned EventsNow(int host)
{
    pollfd asked = {host, POLLIN | POLLOUT | POLLPRI | POLLRDHUP, 0};
    return poll(&asked, 1, 0) > 0 ? unsigned(asked.revents) : 0;
}

} // namespace

Winsock::Winsock(Kernel &owner, bool may_use_network)
    : listening(std::make_shared<Listening>([this] {
          happened = true;
          if (interrupt)
              interrupt();
      })),
      kernel(owner), allowed(may_use_network)
{
}

Winsock::~Winsock()
{
    listening->End();
    watcher.reset();
    for (const auto &[handle, socket] : sockets)
        close(socket.host);
}

// --- who uses it

Winsock::Client &Winsock::OfTask() { return clients[kernel.current ? kernel.current->handle : 0]; }

uint16_t Winsock::Fail(uint16_t error)
{
    OfTask().last_error = error;
    return 0xffff;
}

bool Winsock::MayCall()
{
    const Client &client = OfTask();
    if (client.starts && !client.blocking)
        return true;
    Fail(client.starts ? SocketInProgress : SocketsNotStarted);
    return false;
}

uint16_t Winsock::Start(uint16_t version, uint32_t data)
{
    constexpr uint16_t Version = 0x0101;
    constexpr unsigned Description = 4, Status = 261, Sockets = 390, LargestDatagram = 392, Size = 398;
    Client &client = OfTask();
    if (client.blocking)
        return SocketInProgress;
    if (!allowed)
    {
        if (!std::exchange(refused, true))
            kernel.Report(kernel.ProgramName() + " wants to use the network, which neo3x does not allow without the option --network");
        return NetworkNotReady;
    }
    if (const unsigned major = version & 0xff, minor = version >> 8; major < 1 || (major == 1 && minor < 1))
        return SocketsVersion;
    uint8_t *const about = kernel.guest.At(data, Size);
    if (!about)
        return SocketFault;
    std::fill_n(about, Size, uint8_t(0));
    Store16(about, Version);
    Store16(about + 2, Version);
    constexpr std::string_view Name = "neo3x: Windows Sockets 1.1 on the network of Linux", Running = "Running";
    std::copy(Name.begin(), Name.end(), about + Description);
    std::copy(Running.begin(), Running.end(), about + Status);
    Store16(about + Sockets, MostSockets);
    Store16(about + LargestDatagram, 0x7fff);
    if (!watcher)
        watcher = std::make_unique<SocketWatcher>(listening);
    ++client.starts;
    return 0;
}

uint16_t Winsock::Cleanup()
{
    if (!MayCall())
        return 0xffff;
    Client &client = OfTask();
    if (!--client.starts)
    {
        client.hook = 0;
        EndAllOf(kernel.current->handle);
    }
    return 0;
}

void Winsock::TaskEnds(uint16_t task)
{
    if (!clients.erase(task))
        return;
    EndAllOf(task);
}

// Connections that are still open are reset, as the specification has it.
void Winsock::EndAllOf(uint16_t task)
{
    std::erase_if(questions, [&](const auto &one) { return one.second.task == task; });
    std::vector<uint16_t> all;
    for (const auto &[handle, socket] : sockets)
        if (socket.owner == task)
            all.push_back(handle);
    for (const uint16_t handle : all)
        Remove(handle, true);
}

uint32_t Winsock::Memory(unsigned offset)
{
    Client &client = OfTask();
    if (!client.memory)
        if (const GlobalHeap::Block *const block = kernel.heap.Allocate(MemorySize, GlobalHeap::ZeroInit, kernel.CurrentPsp()))
            client.memory = block->selector;
    return client.memory ? FarPointer(client.memory, offset) : 0;
}

// --- sockets

Winsock::Socket *Winsock::Find(uint16_t handle)
{
    const auto found = sockets.find(handle);
    if (found != sockets.end() && found->second.owner == kernel.current->handle)
        return &found->second;
    Fail(SocketIsNone);
    return nullptr;
}

uint16_t Winsock::Add(const Socket &socket)
{
    if (sockets.size() == MostSockets)
    {
        close(socket.host);
        return Fail(SocketNoMore);
    }
    // One that was just closed does not come back at once: messages for it may still be waiting.
    do
        last_socket = uint16_t(last_socket % (4 * MostSockets) + 1);
    while (sockets.contains(last_socket));
    Socket &added = sockets[last_socket] = socket;
    added.owner = kernel.current->handle;
    return last_socket;
}

void Winsock::Remove(uint16_t handle, bool reset)
{
    const auto found = sockets.find(handle);
    const Socket &socket = found->second;
    if (reset && socket.stream)
    {
        const linger at_once = {1, 0};
        setsockopt(socket.host, SOL_SOCKET, SO_LINGER, &at_once, sizeof at_once);
    }
    else if (socket.stream)
    {
        // Linux resets a connection when something is left to read, and what was sent may be lost then.
        constexpr int MostPieces = 256;
        std::array<char, 0x4000> rest;
        for (int i = 0; i < MostPieces && recv(socket.host, rest.data(), rest.size(), MSG_DONTWAIT) > 0; ++i)
            ;
    }
    close(socket.host);
    sockets.erase(found);
}

bool Winsock::Settle(Socket &socket)
{
    if (!socket.connecting)
        return true;
    if (!(EventsNow(socket.host) & (POLLOUT | POLLERR | POLLHUP)))
        return false;
    int error = 0;
    socklen_t size = sizeof error;
    getsockopt(socket.host, SOL_SOCKET, SO_ERROR, &error, &size);
    socket.connecting = false;
    socket.connected = !error;
    socket.failure = error ? uint16_t(SocketErrorOf(error)) : uint16_t(0);
    socket.due |= Connect;
    if (socket.connected)
        socket.due |= Write;
    return true;
}

// --- waiting

bool Winsock::Block(const std::function<bool()> &done)
{
    Client &client = OfTask(); // it keeps its place while others come and go
    client.blocking = true;
    client.cancelled = false;
    bool finished = false;
    while (!(finished = done()) && !client.cancelled)
        if (!CallHook() && !client.cancelled)
            kernel.Rest();
    client.blocking = false;
    if (!finished)
        Fail(SocketInterrupted);
    return finished;
}

bool Winsock::CallHook()
{
    const uint32_t hook = OfTask().hook;
    return hook ? uint16_t(kernel.CallGuest(hook, kernel.guest.cpu.registers, {})) != 0 : DefaultHook();
}

bool Winsock::DefaultHook()
{
    constexpr unsigned MessageNumber = 2, FirstArgument = 4;
    constexpr uint16_t Quit = 0x12, TakeIt = 1;
    const uint32_t place = Memory(MessagePlace);
    if (!place || !kernel.CallUser(PeekMessage, {Selector(place), uint16_t(place), 0, 0, 0, TakeIt}))
        return false;
    const uint8_t *const message = kernel.guest.At(place, MessageSize);
    if (Load16(message + MessageNumber) == Quit)
    {
        // The program is to end. Its own loop has to see that, so nothing keeps it from there.
        kernel.CallUser(PostQuitMessage, {Load16(message + FirstArgument)});
        Cancel();
        return false;
    }
    kernel.CallUser(TranslateMessage, {Selector(place), uint16_t(place)});
    kernel.CallUser(DispatchMessage, {Selector(place), uint16_t(place)});
    return true;
}

uint32_t Winsock::SetHook(uint32_t function) { return std::exchange(OfTask().hook, function); }

uint16_t Winsock::Cancel()
{
    Client &client = OfTask();
    if (!client.starts)
        return Fail(SocketsNotStarted);
    if (!client.blocking)
        return Fail(SocketInvalid);
    client.cancelled = true;
    return 0;
}

// --- messages

bool Winsock::AnyWaits() const
{
    return !questions.empty() || std::any_of(sockets.begin(), sockets.end(), [](const auto &one) { return one.second.wanted != 0; });
}

void Winsock::Run()
{
    if (posting || !happened.exchange(false))
        return;
    for (auto &[handle, socket] : sockets)
        Look(handle, socket);
    const Entered entered(posting);
    std::erase_if(questions, [&](auto &one) { return Tell(one.second, one.first); });
}

Winsock::Posted Winsock::Post(uint16_t window, uint16_t message, uint16_t first, uint32_t second)
{
    const Drivers &drivers = *kernel.drivers;
    if (drivers.AskUser(PostMessage, {window, message, first, uint16_t(second >> 16), uint16_t(second)}))
        return Posted::Yes;
    if (!drivers.AskUser(IsWindow, {window}))
        return Posted::Never;
    happened = true; // tried again with the next tick of the clock
    return Posted::Later;
}

// What a connection has for the program, and whether its other end has gone. What came
// before that has to be read first, if the program wants to hear of it.
uint16_t Winsock::LookAtStream(Socket &socket, unsigned events)
{
    if (socket.end_seen || !(events & (POLLIN | POLLRDHUP | POLLHUP | POLLERR)))
        return 0;
    char first = 0;
    const ssize_t count = recv(socket.host, &first, 1, MSG_PEEK | MSG_DONTWAIT);
    if (count < 0 && errno == EAGAIN)
        return 0;
    if (count < 0)
        socket.failure = SocketErrorOf(errno);
    const bool reads = socket.wanted & Read && !socket.ended_receiving;
    if (count <= 0 || (!reads && events & POLLRDHUP))
    {
        socket.end_seen = true;
        socket.due |= Close;
    }
    return count > 0 ? Read : 0;
}

// What the watcher has to wait for: what the program wants to know, and does not know yet
uint32_t Winsock::EventsToAwait(const Socket &socket)
{
    const unsigned open = socket.wanted & ~socket.told;
    if (socket.connecting)
        return EPOLLOUT;
    uint32_t events = open & Write && socket.send_waits ? uint32_t(EPOLLOUT) : 0;
    if (open & (socket.listening ? Accept : Read) && !socket.end_seen && !socket.ended_receiving && (socket.listening || !socket.stream || socket.connected))
        events |= EPOLLIN;
    if (socket.stream && socket.connected && !socket.end_seen)
    {
        if (open & Close && !(socket.wanted & Read && socket.told & Read))
            events |= EPOLLRDHUP;
        if (open & Urgent && !socket.urgent_inline)
            events |= EPOLLPRI;
    }
    return events;
}

void Winsock::Look(uint16_t handle, Socket &socket)
{
    if (!socket.wanted)
        return;
    const Entered entered(posting);
    uint16_t now = 0;
    if (Settle(socket))
    {
        const unsigned events = EventsNow(socket.host);
        if (socket.listening)
            now = events & POLLIN ? Accept : 0;
        else if (!socket.stream)
            now = events & POLLIN ? Read : 0;
        else if (socket.connected)
            now = LookAtStream(socket, events) | (events & POLLPRI && !socket.urgent_inline ? Urgent : 0);
        if (socket.send_waits && events & POLLOUT)
        {
            socket.send_waits = false;
            socket.due |= Write;
        }
    }
    for (const Event event : {Connect, Write, Accept, Read, Urgent, Close})
    {
        if (!(socket.wanted & event & (socket.due | now) & ~socket.told))
            continue;
        const uint16_t error = event == Connect || event == Close ? socket.failure : uint16_t(0);
        const Posted posted = Post(socket.window, socket.message, handle, uint32_t(error) << 16 | event);
        if (posted == Posted::Never)
            socket.wanted = 0;
        if (posted != Posted::Yes)
            return;
        socket.due = uint16_t(socket.due & ~event);
        if ((ComeAgain | Close) & event)
            socket.told |= event;
    }
    if (const uint32_t events = EventsToAwait(socket))
        Watch(socket, events);
}

uint16_t Winsock::WantEvents(uint16_t handle, Socket &socket, uint16_t window, uint16_t message, uint16_t events)
{
    if (events && !kernel.drivers->AskUser(IsWindow, {window}))
        return Fail(SocketInvalid);
    socket.blocking = false;
    socket.window = window;
    socket.message = message;
    socket.wanted = events;
    socket.told &= Close; // that one comes only once
    if ((socket.connected || !socket.stream) && !socket.send_waits)
        socket.due |= Write;
    Look(handle, socket);
    return 0;
}

// --- questions about names

uint32_t Winsock::AnswerNow(const Question &question)
{
    Record record;
    uint16_t error = 0;
    const auto ask = [&] { return question(record, error); };
    if (!MayCall() || (!ask() && !Block(ask)))
        return 0;
    const uint32_t place = Memory(0);
    if (!error)
    {
        const std::vector<uint8_t> bytes = record(place);
        uint8_t *const to = bytes.size() <= RecordRoom ? kernel.guest.At(place, uint32_t(bytes.size())) : nullptr;
        if (to)
        {
            std::copy(bytes.begin(), bytes.end(), to);
            return place;
        }
        error = SocketNoBuffers;
    }
    Fail(error);
    return 0;
}

uint16_t Winsock::AnswerLater(const Question &question, uint16_t window, uint16_t message, uint32_t place, uint16_t room)
{
    if (!MayCall())
        return 0;
    do
        ++last_question;
    while (!last_question || questions.contains(last_question));
    questions[last_question] = {question, kernel.current->handle, window, message, place, room, {}};
    listening->Tell(); // it may be there already
    return last_question;
}

// True if the program knows the answer now, or cannot be told
bool Winsock::Tell(Asked &asked, uint16_t number)
{
    if (!asked.result)
    {
        Record record;
        uint16_t error = 0;
        if (!asked.question(record, error))
            return false;
        uint16_t size = 0;
        if (!error)
        {
            const std::vector<uint8_t> bytes = record(asked.place);
            size = uint16_t(bytes.size());
            uint8_t *const to = size <= asked.room ? kernel.guest.At(asked.place, size) : nullptr;
            if (to)
                std::copy(bytes.begin(), bytes.end(), to);
            else
                error = size <= asked.room ? SocketFault : SocketNoBuffers;
        }
        asked.result = uint32_t(error) << 16 | size;
    }
    return Post(asked.window, asked.message, number, *asked.result) != Posted::Later;
}

uint16_t Winsock::CancelQuestion(uint16_t number)
{
    if (!MayCall())
        return 0xffff;
    if (questions.erase(number))
        return 0;
    return Fail(number && number <= last_question ? SocketAlready : SocketInvalid);
}

} // namespace neo3x
