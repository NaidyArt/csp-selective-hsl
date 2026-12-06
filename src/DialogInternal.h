#pragma once

#include "DialogUI.h"
#include "Localization.h"
#include "Theme.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace shsl::detail {

template <typename HandleT>
class ScopedGdiObj {
public:
    ScopedGdiObj() noexcept = default;
    explicit ScopedGdiObj(HandleT h) noexcept : h_(h) {}
    ~ScopedGdiObj() noexcept { Reset(); }

    ScopedGdiObj(const ScopedGdiObj&) = delete;
    ScopedGdiObj& operator=(const ScopedGdiObj&) = delete;

    void Reset(HandleT h = nullptr) noexcept {
        if (h_) DeleteObject(h_);
        h_ = h;
    }

    HandleT Get() const noexcept { return h_; }
    operator HandleT() const noexcept { return h_; }

private:
    HandleT h_ = nullptr;
};

enum class DragTarget {
    None = 0,
    Hue,
    Sat,
    Lum,
    OutL,
    InL,
    InR,
    OutR,
    RangeMove
};

enum class NumericField {
    None = 0,
    Hue,
    Sat,
    Lum
};

enum class EyedropperMode {
    None = 0,
    Set,
    Add,
    Sub
};

struct LayoutRects {
    RECT tabs[kChanCount]{};
    RECT btnPickSet{}, btnPickAdd{}, btnPickSub{};
    RECT sliderHue{}, valBoxHue{};
    RECT sliderSat{}, valBoxSat{};
    RECT sliderLum{}, valBoxLum{};
    RECT specTop{}, specHandles{}, specBot{};
    RECT chkPreview{}, chkMask{}, chkPreserveLuma{}, chkColorize{};
    RECT btnResetCh{}, btnResetAll{}, btnLast{}, btnCancel{}, btnOk{};
};

// [badge: 0=Set, 1=Add, 2=Sub][state: 0=normal, 1=hover, 2=active]
struct PipetteIconCache {
    int bw = 0;
    int bh = 0;
    COLORREF themeBg = 0;
    bool isDark = true;
    std::vector<uint32_t> pixels[3][3];
};

struct ScreenSampler3x3 {
    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ oldBmp = nullptr;
    const uint32_t* bits = nullptr;

    ~ScreenSampler3x3() noexcept {
        Release();
    }

    void Release() noexcept {
        if (memDc) {
            if (oldBmp) {
                SelectObject(memDc, oldBmp);
                oldBmp = nullptr;
            }
            if (dib) {
                DeleteObject(dib);
                dib = nullptr;
            }
            DeleteDC(memDc);
            memDc = nullptr;
        }
        bits = nullptr;
    }
};

struct DialogState {
    DialogConfig cfg{};
    ColorEngine* engine = nullptr;
    const UiStrings* strings = nullptr;
    UiTheme theme{};

    HWND hOwner = nullptr;
    HWND hwnd = nullptr;
    HWND hwndEdit = nullptr;
    WNDPROC origEditProc = nullptr;
    NumericField editingField = NumericField::None;

    float dpiScale = 1.0f;
    ScopedGdiObj<HFONT> fontNormal;
    ScopedGdiObj<HFONT> fontBold;
    ScopedGdiObj<HFONT> fontSmall;
    ScopedGdiObj<HBRUSH> editBgBrush;

    HDC backDc = nullptr;
    ScopedGdiObj<HBITMAP> backBmp;
    HGDIOBJ backOldBmp = nullptr;
    int backW = 0;
    int backH = 0;

    LayoutRects layout{};
    PipetteIconCache iconCache{};
    ScreenSampler3x3 sampler{};
    std::vector<uint32_t> scanlineBuf;

    bool previewEnabled = true;
    bool showMask = false;
    bool spaceHeld = false;
    bool previewDirty = false;
    bool timerArmed = false;
    bool canvasModified = false;
    bool accepted = false;
    bool closed = false;

    EyedropperMode eyedropperMode = EyedropperMode::None;
    EyedropperMode hoveredPicker = EyedropperMode::None;
    bool eyedropperWaitRelease = false;
    COLORREF hoverSampleCol = RGB(128, 128, 128);
    bool hasHoverSample = false;

    DragTarget dragTarget = DragTarget::None;
    float dragStartHue = 0.0f;
    float dragOrigCenter = 0.0f;

    ~DialogState() noexcept {
        ReleaseBackBuffer();
    }

    void ReleaseBackBuffer() noexcept {
        if (backDc) {
            if (backOldBmp) {
                SelectObject(backDc, backOldBmp);
                backOldBmp = nullptr;
            }
            backBmp.Reset();
            DeleteDC(backDc);
            backDc = nullptr;
        }
        backW = 0;
        backH = 0;
    }

    int S(int px) const {
        return static_cast<int>(std::lround(static_cast<float>(px) * dpiScale));
    }

    int HueMin() const {
        return engine->channels[engine->activeChannel].colorize ? 0 : -180;
    }
    int HueMax() const {
        return engine->channels[engine->activeChannel].colorize ? 360 : 180;
    }
    int SatMin() const {
        return engine->channels[engine->activeChannel].colorize ? 0 : -100;
    }
    int SatMax() const {
        return 100;
    }

    void RecreateFonts() {
        const wchar_t* family = strings ? strings->uiFontFamily : L"Segoe UI";
        fontNormal.Reset(CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, family));
        fontBold.Reset(CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, family));
        fontSmall.Reset(CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, family));
        editBgBrush.Reset(CreateSolidBrush(theme.panel));
    }
};

inline bool PtInRectPadded(const RECT& r, int x, int y, int padX = 0, int padY = 0) {
    return x >= r.left - padX && x <= r.right + padX &&
           y >= r.top - padY && y <= r.bottom + padY;
}

inline int HueToX(float deg, const RECT& rc) {
    const float t = Wrap360(deg) * (1.0f / 360.0f);
    return rc.left + static_cast<int>(t * static_cast<float>(rc.right - rc.left) + 0.5f);
}

inline float XToHue(int x, const RECT& rc) {
    const float denom = static_cast<float>((rc.right - rc.left) > 1 ? (rc.right - rc.left) : 1);
    const float t = ClampF(static_cast<float>(x - rc.left) / denom, 0.0f, 1.0f);
    return Wrap360(t * 360.0f);
}

bool SampleScreenColor3x3(ScreenSampler3x3& sampler, POINT screenPt, uint8_t& outR, uint8_t& outG, uint8_t& outB);
void ComputeLayout(DialogState& st, int w, int h);
void PaintDialog(DialogState& st, HDC hdcWin, bool hasLastPreset);

} // namespace shsl::detail
