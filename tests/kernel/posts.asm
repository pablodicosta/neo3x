; SPDX-License-Identifier: GPL-2.0-or-later
; WINSOCK.DLL: the messages of WSAAsyncSelect and of the questions about names, and what
; the usual blocking hook does with messages. postbox.asm stands in for USER.
%define MODULE 'POSTS'
%define SEGMENT_ROOM 0x8000
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "winsock.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
WINDOW equ 0x1234
MESSAGE equ 0x432

%macro WANT 3                   ; title, socket, events
    TRY %1, WSAAsyncSelect, %2, WINDOW, MESSAGE, dword %3
%endmacro
%macro MESSAGES 1               ; how many come: those of the client first. None: a while without any
    mov word [awaited], %1
    call messages
%endmacro
%macro CONNECTION 1             ; the events for the client, which connects without waiting
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [client], ax
    WANT 'WSAAsyncSelect', [client], %1
    TRY 'connect', connect, [client], ds, name, 16
%endmacro
%macro ACCEPT 1                 ; the events for the other end
    TRY 'accept', accept, [server], 0, 0, 0, 0
    mov [connection], ax
    WANT 'WSAAsyncSelect', [connection], %1
%endmacro
%macro ASK_FOR 2-*              ; title, function, arguments without window, message and place
    mov word [answer], 0
    winsock %2, WINDOW, MESSAGE + 1, %{3:-1}, ds, answer, 1024
    mov [question], ax
    test ax, ax
    setnz al
    mov ah, 0
    log %1, ax
    MESSAGES 1
%endmacro

start:
    kernel InitTask
    kernel WaitEvent, 0
    winsock WSAStartup, 0x0101, ds, about
    log 'WSAStartup', ax

    note 'a connection'
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [server], ax
    WANT 'WSAAsyncSelect', [server], FD_ACCEPT | FD_READ | FD_CONNECT
    TRY 'bind', bind, [server], ds, name, 16
    mov word [length], 16
    winsock getsockname, [server], ds, name, ds, length
    TRY 'listen', listen, [server], 5
    mov dword [value], 0
    TRY 'to wait again', ioctlsocket, [server], dword FIONBIO, ds, value
    MESSAGES 0
    CONNECTION FD_CONNECT | FD_WRITE | FD_READ | FD_CLOSE | FD_OOB
    MESSAGES 3
    MESSAGES 0
    ACCEPT FD_READ | FD_WRITE | FD_CLOSE
    MESSAGES 1

    note 'data'
    TRY 'send', send, [client], ds, name, 10, 0
    MESSAGES 1
    TRY 'send more, which is not told', send, [client], ds, name, 5, 0
    MESSAGES 0
    TRY 'recv of a part', recv, [connection], ds, buffer, 4, 0
    MESSAGES 1
    TRY 'recv of the rest', recv, [connection], ds, buffer, 100, 0
    MESSAGES 0
    TRY 'recv of nothing', recv, [connection], ds, buffer, 100, 0
    TRY 'urgent data', send, [connection], ds, name, 1, 1
    MESSAGES 1
    TRY 'recv of it', recv, [client], ds, buffer, 100, 1
    MESSAGES 0

    note 'no more room'
    WANT 'WSAAsyncSelect', [connection], FD_CLOSE
.fill:
    winsock send, [client], ds, buffer, 4096, 0
    cmp ax, -1
    jne .fill
    winsock WSAGetLastError
    log 'send', ax
    MESSAGES 0
.empty:
    winsock recv, [connection], ds, buffer, 4096, 0
    cmp ax, -1
    jne .empty
    winsock WSAGetLastError
    log 'recv', ax
    MESSAGES 1
    winsock recv, [connection], ds, buffer, 4096, 0

    note 'the end'
    WANT 'WSAAsyncSelect', [connection], FD_READ | FD_CLOSE
    TRY 'send', send, [client], ds, name, 5, 0
    TRY 'closesocket', closesocket, [client]
    MESSAGES 1
    TRY 'recv', recv, [connection], ds, buffer, 100, 0
    MESSAGES 1
    TRY 'recv', recv, [connection], ds, buffer, 100, 0
    MESSAGES 0
    TRY 'closesocket', closesocket, [connection]

    note 'an end that is told although something is left to read'
    CONNECTION FD_CLOSE
    MESSAGES 1
    ACCEPT 0
    TRY 'send', send, [connection], ds, name, 5, 0
    TRY 'shutdown', shutdown, [connection], 1
    MESSAGES 1
    TRY 'closesocket', closesocket, [connection]
    TRY 'closesocket', closesocket, [client]

    note 'a hard end'
    CONNECTION FD_READ | FD_CLOSE
    MESSAGES 1
    ACCEPT 0
    mov dword [value], 1
    TRY 'SO_LINGER', setsockopt, [connection], SOL_SOCKET, 0x80, ds, value, 4
    TRY 'closesocket', closesocket, [connection]
    MESSAGES 1
    TRY 'recv', recv, [client], ds, buffer, 100, 0
    TRY 'closesocket', closesocket, [client]

    note 'nobody there, no window, and no events'
    TRY 'closesocket', closesocket, [server]
    CONNECTION FD_CONNECT | FD_WRITE
    MESSAGES 1
    TRY 'WSAAsyncSelect for a window that is gone', WSAAsyncSelect, [client], 0x4321, MESSAGE, dword FD_CONNECT
    TRY 'connect', connect, [client], ds, name, 16
    WANT 'WSAAsyncSelect without events', [client], 0
    TRY 'connect', connect, [client], ds, name, 16
    MESSAGES 0
    TRY 'closesocket', closesocket, [client]

    note 'datagrams'
    TRY 'socket', socket, AF_INET, SOCK_DGRAM, 0
    mov [client], ax
    mov word [name + 2], 0
    TRY 'bind', bind, [client], ds, name, 16
    mov word [length], 16
    winsock getsockname, [client], ds, name, ds, length
    WANT 'WSAAsyncSelect', [client], FD_READ | FD_WRITE
    MESSAGES 1
    TRY 'sendto', sendto, [client], ds, name, 7, 0, ds, name, 16
    TRY 'sendto', sendto, [client], ds, name, 8, 0, ds, name, 16
    MESSAGES 1
    TRY 'recv', recv, [client], ds, buffer, 100, 0
    MESSAGES 1
    TRY 'recv', recv, [client], ds, buffer, 100, 0
    MESSAGES 0

    note 'names'
    TEXT 'localhost'
    ASK_FOR 'WSAAsyncGetHostByName', WSAAsyncGetHostByName, ds, last_text
    les bx, [answer]
    logs '    name', es, bx
    les bx, [answer + 12]
    les bx, [es:bx]
    logm '    address', es, bx, 4
    TEXT 'http'
    mov si, last_text
    TEXT 'tcp'
    mov di, last_text
    ASK_FOR 'WSAAsyncGetServByName', WSAAsyncGetServByName, ds, si, ds, di
    log '    port', word [answer + 8]
    ASK_FOR 'WSAAsyncGetServByPort', WSAAsyncGetServByPort, 0x5000, ds, di
    les bx, [answer]
    logs '    name', es, bx
    ASK_FOR 'WSAAsyncGetProtoByName', WSAAsyncGetProtoByName, ds, di
    log '    number', word [answer + 8]
    ASK_FOR 'WSAAsyncGetProtoByNumber', WSAAsyncGetProtoByNumber, 17
    les bx, [answer]
    logs '    name', es, bx
    ASK_FOR 'WSAAsyncGetProtoByName, none', WSAAsyncGetProtoByName, ds, si
    ASK_FOR 'WSAAsyncGetHostByAddr, too long', WSAAsyncGetHostByAddr, ds, di, 5, AF_INET
    winsock WSAAsyncGetProtoByName, WINDOW, MESSAGE + 1, ds, di, ds, answer, 12
    MESSAGES 1                  ; not enough room: how much it takes
    TRY 'WSACancelAsyncRequest, too late', WSACancelAsyncRequest, [question]
    TRY 'WSACancelAsyncRequest, 0', WSACancelAsyncRequest, 0
    winsock WSAAsyncGetProtoByName, WINDOW, MESSAGE + 1, ds, di, ds, answer, 1024
    note 'more than a queue has room for'
    mov cx, 11
.ask:
    push cx
    winsock WSAAsyncGetProtoByName, WINDOW, MESSAGE + 2, ds, di, ds, answer, 1024
    pop cx
    loop .ask
    MESSAGES 12

    note 'waiting'
    TRY 'socket', socket, AF_INET, SOCK_DGRAM, 0
    mov [connection], ax
    mov word [name + 2], 0
    TRY 'bind', bind, [connection], ds, name, 16
    user PostMessage, WINDOW, 0x500, 1, dword 2
    user PostMessage, WINDOW, 0x501, 1, dword 2
    user PostQuitMessage, 7
    TRY 'recv', recv, [connection], ds, buffer, 100, 0
    user PeekMessage, ds, message, 0, 0, 0, 1
    log 'PeekMessage', ax
    log '    it', word [message + 2]
    log '    code', word [message + 4]
    note 'end'                  ; and its sockets go with it
    mov ax, 0x4c00
    int 0x21

messages:                       ; waits for [awaited] messages, or for a while if that is 0
    pusha
    mov word [count], 0
    call now
    mov [since], ax
.next:
    user PeekMessage, ds, message, 0, 0, 0, 1
    test ax, ax
    jz .none
    mov bx, [count]
    shl bx, 4
    mov eax, [message + 4]      ; the word, and the event
    mov [came + bx], eax
    mov ax, [message + 8]       ; the error
    mov [came + bx + 4], ax
    mov ax, [message + 2]
    mov [came + bx + 6], ax
    inc word [count]
.none:
    kernel Yield
    mov ax, [awaited]
    test ax, ax
    jz .while
    cmp [count], ax
    jae .all
.while:
    call now
    sub ax, [since]
    jnc .same_minute
    add ax, 6000
.same_minute:
    cmp word [awaited], 0
    jne .long
    cmp ax, 25
    jb .next
    jmp .all
.long:
    cmp ax, 1000
    jb .next
    note 'nothing comes'
.all:
    log 'messages', word [count]
    mov ax, [client]
    call messages_of
    mov si, came
    mov cx, [count]
    jcxz .done
.others:
    mov ax, [si]
    cmp word [si + 6], MESSAGE
    jne .show
    cmp ax, [client]
    je .skip
.show:
    call log_message
.skip:
    add si, 16
    loop .others
.done:
    popa
    ret
now:                            ; hundredths of a second, in this minute
    mov ah, 0x2c
    int 0x21
    mov al, dh
    mov ah, 100
    mul ah
    mov dh, 0
    add ax, dx
    ret
messages_of:                    ; those for the socket AX
    mov si, came
    mov cx, [count]
    jcxz .no_more
.one:
    cmp word [si + 6], MESSAGE
    jne .not_this
    cmp [si], ax
    jne .not_this
    call log_message
.not_this:
    add si, 16
    loop .one
.no_more:
    ret
log_message:
    push ax
    log '    message', word [si + 6]
    cmp word [si + 6], MESSAGE  ; the numbers of questions are not told
    jne .question
    log '      socket', word [si]
.question:
    log '      event or size', word [si + 2]
    log '      error', word [si + 4]
    pop ax
    ret

SEGMENT_AGAIN 2
name: dw AF_INET, 0, 0x007f, 0x0100
    times 8 db 0
server: dw 0
client: dw 0
connection: dw 0
question: dw 0
length: dw 0
value: dd 0
awaited: dw 0
count: dw 0
since: dw 0
message: times 18 db 0
came: times 16 * 16 db 0
about: times 400 db 0
answer: times 1024 db 0
buffer: times 4096 db 0
MODULE_END
