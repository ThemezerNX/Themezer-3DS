// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The log (sys/log) is the 3DS's; the code under test only writes to it.

#include "sys/log.hpp"

namespace tz::log
{

void write(const char*, const char*, ...) {}
void writeError(const char*, const Error&) {}

} // namespace tz::log
