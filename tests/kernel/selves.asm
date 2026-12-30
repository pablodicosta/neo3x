; SPDX-License-Identifier: GPL-2.0-or-later
; Starts SELFLOAD.EXE, which loads itself, and waits until it has ended: twice,
; the second time after nothing of it is left. Then once more, when its own
; loader gives an error. (The original forgets to remove the module then.)
%define MODULE 'SELVES'
%include "ne.inc"
%include "kernel.inc"
SEGMENT_BEGIN 1, CODE | MOVEABLE | PRELOAD
SEGMENT_BEGIN 2, DATA | MOVEABLE | PRELOAD
    times 16 db 0
SEGMENT_AGAIN 1
%include "log.inc"

start:
    kernel InitTask
    kernel WaitEvent, 0
    mov word [rounds], 2
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov dword [es:0xf0], 0
    mov dword [es:0xf4], 0x20   ; the least that is no error
.again:
    note "- WinExec"
    kernel WinExec, ds, word program, word 1
    cmp ax, 32
    setae al
    mov ah, 0
    log "- it was started", ax
.wait:
    kernel Yield
    kernel GetNumTasks
    cmp ax, 1
    ja .wait
    kernel GetModuleHandle, ds, word name
    log "- its module, after it ended", ax
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    log "- calls of its ExitProc", word [es:0xf0]
    log "- its module began with", word [es:0xf2]
    log "- rounds left", word [rounds]
    dec word [rounds]
    jnz .again
    note "- its loader gives 1Fh"
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov word [es:0xf4], 0x1f
    kernel WinExec, ds, word program, word 1
    log "- WinExec", ax
    note "- end"
    mov ax, 0x4c00
    int 0x21

SEGMENT_AGAIN 2
rounds: dw 0
program: db 'SELFLOAD.EXE', 0
name: db 'SELFLOAD', 0
MODULE_END
