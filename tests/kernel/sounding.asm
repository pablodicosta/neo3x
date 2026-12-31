; SPDX-License-Identifier: GPL-2.0-or-later
; Someone plays a sound in Sound Recorder and in Media Player, and music.
%define MODULE 'SOUNDING'
%include "session.inc"
%include "sound.inc"
    START_SESSION
    sound sndPlaySound, dword 0, 0  ; the sound at the start of Windows would hold the device
    PROGRAM 'SOUNDREC.EXE C:\WINDOWS\CHIMES.WAV'
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'recorder'
    PRESS 'spc'                 ; the button to play
    PAUSE 30
    TAKE_PICTURE 'played'
    PRESS 'alt-f4'

    PROGRAM 'MPLAYER.EXE C:\WINDOWS\CHIMES.WAV'
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'player'
    PRESS 'spc'
    PAUSE 30
    TAKE_PICTURE 'ended'
    PRESS 'alt-f4'

    PROGRAM 'MPLAYER.EXE C:\WINDOWS\CANYON.MID'
    MOVE_ACTIVE 0, 0
    TAKE_PICTURE 'tune'
    PRESS 'alt-d'
    TAKE_PICTURE 'devices'
    PRESS 'esc'
    PRESS 'esc'
    PRESS 'alt-f4'
    END_SESSION
MODULE_END
