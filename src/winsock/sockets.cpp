// SPDX-License-Identifier: GPL-2.0-or-later
// WINSOCK.DLL's functions for sockets, and its table. Their numbers are those of the
// specification; docs/WINSOCK.md.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <linux/sockios.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <utility>
#include <vector>
#include "cpu/bytes.h"
#include "cpu/guest.h"
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"
#include "winsock/network.h"
#include "winsock/winsock.h"

namespace neo3x
{

namespace
{

using Socket = Winsock::Socket;
using Clock = std::chrono::steady_clock;

constexpr uint16_t Failed = 0xffff; // SOCKET_ERROR and INVALID_SOCKET
constexpr uint16_t Internet = 2;    // AF_INET, for Linux too
constexpr uint16_t UrgentData = 1;  // MSG_OOB; MSG_PEEK is 2 for both
constexpr uint16_t MostAtOnce = 0x7fff; // more would look like an error

Winsock &Library(const Kernel &kernel) { return kernel.drivers->winsock; }

// The socket for a function that may be called now, or null and the error
Socket *Take(const Kernel &kernel, uint16_t handle)
{
    Winsock &winsock = Library(kernel);
    return winsock.MayCall() ? winsock.Find(handle) : nullptr;
}

// 0, or the error of the host's function
uint16_t Result(const Kernel &kernel, int result) { return result < 0 ? Library(kernel).Fail(SocketErrorOf(errno)) : uint16_t(0); }

// A SOCKADDR_IN is the same for both. An error, or 0
uint16_t ReadAddress(const Kernel &kernel, uint32_t place, uint16_t length, sockaddr_in &address)
{
    const uint8_t *const from = length >= sizeof address ? kernel.guest.At(place, sizeof address) : nullptr;
    if (!from)
        return SocketFault;
    std::memcpy(&address, from, sizeof address);
    return address.sin_family == Internet ? uint16_t(0) : uint16_t(SocketNoFamily);
}

// Room for one, whose length is at another place
bool HasRoomForAddress(const Kernel &kernel, uint32_t place, uint32_t length)
{
    const uint8_t *const room = kernel.guest.At(length, 2);
    return room && Load16(room) >= sizeof(sockaddr_in) && kernel.guest.At(place, sizeof(sockaddr_in));
}
void WriteAddress(const Kernel &kernel, uint32_t place, uint32_t length, const sockaddr_in &address)
{
    std::memcpy(kernel.guest.At(place, sizeof address), &address, sizeof address);
    Store16(kernel.guest.At(length, 2), uint16_t(sizeof address));
}

// Does something with the host's socket, and waits for these events and does it again as
// long as that would block, if this is a socket that may. -1 and the error if it fails.
ssize_t Do(const Kernel &kernel, const Socket &socket, uint32_t events, const std::function<ssize_t()> &act)
{
    Winsock &winsock = Library(kernel);
    ssize_t result = act();
    if (result < 0 && errno == EAGAIN && socket.blocking)
    {
        const bool finished = winsock.Block([&] {
            result = act();
            if (result >= 0 || errno != EAGAIN)
                return true;
            winsock.Watch(socket, events);
            return false;
        });
        if (!finished)
            return -1;
    }
    if (result < 0)
        winsock.Fail(SocketErrorOf(errno));
    return result;
}

// --- making and connecting them

uint16_t MakeSocket(Kernel &kernel, uint16_t family, uint16_t type, uint16_t protocol)
{
    Winsock &winsock = Library(kernel);
    if (!winsock.MayCall())
        return Failed;
    if (family != Internet && (family || !protocol))
        return winsock.Fail(SocketNoFamily);
    if (type != SOCK_STREAM && type != SOCK_DGRAM)
        return winsock.Fail(SocketNoType);
    Socket socket;
    socket.stream = type == SOCK_STREAM;
    if (protocol && protocol != (socket.stream ? IPPROTO_TCP : IPPROTO_UDP))
        return winsock.Fail(protocol == IPPROTO_TCP || protocol == IPPROTO_UDP ? SocketWrongProtocol : SocketNoProtocol);
    socket.host = ::socket(AF_INET, type | SOCK_NONBLOCK | SOCK_CLOEXEC, protocol);
    return socket.host < 0 ? Result(kernel, -1) : winsock.Add(socket);
}

uint16_t Bind(Kernel &kernel, uint16_t handle, uint32_t name, uint16_t length)
{
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    sockaddr_in address = {};
    if (const uint16_t error = ReadAddress(kernel, name, length, address))
        return Library(kernel).Fail(error);
    if (socket->bound)
        return Library(kernel).Fail(SocketInvalid);
    const int result = bind(socket->host, reinterpret_cast<const sockaddr *>(&address), sizeof address);
    if (result && errno == EACCES)
        kernel.Report(kernel.ProgramName() + " wants to serve at port " + std::to_string(ntohs(address.sin_port)) +
                      ", but Linux keeps the ports below net.ipv4.ip_unprivileged_port_start (usually 1024) for its administrator");
    socket->bound = !result;
    return Result(kernel, result);
}

uint16_t Listen(Kernel &kernel, uint16_t handle, uint16_t backlog)
{
    constexpr int16_t LeastBacklog = 1, MostBacklog = 5;
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    if (!socket->stream)
        return Library(kernel).Fail(SocketNotSupported);
    if (socket->connected || socket->connecting)
        return Library(kernel).Fail(SocketConnected);
    if (!socket->bound)
        return Library(kernel).Fail(SocketInvalid);
    const uint16_t result = Result(kernel, listen(socket->host, std::clamp(int16_t(backlog), LeastBacklog, MostBacklog)));
    socket->listening = !result;
    Library(kernel).Look(handle, *socket);
    return result;
}

uint16_t AcceptOne(Kernel &kernel, uint16_t handle, uint32_t name, uint32_t length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    if (!socket->stream)
        return winsock.Fail(SocketNotSupported);
    if (!socket->listening)
        return winsock.Fail(SocketInvalid);
    const bool tells = name && length;
    if (tells && !HasRoomForAddress(kernel, name, length))
        return winsock.Fail(SocketFault);
    sockaddr_in address = {};
    const ssize_t host = Do(kernel, *socket, EPOLLIN, [&] {
        socklen_t size = sizeof address;
        return ssize_t(accept4(socket->host, reinterpret_cast<sockaddr *>(&address), &size, SOCK_NONBLOCK | SOCK_CLOEXEC));
    });
    socket->told &= uint16_t(~Winsock::Accept);
    uint16_t result = Failed;
    if (host >= 0)
    {
        Socket connection = *socket; // with all that was set for the one that listens
        connection.host = int(host);
        connection.listening = false;
        connection.connected = true;
        connection.due = Winsock::Write;
        connection.told = 0;
        result = winsock.Add(connection);
    }
    if (result != Failed)
    {
        if (tells && HasRoomForAddress(kernel, name, length)) // it may have moved
            WriteAddress(kernel, name, length, address);
        winsock.Look(result, *winsock.Find(result));
    }
    winsock.Look(handle, *socket);
    return result;
}

uint16_t ConnectTo(Kernel &kernel, uint16_t handle, uint32_t name, uint16_t length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    sockaddr_in address = {};
    if (const uint16_t error = ReadAddress(kernel, name, length, address))
        return winsock.Fail(error);
    if (socket->listening)
        return winsock.Fail(SocketInvalid);
    if (socket->connecting)
    {
        // A program that asks again and again whether it has got through
        if (!Winsock::Settle(*socket))
            return winsock.Fail(SocketAlready);
        return winsock.Fail(socket->connected ? uint16_t(SocketConnected) : socket->failure);
    }
    if (socket->stream && socket->connected)
        return winsock.Fail(SocketConnected);
    if (!address.sin_addr.s_addr)
        return winsock.Fail(SocketNoAddress);
    const auto attempt = [&] { return connect(socket->host, reinterpret_cast<const sockaddr *>(&address), sizeof address); };
    int result = attempt();
    if (result && errno == ECONNABORTED) // Linux says so once after an attempt that failed
        result = attempt();
    // On the same computer the answer may be there at once. The program hears of it as of any other.
    const bool refused = result && errno == ECONNREFUSED;
    if (result && errno != EINPROGRESS && !refused)
        return Result(kernel, result);
    socket->bound = true;
    socket->failure = 0;
    if (!socket->stream)
    {
        socket->connected = true;
        return 0;
    }
    socket->connecting = !refused;
    if (refused)
    {
        socket->failure = SocketRefused;
        socket->due |= Winsock::Connect;
    }
    if (!socket->blocking)
    {
        winsock.Look(handle, *socket);
        return winsock.Fail(SocketWouldBlock);
    }
    const bool finished = Winsock::Settle(*socket) || winsock.Block([&] {
        if (Winsock::Settle(*socket))
            return true;
        winsock.Watch(*socket, EPOLLOUT);
        return false;
    });
    if (!finished)
        return Failed;
    socket->due &= uint16_t(~Winsock::Connect); // the result says it
    return socket->connected ? uint16_t(0) : winsock.Fail(socket->failure);
}

uint16_t ShutDown(Kernel &kernel, uint16_t handle, uint16_t how)
{
    constexpr uint16_t Receiving = 0, Sending = 1, Both = 2;
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    if (how > Both)
        return Library(kernel).Fail(SocketInvalid);
    if (socket->stream && !socket->connected)
        return Library(kernel).Fail(SocketNotConnected);
    // The other end does not notice that this one stops receiving.
    socket->ended_receiving |= how != Sending;
    if (how == Receiving || socket->ended_sending)
        return 0;
    socket->ended_sending = true;
    return socket->stream ? Result(kernel, shutdown(socket->host, SHUT_WR)) : uint16_t(0);
}

uint16_t CloseSocket(Kernel &kernel, uint16_t handle)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    if (socket->lingers && socket->linger && socket->connected)
    {
        if (!socket->blocking)
            return winsock.Fail(SocketWouldBlock);
        shutdown(socket->host, SHUT_WR);
        const auto end = Clock::now() + std::chrono::seconds(socket->linger);
        const auto all_is_sent = [&] {
            int left = 0;
            return ioctl(socket->host, SIOCOUTQ, &left) || !left || Clock::now() > end;
        };
        if (!all_is_sent() && !winsock.Block(all_is_sent))
            return Failed;
    }
    winsock.Remove(handle, socket->lingers && !socket->linger);
    return 0;
}

// --- sending and receiving

// The program's bytes, which may have moved since the last time; or null and errno
uint8_t *Bytes(const Kernel &kernel, uint32_t place, uint16_t count)
{
    static uint8_t none; // an empty datagram needs no place
    uint8_t *const bytes = count ? kernel.guest.At(place, count) : &none;
    if (!bytes)
        errno = EFAULT;
    return bytes;
}

uint16_t ReceiveFrom(Kernel &kernel, uint16_t handle, uint32_t buffer, uint16_t length, uint16_t flags, uint32_t name, uint32_t name_length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    Winsock::Settle(*socket);
    const bool tells = !socket->stream && name;
    uint16_t error = 0;
    if (socket->stream && socket->failure)
        error = socket->failure;
    else if (socket->stream && !socket->connected)
        error = SocketNotConnected;
    else if (!socket->bound)
        error = SocketInvalid;
    else if (socket->ended_receiving)
        error = SocketIsShutDown;
    else if (flags & UrgentData && !socket->stream)
        error = SocketNotSupported;
    else if (tells && !HasRoomForAddress(kernel, name, name_length))
        error = SocketFault;
    if (error)
        return winsock.Fail(error);
    const uint16_t count = std::min(length, MostAtOnce);
    sockaddr_in address = {};
    msghdr message = {};
    const ssize_t received = Do(kernel, *socket, flags & UrgentData ? EPOLLPRI : EPOLLIN, [&]() -> ssize_t {
        uint8_t *const to = Bytes(kernel, buffer, count);
        if (!to)
            return -1;
        iovec part = {to, count};
        message = {};
        message.msg_iov = &part;
        message.msg_iovlen = 1;
        message.msg_name = &address;
        message.msg_namelen = sizeof address;
        return recvmsg(socket->host, &message, flags & (MSG_OOB | MSG_PEEK));
    });
    if (received < 0 && errno == ECONNRESET && socket->stream)
        socket->failure = SocketReset;
    if (received >= 0 && tells && HasRoomForAddress(kernel, name, name_length))
        WriteAddress(kernel, name, name_length, address);
    socket->told &= uint16_t(~(Winsock::Read | Winsock::Urgent));
    winsock.Look(handle, *socket);
    if (received >= 0 && !socket->stream && message.msg_flags & MSG_TRUNC)
        return winsock.Fail(SocketMessageSize);
    return uint16_t(received);
}
uint16_t Receive(Kernel &kernel, uint16_t handle, uint32_t buffer, uint16_t length, uint16_t flags)
{
    return ReceiveFrom(kernel, handle, buffer, length, flags, 0, 0);
}

uint16_t SendTo(Kernel &kernel, uint16_t handle, uint32_t buffer, uint16_t length, uint16_t flags, uint32_t name, uint16_t name_length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    Winsock::Settle(*socket);
    sockaddr_in address = {};
    const bool names = name && !socket->stream;
    uint16_t error = names ? ReadAddress(kernel, name, name_length, address) : uint16_t(0);
    if (socket->stream && socket->failure)
        error = socket->failure;
    else if (!socket->connected && !names)
        error = SocketNotConnected;
    else if (socket->ended_sending)
        error = SocketIsShutDown;
    else if (flags & UrgentData && !socket->stream)
        error = SocketNotSupported;
    if (error)
        return winsock.Fail(error);
    const uint16_t count = std::min(length, MostAtOnce);
    uint16_t sent = 0;
    // One that may block sends all of it.
    const ssize_t result = Do(kernel, *socket, EPOLLOUT, [&]() -> ssize_t {
        const uint8_t *const from = Bytes(kernel, buffer, count);
        if (!from)
            return -1;
        const ssize_t part = sendto(socket->host, from + sent, size_t(count - sent), MSG_NOSIGNAL | (flags & MSG_OOB),
                                    names ? reinterpret_cast<const sockaddr *>(&address) : nullptr, names ? sizeof address : 0);
        if (part > 0)
            sent = uint16_t(sent + part);
        if (part > 0 && sent < count && socket->blocking)
        {
            errno = EAGAIN;
            return -1;
        }
        return part;
    });
    socket->bound = true;
    if (result < 0 && !socket->blocking && winsock.LastError() == SocketWouldBlock)
        socket->send_waits = true;
    winsock.Look(handle, *socket);
    return result < 0 && !sent ? Failed : sent;
}
uint16_t Send(Kernel &kernel, uint16_t handle, uint32_t buffer, uint16_t length, uint16_t flags)
{
    return SendTo(kernel, handle, buffer, length, flags, 0, 0);
}

// --- select

// An fd_set: how many sockets, and their handles
struct SocketSet
{
    uint32_t place;
    std::vector<uint16_t> handles, ready;

    uint8_t *At(const Kernel &kernel, size_t count) const { return kernel.guest.At(place, uint32_t(2 + 2 * count)); }
    // False if it is none
    bool Read(const Kernel &kernel)
    {
        const uint8_t *from = place ? At(kernel, 0) : nullptr;
        const unsigned count = from ? Load16(from) : 0;
        from = count ? At(kernel, count) : from;
        for (unsigned i = 0; from && i < count; ++i)
            handles.push_back(Load16(from + 2 + size_t(i) * 2));
        return from || !place;
    }
    void Write(const Kernel &kernel) const
    {
        uint8_t *const to = place ? At(kernel, handles.size()) : nullptr;
        if (!to)
            return;
        Store16(to, uint16_t(ready.size()));
        for (size_t i = 0; i < ready.size(); ++i)
            Store16(to + 2 + i * 2, ready[i]);
    }
};

// Returns an int, and in DX what makes a long of it: the specification has both.
uint32_t Select(Kernel &kernel, uint16_t, uint32_t to_read, uint32_t to_write, uint32_t to_fail, uint32_t time)
{
    constexpr uint32_t FailedLong = 0xffffffff;
    constexpr int MicrosecondsMost = 1000000;
    Winsock &winsock = Library(kernel);
    if (!winsock.MayCall())
        return FailedLong;
    const auto fail = [&](uint16_t error) {
        winsock.Fail(error);
        return FailedLong;
    };
    SocketSet reads{to_read, {}, {}}, writes{to_write, {}, {}}, failures{to_fail, {}, {}};
    if (!reads.Read(kernel) || !writes.Read(kernel) || !failures.Read(kernel))
        return fail(SocketFault);
    for (const SocketSet *const set : {&reads, &writes, &failures})
        for (const uint16_t handle : set->handles)
            if (!winsock.Find(handle))
                return FailedLong;
    const uint8_t *const limit = time ? kernel.guest.At(time, 8) : nullptr;
    if (time && !limit)
        return fail(SocketFault);
    const auto seconds = int32_t(limit ? Load32(limit) : 0), microseconds = int32_t(limit ? Load32(limit + 4) : 0);
    if (seconds < 0 || microseconds < 0 || microseconds >= MicrosecondsMost)
        return fail(SocketInvalid);
    const auto end = Clock::now() + std::chrono::seconds(seconds) + std::chrono::microseconds(microseconds);

    const auto look = [&](SocketSet &set, uint32_t awaited, const std::function<bool(const Socket &, unsigned)> &is_ready) {
        set.ready.clear();
        for (const uint16_t handle : set.handles)
        {
            Socket &socket = *winsock.Find(handle);
            Winsock::Settle(socket);
            pollfd asked = {socket.host, short(awaited), 0};
            poll(&asked, 1, 0);
            if (is_ready(socket, unsigned(asked.revents)))
                set.ready.push_back(handle);
        }
        return !set.ready.empty();
    };
    const auto look_at_all = [&] {
        // An attempt to connect that failed is told among the failures only.
        const auto is_failed = [](const Socket &socket) { return socket.stream && !socket.connected && socket.failure; };
        const bool any_read = look(reads, POLLIN, [&](const Socket &socket, unsigned events) {
            return !is_failed(socket) && (socket.listening || socket.connected || !socket.stream) && events;
        });
        const bool any_write = look(writes, POLLOUT, [&](const Socket &socket, unsigned events) {
            return (socket.connected || !socket.stream) && events & POLLOUT;
        });
        const bool any_failure = look(failures, POLLPRI, [&](const Socket &socket, unsigned events) {
            return is_failed(socket) || (socket.connected && ((events & POLLPRI && !socket.urgent_inline) || (socket.stream && events & POLLERR)));
        });
        return any_read || any_write || any_failure;
    };
    const auto watch_all = [&] {
        for (const SocketSet *const set : {&reads, &writes, &failures})
            for (const uint16_t handle : set->handles)
            {
                const auto has = [&](const SocketSet &one) { return std::find(one.handles.begin(), one.handles.end(), handle) != one.handles.end(); };
                const Socket &socket = *winsock.Find(handle);
                if (socket.connecting)
                    winsock.Watch(socket, EPOLLOUT);
                else if (socket.listening || socket.connected || !socket.stream)
                    winsock.Watch(socket, (has(reads) ? EPOLLIN : 0u) | (has(writes) ? EPOLLOUT : 0u) | (has(failures) ? EPOLLPRI : 0u));
            }
    };
    const auto is_over = [&] {
        if (look_at_all() || (limit && Clock::now() >= end))
            return true;
        watch_all();
        return false;
    };
    const bool only_asks = limit && !seconds && !microseconds;
    if (!look_at_all() && !only_asks)
    {
        const bool finished = winsock.Block(is_over);
        // What WSAAsyncSelect wants to know of them is watched again.
        for (const SocketSet *const set : {&reads, &writes, &failures})
            for (const uint16_t handle : set->handles)
                winsock.Look(handle, *winsock.Find(handle));
        if (!finished)
            return FailedLong;
    }
    for (const SocketSet *const set : {&reads, &writes, &failures})
        set->Write(kernel);
    return uint32_t(reads.ready.size() + writes.ready.size() + failures.ready.size());
}

uint16_t IsInSet(Kernel &kernel, uint16_t handle, uint32_t place)
{
    SocketSet set{place, {}, {}};
    set.Read(kernel);
    return std::find(set.handles.begin(), set.handles.end(), handle) != set.handles.end();
}

// --- names of sockets, and their options

using AskForName = int (*)(int, sockaddr *, socklen_t *);

uint16_t TellName(const Kernel &kernel, const Socket &socket, AskForName ask, uint32_t name, uint32_t length)
{
    sockaddr_in address = {};
    socklen_t size = sizeof address;
    if (!HasRoomForAddress(kernel, name, length))
        return Library(kernel).Fail(SocketFault);
    if (ask(socket.host, reinterpret_cast<sockaddr *>(&address), &size))
        return Result(kernel, -1);
    WriteAddress(kernel, name, length, address);
    return 0;
}

uint16_t GetPeerName(Kernel &kernel, uint16_t handle, uint32_t name, uint32_t length)
{
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    Winsock::Settle(*socket);
    return socket->connected ? TellName(kernel, *socket, getpeername, name, length) : Library(kernel).Fail(SocketNotConnected);
}

uint16_t GetSocketName(Kernel &kernel, uint16_t handle, uint32_t name, uint32_t length)
{
    const Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    return socket->bound ? TellName(kernel, *socket, getsockname, name, length) : Library(kernel).Fail(SocketInvalid);
}

enum Option : uint16_t
{
    Debug = 1,
    AcceptsConnections = 2,
    ReuseAddress = 4,
    KeepAlive = 8,
    DontRoute = 0x10,
    Broadcast = 0x20,
    Linger = 0x80,
    UrgentInline = 0x100,
    DontLinger = 0xff7f,
    SendBuffer = 0x1001,
    ReceiveBuffer = 0x1002,
    Error = 0x1007,
    Type = 0x1008,
    NoDelay = 1, // of TCP
};
constexpr uint16_t OfSockets = 0xffff, OfTcp = IPPROTO_TCP; // levels

// Those that the host keeps
struct HostOption
{
    uint16_t level, option;
    int host_level, host_option;
    bool stream, datagram; // which kinds of sockets have it
    bool is_switch;
};
constexpr HostOption HostOptions[] = {
    {OfSockets, ReuseAddress, SOL_SOCKET, SO_REUSEADDR, true, true, true},      {OfSockets, KeepAlive, SOL_SOCKET, SO_KEEPALIVE, true, false, true},
    {OfSockets, DontRoute, SOL_SOCKET, SO_DONTROUTE, true, true, true},         {OfSockets, Broadcast, SOL_SOCKET, SO_BROADCAST, false, true, true},
    {OfSockets, UrgentInline, SOL_SOCKET, SO_OOBINLINE, true, false, true},     {OfSockets, SendBuffer, SOL_SOCKET, SO_SNDBUF, true, true, false},
    {OfSockets, ReceiveBuffer, SOL_SOCKET, SO_RCVBUF, true, true, false},       {OfTcp, NoDelay, IPPROTO_TCP, TCP_NODELAY, true, false, true},
};

const HostOption *FindOption(const Socket &socket, uint16_t level, uint16_t option)
{
    const auto *const found = std::find_if(std::begin(HostOptions), std::end(HostOptions), [&](const HostOption &one) {
        return one.level == level && one.option == option && (socket.stream ? one.stream : one.datagram);
    });
    return found == std::end(HostOptions) ? nullptr : found;
}

// The value of one that neo3x knows itself; false if this is none
bool OwnOption(Socket &socket, uint16_t level, uint16_t option, uint16_t &value)
{
    if (level != OfSockets)
        return false;
    switch (option)
    {
    case Debug: value = socket.debug; return true;
    case Type: value = socket.stream ? SOCK_STREAM : SOCK_DGRAM; return true;
    case AcceptsConnections: value = socket.listening; return socket.stream;
    case DontLinger: value = !socket.lingers; return socket.stream;
    case Error:
        Winsock::Settle(socket);
        value = std::exchange(socket.failure, uint16_t(0));
        return true;
    default: return false;
    }
}

uint16_t GetOption(Kernel &kernel, uint16_t handle, uint16_t level, uint16_t option, uint32_t place, uint32_t length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    const bool is_linger = level == OfSockets && option == Linger && socket->stream;
    const uint16_t size = is_linger ? 4 : 2;
    uint8_t *const room = kernel.guest.At(length, 2), *const to = kernel.guest.At(place, size);
    if (!room || !to || Load16(room) < size)
        return winsock.Fail(SocketFault);
    uint16_t value = 0;
    if (is_linger)
    {
        value = socket->lingers;
        Store16(to + 2, socket->linger);
    }
    else if (!OwnOption(*socket, level, option, value))
    {
        const HostOption *const known = FindOption(*socket, level, option);
        if (!known)
            return winsock.Fail(SocketNoOption);
        int host = 0;
        socklen_t host_size = sizeof host;
        if (getsockopt(socket->host, known->host_level, known->host_option, &host, &host_size))
            return Result(kernel, -1);
        // Linux says twice what was asked for, to count its own work too.
        value = known->is_switch ? uint16_t(host != 0) : uint16_t(std::min(host / 2, int(MostAtOnce)));
    }
    Store16(to, value);
    Store16(room, size);
    return 0;
}

uint16_t SetOption(Kernel &kernel, uint16_t handle, uint16_t level, uint16_t option, uint32_t place, uint16_t length)
{
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    if (level != OfSockets && level != OfTcp)
        return winsock.Fail(SocketInvalid);
    const bool is_linger = level == OfSockets && option == Linger && socket->stream;
    const uint8_t *const from = length >= (is_linger ? 4 : 2) ? kernel.guest.At(place, is_linger ? 4 : 2) : nullptr;
    if (!from)
        return winsock.Fail(SocketFault);
    const uint16_t value = Load16(from);
    if (is_linger)
    {
        socket->lingers = value != 0;
        socket->linger = Load16(from + 2);
        return 0;
    }
    if (level == OfSockets && option == DontLinger && socket->stream)
    {
        socket->lingers = !value;
        return 0;
    }
    if (level == OfSockets && option == Debug)
    {
        socket->debug = value != 0;
        return 0;
    }
    const HostOption *const known = FindOption(*socket, level, option);
    if (!known)
        return winsock.Fail(SocketNoOption);
    if (known->option == UrgentInline && known->level == OfSockets)
        socket->urgent_inline = value != 0;
    const int host = known->is_switch ? value != 0 : value;
    return Result(kernel, setsockopt(socket->host, known->host_level, known->host_option, &host, sizeof host));
}

uint16_t Control(Kernel &kernel, uint16_t handle, uint32_t command, uint32_t place)
{
    constexpr uint32_t NotBlocking = 0x8004667e, HowMuch = 0x4004667f, IsAtMark = 0x40047307;
    Winsock &winsock = Library(kernel);
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    uint8_t *const value = kernel.guest.At(place, 4);
    if (!value || (command != NotBlocking && command != HowMuch && command != IsAtMark))
        return winsock.Fail(SocketInvalid);
    if (command == NotBlocking)
    {
        const bool blocking = !Load32(value);
        if (blocking && socket->wanted)
            return winsock.Fail(SocketInvalid);
        socket->blocking = blocking;
        return 0;
    }
    int result = 0;
    if (command == IsAtMark && !socket->stream)
        return winsock.Fail(SocketInvalid);
    if (ioctl(socket->host, command == HowMuch ? FIONREAD : SIOCATMARK, &result))
        return Result(kernel, -1);
    Store32(value, uint32_t(result));
    return 0;
}

// --- Windows' own additions

uint16_t AsyncSelect(Kernel &kernel, uint16_t handle, uint16_t window, uint16_t message, uint32_t events)
{
    Socket *const socket = Take(kernel, handle);
    if (!socket)
        return Failed;
    return Library(kernel).WantEvents(handle, *socket, window, message, uint16_t(events));
}

uint16_t GetLastSocketError(Kernel &kernel) { return Library(kernel).LastError(); }
void SetLastSocketError(Kernel &kernel, uint16_t error) { Library(kernel).Fail(error); }
uint16_t StartUp(Kernel &kernel, uint16_t version, uint32_t data) { return Library(kernel).Start(version, data); }
uint16_t CleanUp(Kernel &kernel) { return Library(kernel).Cleanup(); }
uint16_t IsBlocking(Kernel &kernel) { return Library(kernel).IsBlocking(); }
uint16_t CancelBlockingCall(Kernel &kernel) { return Library(kernel).Cancel(); }
uint16_t DefaultHook(Kernel &kernel) { return Library(kernel).DefaultHook(); }

constexpr unsigned DefaultHookNumber = 1000; // those from here on belong to the maker

// The program gets an address for the usual one too, which it may call or give back.
uint32_t HookBefore(const Kernel &kernel, uint32_t function)
{
    const uint32_t usual = kernel.EntryPoint(*kernel.FindModule("WINSOCK"), DefaultHookNumber);
    const uint32_t before = Library(kernel).SetHook(function == usual ? 0 : function);
    return before ? before : usual;
}
uint32_t SetBlockingHook(Kernel &kernel, uint32_t function) { return Library(kernel).MayCall() ? HookBefore(kernel, function) : 0; }
uint16_t UnhookBlockingHook(Kernel &kernel)
{
    if (!Library(kernel).MayCall())
        return Failed;
    HookBefore(kernel, 0);
    return 0;
}

// --- numbers as they are sent, where the first byte is the highest

uint32_t SwapLong(Kernel &, uint32_t value) { return htonl(value); }
uint16_t SwapShort(Kernel &, uint16_t value) { return htons(value); }

} // namespace

void AddWinsock(Exports &table)
{
    table.Add(1, "ACCEPT", AcceptOne);
    table.Add(2, "BIND", Bind);
    table.Add(3, "CLOSESOCKET", CloseSocket);
    table.Add(4, "CONNECT", ConnectTo);
    table.Add(5, "GETPEERNAME", GetPeerName);
    table.Add(6, "GETSOCKNAME", GetSocketName);
    table.Add(7, "GETSOCKOPT", GetOption);
    table.Add(8, "HTONL", SwapLong);
    table.Add(9, "HTONS", SwapShort);
    table.Add(12, "IOCTLSOCKET", Control);
    table.Add(13, "LISTEN", Listen);
    table.Add(14, "NTOHL", SwapLong);
    table.Add(15, "NTOHS", SwapShort);
    table.Add(16, "RECV", Receive);
    table.Add(17, "RECVFROM", ReceiveFrom);
    table.Add(18, "SELECT", Select);
    table.Add(19, "SEND", Send);
    table.Add(20, "SENDTO", SendTo);
    table.Add(21, "SETSOCKOPT", SetOption);
    table.Add(22, "SHUTDOWN", ShutDown);
    table.Add(23, "SOCKET", MakeSocket);
    AddWinsockNames(table);
    table.Add(101, "WSAASYNCSELECT", AsyncSelect);
    table.Add(109, "WSASETBLOCKINGHOOK", SetBlockingHook);
    table.Add(110, "WSAUNHOOKBLOCKINGHOOK", UnhookBlockingHook);
    table.Add(111, "WSAGETLASTERROR", GetLastSocketError);
    table.Add(112, "WSASETLASTERROR", SetLastSocketError);
    table.Add(113, "WSACANCELBLOCKINGCALL", CancelBlockingCall);
    table.Add(114, "WSAISBLOCKING", IsBlocking);
    table.Add(115, "WSASTARTUP", StartUp);
    table.Add(116, "WSACLEANUP", CleanUp);
    table.Add(151, "__WSAFDISSET", IsInSet);
    table.Add(DefaultHookNumber, "NEO3XBLOCKINGHOOK", DefaultHook);
}

} // namespace neo3x
