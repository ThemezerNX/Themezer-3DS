// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#pragma once

#include "gfx/palette.hpp"

#if defined(TZ_DEVTOOLS) || defined(TZ_SHOT)
#include "core/image.hpp"
#endif

namespace tz::gfx
{

enum class Screen : uint8_t
{
    Top,
    Bottom,
};

// language: the app's (core/language), whose letters the text font has to have
bool init(int language);
void exit();

// A frame: beginFrame, then each screen's drawing between beginScreen calls, then endFrame. The frame waits for
// the screens' refresh, so the app runs at 60 frames a second.
void beginFrame();
void beginScreen(Screen screen, Color clear = color::kBackground);
void endFrame();

float screenWidth();

// Drawing outside the rectangle is cut off until popClip. Clips nest (each is cut to the one before).
void pushClip(float x, float y, float width, float height);
void popClip();

// Seconds since start, for animations.
float time();

// While one lives, what's drawn is moved by (dx, dy), in whole pixels, and its alpha is times opacity, on top of the
// Layers around it. Clips don't move with it.
class Layer
{
public:
    Layer(float dx, float dy, float opacity = 1.0f);
    ~Layer();
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

private:
    float dx_, dy_;
    float outerOpacity_;
};
// A colour as the Layers make it, for the drawing functions.
Color faded(Color color);
float opacity();

#if defined(TZ_DEVTOOLS) || defined(TZ_SHOT)
// The screens as the last frame left them, laid out as on the console: the top screen, the bottom one centred under
// it. Call it after beginFrame, which waits for that frame to reach the screens.
Image captureScreens();
// The most of the GPU's command buffer a frame has used since the last call, from 0 to 1.
float takePeakCommandUse();
#endif

} // namespace tz::gfx
