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
CLASSENTRY_SIZE  equ 0x108      ; size, owner (4), name (6), next (106h)
MODULEENTRY_SIZE equ 0x114      ; size, name (4), handle (0Eh), usage (10h), path (12h), next (112h)
SYSHEAPINFO_SIZE equ 12         ; size, free in USER (4) and GDI (6), their segments (8, 0Ah)
%macro toolhelp 1
    CALL_WITH TOOLHELP, TOOLHELP_%1
%endmacro
%macro toolhelp 2-*
    CALL_WITH TOOLHELP, TOOLHELP_%1, %{2:-1}
%endmacro
