// SPDX-License-Identifier: GPL-2.0-or-later
#include "winsock/network.h"
#include <array>
#include <cerrno>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <string>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace neo3x
{

SocketError SocketErrorOf(int number)
{
    switch (number)
    {
    case EINTR: return SocketInterrupted;
    case EACCES:
    case EPERM: return SocketAccess;
    case EFAULT: return SocketFault;
    case EMFILE:
    case ENFILE: return SocketNoMore;
    case EAGAIN: return SocketWouldBlock;
    case EINPROGRESS:
    case EALREADY: return SocketAlready;
    case ENOTSOCK:
    case EBADF: return SocketIsNone;
    case EDESTADDRREQ: return SocketNoDestination;
    case EMSGSIZE: return SocketMessageSize;
    case EPROTOTYPE: return SocketWrongProtocol;
    case ENOPROTOOPT: return SocketNoOption;
    case EPROTONOSUPPORT: return SocketNoProtocol;
    case ESOCKTNOSUPPORT: return SocketNoType;
    case EOPNOTSUPP: return SocketNotSupported;
    case EPFNOSUPPORT:
    case EAFNOSUPPORT: return SocketNoFamily;
    case EADDRINUSE: return SocketAddressInUse;
    case EADDRNOTAVAIL: return SocketNoAddress;
    case ENETDOWN: return SocketNetworkDown;
    case ENETUNREACH: return SocketNetworkUnreachable;
    case ENETRESET: return SocketNetworkReset;
    case ECONNABORTED: return SocketAborted;
    case EPIPE:
    case ECONNRESET: return SocketReset;
    case ENOMEM:
    case ENOBUFS: return SocketNoBuffers;
    case EISCONN: return SocketConnected;
    case ENOTCONN: return SocketNotConnected;
    case ESHUTDOWN: return SocketIsShutDown;
    case ETIMEDOUT: return SocketTimedOut;
    case ECONNREFUSED: return SocketRefused;
    case EHOSTDOWN: return SocketHostDown;
    case EHOSTUNREACH: return SocketHostUnreachable;
    default: return SocketInvalid;
    }
}

void Listening::Tell()
{
    const std::lock_guard lock(mutex);
    if (told)
        told();
}

void Listening::End()
{
    const std::lock_guard lock(mutex);
    told = {};
}

SocketWatcher::SocketWatcher(std::shared_ptr<Listening> listener)
    : listening(std::move(listener)), waiting(epoll_create1(EPOLL_CLOEXEC)), end(eventfd(0, EFD_CLOEXEC))
{
    epoll_event event = {};
    event.events = EPOLLIN;
    event.data.fd = end;
    epoll_ctl(waiting, EPOLL_CTL_ADD, end, &event);
    thread = std::thread([this] { Run(); });
}

SocketWatcher::~SocketWatcher()
{
    eventfd_write(end, 1);
    thread.join();
    close(end);
    close(waiting);
}

void SocketWatcher::Watch(int socket, uint32_t events) const
{
    epoll_event event = {};
    event.events = events | EPOLLONESHOT;
    event.data.fd = socket;
    if (epoll_ctl(waiting, EPOLL_CTL_MOD, socket, &event) && errno == ENOENT)
        epoll_ctl(waiting, EPOLL_CTL_ADD, socket, &event);
}

void SocketWatcher::Run() const
{
    for (epoll_event event = {}; epoll_wait(waiting, &event, 1, -1) != 0;)
    {
        if (event.data.fd == end)
            return;
        listening->Tell();
    }
}

namespace
{

uint16_t ErrorOfResolver(int result)
{
    switch (result)
    {
    case EAI_NONAME: return HostNotFound;
    case EAI_AGAIN: return HostTryAgain;
    case EAI_NODATA:
    case EAI_ADDRFAMILY: return HostNoData;
    case EAI_MEMORY: return SocketNoBuffers;
    default: return HostNoRecovery;
    }
}

uint16_t FindByName(const std::string &name, HostEntry &host)
{
    addrinfo hints = {}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM; // each address once
    hints.ai_flags = AI_CANONNAME;
    if (const int result = getaddrinfo(name.c_str(), nullptr, &hints, &found))
        return ErrorOfResolver(result);
    host.name = found->ai_canonname ? found->ai_canonname : name;
    if (host.name != name)
        host.aliases.push_back(name);
    for (const addrinfo *one = found; one; one = one->ai_next)
        host.addresses.push_back(reinterpret_cast<const sockaddr_in *>(one->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(found);
    return 0;
}

uint16_t FindByAddress(uint32_t address, HostEntry &host)
{
    sockaddr_in asked = {};
    asked.sin_family = AF_INET;
    asked.sin_addr.s_addr = address;
    std::array<char, NI_MAXHOST> name = {};
    if (const int result = getnameinfo(reinterpret_cast<const sockaddr *>(&asked), sizeof asked, name.data(), name.size(), nullptr, 0, NI_NAMEREQD))
        return ErrorOfResolver(result);
    host.name = name.data();
    host.addresses.push_back(address);
    return 0;
}

} // namespace

std::shared_ptr<HostRequest> HostRequest::Start(std::function<uint16_t(HostEntry &)> ask, std::shared_ptr<Listening> listener)
{
    auto request = std::make_shared<HostRequest>();
    std::thread([request, ask = std::move(ask), listener = std::move(listener)] {
        HostEntry host;
        const uint16_t error = ask(host);
        {
            const std::lock_guard lock(request->mutex);
            request->answer = std::move(host);
            request->failure = error;
            request->done = true;
        }
        listener->Tell();
    }).detach();
    return request;
}

std::shared_ptr<HostRequest> HostRequest::ByName(const std::string &name, std::shared_ptr<Listening> listener)
{
    return Start([name](HostEntry &host) { return FindByName(name, host); }, std::move(listener));
}

std::shared_ptr<HostRequest> HostRequest::ByAddress(uint32_t address, std::shared_ptr<Listening> listener)
{
    return Start([address](HostEntry &host) { return FindByAddress(address, host); }, std::move(listener));
}

bool HostRequest::IsDone(HostEntry &host, uint16_t &error)
{
    const std::lock_guard lock(mutex);
    if (!done)
        return false;
    host = answer;
    error = failure;
    return true;
}

} // namespace neo3x
