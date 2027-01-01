; SPDX-License-Identifier: GPL-2.0-or-later
; Gets a file from a web server: -DHOST='localhost' -DPORT=8080 -DFILE='/'. First with calls
; that wait, then with messages. Logs how long the answer is, and the sum of its bytes.
; -DWITH_USER for the original USER; without it postbox.asm stands in.
%define MODULE 'FETCH'
%include "ne.inc"
%include "kernel.inc"
%include "windows.inc"
%include "winsock.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"
MESSAGE equ 0x432
FOUND equ 0x433

start:
    mov [instance], di
    kernel InitTask
    kernel WaitEvent, 0
%ifdef WITH_USER
    user InitApp, [instance]
    TEXT 'STATIC'
    user CreateWindow, ds, last_text, 0, 0, dword 0, 0, 0, 10, 10, 0, 0, [instance], dword 0
    mov [window], ax
%endif
    winsock WSAStartup, 0x0101, ds, about
    log 'WSAStartup', ax

    note 'with calls that wait'
    winsock gethostbyname, ds, host
    mov es, dx
    mov bx, ax
    les bx, [es:bx + 12]        ; the list of addresses
    les bx, [es:bx]
    call make_address
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [handle], ax
    TRY 'connect', connect, [handle], ds, name, 16
    TRY 'send', send, [handle], ds, request, request_end - request, 0
.more:
    call receive
    cmp ax, 0
    jg .more
    call finish

    note 'with messages'
    winsock WSAAsyncGetHostByName, [window], FOUND, ds, host, ds, answer, 1024
    test ax, ax
    setnz al
    mov ah, 0
    log 'WSAAsyncGetHostByName', ax
.next:
    kernel Yield
    user PeekMessage, ds, message, 0, 0, 0, 1
    test ax, ax
    jz .next
    mov ax, [message + 2]
    cmp ax, FOUND
    je .found
    cmp ax, MESSAGE
    jne .next
    mov ax, [message + 6]
    cmp ax, FD_CONNECT
    je .connected
    cmp ax, FD_READ
    je .read
    cmp ax, FD_CLOSE
    jne .next
    log 'closed, with the error', word [message + 8]
    call finish
    TRY 'WSACleanup', WSACleanup
    note 'end'
    mov ax, 0x4c00
    int 0x21
.found:
    log 'found, with the error', word [message + 8]
    les bx, [answer + 12]
    les bx, [es:bx]
    call make_address
    TRY 'socket', socket, AF_INET, SOCK_STREAM, 0
    mov [handle], ax
    TRY 'WSAAsyncSelect', WSAAsyncSelect, [handle], [window], MESSAGE, dword FD_CONNECT | FD_READ | FD_CLOSE
    TRY 'connect', connect, [handle], ds, name, 16
    jmp .next
.connected:
    log 'connected, with the error', word [message + 8]
    TRY 'send', send, [handle], ds, request, request_end - request, 0
    jmp .next
.read:
    call receive                ; one for each message is enough
    jmp .next

make_address:                   ; from the place ES:BX
    mov eax, [es:bx]
    mov [name + 4], eax
    mov dword [total], 0
    mov word [sum], 0
    ret
receive:
    winsock recv, [handle], ds, buffer, 1000, 0
    cmp ax, 0
    jle .done
    add [total], ax
    adc word [total + 2], 0
    mov cx, ax
    mov si, buffer
    mov dh, 0
.byte:
    mov dl, [si]
    add [sum], dx
    inc si
    loop .byte
.done:
    ret
finish:
    logd 'received', word [total + 2], word [total]
    log '    sum', word [sum]
    TRY 'closesocket', closesocket, [handle]
    ret

SEGMENT_AGAIN 2
instance: dw 0
window: dw 0x1234
handle: dw 0
name: dw AF_INET, ((PORT & 0xff) << 8) | (PORT >> 8), 0, 0
    times 8 db 0
total: dd 0
sum: dw 0
host: db HOST, 0
request: db 'GET ', FILE, ' HTTP/1.0', 13, 10, 'Host: ', HOST, 13, 10, 13, 10
request_end:
message: times 18 db 0
about: times 400 db 0
answer: times 1024 db 0
buffer: times 1000 db 0
MODULE_END
