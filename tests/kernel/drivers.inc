; SPDX-License-Identifier: GPL-2.0-or-later
; The numbers under which the drivers export their functions, and macros that
; call them: `system CreateSystemTimer, argument, ...`
%macro system 1
    CALL_WITH SYSTEM, SYSTEM_%1
%endmacro
%macro system 2-*
    CALL_WITH SYSTEM, SYSTEM_%1, %{2:-1}
%endmacro
%macro keyboard 1
    CALL_WITH KEYBOARD, KEYBOARD_%1
%endmacro
%macro keyboard 2-*
    CALL_WITH KEYBOARD, KEYBOARD_%1, %{2:-1}
%endmacro
%macro mouse 1
    CALL_WITH MOUSE, MOUSE_%1
%endmacro
%macro mouse 2-*
    CALL_WITH MOUSE, MOUSE_%1, %{2:-1}
%endmacro

%define SYSTEM_InquireSystem 1
%define SYSTEM_CreateSystemTimer 2
%define SYSTEM_KillSystemTimer 3
%define SYSTEM_EnableSystemTimers 4
%define SYSTEM_DisableSystemTimers 5
%define SYSTEM_GetSystemMsecCount 6

%define KEYBOARD_Inquire 1
%define KEYBOARD_Enable 2
%define KEYBOARD_Disable 3
%define KEYBOARD_ToAscii 4
%define KEYBOARD_AnsiToOem 5
%define KEYBOARD_OemToAnsi 6
%define KEYBOARD_SetSpeed 7
%define KEYBOARD_ScreenSwitchEnable 100
%define KEYBOARD_OemKeyScan 128
%define KEYBOARD_VkKeyScan 129
%define KEYBOARD_GetKeyboardType 130
%define KEYBOARD_MapVirtualKey 131
%define KEYBOARD_GetKBCodePage 132
%define KEYBOARD_GetKeyNameText 133
%define KEYBOARD_AnsiToOemBuff 134
%define KEYBOARD_OemToAnsiBuff 135

%define MOUSE_Inquire 1
%define MOUSE_Enable 2
%define MOUSE_Disable 3
