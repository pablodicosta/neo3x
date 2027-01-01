; SPDX-License-Identifier: GPL-2.0-or-later
; WINSOCK.DLL: every function that waits for its answer, with sockets that talk to each
; other on this computer, and every error that a program can cause.
%define MODULE 'SOCKETS'
%define SEGMENT_ROOM 0x8000
%include "ne.inc"
%include "kernel.inc"
%include "winsock.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

%macro ADDRESS_OF 1             ; a text
    TEXT %1
    winsock inet_addr, ds, last_text
    logd %strcat('inet_addr of ', %1), dx, ax
%endmacro
%macro GET_OPTION 4             ; title, socket, level, option
    mov word [length], 4
    mov dword [value], 0x55555555
    TRY %1, getsockopt, %2, %3, %4, ds, value, ds, length
    logm '    value', ds, value, 4
    log '    length', word [length]
%endmacro
%macro SET_OPTION 5             ; title, socket, level, option, value
    mov word [value], %5
    TRY %1, setsockopt, %2, %3, %4, ds, value, 2
%endmacro
%macro SET_ONE 2                ; a set with one socket
    mov word [%1], 1
    mov ax, %2
    mov [%1 + 2], ax
%endmacro
%macro SELECT 1                 ; title; the sets and the time are there
    TRY %1, select, 0, ds, reads, ds, writes, ds, failures, ds, time
    log '    to read', word [reads]
    log '    to write', word [writes]
    log '    failed', word [failures]
%endmacro
%macro CONTROL 4                ; title, socket, command, value
    mov dword [value], %4
    TRY %1, ioctlsocket, %2, dword %3, ds, value
    logd '    value', word [value + 2], word [value]
%endmacro
%macro ADDRESS 2                ; the place of one, the port as it is sent
    mov word [%1], AF_INET
    mov ax, %2
    mov [%1 + 2], ax
    mov dword [%1 + 4], 0x0100007f
%endmacro
%macro LOG_ENTRY 1              ; of a hostent, ...: the name, the first other name
    log %1, ax
    mov es, dx
    mov bx, ax
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    note 'before WSAStartup'
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    TRY 'WSACleanup', WSACleanup
    TRY 'WSACancelBlockingCall', WSACancelBlockingCall
    winsock WSAIsBlocking
    log 'WSAIsBlocking', ax
    winsock WSAStartup, 0x0001, ds, about
    log 'WSAStartup 1.0', ax
%ifdef OFFLINE                  ; only this much, without the option --network
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov ax, 0x4c00
    int 0x21
%endif
    winsock WSAStartup, 0x0101, 0, 0
    log 'WSAStartup without a place', ax
    winsock WSAStartup, 0x0202, ds, about
    log 'WSAStartup 2.2', ax
    log '    version', word [about]
    log '    highest version', word [about + 2]
    cmp word [about + 390], 8
    setae al
    mov ah, 0
    log '    8 sockets or more', ax
    winsock WSAStartup, 0x0101, ds, about
    log 'WSAStartup 1.1', ax
    TRY 'WSACleanup, one of two', WSACleanup

    winsock htonl, dword 0x12345678
    logd 'htonl', dx, ax
    winsock ntohl, dword 0x12345678
    logd 'ntohl', dx, ax
    winsock htons, 0x1234
    log 'htons', ax
    winsock ntohs, 0x1234
    log 'ntohs', ax
    ADDRESS_OF '127.0.0.1'
    ADDRESS_OF '128.2.258'
    ADDRESS_OF '10.258'
    ADDRESS_OF '0x7f000001'
    ADDRESS_OF '1.2.3.256'
    ADDRESS_OF 'localhost'
    winsock inet_ntoa, dword 0x0201a8c0
    logs 'inet_ntoa', dx, ax
    winsock WSASetLastError, 1234
    winsock WSAGetLastError
    log 'WSAGetLastError', ax

    note 'kinds of sockets'
    TRY 'family 5', socket, 5, SOCK_STREAM, 0
    TRY 'no family and no protocol', socket, 0, SOCK_STREAM, 0
    TRY 'type 9', socket, AF_INET, 9, 0
    TRY 'TCP for datagrams', socket, AF_INET, SOCK_DGRAM, 6
    TRY 'protocol 99', socket, AF_INET, SOCK_STREAM, 99
    TRY 'the server', socket, AF_INET, SOCK_STREAM, 0
    mov [server], ax
    TRY 'the client', socket, 0, SOCK_STREAM, 6
    mov [client], ax
    TRY 'datagrams', socket, AF_INET, SOCK_DGRAM, 17
    mov [datagrams], ax

    note 'options'
    GET_OPTION 'SO_TYPE', [server], SOL_SOCKET, 0x1008
    GET_OPTION 'SO_TYPE of datagrams', [datagrams], SOL_SOCKET, 0x1008
    GET_OPTION 'SO_ERROR', [server], SOL_SOCKET, 0x1007
    GET_OPTION 'SO_ACCEPTCONN', [server], SOL_SOCKET, 2
    GET_OPTION 'SO_ACCEPTCONN of datagrams', [datagrams], SOL_SOCKET, 2
    GET_OPTION 'SO_DEBUG', [server], SOL_SOCKET, 1
    SET_OPTION 'SO_DEBUG', [server], SOL_SOCKET, 1, 1
    GET_OPTION 'SO_DEBUG', [server], SOL_SOCKET, 1
    GET_OPTION 'SO_KEEPALIVE', [server], SOL_SOCKET, 8
    SET_OPTION 'SO_KEEPALIVE', [server], SOL_SOCKET, 8, 0x100
    GET_OPTION 'SO_KEEPALIVE', [server], SOL_SOCKET, 8
    SET_OPTION 'SO_KEEPALIVE of datagrams', [datagrams], SOL_SOCKET, 8, 1
    SET_OPTION 'SO_BROADCAST', [server], SOL_SOCKET, 0x20, 1
    SET_OPTION 'SO_BROADCAST of datagrams', [datagrams], SOL_SOCKET, 0x20, 1
    GET_OPTION 'SO_BROADCAST of datagrams', [datagrams], SOL_SOCKET, 0x20
    SET_OPTION 'SO_REUSEADDR', [server], SOL_SOCKET, 4, 1
    GET_OPTION 'SO_REUSEADDR', [server], SOL_SOCKET, 4
    GET_OPTION 'TCP_NODELAY', [client], 6, 1
    SET_OPTION 'TCP_NODELAY', [client], 6, 1, 1
    GET_OPTION 'TCP_NODELAY', [client], 6, 1
    SET_OPTION 'SO_RCVBUF', [client], SOL_SOCKET, 0x1002, 8192
    GET_OPTION 'SO_RCVBUF', [client], SOL_SOCKET, 0x1002
    GET_OPTION 'SO_DONTLINGER', [client], SOL_SOCKET, 0xff7f
    GET_OPTION 'SO_LINGER', [client], SOL_SOCKET, 0x80
    mov dword [value], 0x00050001
    TRY 'SO_LINGER', setsockopt, [client], SOL_SOCKET, 0x80, ds, value, 4
    TRY 'SO_LINGER, too short', setsockopt, [client], SOL_SOCKET, 0x80, ds, value, 2
    GET_OPTION 'SO_LINGER', [client], SOL_SOCKET, 0x80
    GET_OPTION 'SO_DONTLINGER', [client], SOL_SOCKET, 0xff7f
    SET_OPTION 'SO_DONTLINGER', [client], SOL_SOCKET, 0xff7f, 1
    GET_OPTION 'SO_LINGER', [client], SOL_SOCKET, 0x80
    GET_OPTION 'SO_RCVTIMEO', [client], SOL_SOCKET, 0x1006
    SET_OPTION 'SO_TYPE', [client], SOL_SOCKET, 0x1008, 2
    SET_OPTION 'level 1', [client], 1, 1, 1
    mov word [length], 1
    TRY 'a value without room', getsockopt, [server], SOL_SOCKET, 1, ds, value, ds, length

    note 'the server'
    TRY 'listen without a name', listen, [server], 5
    TRY 'getsockname', getsockname, [server], ds, name, ds, length
    ADDRESS name, 0
    TRY 'bind, too short', bind, [server], ds, name, 8
    mov word [name], 5
    TRY 'bind, another family', bind, [server], ds, name, 16
    mov word [name], AF_INET
    TRY 'bind', bind, [server], ds, name, 16
    TRY 'bind again', bind, [server], ds, name, 16
    mov word [length], 8
    TRY 'getsockname, too short', getsockname, [server], ds, name, ds, length
    mov word [length], 20
    TRY 'getsockname', getsockname, [server], ds, name, ds, length
    log '    length', word [length]
    log '    family', word [name]
    logm '    address', ds, name + 4, 4
    mov ax, [name + 2]
    mov [port], ax
    test ax, ax
    setnz al
    mov ah, 0
    log '    has a port', ax
    TRY 'accept too early', accept, [server], 0, 0, 0, 0
    TRY 'getpeername', getpeername, [server], ds, name, ds, length
    TRY 'listen', listen, [server], 100
    GET_OPTION 'SO_ACCEPTCONN', [server], SOL_SOCKET, 2
    CONTROL 'FIONBIO', [server], FIONBIO, 1
    TRY 'accept without a client', accept, [server], 0, 0, 0, 0
    TRY 'datagrams, listen', listen, [datagrams], 1
    TRY 'datagrams, accept', accept, [datagrams], 0, 0, 0, 0

    note 'the client'
    TRY 'send too early', send, [client], ds, hello, 5, 0
    TRY 'recv too early', recv, [client], ds, buffer, 5, 0
    TRY 'shutdown too early', shutdown, [client], 1
    ADDRESS name, [port]
    mov dword [name + 4], 0
    TRY 'connect to nobody', connect, [client], ds, name, 16
    ADDRESS name, [port]
    TRY 'connect', connect, [client], ds, name, 16
    TRY 'connect again', connect, [client], ds, name, 16
    mov word [length], 16
    TRY 'getpeername', getpeername, [client], ds, name, ds, length
    mov ax, [name + 2]
    sub ax, [port]
    log '    other port', ax
    mov dword [time], 2
    mov dword [time + 4], 0
    SET_ONE reads, [server]
    SET_ONE writes, [client]
    SET_ONE failures, [client]
    SELECT 'select'
    winsock IsInSet, [server], ds, reads
    log '    is in the set', ax
    winsock IsInSet, [client], ds, reads
    log '    is not', ax
    mov word [length], 16
    TRY 'accept', accept, [server], ds, name, ds, length
    mov [connection], ax
    logm '    from', ds, name + 4, 4
    mov ax, [name + 2]
    mov [client_port], ax
    mov word [length], 16
    winsock getsockname, [client], ds, name, ds, length
    mov ax, [name + 2]
    sub ax, [client_port]
    log '    other port', ax

    note 'sending'
    TRY 'send', send, [client], ds, hello, 11, 0
    SET_ONE reads, [connection]
    mov word [writes], 0
    mov word [failures], 0
    SELECT 'select'
    CONTROL 'FIONREAD', [connection], FIONREAD, 0
    TRY 'recv, only a look', recv, [connection], ds, buffer, 5, 2
    TRY 'recv', recv, [connection], ds, buffer, 6, 0
    logm '    it', ds, buffer, 6
    TRY 'recv, the rest', recv, [connection], ds, buffer, 100, 0
    logm '    it', ds, buffer, 5
    TRY 'recv, a wrong place', recv, [connection], 0, 0, 100, 0
    TRY 'recv, nothing left', recv, [connection], ds, buffer, 100, 0
    mov dword [time], 0
    SET_ONE reads, [connection]
    SELECT 'select, nothing left'
    mov dword [time + 4], 100000
    SET_ONE reads, [connection]
    SELECT 'select for a tenth of a second'
    mov dword [time + 4], 1000000
    SELECT 'select, a wrong time'
    TRY 'send urgent data', send, [client], ds, hello, 1, 1
    mov dword [time], 2
    mov dword [time + 4], 0
    SET_ONE failures, [connection]
    SELECT 'select'
    TRY 'recv urgent data', recv, [connection], ds, buffer, 100, 1
    logm '    it', ds, buffer, 1
    TRY 'urgent datagrams', sendto, [datagrams], ds, hello, 1, 1, ds, name, 16

    note 'waiting'
    CONTROL 'FIONBIO', [connection], FIONBIO, 0
    kernel MakeProcInstance, cs, hook, [instance]
    mov [our_hook], ax
    mov [our_hook + 2], dx
    winsock WSASetBlockingHook, dx, ax
    mov [usual_hook], ax
    mov [usual_hook + 2], dx
    or ax, dx
    setnz al
    mov ah, 0
    log 'there was another hook', ax
    TRY 'recv, cancelled', recv, [connection], ds, buffer, 100, 0
    log '    calls of the hook', word [hook_calls]
    winsock WSASetBlockingHook, word [usual_hook + 2], word [usual_hook]
    sub ax, [our_hook]
    log 'the hook before, less ours', ax
    TRY 'WSAUnhookBlockingHook', WSAUnhookBlockingHook
    TRY 'WSACancelBlockingCall', WSACancelBlockingCall

    note 'as much as it takes'
    CONTROL 'FIONBIO', [client], FIONBIO, 1
.fill:
    winsock send, [client], ds, buffer, 4096, 0
    cmp ax, -1
    je .full
    add [sent], ax
    adc word [sent + 2], 0
    jmp .fill
.full:
    winsock WSAGetLastError
    log 'send, and no more room', ax
    SET_ONE writes, [client]
    mov word [reads], 0
    mov word [failures], 0
    mov dword [time], 0
    SELECT 'select'
    CONTROL 'FIONBIO', [connection], FIONBIO, 1
.empty:
    winsock recv, [connection], ds, buffer, 4096, 0
    cmp ax, -1
    je .nothing
    sub [sent], ax
    sbb word [sent + 2], 0
    jmp .empty
.nothing:                       ; some may still be on its way
    SET_ONE reads, [connection]
    mov word [writes], 0
    mov dword [time + 4], 200000
    winsock select, 0, ds, reads, 0, 0, 0, 0, ds, time
    test ax, ax
    jnz .empty
    logd 'sent, less received', word [sent + 2], word [sent]

    note 'the end'
    TRY 'shutdown, a wrong way', shutdown, [client], 3
    TRY 'shutdown', shutdown, [client], 1
    TRY 'send', send, [client], ds, hello, 5, 0
    mov dword [time], 2
    SET_ONE reads, [connection]
    SELECT 'select'
    TRY 'recv', recv, [connection], ds, buffer, 100, 0
    TRY 'send back', send, [connection], ds, hello, 5, 0
    TRY 'shutdown of receiving', shutdown, [connection], 0
    TRY 'recv', recv, [connection], ds, buffer, 100, 0
    mov dword [value], 0x00050001
    winsock setsockopt, [connection], SOL_SOCKET, 0x80, ds, value, 4
    TRY 'closesocket that would wait', closesocket, [connection]
    CONTROL 'FIONBIO', [connection], FIONBIO, 0
    TRY 'closesocket that waits', closesocket, [connection]
    TRY 'closesocket again', closesocket, [connection]
    mov dword [time], 2
    SET_ONE reads, [client]
    mov word [writes], 0
    SELECT 'select'
    TRY 'recv what came before the end', recv, [client], ds, buffer, 100, 0
    TRY 'closesocket', closesocket, [client]

    note 'a hard end'
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [client], ax
    ADDRESS name, [port]
    TRY 'connect', connect, [client], ds, name, 16
    CONTROL 'FIONBIO', [server], FIONBIO, 0
    TRY 'accept', accept, [server], 0, 0, 0, 0
    mov [connection], ax
    mov dword [value], 0x00000001
    winsock setsockopt, [connection], SOL_SOCKET, 0x80, ds, value, 4
    TRY 'closesocket', closesocket, [connection]
    TRY 'recv', recv, [client], ds, buffer, 100, 0
    TRY 'recv again', recv, [client], ds, buffer, 100, 0
    TRY 'closesocket', closesocket, [client]

    note 'nobody there'
    TRY 'closesocket', closesocket, [server]
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [client], ax
    TRY 'connect', connect, [client], ds, name, 16
    CONTROL 'FIONBIO', [client], FIONBIO, 1
    TRY 'connect without waiting', connect, [client], ds, name, 16
    mov dword [time], 2
    mov word [reads], 0
    SET_ONE writes, [client]
    SET_ONE failures, [client]
    SELECT 'select'
    GET_OPTION 'SO_ERROR', [client], SOL_SOCKET, 0x1007
    GET_OPTION 'SO_ERROR again', [client], SOL_SOCKET, 0x1007
    TRY 'closesocket', closesocket, [client]
    SELECT 'select of a socket that is gone'

    note 'datagrams'
    TRY 'recv without a name', recv, [datagrams], ds, buffer, 100, 0
    ADDRESS name, 0
    TRY 'bind', bind, [datagrams], ds, name, 16
    mov word [length], 16
    winsock getsockname, [datagrams], ds, name, ds, length
    TRY 'another one', socket, AF_INET, SOCK_DGRAM, 0
    mov [client], ax
    TRY 'send without a name', send, [client], ds, hello, 5, 0
    TRY 'sendto', sendto, [client], ds, hello, 11, 0, ds, name, 16
    TRY 'connect', connect, [client], ds, name, 16
    TRY 'send', send, [client], ds, hello, 5, 0
    TRY 'send, none', send, [client], ds, hello, 0, 0
    mov word [length], 16
    TRY 'recvfrom, too short', recvfrom, [datagrams], ds, buffer, 4, 0, ds, name, ds, length
    logm '    it', ds, buffer, 4
    logm '    from', ds, name + 4, 4
    TRY 'recvfrom', recvfrom, [datagrams], ds, buffer, 100, 0, ds, name, ds, length
    TRY 'recvfrom, none', recvfrom, [datagrams], ds, buffer, 100, 0, 0, 0, 0, 0
    TRY 'beyond the segment', send, [client], ds, 0, 0x7fff, 0

    note 'names'
    TEXT 'localhost'
    winsock gethostbyname, ds, last_text
    mov es, dx
    mov bx, ax
    les di, [es:bx]
    logs 'gethostbyname', es, di
    mov es, dx
    log '    kind', word [es:bx + 8]
    log '    length', word [es:bx + 10]
    les di, [es:bx + 12]
    les di, [es:di]
    logm '    address', es, di, 4
    TEXT '127.0.0.2'
    winsock gethostbyname, ds, last_text
    mov es, dx
    mov bx, ax
    les di, [es:bx + 12]
    logd '    one address', word [es:di + 6], word [es:di + 4]
    les di, [es:di]
    logm 'gethostbyname of an address', es, di, 4
    TEXT 'http'
    mov si, last_text
    TEXT 'tcp'
    winsock getservbyname, ds, si, ds, last_text
    call log_service
    winsock getservbyname, ds, si, 0, 0
    call log_service
    winsock getservbyport, 0x1500, ds, last_text
    call log_service
    winsock getprotobyname, ds, last_text
    call log_protocol
    winsock getprotobynumber, 17
    call log_protocol
    winsock getprotobyname, ds, si
    logd 'getprotobyname, none', dx, ax
    winsock WSAGetLastError
    log '    its error', ax
    winsock getservbyport, 0x1234, ds, si
    logd 'getservbyport, none', dx, ax
    winsock gethostbyaddr, ds, hello, 5, AF_INET
    logd 'gethostbyaddr, too long', dx, ax
    TRY 'gethostname', gethostname, ds, buffer, 256
    TRY 'gethostname, too short', gethostname, ds, buffer, 1

    TRY 'WSACleanup', WSACleanup
    TRY 'closesocket', closesocket, [client]
    note 'end'
    mov ax, 0x4c00
    int 0x21

log_service:                    ; DX:AX
    mov es, dx
    mov bx, ax
    les di, [es:bx]
    logs 'service', es, di
    mov es, dx
    log '    port', word [es:bx + 8]
    les di, [es:bx + 10]
    logs '    protocol', es, di
    ret
log_protocol:
    mov es, dx
    mov bx, ax
    les di, [es:bx]
    logs 'protocol', es, di
    mov es, dx
    log '    number', word [es:bx + 8]
    mov es, dx
    les di, [es:bx + 4]
    les di, [es:di]
    logs '    also', es, di
    ret

hook:                           ; the third time it cancels the call
    push bp
    mov bp, sp
    push ds
    mov ds, ax
    push si
    push di
    inc word [hook_calls]
    cmp word [hook_calls], 1
    jne .second
    winsock WSAIsBlocking
    log '    in the hook: WSAIsBlocking', ax
    TRY '    in the hook: socket', socket, AF_INET, SOCK_STREAM, 0
    jmp .nothing
.second:
    cmp word [hook_calls], 3
    jne .nothing
    TRY '    in the hook: WSACancelBlockingCall', WSACancelBlockingCall
.nothing:
    xor ax, ax
    pop di
    pop si
    pop ds
    pop bp
    retf

SEGMENT_AGAIN 2
hello: db 'Hello world', 0
instance: dw 0
server: dw 0
client: dw 0
connection: dw 0
datagrams: dw 0
port: dw 0
client_port: dw 0
length: dw 0
value: dd 0
sent: dd 0
time: dd 0, 0
hook_calls: dw 0
our_hook: dd 0
usual_hook: dd 0
name: times 20 db 0
reads: times 4 dw 0
writes: times 4 dw 0
failures: times 4 dw 0
about: times 400 db 0
buffer: times 4096 db 0
MODULE_END
