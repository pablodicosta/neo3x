// SPDX-License-Identifier: GPL-2.0-or-later
// What WINSOCK.DLL needs of the host besides its sockets: to be told when something
// happens at one of them, names of computers, and the numbers of errors.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace neo3x
{

// Windows Sockets' numbers for errors: Berkeley's and 10000
enum SocketError : uint16_t
{
    SocketInterrupted = 10004,
    SocketAccess = 10013,
    SocketFault = 10014,
    SocketInvalid = 10022,
    SocketNoMore = 10024,
    SocketWouldBlock = 10035,
    SocketInProgress = 10036,
    SocketAlready = 10037,
    SocketIsNone = 10038,
    SocketNoDestination = 10039,
    SocketMessageSize = 10040,
    SocketWrongProtocol = 10041,
    SocketNoOption = 10042,
    SocketNoProtocol = 10043,
    SocketNoType = 10044,
    SocketNotSupported = 10045,
    SocketNoFamily = 10047,
    SocketAddressInUse = 10048,
    SocketNoAddress = 10049,
    SocketNetworkDown = 10050,
    SocketNetworkUnreachable = 10051,
    SocketNetworkReset = 10052,
    SocketAborted = 10053,
    SocketReset = 10054,
    SocketNoBuffers = 10055,
    SocketConnected = 10056,
    SocketNotConnected = 10057,
    SocketIsShutDown = 10058,
    SocketTimedOut = 10060,
    SocketRefused = 10061,
    SocketHostDown = 10064,
    SocketHostUnreachable = 10065,
    NetworkNotReady = 10091,
    SocketsVersion = 10092,
    SocketsNotStarted = 10093,
    HostNotFound = 11001,
    HostTryAgain = 11002,
    HostNoRecovery = 11003,
    HostNoData = 11004,
};
SocketError SocketErrorOf(int number); // of errno

// Whom the threads here tell that something has happened. It may be gone before they are.
class Listening
{
  public:
    explicit Listening(std::function<void()> function) : told(std::move(function)) {}
    void Tell();
    void End();

  private:
    std::mutex mutex;
    std::function<void()> told;
};

// Waits for sockets in a thread of its own.
class SocketWatcher
{
  public:
    explicit SocketWatcher(std::shared_ptr<Listening> listener);
    ~SocketWatcher();
    SocketWatcher(const SocketWatcher &) = delete;
    SocketWatcher &operator=(const SocketWatcher &) = delete;
    // Tells once when one of these events (EPOLLIN, ...) is there or comes, or an error. This
    // replaces what was asked before for that socket. Closing it ends that.
    void Watch(int socket, uint32_t events) const;

  private:
    void Run() const;
    const std::shared_ptr<Listening> listening;
    int waiting = -1, end = -1;
    std::thread thread;
};

// A computer: its name, others that it has, and its addresses as they are sent
struct HostEntry
{
    std::string name;
    std::vector<std::string> aliases;
    std::vector<uint32_t> addresses;
};

// Asks for a computer in a thread of its own, since that can take many seconds.
class HostRequest
{
  public:
    static std::shared_ptr<HostRequest> ByName(const std::string &name, std::shared_ptr<Listening> listener);
    static std::shared_ptr<HostRequest> ByAddress(uint32_t address, std::shared_ptr<Listening> listener);
    // Whether there is an answer: a computer, or an error
    bool IsDone(HostEntry &host, uint16_t &error);

  private:
    static std::shared_ptr<HostRequest> Start(std::function<uint16_t(HostEntry &)> ask, std::shared_ptr<Listening> listener);
    std::mutex mutex;
    bool done = false;
    uint16_t failure = 0;
    HostEntry answer;
};

} // namespace neo3x
