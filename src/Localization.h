#pragma once

#include "ColorMath.h"

namespace shsl {

enum class Lang {
    En = 0,
    Es = 1,
    Ja = 2
};

struct UiStrings {
    Lang lang;
    const wchar_t* uiFontFamily;

    const wchar_t* menuCategory;
    const wchar_t* menuFilterName;

    const wchar_t* windowTitle;
    const wchar_t* channels[kChanCount];
    const wchar_t* hintPickSet;
    const wchar_t* hintPickAdd;
    const wchar_t* hintPickSub;

    const wchar_t* hue;
    const wchar_t* saturation;
    const wchar_t* luminosity;
    const wchar_t* masterSpectrumHint;
    const wchar_t* canvasPickHint;

    const wchar_t* preview;
    const wchar_t* showMask;
    const wchar_t* preserveLuma;
    const wchar_t* colorize;
    const wchar_t* resetChannel;
    const wchar_t* resetChannelShort;
    const wchar_t* resetAll;
    const wchar_t* resetAllShort;
    const wchar_t* lastPreset;
    const wchar_t* cancel;
    const wchar_t* ok;
};

Lang DetectAppLanguage();
const UiStrings& GetStrings(Lang lang);

} // namespace shsl
