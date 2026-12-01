// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// Which camera the QR scanner uses (a setting), apart from the camera driver.

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace tz
{

enum class QrCamera : uint8_t
{
    OuterRight, // the camera of normal photos, and the default
    OuterLeft,  // the second camera for 3D photos; the 2DS and 2DS XL don't have it
    Inner,
};

// The name in config.json.
const char* qrCameraKey(QrCamera camera);
std::optional<QrCamera> parseQrCamera(std::string_view key);

// The camera to open for a saved choice: the outer right camera when it is the outer left one and there is none.
QrCamera usableQrCamera(QrCamera camera, bool hasOuterLeft);

// The next in the settings' order (outer right, outer left, inner), skipping the outer left camera when there is none.
QrCamera nextQrCamera(QrCamera camera, bool hasOuterLeft);

} // namespace tz
