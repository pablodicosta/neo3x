// SPDX-License-Identifier: GPL-2.0-or-later
// Drivers for what neo3x does not have: SOUND, which can only beep, as Windows'
// MMSOUND.DRV, and COMM say that there is no such device.
#include <cstdint>
#include "drivers/drivers.h"
#include "kernel/exports.h"
#include "kernel/kernel.h"

namespace neo3x
{

namespace
{

using W = uint16_t; // a word
using L = uint32_t; // a long or a far pointer

template <W result, typename... A> W Always(Kernel &, A...) { return result; }
template <typename... A> L Null(Kernel &, A...) { return 0; }

// Results of COMM's functions for a port that does not exist or is not open
constexpr W BadPort = 0xffff, NotOpen = 0x8000;

} // namespace

void AddSoundDriver(Exports &table)
{
    table.Add(1, "OPENSOUND", Always<0>);
    table.Add(2, "CLOSESOUND", Always<0>);
    table.Add(3, "SETVOICEQUEUESIZE", Always<0, W, W>);
    table.Add(4, "SETVOICENOTE", Always<0, W, W, W, W>);
    table.Add(5, "SETVOICEACCENT", Always<0, W, W, W, W, W>);
    table.Add(6, "SETVOICEENVELOPE", Always<0, W, W, W>);
    table.Add(7, "SETSOUNDNOISE", Always<0, W, W>);
    table.Add(8, "SETVOICESOUND", Always<0, W, L, W>);
    table.Add(9, "STARTSOUND", Always<0>);
    table.Add(10, "STOPSOUND", Always<0>);
    table.Add(11, "WAITSOUNDSTATE", Always<0, W>);
    table.Add(12, "SYNCALLVOICES", Always<0>);
    table.Add(13, "COUNTVOICENOTES", Always<0, W>);
    table.Add(14, "GETTHRESHOLDEVENT", Null<>);
    table.Add(15, "GETTHRESHOLDSTATUS", Always<0>);
    table.Add(16, "SETVOICETHRESHOLD", Always<0, W, W>);
    table.Add(17, "DOBEEP", DoBeep);
}

void AddCommDriver(Exports &table)
{
    table.Add(1, "INICOM", Always<BadPort, L>);
    table.Add(2, "SETCOM", Always<BadPort, L>);
    table.Add(3, "SETQUE", Always<NotOpen, W, L>);
    table.Add(4, "RECCOM", Always<BadPort, W>);
    table.Add(5, "SNDCOM", Always<NotOpen, W, W>);
    table.Add(6, "CTX", Always<NotOpen, W, W>);
    table.Add(7, "TRMCOM", Always<NotOpen, W>);
    table.Add(8, "STACOM", Always<NotOpen, W, L>);
    table.Add(9, "CEXTFCN", Always<NotOpen, W, W>);
    table.Add(10, "CFLUSH", Always<NotOpen, W, W>);
    table.Add(11, "CEVT", Null<W, W>);
    table.Add(12, "CEVTGET", Always<0, W, W>);
    table.Add(13, "CSETBRK", Always<NotOpen, W>);
    table.Add(14, "CCLRBRK", Always<NotOpen, W>);
    table.Add(15, "GETDCB", Null<W>);
    table.Add(17, "SUSPENDOPENCOMMPORTS", Always<0>);
    table.Add(18, "REACTIVATEOPENCOMMPORTS", Always<0>);
    table.Add(19, "COMMWRITESTRING", Always<0, W, L, W>);
    table.Add(20, "READCOMMSTRING", Always<0, W, L, W>);
    table.Add(100, "ENABLENOTIFICATION", Always<0, W, W, W, W>);
}

} // namespace neo3x
