; SPDX-License-Identifier: GPL-2.0-or-later
; The numbers under which WINSOCK.DLL exports its functions, from the specification of
; Windows Sockets 1.1. `winsock Function, argument, ...` calls one, and TRY logs the result.
MODULE_REFERENCE WINSOCK, 'WINSOCK'
%define WINSOCK_accept 1
%define WINSOCK_bind 2
%define WINSOCK_closesocket 3
%define WINSOCK_connect 4
%define WINSOCK_getpeername 5
%define WINSOCK_getsockname 6
%define WINSOCK_getsockopt 7
%define WINSOCK_htonl 8
%define WINSOCK_htons 9
%define WINSOCK_inet_addr 10
%define WINSOCK_inet_ntoa 11
%define WINSOCK_ioctlsocket 12
%define WINSOCK_listen 13
%define WINSOCK_ntohl 14
%define WINSOCK_ntohs 15
%define WINSOCK_recv 16
%define WINSOCK_recvfrom 17
%define WINSOCK_select 18
%define WINSOCK_send 19
%define WINSOCK_sendto 20
%define WINSOCK_setsockopt 21
%define WINSOCK_shutdown 22
%define WINSOCK_socket 23
%define WINSOCK_gethostbyaddr 51
%define WINSOCK_gethostbyname 52
%define WINSOCK_getprotobyname 53
%define WINSOCK_getprotobynumber 54
%define WINSOCK_getservbyname 55
%define WINSOCK_getservbyport 56
%define WINSOCK_gethostname 57
%define WINSOCK_WSAAsyncSelect 101
%define WINSOCK_WSAAsyncGetHostByAddr 102
%define WINSOCK_WSAAsyncGetHostByName 103
%define WINSOCK_WSAAsyncGetProtoByNumber 104
%define WINSOCK_WSAAsyncGetProtoByName 105
%define WINSOCK_WSAAsyncGetServByPort 106
%define WINSOCK_WSAAsyncGetServByName 107
%define WINSOCK_WSACancelAsyncRequest 108
%define WINSOCK_WSASetBlockingHook 109
%define WINSOCK_WSAUnhookBlockingHook 110
%define WINSOCK_WSAGetLastError 111
%define WINSOCK_WSASetLastError 112
%define WINSOCK_WSACancelBlockingCall 113
%define WINSOCK_WSAIsBlocking 114
%define WINSOCK_WSAStartup 115
%define WINSOCK_WSACleanup 116
%define WINSOCK_IsInSet 151     ; __WSAFDIsSet
%macro winsock 1
    CALL_WITH WINSOCK, WINSOCK_%1
%endmacro
%macro winsock 2-*
    CALL_WITH WINSOCK, WINSOCK_%1, %{2:-1}
%endmacro
; Title, function, arguments: logs AX and, if it is SOCKET_ERROR, the error. AX survives.
%macro TRY 2-*
    winsock %{2:-1}
    log %1, ax
    cmp ax, -1
    jne %%done
    push ax
    winsock WSAGetLastError
    log '    its error', ax
    pop ax
%%done:
%endmacro
AF_INET equ 2
SOCK_STREAM equ 1
SOCK_DGRAM equ 2
SOL_SOCKET equ 0xffff
FIONBIO equ 0x8004667e
FIONREAD equ 0x4004667f
SIOCATMARK equ 0x40047307
FD_READ equ 1
FD_WRITE equ 2
FD_OOB equ 4
FD_ACCEPT equ 8
FD_CONNECT equ 0x10
FD_CLOSE equ 0x20
