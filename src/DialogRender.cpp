#include "DialogInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace shsl::detail {

namespace {

constexpr COLORREF kChannelDots[kChanCount] = {
    RGB(190, 190, 190),
    RGB(235, 65, 65),
    RGB(235, 210, 50),
    RGB(65, 205, 85),
    RGB(55, 205, 220),
    RGB(75, 130, 245),
    RGB(220, 75, 220)
};

void BlitHorizontalScanline(HDC hdc, const RECT& rc, const uint32_t* pixels, int count) {
    const int dstW = rc.right - rc.left;
    const int dstH = rc.bottom - rc.top;
    if (dstW <= 0 || dstH <= 0 || count <= 0) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = count;
    bmi.bmiHeader.biHeight = 1;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(
        hdc,
        rc.left, rc.top, dstW, dstH,
        0, 0, count, 1,
        pixels,
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY
    );
}

void FillSolid(HDC hdc, const RECT& rc, COLORREF color) {
    SetBkColor(hdc, color);
    ExtTextOutW(hdc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);
}

void DrawBorder(HDC hdc, const RECT& rc, COLORREF color) {
    ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, color));
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
}

void DrawTextBox(HDC hdc, const RECT& rc, const wchar_t* text, COLORREF color, HFONT font, UINT alignFlags) {
    HGDIOBJ oldF = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    RECT r = rc;
    DrawTextW(hdc, text, -1, &r, alignFlags | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldF);
}

void DrawTriangle(HDC hdc, int cx, int tipY, int halfW, int height, COLORREF fill, COLORREF border) {
    const POINT pts[3] = {
        { cx, tipY },
        { cx - halfW, tipY + height },
        { cx + halfW, tipY + height }
    };
    ScopedGdiObj<HBRUSH> br(CreateSolidBrush(fill));
    ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, border));
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    Polygon(hdc, pts, 3);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
}

float DistToSegment(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay;
    const float wx = px - ax, wy = py - ay;
    const float len2 = vx * vx + vy * vy;
    const float t = (len2 > 1e-6f) ? ClampF((wx * vx + wy * vy) / len2, 0.0f, 1.0f) : 0.0f;
    const float dx = px - (ax + t * vx);
    const float dy = py - (ay + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}

void RasterizePipetteBitmap(
    std::vector<uint32_t>& outDib,
    int bw, int bh,
    COLORREF bgCol,
    bool isDarkTheme,
    bool active,
    int badge,
    float dpiScale
) {
    outDib.assign(static_cast<size_t>(bw) * static_cast<size_t>(bh), 0u);

    const uint8_t bgR = GetRValue(bgCol), bgG = GetGValue(bgCol), bgB = GetBValue(bgCol);
    const bool darkBg = isDarkTheme || active;

    const uint8_t outR = active ? 255 : (darkBg ? 235 : 42);
    const uint8_t outG = active ? 255 : (darkBg ? 238 : 45);
    const uint8_t outB = active ? 255 : (darkBg ? 245 : 52);
    const uint8_t bulbR = active ? 255 : (darkBg ? 235 : 55);
    const uint8_t bulbG = active ? 255 : (darkBg ? 238 : 60);
    const uint8_t bulbB = active ? 255 : (darkBg ? 245 : 70);
    const uint8_t glassR = active ? bgR : (darkBg ? 42 : 252);
    const uint8_t glassG = active ? bgG : (darkBg ? 44 : 252);
    const uint8_t glassB = active ? bgB : (darkBg ? 48 : 254);

    const float scale = static_cast<float>(std::min(bw, bh));
    const float shiftX = (badge != 0) ? -0.06f : 0.0f;
    const float shiftY = (badge != 0) ? 0.02f : 0.0f;

    for (int py = 0; py < bh; ++py) {
        const int dstRow = (bh - 1) - py;
        uint32_t* pRow = &outDib[static_cast<size_t>(dstRow) * static_cast<size_t>(bw)];

        for (int px = 0; px < bw; ++px) {
            int accR = 0, accG = 0, accB = 0;

            for (int sy = 0; sy < 4; ++sy) {
                const float ny = ((static_cast<float>(py) + (sy + 0.5f) * 0.25f) - bh * 0.5f) / scale - shiftY;
                for (int sx = 0; sx < 4; ++sx) {
                    const float nx = ((static_cast<float>(px) + (sx + 0.5f) * 0.25f) - bw * 0.5f) / scale - shiftX;

                    uint8_t sr = bgR, sg = bgG, sb = bgB;

                    const float dBarrel = DistToSegment(nx, ny, -0.22f, 0.22f, 0.07f, -0.07f);
                    const float dTip = DistToSegment(nx, ny, -0.33f, 0.33f, -0.22f, 0.22f);
                    const float dGuard = DistToSegment(nx, ny, -0.03f, -0.15f, 0.15f, 0.03f);
                    const float dBulb = DistToSegment(nx, ny, 0.09f, -0.09f, 0.27f, -0.27f);

                    if (dBulb <= 0.105f || dGuard <= 0.052f) {
                        sr = bulbR; sg = bulbG; sb = bulbB;
                    } else if (dBarrel <= 0.090f) {
                        if (dBarrel <= 0.044f) {
                            sr = glassR; sg = glassG; sb = glassB;
                        } else {
                            sr = outR; sg = outG; sb = outB;
                        }
                    } else if (dTip <= 0.044f) {
                        sr = outR; sg = outG; sb = outB;
                    }

                    accR += sr; accG += sg; accB += sb;
                }
            }

            pRow[px] = PackBGRA(
                static_cast<uint8_t>((accR + 8) >> 4),
                static_cast<uint8_t>((accG + 8) >> 4),
                static_cast<uint8_t>((accB + 8) >> 4)
            );
        }
    }

    if (badge != 0) {
        const uint32_t fg = active
            ? PackBGRA(255, 255, 255)
            : (isDarkTheme ? PackBGRA(235, 238, 245) : PackBGRA(35, 38, 45));
        const int thick = std::max(1, static_cast<int>(std::lround(1.6f * dpiScale)));
        const int arm = std::max(2, static_cast<int>(std::lround(3.0f * dpiScale)));
        const int cx = bw - std::max(5, static_cast<int>(std::lround(5.5f * dpiScale)));
        const int cy = bh - std::max(5, static_cast<int>(std::lround(5.5f * dpiScale)));

        auto putPx = [&](int x, int y) {
            if (x >= 0 && x < bw && y >= 0 && y < bh) {
                outDib[static_cast<size_t>((bh - 1) - y) * static_cast<size_t>(bw) + static_cast<size_t>(x)] = fg;
            }
        };

        for (int x = cx - arm; x <= cx + arm; ++x) {
            for (int t = 0; t < thick; ++t) putPx(x, cy + t - thick / 2);
        }
        if (badge > 0) {
            for (int y = cy - arm; y <= cy + arm; ++y) {
                for (int t = 0; t < thick; ++t) putPx(cx + t - thick / 2, y);
            }
        }
    }
}

void EnsurePipetteIconsCached(DialogState& st, int bw, int bh) {
    PipetteIconCache& cache = st.iconCache;
    if (cache.bw == bw && cache.bh == bh &&
        cache.themeBg == st.theme.bg && cache.isDark == st.theme.isDark &&
        !cache.pixels[0][0].empty()) {
        return;
    }

    cache.bw = bw;
    cache.bh = bh;
    cache.themeBg = st.theme.bg;
    cache.isDark = st.theme.isDark;

    const int badges[3] = { 0, +1, -1 };
    const COLORREF stateBgs[3] = { st.theme.btnBg, st.theme.tabBg, st.theme.tabActive };

    for (int b = 0; b < 3; ++b) {
        for (int s = 0; s < 3; ++s) {
            RasterizePipetteBitmap(
                cache.pixels[b][s],
                bw, bh,
                stateBgs[s],
                st.theme.isDark,
                (s == 2),
                badges[b],
                st.dpiScale
            );
        }
    }
}

void DrawPipetteButton(DialogState& st, HDC hdc, const RECT& rc, int badgeIdx, bool active, bool hovered) {
    const int stateIdx = active ? 2 : (hovered ? 1 : 0);
    DrawBorder(hdc, rc, active ? st.theme.tabActiveBorder : st.theme.border);

    const int bw = rc.right - rc.left - 2;
    const int bh = rc.bottom - rc.top - 2;
    if (bw <= 4 || bh <= 4) return;

    EnsurePipetteIconsCached(st, bw, bh);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bw;
    bmi.bmiHeader.biHeight = bh;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(
        hdc,
        rc.left + 1, rc.top + 1, bw, bh,
        0, 0, bw, bh,
        st.iconCache.pixels[badgeIdx][stateIdx].data(),
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY
    );
}

void DrawSpectrumSpan(HDC hdc, const RECT& rc, float startDeg, float spanDeg, COLORREF fill) {
    if (spanDeg <= 0.1f) return;
    const float s = Wrap360(startDeg);
    const float e = s + spanDeg;
    const int w = rc.right - rc.left;
    if (e <= 360.0f) {
        const RECT r = {
            rc.left + static_cast<int>(s * (1.0f / 360.0f) * w + 0.5f),
            rc.top,
            rc.left + static_cast<int>(e * (1.0f / 360.0f) * w + 0.5f),
            rc.bottom
        };
        FillSolid(hdc, r, fill);
    } else {
        const RECT r1 = { rc.left + static_cast<int>(s * (1.0f / 360.0f) * w + 0.5f), rc.top, rc.right, rc.bottom };
        const RECT r2 = { rc.left, rc.top, rc.left + static_cast<int>((e - 360.0f) * (1.0f / 360.0f) * w + 0.5f), rc.bottom };
        FillSolid(hdc, r1, fill);
        FillSolid(hdc, r2, fill);
    }
}

void DrawSliderRow(
    DialogState& st,
    HDC hdc,
    const RECT& rcBar,
    const RECT& rcVal,
    const wchar_t* label,
    int val, int minVal, int maxVal,
    int mode,
    float refHue,
    bool isColorize
) {
    const RECT rcLbl = { rcBar.left, rcBar.top - st.S(19), rcBar.right, rcBar.top - st.S(2) };
    DrawTextBox(hdc, rcLbl, label, st.theme.text, st.fontNormal, DT_LEFT);

    FillSolid(hdc, rcVal, st.theme.panel);
    DrawBorder(hdc, rcVal, st.theme.border);
    wchar_t numBuf[32]{};
    if (isColorize && mode != 2) {
        swprintf_s(numBuf, L"%d", val);
    } else if (val == 0) {
        wcscpy_s(numBuf, L"0");
    } else {
        swprintf_s(numBuf, L"%+d", val);
    }
    DrawTextBox(hdc, rcVal, numBuf, st.theme.text, st.fontBold, DT_CENTER);

    const int barW = std::max(1L, rcBar.right - rcBar.left);
    if (static_cast<int>(st.scanlineBuf.size()) < barW) {
        st.scanlineBuf.resize(static_cast<size_t>(barW));
    }

    const float invDenom = 1.0f / static_cast<float>(std::max(1, barW - 1));
    for (int dx = 0; dx < barW; ++dx) {
        const float t = static_cast<float>(dx) * invDenom;
        if (mode == 0) {
            const float h = isColorize ? (t * 360.0f) : Wrap360(refHue - 180.0f + t * 360.0f);
            st.scanlineBuf[dx] = HSLtoBGRA(h, 0.85f, 0.52f);
        } else if (mode == 1) {
            st.scanlineBuf[dx] = HSLtoBGRA(refHue, t, 0.50f);
        } else {
            const uint8_t v = FloatToByte(t);
            st.scanlineBuf[dx] = PackBGRA(v, v, v);
        }
    }
    BlitHorizontalScanline(hdc, rcBar, st.scanlineBuf.data(), barW);
    DrawBorder(hdc, rcBar, st.theme.border);

    if (!isColorize || mode == 2) {
        const int midX = (rcBar.left + rcBar.right) / 2;
        ScopedGdiObj<HPEN> tickPen(CreatePen(PS_SOLID, std::max(1, st.S(1)), RGB(255, 255, 255)));
        HGDIOBJ oldPen = SelectObject(hdc, tickPen);
        MoveToEx(hdc, midX, rcBar.top, nullptr);
        LineTo(hdc, midX, rcBar.top + st.S(5));
        SelectObject(hdc, oldPen);
    }

    const float norm = ClampF(static_cast<float>(val - minVal) / static_cast<float>(std::max(1, maxVal - minVal)), 0.0f, 1.0f);
    const int thumbX = rcBar.left + static_cast<int>(norm * static_cast<float>(barW) + 0.5f);
    DrawTriangle(hdc, thumbX, rcBar.bottom - st.S(2), st.S(6), st.S(10), st.theme.handleFill, st.theme.handleBorder);
}

void DrawCheckbox(DialogState& st, HDC hdc, const RECT& rc, const wchar_t* label, bool checked) {
    const int boxSz = st.S(15);
    const int boxTop = rc.top + ((rc.bottom - rc.top) - boxSz) / 2;
    const RECT box = { rc.left, boxTop, rc.left + boxSz, boxTop + boxSz };

    FillSolid(hdc, box, checked ? st.theme.tabActive : st.theme.panel);
    DrawBorder(hdc, box, checked ? st.theme.tabActiveBorder : st.theme.border);

    if (checked) {
        ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, std::max(2, st.S(2)), st.theme.textOnAccent));
        HGDIOBJ oldP = SelectObject(hdc, pen);
        MoveToEx(hdc, box.left + st.S(3), box.top + st.S(7), nullptr);
        LineTo(hdc, box.left + st.S(6), box.top + st.S(11));
        LineTo(hdc, box.left + st.S(12), box.top + st.S(3));
        SelectObject(hdc, oldP);
    }

    const RECT lbl = { box.right + st.S(7), rc.top, rc.right, rc.bottom };
    DrawTextBox(hdc, lbl, label, st.theme.text, st.fontSmall, DT_LEFT);
}

HDC AcquireBackBuffer(DialogState& st, HDC hdcWin, int w, int h) {
    if (st.backDc && st.backW == w && st.backH == h) {
        return st.backDc;
    }
    st.ReleaseBackBuffer();
    st.backDc = CreateCompatibleDC(hdcWin);
    if (!st.backDc) return nullptr;

    HBITMAP bmp = CreateCompatibleBitmap(hdcWin, w, h);
    if (!bmp) {
        DeleteDC(st.backDc);
        st.backDc = nullptr;
        return nullptr;
    }
    st.backBmp.Reset(bmp);
    st.backOldBmp = SelectObject(st.backDc, bmp);
    st.backW = w;
    st.backH = h;
    return st.backDc;
}

} // namespace

bool SampleScreenColor3x3(ScreenSampler3x3& sampler, POINT screenPt, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;

    if (!sampler.memDc || !sampler.bits) {
        sampler.Release();
        sampler.memDc = CreateCompatibleDC(hdcScreen);
        if (!sampler.memDc) {
            ReleaseDC(nullptr, hdcScreen);
            return false;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = 3;
        bmi.bmiHeader.biHeight = -3;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* pvBits = nullptr;
        sampler.dib = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &pvBits, nullptr, 0);
        if (!sampler.dib || !pvBits) {
            sampler.Release();
            ReleaseDC(nullptr, hdcScreen);
            return false;
        }
        sampler.oldBmp = SelectObject(sampler.memDc, sampler.dib);
        sampler.bits = static_cast<const uint32_t*>(pvBits);
    }

    const BOOL copied = BitBlt(sampler.memDc, 0, 0, 3, 3, hdcScreen, screenPt.x - 1, screenPt.y - 1, SRCCOPY);
    ReleaseDC(nullptr, hdcScreen);
    if (!copied) return false;

    int sumR = 0, sumG = 0, sumB = 0;
    for (int i = 0; i < 9; ++i) {
        const uint32_t c = sampler.bits[i];
        sumB += static_cast<int>(c & 0xFFu);
        sumG += static_cast<int>((c >> 8) & 0xFFu);
        sumR += static_cast<int>((c >> 16) & 0xFFu);
    }
    outR = static_cast<uint8_t>((sumR + 4) / 9);
    outG = static_cast<uint8_t>((sumG + 4) / 9);
    outB = static_cast<uint8_t>((sumB + 4) / 9);
    return true;
}

void ComputeLayout(DialogState& st, int w, int h) {
    const int pad = st.S(12);
    const int gap = st.S(4);
    const int topY = st.S(10);

    const int tabH = st.S(26);
    const int todosW = st.S(56);
    const int pipW = st.S(28);
    const int toolsW = pipW * 3 + gap * 2;

    int rx = w - pad;
    st.layout.btnPickSub = { rx - pipW, topY, rx, topY + tabH };
    rx = st.layout.btnPickSub.left - gap;
    st.layout.btnPickAdd = { rx - pipW, topY, rx, topY + tabH };
    rx = st.layout.btnPickAdd.left - gap;
    st.layout.btnPickSet = { rx - pipW, topY, rx, topY + tabH };

    const int availC = std::max(st.S(114), w - pad * 2 - todosW - toolsW - gap * 2);
    const int cBtnW = (availC - gap * 5) / 6;

    int x = pad;
    st.layout.tabs[0] = { x, topY, x + todosW, topY + tabH };
    x += todosW + gap;
    for (int i = 1; i < kChanCount; ++i) {
        st.layout.tabs[i] = { x, topY, x + cBtnW, topY + tabH };
        x += cBtnW + gap;
    }

    const int btnH = st.S(28);
    const int btnTop = h - pad - btnH;
    const int btnGap = st.S(5);
    const bool compact = (w < st.S(450));

    const int resetChW = compact ? st.S(54) : st.S(86);
    const int resetAllW = compact ? st.S(48) : st.S(76);
    const int lastW = compact ? st.S(52) : st.S(66);
    const int okW = compact ? st.S(66) : st.S(80);
    const int cancelW = compact ? st.S(70) : st.S(80);

    st.layout.btnResetCh = { pad, btnTop, pad + resetChW, btnTop + btnH };
    st.layout.btnResetAll = { st.layout.btnResetCh.right + btnGap, btnTop, st.layout.btnResetCh.right + btnGap + resetAllW, btnTop + btnH };
    st.layout.btnLast = { st.layout.btnResetAll.right + btnGap, btnTop, st.layout.btnResetAll.right + btnGap + lastW, btnTop + btnH };
    st.layout.btnOk = { w - pad - okW, btnTop, w - pad, btnTop + btnH };
    st.layout.btnCancel = { st.layout.btnOk.left - btnGap - cancelW, btnTop, st.layout.btnOk.left - btnGap, btnTop + btnH };

    const int chkH = st.S(20);
    const int chkGapY = st.S(4);
    const int chkRow2 = btnTop - chkH - st.S(9);
    const int chkRow1 = chkRow2 - chkH - chkGapY;
    const int colMid = pad + (w - pad * 2) / 2 + st.S(4);

    st.layout.chkPreview = { pad, chkRow1, colMid - st.S(6), chkRow1 + chkH };
    st.layout.chkMask = { colMid, chkRow1, w - pad, chkRow1 + chkH };
    st.layout.chkPreserveLuma = { pad, chkRow2, colMid - st.S(6), chkRow2 + chkH };
    st.layout.chkColorize = { colMid, chkRow2, w - pad, chkRow2 + chkH };

    const int midTop = topY + tabH + st.S(10);
    const int midBot = chkRow1 - st.S(10);
    const int midH = std::max(st.S(165), midBot - midTop);

    const int slidersH = (midH * 58) / 100;
    const int rowStep = slidersH / 3;
    const int lblOff = st.S(17);
    const int sliderH = ClampI(rowStep - lblOff - st.S(8), st.S(14), st.S(24));
    const int sliderLeft = pad;
    const int sliderRight = w - pad - st.S(54);
    const int valLeft = sliderRight + st.S(8);
    const int valRight = w - pad;

    int sy = midTop;
    st.layout.sliderHue = { sliderLeft, sy + lblOff, sliderRight, sy + lblOff + sliderH };
    st.layout.valBoxHue = { valLeft, st.layout.sliderHue.top - st.S(2), valRight, st.layout.sliderHue.bottom + st.S(2) };
    sy += rowStep;

    st.layout.sliderSat = { sliderLeft, sy + lblOff, sliderRight, sy + lblOff + sliderH };
    st.layout.valBoxSat = { valLeft, st.layout.sliderSat.top - st.S(2), valRight, st.layout.sliderSat.bottom + st.S(2) };
    sy += rowStep;

    st.layout.sliderLum = { sliderLeft, sy + lblOff, sliderRight, sy + lblOff + sliderH };
    st.layout.valBoxLum = { valLeft, st.layout.sliderLum.top - st.S(2), valRight, st.layout.sliderLum.bottom + st.S(2) };

    const int specAreaTop = midTop + slidersH + st.S(16);
    const int specAreaH = std::max(st.S(50), midBot - specAreaTop);
    const int barH = ClampI((specAreaH * 30) / 100, st.S(14), st.S(30));
    const int trackH = std::max(st.S(20), specAreaH - barH * 2);

    st.layout.specTop = { pad, specAreaTop, w - pad, specAreaTop + barH };
    st.layout.specHandles = { pad, st.layout.specTop.bottom, w - pad, st.layout.specTop.bottom + trackH };
    st.layout.specBot = { pad, st.layout.specHandles.bottom, w - pad, st.layout.specHandles.bottom + barH };
}

void PaintDialog(DialogState& st, HDC hdcWin, bool hasLastPreset) {
    RECT client{};
    GetClientRect(st.hwnd, &client);
    const int w = client.right - client.left;
    const int h = client.bottom - client.top;
    if (w <= 0 || h <= 0) return;

    ComputeLayout(st, w, h);

    HDC hdc = AcquireBackBuffer(st, hdcWin, w, h);
    if (!hdc) hdc = hdcWin;

    FillSolid(hdc, client, st.theme.bg);

    const UiStrings& trStr = *st.strings;
    const int colorTabW = st.layout.tabs[1].right - st.layout.tabs[1].left;
    const bool showColorLabels = (colorTabW >= st.S(74));

    for (int i = 0; i < kChanCount; ++i) {
        const RECT& tr = st.layout.tabs[i];
        const bool isActive = (i == st.engine->activeChannel);
        const bool isEdited = st.engine->channels[i].HasEdits();

        FillSolid(hdc, tr, isActive ? st.theme.tabActive : st.theme.tabBg);
        DrawBorder(hdc, tr, isActive ? st.theme.tabActiveBorder : st.theme.border);

        const COLORREF tabTextCol = isActive ? st.theme.textOnAccent : st.theme.text;

        if (i == kChanMaster) {
            DrawTextBox(hdc, tr, trStr.channels[0], tabTextCol, isActive ? st.fontBold : st.fontSmall, DT_CENTER);
        } else if (showColorLabels) {
            const int dotSz = st.S(10);
            const int dotTop = tr.top + ((tr.bottom - tr.top) - dotSz) / 2;
            const RECT dot = { tr.left + st.S(5), dotTop, tr.left + st.S(5) + dotSz, dotTop + dotSz };
            ScopedGdiObj<HBRUSH> br(CreateSolidBrush(kChannelDots[i]));
            ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, RGB(30, 30, 30)));
            HGDIOBJ oldBr = SelectObject(hdc, br);
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            Ellipse(hdc, dot.left, dot.top, dot.right, dot.bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBr);

            const RECT lbl = { dot.right + st.S(2), tr.top, tr.right - st.S(2), tr.bottom };
            DrawTextBox(hdc, lbl, trStr.channels[i], tabTextCol, isActive ? st.fontBold : st.fontSmall, DT_CENTER);
        } else {
            const int dotSz = st.S(13);
            const int cx = (tr.left + tr.right) / 2;
            const int cy = (tr.top + tr.bottom) / 2;
            ScopedGdiObj<HBRUSH> br(CreateSolidBrush(kChannelDots[i]));
            ScopedGdiObj<HPEN> pen(CreatePen(PS_SOLID, 1, isActive ? RGB(255, 255, 255) : RGB(35, 35, 35)));
            HGDIOBJ oldBr = SelectObject(hdc, br);
            HGDIOBJ oldPen = SelectObject(hdc, pen);
            Ellipse(hdc, cx - dotSz / 2, cy - dotSz / 2, cx + dotSz / 2, cy + dotSz / 2);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBr);
        }

        if (isEdited) {
            const RECT ind = { tr.left + st.S(3), tr.bottom - st.S(3), tr.right - st.S(3), tr.bottom - 1 };
            FillSolid(hdc, ind, st.theme.editedMark);
        }
    }

    DrawPipetteButton(st, hdc, st.layout.btnPickSet, 0, st.eyedropperMode == EyedropperMode::Set, st.hoveredPicker == EyedropperMode::Set);
    DrawPipetteButton(st, hdc, st.layout.btnPickAdd, 1, st.eyedropperMode == EyedropperMode::Add, st.hoveredPicker == EyedropperMode::Add);
    DrawPipetteButton(st, hdc, st.layout.btnPickSub, 2, st.eyedropperMode == EyedropperMode::Sub, st.hoveredPicker == EyedropperMode::Sub);

    const ChannelParams& ch = st.engine->channels[st.engine->activeChannel];
    const float refHue = ch.colorize
        ? static_cast<float>(ch.hue)
        : ((st.engine->activeChannel == kChanMaster) ? 0.0f : ch.center);

    DrawSliderRow(st, hdc, st.layout.sliderHue, st.layout.valBoxHue, trStr.hue, ch.hue, st.HueMin(), st.HueMax(), 0, refHue, ch.colorize);
    DrawSliderRow(st, hdc, st.layout.sliderSat, st.layout.valBoxSat, trStr.saturation, ch.sat, st.SatMin(), st.SatMax(), 1, refHue, ch.colorize);
    DrawSliderRow(st, hdc, st.layout.sliderLum, st.layout.valBoxLum, trStr.luminosity, ch.lum, -100, 100, 2, refHue, ch.colorize);

    const RECT rcSpecTitle = { st.layout.specTop.left, st.layout.specTop.top - st.S(18), st.layout.specTop.right, st.layout.specTop.top - st.S(2) };
    if (st.eyedropperMode != EyedropperMode::None) {
        int textLeft = rcSpecTitle.left;
        if (st.hasHoverSample) {
            const int swSz = st.S(12);
            const RECT sw = { textLeft, rcSpecTitle.top + st.S(2), textLeft + swSz, rcSpecTitle.top + st.S(2) + swSz };
            FillSolid(hdc, sw, st.hoverSampleCol);
            DrawBorder(hdc, sw, st.theme.handleBorder);
            textLeft = sw.right + st.S(6);
        }
        const RECT rcHint = { textLeft, rcSpecTitle.top, rcSpecTitle.right, rcSpecTitle.bottom };
        DrawTextBox(hdc, rcHint, trStr.canvasPickHint, st.theme.editedMark, st.fontSmall, DT_LEFT);
    } else if (st.hoveredPicker != EyedropperMode::None) {
        const wchar_t* hoverTxt = (st.hoveredPicker == EyedropperMode::Set) ? trStr.hintPickSet
                                : (st.hoveredPicker == EyedropperMode::Add) ? trStr.hintPickAdd
                                : trStr.hintPickSub;
        DrawTextBox(hdc, rcSpecTitle, hoverTxt, st.theme.text, st.fontSmall, DT_LEFT);
    } else if (st.engine->activeChannel == kChanMaster) {
        DrawTextBox(hdc, rcSpecTitle, trStr.masterSpectrumHint, st.theme.textDim, st.fontSmall, DT_LEFT);
    } else {
        wchar_t info[128]{};
        const int hOutL = static_cast<int>(Wrap360(ch.center - ch.halfCore - ch.falloffL) + 0.5f);
        const int hInL = static_cast<int>(Wrap360(ch.center - ch.halfCore) + 0.5f);
        const int hInR = static_cast<int>(Wrap360(ch.center + ch.halfCore) + 0.5f);
        const int hOutR = static_cast<int>(Wrap360(ch.center + ch.halfCore + ch.falloffR) + 0.5f);
        swprintf_s(info, L"%s: %d° / %d° — %d° / %d°",
                   trStr.channels[st.engine->activeChannel], hOutL, hInL, hInR, hOutR);
        DrawTextBox(hdc, rcSpecTitle, info, st.theme.textDim, st.fontSmall, DT_LEFT);
    }

    const int specW = std::max(1L, st.layout.specTop.right - st.layout.specTop.left);
    if (static_cast<int>(st.scanlineBuf.size()) < specW) {
        st.scanlineBuf.resize(static_cast<size_t>(specW));
    }

    const float specScale = 360.0f / static_cast<float>(std::max(1, specW - 1));
    for (int dx = 0; dx < specW; ++dx) {
        st.scanlineBuf[dx] = HSLtoBGRA(static_cast<float>(dx) * specScale, 0.90f, 0.50f);
    }
    BlitHorizontalScanline(hdc, st.layout.specTop, st.scanlineBuf.data(), specW);
    DrawBorder(hdc, st.layout.specTop, st.theme.border);

    for (int dx = 0; dx < specW; ++dx) {
        const float deg = static_cast<float>(dx) * specScale;
        float r0, g0, b0;
        HSLtoRGB(deg, 0.90f, 0.50f, r0, g0, b0);
        uint8_t dr = 0, dg = 0, db = 0;
        st.engine->TransformPixel(FloatToByte(r0), FloatToByte(g0), FloatToByte(b0), dr, dg, db, 1.0f, false);
        st.scanlineBuf[dx] = PackBGRA(dr, dg, db);
    }
    BlitHorizontalScanline(hdc, st.layout.specBot, st.scanlineBuf.data(), specW);
    DrawBorder(hdc, st.layout.specBot, st.theme.border);

    FillSolid(hdc, st.layout.specHandles, st.theme.panel);
    DrawBorder(hdc, st.layout.specHandles, st.theme.border);

    if (st.engine->activeChannel != kChanMaster) {
        const RECT rcFall = { st.layout.specHandles.left + 1, st.layout.specHandles.top + st.S(7), st.layout.specHandles.right - 1, st.layout.specHandles.bottom - st.S(7) };
        const RECT rcCore = { st.layout.specHandles.left + 1, st.layout.specHandles.top + st.S(4), st.layout.specHandles.right - 1, st.layout.specHandles.bottom - st.S(4) };

        DrawSpectrumSpan(hdc, rcFall, ch.center - ch.halfCore - ch.falloffL, ch.falloffL, st.theme.rangeFalloff);
        DrawSpectrumSpan(hdc, rcFall, ch.center + ch.halfCore, ch.falloffR, st.theme.rangeFalloff);
        DrawSpectrumSpan(hdc, rcCore, ch.center - ch.halfCore, ch.halfCore * 2.0f, st.theme.rangeCore);

        const int xOutL = HueToX(ch.center - ch.halfCore - ch.falloffL, st.layout.specHandles);
        const int xInL = HueToX(ch.center - ch.halfCore, st.layout.specHandles);
        const int xInR = HueToX(ch.center + ch.halfCore, st.layout.specHandles);
        const int xOutR = HueToX(ch.center + ch.halfCore + ch.falloffR, st.layout.specHandles);

        const int triTop = st.layout.specHandles.top + st.S(3);
        const int triH = std::max(st.S(12), static_cast<int>(st.layout.specHandles.bottom - st.layout.specHandles.top - st.S(6)));
        DrawTriangle(hdc, xOutL, triTop, st.S(5), triH, st.theme.handleOuterFill, st.theme.handleBorder);
        DrawTriangle(hdc, xOutR, triTop, st.S(5), triH, st.theme.handleOuterFill, st.theme.handleBorder);

        const int hw = st.S(3);
        const RECT hL = { xInL - hw, st.layout.specHandles.top + st.S(2), xInL + hw, st.layout.specHandles.bottom - st.S(2) };
        const RECT hR = { xInR - hw, st.layout.specHandles.top + st.S(2), xInR + hw, st.layout.specHandles.bottom - st.S(2) };
        FillSolid(hdc, hL, st.theme.handleFill);
        DrawBorder(hdc, hL, st.theme.handleBorder);
        FillSolid(hdc, hR, st.theme.handleFill);
        DrawBorder(hdc, hR, st.theme.handleBorder);
    }

    DrawCheckbox(st, hdc, st.layout.chkPreview, trStr.preview, st.previewEnabled && !st.spaceHeld);
    DrawCheckbox(st, hdc, st.layout.chkMask, trStr.showMask, st.showMask);
    DrawCheckbox(st, hdc, st.layout.chkPreserveLuma, trStr.preserveLuma, st.engine->preserveLuma);
    DrawCheckbox(st, hdc, st.layout.chkColorize, trStr.colorize, ch.colorize);

    const bool compact = (w < st.S(450));
    auto drawBtn = [&](const RECT& r, const wchar_t* txt, COLORREF bg, COLORREF fg) {
        FillSolid(hdc, r, bg);
        DrawBorder(hdc, r, st.theme.border);
        DrawTextBox(hdc, r, txt, fg, st.fontSmall, DT_CENTER);
    };
    drawBtn(st.layout.btnResetCh, compact ? trStr.resetChannelShort : trStr.resetChannel, st.theme.btnBg, st.theme.text);
    drawBtn(st.layout.btnResetAll, compact ? trStr.resetAllShort : trStr.resetAll, st.theme.btnBg, st.theme.text);
    drawBtn(st.layout.btnLast, trStr.lastPreset, st.theme.btnBg, hasLastPreset ? st.theme.text : st.theme.textDim);
    drawBtn(st.layout.btnCancel, trStr.cancel, st.theme.btnBg, st.theme.text);
    drawBtn(st.layout.btnOk, trStr.ok, st.theme.btnOk, st.theme.textOnAccent);

    if (hdc != hdcWin) {
        BitBlt(hdcWin, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    }
}

} // namespace shsl::detail
