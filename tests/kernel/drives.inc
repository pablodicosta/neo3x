; SPDX-License-Identifier: GPL-2.0-or-later
; Drives and their disks, for test programs. Needs log.inc and ask.inc.

; INT 21h with AX (and DX = a string): logs that it worked, or its error
%macro dos 2-3                  ; title, AX, string
    %if %0 = 3
        TEXT %3
        mov dx, last_text
    %endif
    mov ax, %2
    int 0x21
    pushf
    jnc %%fine
    log %strcat(%1, ': error'), ax
    jmp %%done
%%fine:
    note %strcat(%1, ': works')
%%done:
    popf
%endmacro
; The same, and logs AX if it worked
%macro dos_value 2
    dos %1, %2
    jc %%done
    log '    it gives', ax
    clc
%%done:
%endmacro

; Another disk in drive A:, by its name in programs.py; 'none', or 'back': the one the PC
; started with. DOS believes for two seconds that a disk is still there.
%macro CHANGE_DISK 1
    note %strcat('--- disk: ', %1)
    ASK %strcat('@disk ', %1)
    call disk_is_in
%endmacro
%macro CHANGE_CD 1
    note %strcat('--- CD: ', %1)
    ASK %strcat('@cd ', %1)
    call disk_is_in
%endmacro
disk_is_in:
    cmp byte [by_file], 0       ; neo3x: the other end says so
    jne .asked
    MOV_IMPORT ax, KERNEL, KERNEL_CONST_0040H
    mov es, ax
    mov bx, [es:0x6c]
.wait:
    mov ax, [es:0x6c]
    sub ax, bx
    cmp ax, 45
    jb .wait
    ret
.asked:
    call are_answered
    jc .asked
    ret
