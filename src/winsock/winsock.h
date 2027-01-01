// SPDX-License-Identifier: GPL-2.0-or-later
// neo3x's own WINSOCK.DLL: Windows Sockets 1.1 on the host's sockets. Windows 3.1 has
// none itself, so the published specification says what is right; docs/WINSOCK.md has
// what it leaves open and what neo3x does there.
//
// A host's socket never blocks. When a program wants to wait, its function asks again
// and again, and the program's blocking hook runs meanwhile, as the specification has it.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include "winsock/network.h"

namespace neo3x
{

class Exports;
class Kernel;

class Winsock
{
  public:
    // Events of WSAAsyncSelect
    enum Event : uint16_t
    {
        Read = 1,
        Write = 2,
        Urgent = 4,
        Accept = 8,
        Connect = 0x10,
        Close = 0x20,
    };
    struct Socket
    {
        int host = -1;
        uint16_t owner = 0; // the task
        bool stream = true, blocking = true;
        bool bound = false, listening = false, connecting = false, connected = false;
        bool ended_receiving = false, ended_sending = false;
        bool urgent_inline = false, debug = false, lingers = false;
        uint16_t linger = 0;  // seconds
        uint16_t failure = 0; // that ended it, or its attempt to connect
        // Of WSAAsyncSelect:
        uint16_t window = 0, message = 0, wanted = 0;
        uint16_t due = 0;  // events that have happened, and the program does not know
        uint16_t told = 0; // those that it knows; they come again after its next recv or accept
        bool send_waits = false, end_seen = false;
    };
    static constexpr uint16_t MostSockets = 256;

    Winsock(Kernel &owner, bool may_use_network);
    ~Winsock();
    Winsock(const Winsock &) = delete;
    Winsock &operator=(const Winsock &) = delete;

    // --- for the drivers, which run it as they run what interrupts do

    // Whether a message may still come
    bool AnyWaits() const;
    // Posts the messages for all that has happened.
    void Run();
    void TaskEnds(uint16_t task);

    // --- for the functions of the library

    uint16_t Start(uint16_t version, uint32_t data);
    uint16_t Cleanup();
    // The error for WSAGetLastError, of the running program. Returns SOCKET_ERROR.
    uint16_t Fail(uint16_t error);
    uint16_t LastError() { return OfTask().last_error; }
    // Whether the running program may call a function now; if not, the error is set.
    bool MayCall();
    // The socket, or null and the error
    Socket *Find(uint16_t handle);
    // A new one, or 0xffff
    uint16_t Add(const Socket &socket);
    void Remove(uint16_t handle, bool reset);
    // Asks `done` again and again until it says true; Windows goes on meanwhile. It has
    // to have something watched. False if the program has cancelled the call.
    bool Block(const std::function<bool()> &done);
    void Watch(const Socket &socket, uint32_t events) const { watcher->Watch(socket.host, events); }
    // Whether an attempt to connect has ended; the socket then knows how.
    static bool Settle(Socket &socket);
    // Looks what has happened at a socket, tells its program, and has the rest watched.
    void Look(uint16_t handle, Socket &socket);
    uint16_t WantEvents(uint16_t handle, Socket &socket, uint16_t window, uint16_t message, uint16_t events);

    uint32_t SetHook(uint32_t function);
    bool DefaultHook();
    bool IsBlocking() { return OfTask().blocking; }
    uint16_t Cancel();

    // Where a program finds the answers of functions that return a pointer; 0 without memory
    uint32_t Memory(unsigned offset);
    static constexpr unsigned RecordRoom = 4096, TextPlace = RecordRoom, TextRoom = 16, MessagePlace = TextPlace + TextRoom,
                              MessageSize = 18, MemorySize = MessagePlace + MessageSize;

    // An answer about a computer, a service or a protocol: a structure with its texts and
    // tables behind it, as it has to be at this place
    using Record = std::function<std::vector<uint8_t>(uint32_t place)>;
    // Says whether there is an answer already: the record, or an error
    using Question = std::function<bool(Record &record, uint16_t &error)>;
    // Waits for the answer: its place, or 0 and the error
    uint32_t AnswerNow(const Question &question);
    // Sends a message when it is there. The number of the question, or 0 and the error
    uint16_t AnswerLater(const Question &question, uint16_t window, uint16_t message, uint32_t place, uint16_t room);
    uint16_t CancelQuestion(uint16_t number);

    // What tells the drivers that Run has something to do; from any thread
    void Notify(std::function<void()> function) { interrupt = std::move(function); }
    const std::shared_ptr<Listening> listening;

  private:
    struct Client // a task that uses it
    {
        unsigned starts = 0;
        uint16_t last_error = 0;
        bool blocking = false, cancelled = false;
        uint32_t hook = 0; // 0: the usual one
        uint16_t memory = 0;
    };
    struct Asked
    {
        Question question;
        uint16_t task = 0, window = 0, message = 0;
        uint32_t place = 0;
        uint16_t room = 0;
        std::optional<uint32_t> result; // for the message; none while there is no answer
    };
    enum class Posted
    {
        Yes,
        Later, // the program's queue is full
        Never, // its window is gone
    };
    Client &OfTask();
    bool CallHook();
    static uint16_t LookAtStream(Socket &socket, unsigned events);
    static uint32_t EventsToAwait(const Socket &socket);
    Posted Post(uint16_t window, uint16_t message, uint16_t first, uint32_t second);
    bool Tell(Asked &asked, uint16_t number);
    void EndAllOf(uint16_t task);

    Kernel &kernel;
    const bool allowed;
    bool refused = false; // and the user was told
    std::map<uint16_t, Client> clients;
    std::map<uint16_t, Socket> sockets;
    std::map<uint16_t, Asked> questions;
    uint16_t last_socket = 0, last_question = 0;
    std::function<void()> interrupt;
    std::atomic<bool> happened = false;
    bool posting = false;
    std::unique_ptr<SocketWatcher> watcher; // from the first start on
};

// The library's functions, by the file they are in
void AddWinsock(Exports &table);
void AddWinsockNames(Exports &table); // names.cpp

} // namespace neo3x
