// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "core/qr_camera.hpp"

namespace tz
{

const char* qrCameraKey(QrCamera camera)
{
    switch (camera)
    {
    case QrCamera::OuterLeft:
        return "outerLeft";
    case QrCamera::Inner:
        return "inner";
    case QrCamera::OuterRight:
        break;
    }
    return "outerRight";
}

std::optional<QrCamera> parseQrCamera(std::string_view key)
{
    for (QrCamera camera : {QrCamera::OuterRight, QrCamera::OuterLeft, QrCamera::Inner})
        if (key == qrCameraKey(camera))
            return camera;
    return std::nullopt;
}

QrCamera usableQrCamera(QrCamera camera, bool hasOuterLeft)
{
    return camera == QrCamera::OuterLeft && !hasOuterLeft ? QrCamera::OuterRight : camera;
}

QrCamera nextQrCamera(QrCamera camera, bool hasOuterLeft)
{
    switch (usableQrCamera(camera, hasOuterLeft))
    {
    case QrCamera::OuterRight:
        return hasOuterLeft ? QrCamera::OuterLeft : QrCamera::Inner;
    case QrCamera::OuterLeft:
        return QrCamera::Inner;
    case QrCamera::Inner:
        break;
    }
    return QrCamera::OuterRight;
}

} // namespace tz
