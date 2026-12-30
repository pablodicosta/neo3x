; SPDX-License-Identifier: GPL-2.0-or-later
; What a user sees when something goes wrong.
%define MODULE 'TROUBLE'
%include "session.inc"
    START_SESSION
    LATER 'choice', 'enter'
    LATER 'fault', 'enter'
    note 'FAULTY.EXE p'
    PROGRAM 'FAULTY.EXE p'
    PAUSE 40
    LATER 'before', 'i'
    note 'FAULTY.EXE p'
    PROGRAM 'FAULTY.EXE p'
    PAUSE 20
    LATER 'stack', 'enter'
    LATER 'stack2', 'enter'
    note 'FAULTY.EXE s'
    PROGRAM 'FAULTY.EXE s'
    PAUSE 40
    LATER 'exit', 'enter'
    note 'FAULTY.EXE a'
    PROGRAM 'FAULTY.EXE a'
    PAUSE 20
    LATER 'instruction', 'enter'
    note 'FAULTY.EXE i'
    PROGRAM 'FAULTY.EXE i'
    PAUSE 20
    LATER 'division', 'enter'
    note 'FAULTY.EXE d'
    PROGRAM 'FAULTY.EXE d'
    PAUSE 20
    LATER 'missing', 'enter'
    TEXT 'MISSES.EXE'
    kernel WinExec, ds, last_text, 1
    log "without its library", ax
    PAUSE 20
    TAKE_PICTURE 'after'
    END_SESSION
MODULE_END
