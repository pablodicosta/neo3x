// SPDX-License-Identifier: GPL-2.0-or-later
// The window that is Windows' monitor, keyboard and mouse. Below Windows' screen is a bar
// with the drives (status_bar.h), whose text is in `font`. A file or folder that is dropped
// on the window goes into its drive.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "drivers/input.h"
#include "drivers/screen.h"
#include "host/canvas.h"
#include "host/disks.h"

namespace neo3x
{

// Opens the window and serves it in this thread, which has to be the process's
// first one, until the user closes it or `work`, which runs in a thread of its
// own, is done. False with the reason if there can be no window; then `work`
// did not start. `closed`: the user closed it, and `work` still runs; then the
// process has to end at once.
bool RunInWindow(const std::shared_ptr<Screen> &screen, const std::shared_ptr<InputQueue> &input, const std::shared_ptr<Disks> &disks,
                 const RasterFont &font, const std::function<void()> &work, bool &closed, std::string &error);

} // namespace neo3x
