; SPDX-License-Identifier: GPL-2.0-or-later
; TOOLHELP for test programs: the numbers under which it exports its functions,
; the sizes of its structures (SDK, Programmer's Reference, volume 3), and
; `toolhelp Function, argument, ...`.
MODULE_REFERENCE TOOLHELP, 'TOOLHELP'
%define TOOLHELP_GlobalHandleToSel 50
%define TOOLHELP_GlobalFirst 51
%define TOOLHELP_GlobalNext 52
%define TOOLHELP_GlobalInfo 53
%define TOOLHELP_GlobalEntryHandle 54
%define TOOLHELP_GlobalEntryModule 55
%define TOOLHELP_LocalInfo 56
%define TOOLHELP_LocalFirst 57
%define TOOLHELP_LocalNext 58
%define TOOLHELP_ModuleFirst 59
%define TOOLHELP_ModuleNext 60
%define TOOLHELP_ModuleFindName 61
%define TOOLHELP_ModuleFindHandle 62
%define TOOLHELP_TaskFirst 63
%define TOOLHELP_TaskNext 64
%define TOOLHELP_TaskFindHandle 65
%define TOOLHELP_StackTraceFirst 66
%define TOOLHELP_StackTraceCSIPFirst 67
%define TOOLHELP_StackTraceNext 68
%define TOOLHELP_ClassFirst 69
%define TOOLHELP_ClassNext 70
%define TOOLHELP_SystemHeapInfo 71
%define TOOLHELP_MemManInfo 72
%define TOOLHELP_NotifyRegister 73
%define TOOLHELP_NotifyUnRegister 74
%define TOOLHELP_InterruptRegister 75
%define TOOLHELP_InterruptUnRegister 76
%define TOOLHELP_TerminateApp 77
%define TOOLHELP_MemoryRead 78
%define TOOLHELP_MemoryWrite 79
%define TOOLHELP_TimerCount 80
%define TOOLHELP_TaskSetCSIP 81
%define TOOLHELP_TaskGetCSIP 82
%define TOOLHELP_TaskSwitch 83
; Each structure begins with its size, a double word.
CLASSENTRY_SIZE  equ 0x108      ; owner (4), name (6), next (106h)
MODULEENTRY_SIZE equ 0x114      ; name (4), handle (0Eh), usage (10h), path (12h), next (112h)
TASKENTRY_SIZE   equ 0x28       ; task (4), parent (6), instance (8), module (0Ah), SS (0Ch), SP (0Eh), the stack's top (10h),
                                ; minimum (12h) and bottom (14h), events (16h), queue (18h), name (1Ah), PSP (24h), next (26h)
GLOBALENTRY_SIZE equ 0x24       ; address (4), size (8), handle (0Ch), locks (0Eh), page locks (10h), flags (12h), has a local
                                ; heap (14h), owner (16h), type (18h), data (1Ah), next (1Ch), next of its kind (20h)
GLOBALINFO_SIZE  equ 0x0a       ; blocks (4), free (6), that can be thrown out (8)
SYSHEAPINFO_SIZE equ 0x0c       ; free in USER (4) and GDI (6), their segments (8, 0Ah)
MEMMANINFO_SIZE  equ 0x2a       ; nine numbers, the size of a page (28h)
TIMERINFO_SIZE   equ 0x0c       ; milliseconds since the start (4), of this machine (8)
LOCALINFO_SIZE   equ 0x06       ; blocks (4)
LOCALENTRY_SIZE  equ 0x16       ; handle (4), address (6), size (8), flags (0Ah), locks (0Ch), type (0Eh), heap (10h),
                                ; its type (12h), next (14h)
STACKENTRY_SIZE  equ 0x14       ; task (4), SS (6), BP (8), CS (0Ah), IP (0Ch), module (0Eh), segment (10h), flags (12h)
%macro toolhelp 1
    CALL_WITH TOOLHELP, TOOLHELP_%1
%endmacro
%macro toolhelp 2-*
    CALL_WITH TOOLHELP, TOOLHELP_%1, %{2:-1}
%endmacro
; What the programs for it share
%macro SIZE 2                   ; structure, its size
    mov word [%1], %2
    mov word [%1 + 2], 0
%endmacro
%macro IS_ZERO 2                ; title, word
    push ax
    mov ax, %2
    test ax, ax
    setz al
    mov ah, 0
    log %1, ax
    pop ax
%endmacro
%macro SAME 3                   ; title, two words: 1 if they are the same
    push ax
    push dx
    mov ax, %2
    mov dx, %3
    cmp ax, dx
    sete al
    mov ah, 0
    log %1, ax
    pop dx
    pop ax
%endmacro
