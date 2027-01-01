<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# WINSOCK.DLL: Windows Sockets on Linux's network

Windows 3.1 has no WINSOCK.DLL. It came with products for TCP/IP, each with a protocol stack of its own and a driver for a network card or a
modem. neo3x has neither card nor modem: its WINSOCK.DLL (`src/winsock/`) hands everything to the sockets of Linux.

What is right comes from the published specification, *Windows Sockets, Version 1.1* (20 January 1993), whose appendix has the numbers of
all functions and constants ([ibiblio](https://www.ibiblio.org/pub/micro/pc-stuff/ms-windows/winsock/winsock-1.1/winsock.html)). There is no
original to compare with.

## Who may use it

Only with the option `--network`. Without it the library is there, but WSAStartup answers WSASYSNOTREADY (10091), and the terminal says once
which program wanted the network. neo3x takes the place of any WINSOCK.DLL that a program brings: such a one would look for a card.

## How it works

- **A host's socket never blocks.** When a program's socket may, its function tries, and if there is nothing yet: calls the program's blocking hook,
  lets the other programs run, sleeps until something happens, and tries again (`Winsock::Block`, `Kernel::Rest`).
- **The usual hook** takes one message and dispatches it. For WM_QUIT it ends the waiting call with WSAEINTR and posts the message again.
  The specification's own example would lose it, and the program would never end.
- **A thread** waits for the sockets (`SocketWatcher`, epoll) and only wakes the guest. The messages of WSAAsyncSelect are posted from the
  guest's thread, as an interrupt would, by USER's PostMessage, which allows that.
- **A queue holds 8 messages.** If it is full, the message comes with a later tick of the clock, as long as the window exists.
- **Names** are looked up by the host (getaddrinfo) in a thread of their own; services and protocols come from its /etc/services and /etc/protocols.
- **The answer of gethostbyname** and its relatives lies in memory of the program that asked, which goes with it.
- When a program ends without WSACleanup, its sockets are closed, and connections that are open are reset.

## Where the specification leaves a choice

| What | neo3x |
|---|---|
| Sockets at the same time | 256 for all programs; WSAStartup says so. A handle that was closed is not used again at once |
| Whose is a socket | Of the program that made it. For others it is WSAENOTSOCK |
| Kinds of sockets | TCP and UDP. Raw ones, as for a ping, are refused (WSAESOCKTNOSUPPORT), as the specification allows |
| connect() without waiting | Always WSAEWOULDBLOCK first, also on the same computer, where Linux may be through at once |
| SO_DEBUG | Is remembered, and does nothing |
| SO_SNDBUF, SO_RCVBUF | At most 32767; Linux doubles them for itself, which programs do not see |
| MSG_DONTROUTE | Has no effect |

## Where Linux is different, and programs do not notice

- Closing a connection with something left to read resets it on Linux, and what was sent last may be lost. neo3x reads the rest first.
- After an attempt to connect that failed, the next one fails once more with ECONNABORTED on Linux. neo3x tries again.
- Linux tells an unbound socket's name, listens without a name and connects to 0.0.0.0. Here these are errors, as in the specification.
- After shutdown(0) Linux tells the other end nothing, but itself the end of the connection. neo3x does not tell Linux then.

One difference stays: Linux keeps the ports below 1024 for its administrator, so a server at port 80 or 21 gets WSAEACCES. The terminal says
why.

## Tests

`sockets` has every function that waits and every error, `posts` the messages, `fetch` gets a file from `tests/kernel/webserver.py`. All of it stays on
the computer that runs the tests. `postbox.asm` stands in for USER; the VM tests run `fetch` with the original USER.
