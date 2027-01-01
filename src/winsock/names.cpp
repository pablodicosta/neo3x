// SPDX-License-Identifier: GPL-2.0-or-later
// WINSOCK.DLL's functions for names and addresses of computers, services and protocols.
#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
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

constexpr uint16_t Internet = 2, AddressSize = 4;

Winsock &Library(const Kernel &kernel) { return kernel.drivers->winsock; }

// A hostent, servent or protoent, with what it points to behind it
class Structure
{
  public:
    Structure(uint32_t begin, size_t size) : place(begin), bytes(size) {}
    void Word(size_t at, uint16_t value) { Store16(&bytes[at], value); }
    void Text(size_t at, const std::string &text)
    {
        Store32(&bytes[at], uint32_t(place + bytes.size()));
        bytes.insert(bytes.end(), text.c_str(), text.c_str() + text.size() + 1);
    }
    // A table of pointers with a 0 behind them
    void List(size_t at, const std::vector<std::string> &items)
    {
        const size_t table = bytes.size();
        Store32(&bytes[at], uint32_t(place + table));
        bytes.resize(table + (items.size() + 1) * 4);
        for (size_t i = 0; i < items.size(); ++i)
            Text(table + i * 4, items[i]);
    }
    std::vector<uint8_t> Bytes() const { return bytes; }

  private:
    uint32_t place;
    std::vector<uint8_t> bytes;
};

// All begin with the name and the other names.
Structure Begin(uint32_t place, size_t size, const std::string &name, const std::vector<std::string> &others)
{
    Structure result(place, size);
    result.Text(0, name);
    result.List(4, others);
    return result;
}

std::vector<uint8_t> HostRecord(uint32_t place, const HostEntry &host)
{
    constexpr size_t MostAddresses = 32, Size = 16; // so that all fits into the 1024 bytes that programs have for it
    Structure result = Begin(place, Size, host.name, host.aliases);
    result.Word(8, Internet);
    result.Word(10, AddressSize);
    std::vector<std::string> addresses;
    for (size_t i = 0; i < std::min(host.addresses.size(), MostAddresses); ++i)
        addresses.emplace_back(reinterpret_cast<const char *>(&host.addresses[i]), AddressSize);
    result.List(12, addresses);
    return result.Bytes();
}

Winsock::Question AboutHost(std::shared_ptr<HostRequest> request)
{
    return [request = std::move(request)](Winsock::Record &record, uint16_t &error) {
        HostEntry host;
        if (!request->IsDone(host, error))
            return false;
        record = [host](uint32_t place) { return HostRecord(place, host); };
        return true;
    };
}

Winsock::Question Known(const Winsock::Record &answer)
{
    return [answer](Winsock::Record &record, uint16_t &error) {
        record = answer;
        error = answer ? 0 : HostNoData;
        return true;
    };
}

std::vector<std::string> Texts(char *const *list)
{
    std::vector<std::string> result;
    for (; *list; ++list)
        result.emplace_back(*list);
    return result;
}

using Room = std::array<char, 4096>; // for the host's own tables

Winsock::Question Service(const servent *found)
{
    if (!found)
        return Known({});
    const std::string name = found->s_name, protocol = found->s_proto;
    return Known([name, protocol, others = Texts(found->s_aliases), port = uint16_t(found->s_port)](uint32_t place) {
        Structure result = Begin(place, 14, name, others);
        result.Word(8, port);
        result.Text(10, protocol);
        return result.Bytes();
    });
}
Winsock::Question Protocol(const protoent *found)
{
    if (!found)
        return Known({});
    const std::string name = found->p_name;
    return Known([name, others = Texts(found->p_aliases), number = uint16_t(found->p_proto)](uint32_t place) {
        Structure result = Begin(place, 10, name, others);
        result.Word(8, number);
        return result.Bytes();
    });
}

// A text that a program gave; without one, or at a wrong place, it is empty.
std::string TextAt(const Kernel &kernel, uint32_t place)
{
    std::string text;
    return place && kernel.guest.ReadString(place, text) ? text : "";
}

// --- the questions, for both ways to ask them

Winsock::Question HostByName(const Kernel &kernel, uint32_t name)
{
    return AboutHost(HostRequest::ByName(TextAt(kernel, name), Library(kernel).listening));
}
Winsock::Question HostByAddress(const Kernel &kernel, uint32_t address, uint16_t length, uint16_t type)
{
    const uint8_t *const bytes = length == AddressSize && type == Internet ? kernel.guest.At(address, AddressSize) : nullptr;
    return bytes ? AboutHost(HostRequest::ByAddress(Load32(bytes), Library(kernel).listening)) : Known({});
}
Winsock::Question ProtocolByName(const Kernel &kernel, uint32_t name)
{
    protoent entry = {}, *found = nullptr;
    Room room;
    getprotobyname_r(TextAt(kernel, name).c_str(), &entry, room.data(), room.size(), &found);
    return Protocol(found);
}
Winsock::Question ProtocolByNumber(uint16_t number)
{
    protoent entry = {}, *found = nullptr;
    Room room;
    getprotobynumber_r(number, &entry, room.data(), room.size(), &found);
    return Protocol(found);
}
Winsock::Question ServiceByName(const Kernel &kernel, uint32_t name, uint32_t protocol)
{
    servent entry = {}, *found = nullptr;
    Room room;
    const std::string wanted = TextAt(kernel, protocol);
    getservbyname_r(TextAt(kernel, name).c_str(), wanted.empty() ? nullptr : wanted.c_str(), &entry, room.data(), room.size(), &found);
    return Service(found);
}
Winsock::Question ServiceByPort(const Kernel &kernel, uint16_t port, uint32_t protocol)
{
    servent entry = {}, *found = nullptr;
    Room room;
    const std::string wanted = TextAt(kernel, protocol);
    getservbyport_r(port, wanted.empty() ? nullptr : wanted.c_str(), &entry, room.data(), room.size(), &found);
    return Service(found);
}

// --- waiting for the answer

uint32_t GetHostByAddress(Kernel &kernel, uint32_t address, uint16_t length, uint16_t type)
{
    return Library(kernel).AnswerNow(HostByAddress(kernel, address, length, type));
}
uint32_t GetHostByName(Kernel &kernel, uint32_t name) { return Library(kernel).AnswerNow(HostByName(kernel, name)); }
uint32_t GetProtocolByName(Kernel &kernel, uint32_t name) { return Library(kernel).AnswerNow(ProtocolByName(kernel, name)); }
uint32_t GetProtocolByNumber(Kernel &kernel, uint16_t number) { return Library(kernel).AnswerNow(ProtocolByNumber(number)); }
uint32_t GetServiceByName(Kernel &kernel, uint32_t name, uint32_t protocol) { return Library(kernel).AnswerNow(ServiceByName(kernel, name, protocol)); }
uint32_t GetServiceByPort(Kernel &kernel, uint16_t port, uint32_t protocol) { return Library(kernel).AnswerNow(ServiceByPort(kernel, port, protocol)); }

// --- or a message when it is there

uint16_t AsyncHostByAddress(Kernel &kernel, uint16_t window, uint16_t message, uint32_t address, uint16_t length, uint16_t type, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(HostByAddress(kernel, address, length, type), window, message, place, room);
}
uint16_t AsyncHostByName(Kernel &kernel, uint16_t window, uint16_t message, uint32_t name, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(HostByName(kernel, name), window, message, place, room);
}
uint16_t AsyncProtocolByNumber(Kernel &kernel, uint16_t window, uint16_t message, uint16_t number, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(ProtocolByNumber(number), window, message, place, room);
}
uint16_t AsyncProtocolByName(Kernel &kernel, uint16_t window, uint16_t message, uint32_t name, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(ProtocolByName(kernel, name), window, message, place, room);
}
uint16_t AsyncServiceByPort(Kernel &kernel, uint16_t window, uint16_t message, uint16_t port, uint32_t protocol, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(ServiceByPort(kernel, port, protocol), window, message, place, room);
}
uint16_t AsyncServiceByName(Kernel &kernel, uint16_t window, uint16_t message, uint32_t name, uint32_t protocol, uint32_t place, uint16_t room)
{
    return Library(kernel).AnswerLater(ServiceByName(kernel, name, protocol), window, message, place, room);
}
uint16_t CancelAsyncRequest(Kernel &kernel, uint16_t number) { return Library(kernel).CancelQuestion(number); }

// --- without a question

uint16_t GetHostName(Kernel &kernel, uint32_t place, uint16_t room)
{
    Winsock &winsock = Library(kernel);
    if (!winsock.MayCall())
        return 0xffff;
    std::array<char, 256> name = {};
    gethostname(name.data(), name.size() - 1);
    const std::string text = name.data();
    if (text.size() >= room || !kernel.guest.At(place, room))
        return winsock.Fail(SocketFault);
    kernel.guest.WriteString(place, text, room);
    return 0;
}

uint32_t AddressOfText(Kernel &kernel, uint32_t text) { return inet_addr(TextAt(kernel, text).c_str()); }

uint32_t TextOfAddress(Kernel &kernel, uint32_t address)
{
    const uint32_t place = Library(kernel).Memory(Winsock::TextPlace);
    std::array<char, Winsock::TextRoom> text = {};
    inet_ntop(AF_INET, &address, text.data(), text.size());
    if (place)
        kernel.guest.WriteString(place, text.data(), Winsock::TextRoom);
    return place;
}

} // namespace

void AddWinsockNames(Exports &table)
{
    table.Add(10, "INET_ADDR", AddressOfText);
    table.Add(11, "INET_NTOA", TextOfAddress);
    table.Add(51, "GETHOSTBYADDR", GetHostByAddress);
    table.Add(52, "GETHOSTBYNAME", GetHostByName);
    table.Add(53, "GETPROTOBYNAME", GetProtocolByName);
    table.Add(54, "GETPROTOBYNUMBER", GetProtocolByNumber);
    table.Add(55, "GETSERVBYNAME", GetServiceByName);
    table.Add(56, "GETSERVBYPORT", GetServiceByPort);
    table.Add(57, "GETHOSTNAME", GetHostName);
    table.Add(102, "WSAASYNCGETHOSTBYADDR", AsyncHostByAddress);
    table.Add(103, "WSAASYNCGETHOSTBYNAME", AsyncHostByName);
    table.Add(104, "WSAASYNCGETPROTOBYNUMBER", AsyncProtocolByNumber);
    table.Add(105, "WSAASYNCGETPROTOBYNAME", AsyncProtocolByName);
    table.Add(106, "WSAASYNCGETSERVBYPORT", AsyncServiceByPort);
    table.Add(107, "WSAASYNCGETSERVBYNAME", AsyncServiceByName);
    table.Add(108, "WSACANCELASYNCREQUEST", CancelAsyncRequest);
}

} // namespace neo3x
