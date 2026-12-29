; SPDX-License-Identifier: GPL-2.0-or-later
; In place of a file with fonts: a library with nothing but a name, which is
; given with -DMODULE="'NAME'".
%define LIBRARY
%define START_SEGMENT 0
%define DATA_SEGMENT 0
%include "ne.inc"
MODULE_END
