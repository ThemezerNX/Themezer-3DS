// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "core/qr_camera.hpp"
#include "test.hpp"

using namespace tz;

TEST(qr_camera_parse)
{
    for (QrCamera camera : {QrCamera::OuterRight, QrCamera::OuterLeft, QrCamera::Inner})
    {
        const auto parsed = parseQrCamera(qrCameraKey(camera));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == camera);
    }
    // an unknown name has no camera: the setting keeps its default
    CHECK(!parseQrCamera("").has_value());
    CHECK(!parseQrCamera("outerleft").has_value());
    CHECK(!parseQrCamera("front").has_value());
}

TEST(qr_camera_fallback_without_outer_left)
{
    CHECK(usableQrCamera(QrCamera::OuterLeft, false) == QrCamera::OuterRight);
    CHECK(usableQrCamera(QrCamera::OuterLeft, true) == QrCamera::OuterLeft);
    CHECK(usableQrCamera(QrCamera::Inner, false) == QrCamera::Inner);
    CHECK(usableQrCamera(QrCamera::OuterRight, false) == QrCamera::OuterRight);
}

TEST(qr_camera_next)
{
    CHECK(nextQrCamera(QrCamera::OuterRight, true) == QrCamera::OuterLeft);
    CHECK(nextQrCamera(QrCamera::OuterLeft, true) == QrCamera::Inner);
    CHECK(nextQrCamera(QrCamera::Inner, true) == QrCamera::OuterRight);
    // a 2DS skips the outer left camera, also for a saved choice of it
    CHECK(nextQrCamera(QrCamera::OuterRight, false) == QrCamera::Inner);
    CHECK(nextQrCamera(QrCamera::Inner, false) == QrCamera::OuterRight);
    CHECK(nextQrCamera(QrCamera::OuterLeft, false) == QrCamera::Inner);
}
