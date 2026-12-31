; SPDX-License-Identifier: GPL-2.0-or-later
; MMSYSTEM for test programs: `sound Function, argument, ...` with the numbers
; under which it exports them, and its structures and constants.
MODULE_REFERENCE MMSYSTEM, 'MMSYSTEM'
%define SOUND_sndPlaySound 2
%define SOUND_joyGetNumDevs 101
%define SOUND_joyGetDevCaps 102
%define SOUND_joyGetPos 103
%define SOUND_midiOutGetNumDevs 201
%define SOUND_midiOutOpen 204
%define SOUND_midiOutClose 205
%define SOUND_midiOutPrepareHeader 206
%define SOUND_midiOutUnprepareHeader 207
%define SOUND_midiOutShortMsg 208
%define SOUND_midiOutLongMsg 209
%define SOUND_midiOutReset 210
%define SOUND_midiOutGetVolume 211
%define SOUND_midiOutSetVolume 212
%define SOUND_waveOutGetNumDevs 401
%define SOUND_waveOutGetDevCaps 402
%define SOUND_waveOutOpen 404
%define SOUND_waveOutClose 405
%define SOUND_waveOutPrepareHeader 406
%define SOUND_waveOutUnprepareHeader 407
%define SOUND_waveOutWrite 408
%define SOUND_waveOutPause 409
%define SOUND_waveOutRestart 410
%define SOUND_waveOutReset 411
%define SOUND_waveOutGetPosition 412
%define SOUND_waveOutGetVolume 415
%define SOUND_waveOutSetVolume 416
%define SOUND_waveOutBreakLoop 419
%define SOUND_waveInGetNumDevs 501
%define SOUND_waveInOpen 504
%define SOUND_waveInClose 505
%define SOUND_waveInPrepareHeader 506
%define SOUND_waveInUnprepareHeader 507
%define SOUND_waveInAddBuffer 508
%define SOUND_waveInStart 509
%define SOUND_waveInStop 510
%define SOUND_waveInReset 511
%define SOUND_waveInGetPosition 512
%define SOUND_mciSendCommand 701
%define SOUND_mciSendString 702
%macro sound 1
    CALL_WITH MMSYSTEM, SOUND_%1
%endmacro
%macro sound 2-*
    CALL_WITH MMSYSTEM, SOUND_%1, %{2:-1}
%endmacro

CALLBACK_WINDOW equ 0x10000
CALLBACK_TASK equ 0x20000
CALLBACK_FUNCTION equ 0x30000
WAVE_FORMAT_QUERY equ 1
; A WAVEHDR of 32 bytes
HEADER_DATA equ 0
HEADER_LENGTH equ 4
HEADER_FLAGS equ 16
HEADER_LOOPS equ 20
HEADER_SIZE equ 32
HEADER_DONE equ 1
BEGIN_LOOP equ 4
END_LOOP equ 8
; An MMTIME of 8 bytes: the kind, and the time
TIME_MS equ 1
TIME_SAMPLES equ 2
TIME_BYTES equ 4
