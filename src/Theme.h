#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace shsl {

struct UiTheme {
    bool isDark = true;
    COLORREF bg = RGB(55, 55, 55);
    COLORREF panel = RGB(38, 38, 38);
    COLORREF border = RGB(84, 84, 84);
    COLORREF tabBg = RGB(68, 68, 68);
    COLORREF tabActive = RGB(62, 118, 198);
    COLORREF tabActiveBorder = RGB(115, 168, 242);
    COLORREF btnBg = RGB(70, 70, 70);
    COLORREF btnOk = RGB(54, 120, 212);
    COLORREF text = RGB(232, 232, 232);
    COLORREF textDim = RGB(168, 168, 168);
    COLORREF textOnAccent = RGB(255, 255, 255);
    COLORREF editedMark = RGB(255, 210, 75);
    COLORREF rangeCore = RGB(178, 198, 228);
    COLORREF rangeFalloff = RGB(98, 114, 136);
    COLORREF handleFill = RGB(242, 242, 242);
    COLORREF handleOuterFill = RGB(196, 196, 196);
    COLORREF handleBorder = RGB(24, 24, 24);
};

UiTheme DetectCspTheme(HWND hOwnerWindow);
void ApplyWindowTitleBarTheme(HWND hwnd, bool isDark);

} // namespace shsl
