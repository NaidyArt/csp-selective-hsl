#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "ColorMath.h"

namespace shsl {

using RenderPreviewFn = void (*)(
    void* userData,
    const ColorEngine& engine,
    bool showMask,
    bool forceOriginal
);

struct DialogConfig {
    HINSTANCE hInstance = nullptr;
    RenderPreviewFn onPreview = nullptr;
    void* userData = nullptr;
};

struct DialogResult {
    bool accepted = false;
    bool canvasModified = false;
};

DialogResult RunSelectiveHslDialog(const DialogConfig& config, ColorEngine& engine);

} // namespace shsl
