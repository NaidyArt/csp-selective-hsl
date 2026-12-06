#include "DialogInternal.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

namespace shsl {

namespace {

using namespace detail;

constexpr const wchar_t* kWindowClassName = L"CSPSelectiveHSLDialog_v5";
constexpr UINT_PTR kPreviewTimerId = 1;
constexpr UINT_PTR kEyedropperTimerId = 2;
constexpr int kInlineEditId = 500;

struct WindowPlacementCache {
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    int w = 0;
    int h = 0;
};
WindowPlacementCache g_placement;

bool g_hasLastPreset = false;
ColorEngine g_lastPreset{};

void SaveWindowPlacement(const DialogState& st) {
    if (!st.hwnd || !IsWindow(st.hwnd) || IsIconic(st.hwnd)) return;
    RECT wr{};
    if (GetWindowRect(st.hwnd, &wr)) {
        g_placement.x = wr.left;
        g_placement.y = wr.top;
        g_placement.w = wr.right - wr.left;
        g_placement.h = wr.bottom - wr.top;
    }
}

void InvokePreview(DialogState& st, bool forceOriginal) {
    st.engine->RebuildLut();
    if (st.cfg.onPreview) {
        st.cfg.onPreview(st.cfg.userData, *st.engine, st.showMask, forceOriginal);
        if (st.hOwner && IsWindow(st.hOwner)) {
            RedrawWindow(st.hOwner, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
        }
        if (!forceOriginal && (st.showMask || st.engine->HasAnyEdits())) {
            st.canvasModified = true;
        } else if (forceOriginal) {
            st.canvasModified = false;
        }
    }
}

void SchedulePreview(DialogState& st) {
    st.engine->RebuildLut();
    InvalidateRect(st.hwnd, nullptr, FALSE);
    if (!st.previewEnabled || st.spaceHeld || st.eyedropperMode != EyedropperMode::None) return;
    st.previewDirty = true;
    if (!st.timerArmed) {
        st.timerArmed = true;
        SetTimer(st.hwnd, kPreviewTimerId, 16, nullptr);
    }
}

void CancelEyedropper(DialogState& st) {
    if (st.eyedropperMode == EyedropperMode::None) return;
    st.eyedropperMode = EyedropperMode::None;
    st.eyedropperWaitRelease = false;
    st.hasHoverSample = false;
    KillTimer(st.hwnd, kEyedropperTimerId);
    if (GetCapture() == st.hwnd) {
        ReleaseCapture();
    }
    if (st.previewEnabled && !st.spaceHeld) {
        InvokePreview(st, false);
    }
    InvalidateRect(st.hwnd, nullptr, FALSE);
}

void StartEyedropper(DialogState& st, EyedropperMode mode) {
    if (st.eyedropperMode == mode) {
        CancelEyedropper(st);
        return;
    }
    st.eyedropperMode = mode;
    st.eyedropperWaitRelease = true;
    st.hasHoverSample = false;
    if (st.canvasModified) {
        InvokePreview(st, true);
    }
    SetCapture(st.hwnd);
    SetTimer(st.hwnd, kEyedropperTimerId, 16, nullptr);
    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
    InvalidateRect(st.hwnd, nullptr, FALSE);
}

float DetectWindowDpiScale(HWND hwndRef) {
    UINT dpi = 96;
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32 && hwndRef) {
        using GetDpiForWindowProc = UINT (WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowProc>(GetProcAddress(hUser32, "GetDpiForWindow"));
        if (fn) {
            const UINT d = fn(hwndRef);
            if (d >= 96) dpi = d;
        }
    }
    if (dpi == 96) {
        HDC hdc = GetDC(nullptr);
        if (hdc) {
            const int d = GetDeviceCaps(hdc, LOGPIXELSY);
            if (d >= 96) dpi = static_cast<UINT>(d);
            ReleaseDC(nullptr, hdc);
        }
    }
    return static_cast<float>(dpi) / 96.0f;
}

void CloseInlineEdit(DialogState& st, bool commit) {
    if (!st.hwndEdit) return;
    HWND edit = st.hwndEdit;
    const NumericField field = st.editingField;
    st.hwndEdit = nullptr;
    st.editingField = NumericField::None;

    if (commit && field != NumericField::None) {
        wchar_t buf[32]{};
        GetWindowTextW(edit, buf, 31);
        wchar_t* endPtr = nullptr;
        const long parsed = std::wcstol(buf, &endPtr, 10);
        if (endPtr != buf) {
            ChannelParams& ch = st.engine->channels[st.engine->activeChannel];
            if (field == NumericField::Hue) ch.hue = ClampI(static_cast<int>(parsed), st.HueMin(), st.HueMax());
            else if (field == NumericField::Sat) ch.sat = ClampI(static_cast<int>(parsed), st.SatMin(), st.SatMax());
            else if (field == NumericField::Lum) ch.lum = ClampI(static_cast<int>(parsed), -100, 100);
            SchedulePreview(st);
        }
    }
    DestroyWindow(edit);
    InvalidateRect(st.hwnd, nullptr, FALSE);
}

LRESULT CALLBACK InlineEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DialogState* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return DefWindowProcW(hwnd, msg, wParam, lParam);
    WNDPROC orig = st->origEditProc;

    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            CloseInlineEdit(*st, true);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            CloseInlineEdit(*st, false);
            return 0;
        }
    } else if (msg == WM_CHAR && (wParam == L'\r' || wParam == L'\x1B')) {
        return 0;
    }
    return CallWindowProcW(orig, hwnd, msg, wParam, lParam);
}

void OpenInlineEdit(DialogState& st, NumericField field, const RECT& rcBox, int currentVal) {
    CloseInlineEdit(st, true);

    wchar_t initial[32]{};
    swprintf_s(initial, L"%d", currentVal);

    HWND edit = CreateWindowExW(
        0, L"EDIT", initial,
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL,
        rcBox.left, rcBox.top, rcBox.right - rcBox.left, rcBox.bottom - rcBox.top,
        st.hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kInlineEditId)),
        st.cfg.hInstance,
        nullptr
    );
    if (!edit) return;

    st.hwndEdit = edit;
    st.editingField = field;
    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(st.fontBold.Get()), TRUE);
    SetWindowLongPtrW(edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    st.origEditProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(InlineEditSubclassProc))
    );
    SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, 0, -1);
}

void ApplySampledColorToRange(DialogState& st, uint8_t r, uint8_t g, uint8_t b) {
    float h = 0.0f, s = 0.0f, l = 0.0f;
    RGBtoHSL(r * (1.0f / 255.0f), g * (1.0f / 255.0f), b * (1.0f / 255.0f), h, s, l);
    if (s <= 0.01f) return;

    if (st.eyedropperMode == EyedropperMode::Set) {
        if (st.engine->activeChannel == kChanMaster) {
            st.engine->activeChannel = FindNearestColorChannel(h);
        }
        st.engine->channels[st.engine->activeChannel].center = h;
    } else if (st.eyedropperMode == EyedropperMode::Add) {
        if (st.engine->activeChannel == kChanMaster) {
            st.engine->activeChannel = FindNearestColorChannel(h);
            st.engine->channels[st.engine->activeChannel].center = h;
        } else {
            ExpandChannelRangeToHue(st.engine->channels[st.engine->activeChannel], h);
        }
    } else if (st.eyedropperMode == EyedropperMode::Sub) {
        if (st.engine->activeChannel != kChanMaster) {
            ShrinkChannelRangeFromHue(st.engine->channels[st.engine->activeChannel], h);
        }
    }
}

void UpdateDrag(DialogState& st, int mx) {
    ChannelParams& ch = st.engine->channels[st.engine->activeChannel];
    switch (st.dragTarget) {
        case DragTarget::Hue: {
            const float t = ClampF(static_cast<float>(mx - st.layout.sliderHue.left) / static_cast<float>(std::max(1L, st.layout.sliderHue.right - st.layout.sliderHue.left)), 0.0f, 1.0f);
            const int lo = st.HueMin(), hi = st.HueMax();
            ch.hue = ClampI(static_cast<int>(std::lround(lo + t * static_cast<float>(hi - lo))), lo, hi);
            SchedulePreview(st);
            break;
        }
        case DragTarget::Sat: {
            const float t = ClampF(static_cast<float>(mx - st.layout.sliderSat.left) / static_cast<float>(std::max(1L, st.layout.sliderSat.right - st.layout.sliderSat.left)), 0.0f, 1.0f);
            const int lo = st.SatMin(), hi = st.SatMax();
            ch.sat = ClampI(static_cast<int>(std::lround(lo + t * static_cast<float>(hi - lo))), lo, hi);
            SchedulePreview(st);
            break;
        }
        case DragTarget::Lum: {
            const float t = ClampF(static_cast<float>(mx - st.layout.sliderLum.left) / static_cast<float>(std::max(1L, st.layout.sliderLum.right - st.layout.sliderLum.left)), 0.0f, 1.0f);
            ch.lum = ClampI(static_cast<int>(std::lround(-100.0f + t * 200.0f)), -100, 100);
            SchedulePreview(st);
            break;
        }
        case DragTarget::OutL: {
            const float h = XToHue(mx, st.layout.specHandles);
            const float sd = SignedAngleDiff(h, ch.center);
            ch.falloffL = ClampF(-ch.halfCore - sd, 0.0f, 90.0f);
            SchedulePreview(st);
            break;
        }
        case DragTarget::OutR: {
            const float h = XToHue(mx, st.layout.specHandles);
            const float sd = SignedAngleDiff(h, ch.center);
            ch.falloffR = ClampF(sd - ch.halfCore, 0.0f, 90.0f);
            SchedulePreview(st);
            break;
        }
        case DragTarget::InL: {
            const float h = XToHue(mx, st.layout.specHandles);
            const float oldInR = Wrap360(ch.center + ch.halfCore);
            float span = Wrap360(oldInR - h);
            if (span > 240.0f) span = 2.0f;
            span = ClampF(span, 2.0f, 240.0f);
            ch.halfCore = span * 0.5f;
            ch.center = Wrap360(oldInR - ch.halfCore);
            SchedulePreview(st);
            break;
        }
        case DragTarget::InR: {
            const float h = XToHue(mx, st.layout.specHandles);
            const float oldInL = Wrap360(ch.center - ch.halfCore);
            float span = Wrap360(h - oldInL);
            if (span > 240.0f) span = 2.0f;
            span = ClampF(span, 2.0f, 240.0f);
            ch.halfCore = span * 0.5f;
            ch.center = Wrap360(oldInL + ch.halfCore);
            SchedulePreview(st);
            break;
        }
        case DragTarget::RangeMove: {
            const float curHue = XToHue(mx, st.layout.specHandles);
            const float delta = SignedAngleDiff(curHue, st.dragStartHue);
            ch.center = Wrap360(st.dragOrigCenter + delta);
            SchedulePreview(st);
            break;
        }
        case DragTarget::None:
            break;
    }
}

LRESULT CALLBACK DialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DialogState* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<DialogState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->hwnd = hwnd;
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_SETCURSOR: {
            if (st && st->eyedropperMode != EyedropperMode::None) {
                SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLOREDIT: {
            if (st) {
                HDC hdcEdit = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdcEdit, st->theme.text);
                SetBkColor(hdcEdit, st->theme.panel);
                return reinterpret_cast<LRESULT>(st->editBgBrush.Get());
            }
            break;
        }

        case WM_COMMAND: {
            if (st && LOWORD(wParam) == kInlineEditId && HIWORD(wParam) == EN_KILLFOCUS) {
                CloseInlineEdit(*st, true);
                return 0;
            }
            break;
        }

        case WM_GETMINMAXINFO: {
            if (st) {
                auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
                mmi->ptMinTrackSize.x = st->S(350);
                mmi->ptMinTrackSize.y = st->S(330);
            }
            return 0;
        }

        case WM_DPICHANGED: {
            if (st) {
                const UINT newDpi = HIWORD(wParam);
                if (newDpi >= 96) {
                    st->dpiScale = static_cast<float>(newDpi) / 96.0f;
                    st->RecreateFonts();
                }
                const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
                if (suggested) {
                    SetWindowPos(hwnd, nullptr,
                                 suggested->left, suggested->top,
                                 suggested->right - suggested->left,
                                 suggested->bottom - suggested->top,
                                 SWP_NOZORDER | SWP_NOACTIVATE);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_SIZE: {
            if (st) {
                CloseInlineEdit(*st, true);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_EXITSIZEMOVE: {
            if (st) SaveWindowPlacement(*st);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) PaintDialog(*st, hdc, g_hasLastPreset);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_TIMER: {
            if (!st) return 0;
            if (wParam == kPreviewTimerId) {
                KillTimer(hwnd, kPreviewTimerId);
                st->timerArmed = false;
                if (st->previewDirty && st->previewEnabled && !st->spaceHeld && st->eyedropperMode == EyedropperMode::None) {
                    st->previewDirty = false;
                    InvokePreview(*st, false);
                }
                return 0;
            }
            if (wParam == kEyedropperTimerId && st->eyedropperMode != EyedropperMode::None) {
                POINT screenPt{};
                if (GetCursorPos(&screenPt)) {
                    uint8_t sr = 0, sg = 0, sb = 0;
                    if (SampleScreenColor3x3(st->sampler, screenPt, sr, sg, sb)) {
                        const COLORREF col = RGB(sr, sg, sb);
                        if (!st->hasHoverSample || st->hoverSampleCol != col) {
                            st->hoverSampleCol = col;
                            st->hasHoverSample = true;
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                    }
                    const bool lDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
                    const bool rDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
                    if (rDown) {
                        CancelEyedropper(*st);
                        return 0;
                    }
                    if (st->eyedropperWaitRelease) {
                        if (!lDown) st->eyedropperWaitRelease = false;
                    } else if (lDown) {
                        POINT clientPt = screenPt;
                        ScreenToClient(hwnd, &clientPt);
                        RECT clientRc{};
                        GetClientRect(hwnd, &clientRc);
                        if (!PtInRectPadded(clientRc, clientPt.x, clientPt.y)) {
                            ApplySampledColorToRange(*st, sr, sg, sb);
                            CancelEyedropper(*st);
                        }
                    }
                }
                return 0;
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (!st) return 0;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            const int ticks = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
            const int step = ((GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) != 0) ? 5 : 1;
            ChannelParams& ch = st->engine->channels[st->engine->activeChannel];

            if (PtInRectPadded(st->layout.sliderHue, pt.x, pt.y, st->S(8), st->S(12)) ||
                PtInRectPadded(st->layout.valBoxHue, pt.x, pt.y)) {
                ch.hue = ClampI(ch.hue + ticks * step, st->HueMin(), st->HueMax());
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.sliderSat, pt.x, pt.y, st->S(8), st->S(12)) ||
                PtInRectPadded(st->layout.valBoxSat, pt.x, pt.y)) {
                ch.sat = ClampI(ch.sat + ticks * step, st->SatMin(), st->SatMax());
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.sliderLum, pt.x, pt.y, st->S(8), st->S(12)) ||
                PtInRectPadded(st->layout.valBoxLum, pt.x, pt.y)) {
                ch.lum = ClampI(ch.lum + ticks * step, -100, 100);
                SchedulePreview(*st);
                return 0;
            }
            return 0;
        }

        case WM_RBUTTONDOWN: {
            if (st && st->eyedropperMode != EyedropperMode::None) {
                CancelEyedropper(*st);
                return 0;
            }
            break;
        }

        case WM_LBUTTONDBLCLK: {
            if (!st) return 0;
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            ChannelParams& ch = st->engine->channels[st->engine->activeChannel];
            if (PtInRectPadded(st->layout.sliderHue, x, y, st->S(6), st->S(16))) { ch.hue = 0; SchedulePreview(*st); return 0; }
            if (PtInRectPadded(st->layout.sliderSat, x, y, st->S(6), st->S(16))) { ch.sat = ch.colorize ? 35 : 0; SchedulePreview(*st); return 0; }
            if (PtInRectPadded(st->layout.sliderLum, x, y, st->S(6), st->S(16))) { ch.lum = 0; SchedulePreview(*st); return 0; }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            if (!st) return 0;
            CloseInlineEdit(*st, true);
            SetFocus(hwnd);

            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);

            if (st->eyedropperMode != EyedropperMode::None) {
                if (PtInRectPadded(st->layout.btnPickSet, x, y)) { StartEyedropper(*st, EyedropperMode::Set); return 0; }
                if (PtInRectPadded(st->layout.btnPickAdd, x, y)) { StartEyedropper(*st, EyedropperMode::Add); return 0; }
                if (PtInRectPadded(st->layout.btnPickSub, x, y)) { StartEyedropper(*st, EyedropperMode::Sub); return 0; }

                RECT clientRc{};
                GetClientRect(hwnd, &clientRc);
                if (!PtInRectPadded(clientRc, x, y)) {
                    POINT screenPt{};
                    if (GetCursorPos(&screenPt)) {
                        uint8_t sr = 0, sg = 0, sb = 0;
                        if (SampleScreenColor3x3(st->sampler, screenPt, sr, sg, sb)) {
                            ApplySampledColorToRange(*st, sr, sg, sb);
                        }
                    }
                }
                CancelEyedropper(*st);
                return 0;
            }

            if (PtInRectPadded(st->layout.btnPickSet, x, y)) { StartEyedropper(*st, EyedropperMode::Set); return 0; }
            if (PtInRectPadded(st->layout.btnPickAdd, x, y)) { StartEyedropper(*st, EyedropperMode::Add); return 0; }
            if (PtInRectPadded(st->layout.btnPickSub, x, y)) { StartEyedropper(*st, EyedropperMode::Sub); return 0; }

            const ChannelParams& curCh = st->engine->channels[st->engine->activeChannel];
            if (PtInRectPadded(st->layout.valBoxHue, x, y)) { OpenInlineEdit(*st, NumericField::Hue, st->layout.valBoxHue, curCh.hue); return 0; }
            if (PtInRectPadded(st->layout.valBoxSat, x, y)) { OpenInlineEdit(*st, NumericField::Sat, st->layout.valBoxSat, curCh.sat); return 0; }
            if (PtInRectPadded(st->layout.valBoxLum, x, y)) { OpenInlineEdit(*st, NumericField::Lum, st->layout.valBoxLum, curCh.lum); return 0; }

            for (int i = 0; i < kChanCount; ++i) {
                if (PtInRectPadded(st->layout.tabs[i], x, y)) {
                    st->engine->activeChannel = i;
                    st->engine->RebuildLut();
                    if (st->showMask) SchedulePreview(*st);
                    else InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }

            if (PtInRectPadded(st->layout.sliderHue, x, y, st->S(8), st->S(10))) {
                st->dragTarget = DragTarget::Hue; SetCapture(hwnd); UpdateDrag(*st, x); return 0;
            }
            if (PtInRectPadded(st->layout.sliderSat, x, y, st->S(8), st->S(10))) {
                st->dragTarget = DragTarget::Sat; SetCapture(hwnd); UpdateDrag(*st, x); return 0;
            }
            if (PtInRectPadded(st->layout.sliderLum, x, y, st->S(8), st->S(10))) {
                st->dragTarget = DragTarget::Lum; SetCapture(hwnd); UpdateDrag(*st, x); return 0;
            }

            if (st->engine->activeChannel != kChanMaster &&
                PtInRectPadded(st->layout.specHandles, x, y, st->S(8), st->S(5))) {
                const ChannelParams& ch = st->engine->channels[st->engine->activeChannel];
                const int xInL = HueToX(ch.center - ch.halfCore, st->layout.specHandles);
                const int xInR = HueToX(ch.center + ch.halfCore, st->layout.specHandles);
                const int xOutL = HueToX(ch.center - ch.halfCore - ch.falloffL, st->layout.specHandles);
                const int xOutR = HueToX(ch.center + ch.halfCore + ch.falloffR, st->layout.specHandles);

                struct HitCand { DragTarget target; int dist; };
                const HitCand cands[4] = {
                    { DragTarget::InL, std::abs(x - xInL) },
                    { DragTarget::InR, std::abs(x - xInR) },
                    { DragTarget::OutL, std::abs(x - xOutL) },
                    { DragTarget::OutR, std::abs(x - xOutR) },
                };
                int best = 0;
                for (int i = 1; i < 4; ++i) {
                    if (cands[i].dist < cands[best].dist) best = i;
                }
                if (cands[best].dist <= st->S(11)) {
                    st->dragTarget = cands[best].target;
                } else {
                    st->dragTarget = DragTarget::RangeMove;
                    st->dragStartHue = XToHue(x, st->layout.specHandles);
                    st->dragOrigCenter = ch.center;
                }
                SetCapture(hwnd);
                UpdateDrag(*st, x);
                return 0;
            }

            if (PtInRectPadded(st->layout.chkPreview, x, y)) {
                st->previewEnabled = !st->previewEnabled;
                InvokePreview(*st, !st->previewEnabled);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRectPadded(st->layout.chkMask, x, y)) {
                st->showMask = !st->showMask;
                if (st->previewEnabled) InvokePreview(*st, false);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRectPadded(st->layout.chkPreserveLuma, x, y)) {
                st->engine->preserveLuma = !st->engine->preserveLuma;
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.chkColorize, x, y)) {
                ChannelParams& ch = st->engine->channels[st->engine->activeChannel];
                ch.colorize = !ch.colorize;
                if (ch.colorize) {
                    ch.hue = static_cast<int>(Wrap360((st->engine->activeChannel == kChanMaster) ? 0.0f : ch.center) + 0.5f);
                    ch.sat = ClampI(ch.sat <= 0 ? 35 : ch.sat, 0, 100);
                } else {
                    ch.hue = 0;
                    ch.sat = 0;
                }
                SchedulePreview(*st);
                return 0;
            }

            if (PtInRectPadded(st->layout.btnResetCh, x, y)) {
                st->engine->ResetChannel(st->engine->activeChannel);
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.btnResetAll, x, y)) {
                st->showMask = false;
                st->engine->ResetAll();
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.btnLast, x, y) && g_hasLastPreset) {
                *st->engine = g_lastPreset;
                SchedulePreview(*st);
                return 0;
            }
            if (PtInRectPadded(st->layout.btnCancel, x, y)) {
                st->accepted = false;
                st->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (PtInRectPadded(st->layout.btnOk, x, y)) {
                st->accepted = true;
                st->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (!st) return 0;
            const int mx = GET_X_LPARAM(lParam);
            const int my = GET_Y_LPARAM(lParam);

            if (st->eyedropperMode != EyedropperMode::None) {
                SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                POINT screenPt{};
                if (GetCursorPos(&screenPt)) {
                    uint8_t sr = 0, sg = 0, sb = 0;
                    if (SampleScreenColor3x3(st->sampler, screenPt, sr, sg, sb)) {
                        st->hoverSampleCol = RGB(sr, sg, sb);
                        st->hasHoverSample = true;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }
            if (st->dragTarget != DragTarget::None) {
                UpdateDrag(*st, mx);
                return 0;
            }

            EyedropperMode newHover = EyedropperMode::None;
            if (PtInRectPadded(st->layout.btnPickSet, mx, my)) newHover = EyedropperMode::Set;
            else if (PtInRectPadded(st->layout.btnPickAdd, mx, my)) newHover = EyedropperMode::Add;
            else if (PtInRectPadded(st->layout.btnPickSub, mx, my)) newHover = EyedropperMode::Sub;

            if (newHover != st->hoveredPicker) {
                st->hoveredPicker = newHover;
                if (newHover != EyedropperMode::None) {
                    TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
                    TrackMouseEvent(&tme);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE: {
            if (st && st->hoveredPicker != EyedropperMode::None) {
                st->hoveredPicker = EyedropperMode::None;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (st && st->dragTarget != DragTarget::None) {
                st->dragTarget = DragTarget::None;
                ReleaseCapture();
                if (st->previewEnabled && st->previewDirty && !st->spaceHeld) {
                    KillTimer(hwnd, kPreviewTimerId);
                    st->timerArmed = false;
                    st->previewDirty = false;
                    InvokePreview(*st, false);
                }
            }
            return 0;
        }

        case WM_CAPTURECHANGED: {
            if (st) {
                if (st->eyedropperMode != EyedropperMode::None && reinterpret_cast<HWND>(lParam) != hwnd) {
                    st->eyedropperMode = EyedropperMode::None;
                    st->hasHoverSample = false;
                    if (st->previewEnabled && !st->spaceHeld) {
                        InvokePreview(*st, false);
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                if (st->dragTarget != DragTarget::None) {
                    st->dragTarget = DragTarget::None;
                    if (st->previewEnabled && st->previewDirty && !st->spaceHeld) {
                        KillTimer(hwnd, kPreviewTimerId);
                        st->timerArmed = false;
                        st->previewDirty = false;
                        InvokePreview(*st, false);
                    }
                }
            }
            return 0;
        }

        case WM_KEYDOWN: {
            if (!st) return 0;
            if (wParam == VK_ESCAPE) {
                if (st->eyedropperMode != EyedropperMode::None) {
                    CancelEyedropper(*st);
                    return 0;
                }
                st->accepted = false;
                st->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (wParam == VK_SPACE && (lParam & 0x40000000) == 0 && !st->hwndEdit) {
                st->spaceHeld = true;
                InvokePreview(*st, true);
                InvalidateRect(hwnd, &st->layout.chkPreview, FALSE);
                return 0;
            }
            if (wParam == VK_RETURN && !st->hwndEdit) {
                st->accepted = true;
                st->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }

        case WM_KEYUP: {
            if (st && wParam == VK_SPACE && st->spaceHeld) {
                st->spaceHeld = false;
                InvokePreview(*st, !st->previewEnabled);
                InvalidateRect(hwnd, &st->layout.chkPreview, FALSE);
                return 0;
            }
            return 0;
        }

        case WM_CLOSE: {
            if (st) {
                CancelEyedropper(*st);
                st->accepted = false;
                st->closed = true;
            }
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY: {
            if (st) {
                CloseInlineEdit(*st, false);
                SaveWindowPlacement(*st);
            }
            KillTimer(hwnd, kPreviewTimerId);
            KillTimer(hwnd, kEyedropperTimerId);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

DialogResult RunSelectiveHslDialog(const DialogConfig& config, ColorEngine& engine) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = DialogWndProc;
    wc.hInstance = config.hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;
    RegisterClassExW(&wc);

    HWND hOwner = GetActiveWindow();
    if (!hOwner) hOwner = GetForegroundWindow();

    DialogState st{};
    st.cfg = config;
    st.hOwner = hOwner;
    st.engine = &engine;
    st.strings = &GetStrings(DetectAppLanguage());
    st.theme = DetectCspTheme(hOwner);
    st.dpiScale = DetectWindowDpiScale(hOwner);
    st.RecreateFonts();
    st.engine->RebuildLut();

    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    constexpr DWORD kExStyle = WS_EX_TOPMOST;

    int winW = g_placement.w;
    int winH = g_placement.h;
    if (winW <= 0 || winH <= 0) {
        RECT wr = { 0, 0, st.S(450), st.S(380) };
        AdjustWindowRectEx(&wr, kStyle, FALSE, kExStyle);
        winW = wr.right - wr.left;
        winH = wr.bottom - wr.top;
    }

    int posX = g_placement.x;
    int posY = g_placement.y;
    if (posX == CW_USEDEFAULT && hOwner) {
        RECT pr{};
        if (GetWindowRect(hOwner, &pr)) {
            posX = pr.left + ((pr.right - pr.left) - winW) / 2;
            posY = pr.top + ((pr.bottom - pr.top) - winH) / 2;
        }
    }

    HWND hwnd = CreateWindowExW(
        kExStyle,
        kWindowClassName,
        st.strings->windowTitle,
        kStyle,
        posX, posY, winW, winH,
        hOwner,
        nullptr,
        config.hInstance,
        &st
    );

    if (hwnd) {
        ApplyWindowTitleBarTheme(hwnd, st.theme.isDark);
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        UpdateWindow(hwnd);

        MSG msg{};
        while (!st.closed && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (st.accepted && engine.HasAnyEdits()) {
        g_lastPreset = engine;
        g_hasLastPreset = true;
    }

    return DialogResult{ st.accepted, st.canvasModified };
}

} // namespace shsl
