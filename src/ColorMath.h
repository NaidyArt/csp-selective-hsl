#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace shsl {

constexpr int kLutSize = 3600; // 0.1 deg steps

enum ChannelId : int {
    kChanMaster = 0,
    kChanReds = 1,
    kChanYellows = 2,
    kChanGreens = 3,
    kChanCyans = 4,
    kChanBlues = 5,
    kChanMagentas = 6,
    kChanCount = 7
};

struct ChannelParams {
    int hue = 0;
    int sat = 0;
    int lum = 0;
    bool colorize = false;
    float center = 0.0f;
    float halfCore = 15.0f;
    float falloffL = 30.0f;
    float falloffR = 30.0f;

    bool HasEdits() const {
        return colorize || hue != 0 || sat != 0 || lum != 0;
    }
};

inline constexpr float ClampF(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline constexpr int ClampI(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float Wrap360(float deg) {
    if (deg >= 0.0f && deg < 360.0f) return deg;
    if (deg >= 360.0f && deg < 720.0f) return deg - 360.0f;
    if (deg < 0.0f && deg >= -360.0f) {
        const float w = deg + 360.0f;
        return (w >= 360.0f) ? 0.0f : w;
    }
    float r = std::fmod(deg, 360.0f);
    if (r < 0.0f) r += 360.0f;
    return (r >= 360.0f) ? 0.0f : r;
}

// Shortest signed angle difference (angle - ref) in (-180, +180].
inline float SignedAngleDiff(float angle, float ref) {
    float d = Wrap360(angle - ref);
    if (d > 180.0f) d -= 360.0f;
    return d;
}

inline uint8_t FloatToByte(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    return static_cast<uint8_t>(v * 255.0f + 0.5f);
}

inline void ResetChannelToDefault(ChannelParams& ch, int channelId) {
    ch.hue = 0;
    ch.sat = 0;
    ch.lum = 0;
    ch.colorize = false;
    ch.halfCore = 15.0f;
    ch.falloffL = 30.0f;
    ch.falloffR = 30.0f;
    switch (channelId) {
        case kChanReds:     ch.center = 0.0f; break;
        case kChanYellows:  ch.center = 60.0f; break;
        case kChanGreens:   ch.center = 120.0f; break;
        case kChanCyans:    ch.center = 180.0f; break;
        case kChanBlues:    ch.center = 240.0f; break;
        case kChanMagentas: ch.center = 300.0f; break;
        default:            ch.center = 0.0f; break;
    }
}

inline void RGBtoHSL(float r, float g, float b, float& outH, float& outS, float& outL) {
    const float maxC = std::max(r, std::max(g, b));
    const float minC = std::min(r, std::min(g, b));
    const float delta = maxC - minC;
    outL = 0.5f * (maxC + minC);

    if (delta <= 1e-6f) {
        outH = 0.0f;
        outS = 0.0f;
        return;
    }

    const float denom = 1.0f - std::fabs(2.0f * outL - 1.0f);
    outS = (denom > 1e-6f) ? ClampF(delta / denom, 0.0f, 1.0f) : 0.0f;

    const float invDelta = 60.0f / delta;
    float h = 0.0f;
    if (maxC == r) {
        h = (g - b) * invDelta;
        if (h < 0.0f) h += 360.0f;
    } else if (maxC == g) {
        h = (b - r) * invDelta + 120.0f;
    } else {
        h = (r - g) * invDelta + 240.0f;
    }
    outH = (h >= 360.0f) ? 0.0f : h;
}

// Requires maxC > minC.
inline void RGB8toHSLChromatic(
    int sr, int sg, int sb,
    int maxC, int minC,
    float& outH, float& outS, float& outL
) {
    const int deltaI = maxC - minC;
    const int sumI = maxC + minC;
    outL = static_cast<float>(sumI) * (0.5f / 255.0f);

    const int denomI = 255 - std::abs(sumI - 255);
    outS = (denomI > 0) ? ClampF(static_cast<float>(deltaI) / static_cast<float>(denomI), 0.0f, 1.0f) : 0.0f;

    const float scale = 60.0f / static_cast<float>(deltaI);
    float h = 0.0f;
    if (maxC == sr) {
        h = static_cast<float>(sg - sb) * scale;
        if (h < 0.0f) h += 360.0f;
    } else if (maxC == sg) {
        h = static_cast<float>(sb - sr) * scale + 120.0f;
    } else {
        h = static_cast<float>(sr - sg) * scale + 240.0f;
    }
    outH = (h >= 360.0f) ? 0.0f : h;
}

inline float Hue2RGB(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f) return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

inline void HSLtoRGB(float h, float s, float l, float& outR, float& outG, float& outB) {
    if (s <= 1e-6f) {
        outR = outG = outB = l;
        return;
    }
    const float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
    const float p = 2.0f * l - q;
    const float hk = Wrap360(h) * (1.0f / 360.0f);
    outR = Hue2RGB(p, q, hk + (1.0f / 3.0f));
    outG = Hue2RGB(p, q, hk);
    outB = Hue2RGB(p, q, hk - (1.0f / 3.0f));
}

inline float SrgbToLinear(float c) {
    c = ClampF(c, 0.0f, 1.0f);
    return (c <= 0.04045f) ? (c * (1.0f / 12.92f)) : std::pow((c + 0.055f) * (1.0f / 1.055f), 2.4f);
}

inline const float* GetSrgbToLinearTable() {
    struct Table {
        float data[256]{};
        Table() {
            for (int i = 0; i < 256; ++i) {
                data[i] = SrgbToLinear(static_cast<float>(i) * (1.0f / 255.0f));
            }
        }
    };
    static const Table kTable{};
    return kTable.data;
}

inline float Rec709LinearLuma(float r, float g, float b) {
    return 0.2126f * SrgbToLinear(r) + 0.7152f * SrgbToLinear(g) + 0.0722f * SrgbToLinear(b);
}

// Solves for HSL lightness L so HSLtoRGB(h, s, L) matches targetLinearY without channel clipping.
inline void HSLtoRGBPreservingLuma(float h, float s, float targetLinearY, float& outR, float& outG, float& outB) {
    if (targetLinearY <= 1e-5f) {
        outR = outG = outB = 0.0f;
        return;
    }
    if (targetLinearY >= 0.9999f) {
        outR = outG = outB = 1.0f;
        return;
    }

    float lo = 0.0f;
    float hi = 1.0f;
    float r = 0.0f, g = 0.0f, b = 0.0f;
    for (int iter = 0; iter < 7; ++iter) {
        const float mid = 0.5f * (lo + hi);
        HSLtoRGB(h, s, mid, r, g, b);
        const float y = Rec709LinearLuma(r, g, b);
        if (y < targetLinearY) lo = mid;
        else hi = mid;
    }
    outR = r;
    outG = g;
    outB = b;
}

inline void CmykToRgb8(uint8_t c, uint8_t m, uint8_t y, uint8_t k, uint8_t& r, uint8_t& g, uint8_t& b) {
    const int invK = 255 - k;
    r = static_cast<uint8_t>(((255 - c) * invK + 127) / 255);
    g = static_cast<uint8_t>(((255 - m) * invK + 127) / 255);
    b = static_cast<uint8_t>(((255 - y) * invK + 127) / 255);
}

// Converts RGB back to device-CMYK preserving the original pixel's GCR black ratio.
inline void RgbToCmykPreservingK(
    uint8_t dr, uint8_t dg, uint8_t db,
    uint8_t origR, uint8_t origG, uint8_t origB, uint8_t origK,
    uint8_t& outC, uint8_t& outM, uint8_t& outY, uint8_t& outK
) {
    const int maxOrig = std::max(static_cast<int>(origR), std::max(static_cast<int>(origG), static_cast<int>(origB)));
    const int kMaxOrig = 255 - maxOrig;
    const float gcr = (kMaxOrig > 0)
        ? ClampF(static_cast<float>(origK) / static_cast<float>(kMaxOrig), 0.0f, 1.0f)
        : 0.35f;

    const int maxNew = std::max(static_cast<int>(dr), std::max(static_cast<int>(dg), static_cast<int>(db)));
    const int kMaxNew = 255 - maxNew;
    const int newK = ClampI(static_cast<int>(static_cast<float>(kMaxNew) * gcr + 0.5f), 0, 255);
    if (newK >= 255) {
        outC = 0; outM = 0; outY = 0; outK = 255;
        return;
    }

    const int invK = 255 - newK;
    outC = static_cast<uint8_t>(ClampI(255 - (static_cast<int>(dr) * 255 + invK / 2) / invK, 0, 255));
    outM = static_cast<uint8_t>(ClampI(255 - (static_cast<int>(dg) * 255 + invK / 2) / invK, 0, 255));
    outY = static_cast<uint8_t>(ClampI(255 - (static_cast<int>(db) * 255 + invK / 2) / invK, 0, 255));
    outK = static_cast<uint8_t>(newK);
}

inline uint32_t PackBGRA(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint32_t>(b) |
           (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(r) << 16) |
           0xFF000000u;
}

inline uint32_t HSLtoBGRA(float h, float s, float l) {
    float r, g, b;
    HSLtoRGB(h, s, l, r, g, b);
    return PackBGRA(FloatToByte(r), FloatToByte(g), FloatToByte(b));
}

inline float ComputeChannelWeight(float hueDeg, const ChannelParams& ch) {
    const float sd = SignedAngleDiff(hueDeg, ch.center);
    if (sd >= -ch.halfCore && sd <= ch.halfCore) {
        return 1.0f;
    }
    if (sd < -ch.halfCore) {
        const float dist = -ch.halfCore - sd;
        return (ch.falloffL > 0.001f && dist < ch.falloffL) ? (1.0f - dist / ch.falloffL) : 0.0f;
    }
    const float dist = sd - ch.halfCore;
    return (ch.falloffR > 0.001f && dist < ch.falloffR) ? (1.0f - dist / ch.falloffR) : 0.0f;
}

inline void ExpandChannelRangeToHue(ChannelParams& ch, float sampleHue) {
    const float sd = SignedAngleDiff(sampleHue, ch.center);
    if (std::fabs(sd) <= ch.halfCore) return;

    float inL = Wrap360(ch.center - ch.halfCore);
    float inR = Wrap360(ch.center + ch.halfCore);
    if (sd < 0.0f) {
        inL = sampleHue;
    } else {
        inR = sampleHue;
    }
    const float span = ClampF(Wrap360(inR - inL), 2.0f, 300.0f);
    ch.halfCore = span * 0.5f;
    ch.center = Wrap360(inL + ch.halfCore);
}

inline void ShrinkChannelRangeFromHue(ChannelParams& ch, float sampleHue) {
    const float sd = SignedAngleDiff(sampleHue, ch.center);
    if (sd < 0.0f) {
        const float dist = -sd;
        if (dist >= ch.halfCore + ch.falloffL) return;
        if (dist > ch.halfCore) {
            ch.falloffL = std::max(0.0f, dist - ch.halfCore - 1.0f);
        } else {
            const float oldInR = Wrap360(ch.center + ch.halfCore);
            const float newInL = Wrap360(sampleHue + std::min(ch.falloffL, 8.0f) + 1.0f);
            float span = Wrap360(oldInR - newInL);
            if (span > 240.0f) span = 2.0f;
            span = ClampF(span, 2.0f, 240.0f);
            ch.halfCore = span * 0.5f;
            ch.center = Wrap360(oldInR - ch.halfCore);
            ch.falloffL = std::min(ch.falloffL, std::max(0.0f, -SignedAngleDiff(sampleHue, ch.center) - ch.halfCore));
        }
    } else {
        const float dist = sd;
        if (dist >= ch.halfCore + ch.falloffR) return;
        if (dist > ch.halfCore) {
            ch.falloffR = std::max(0.0f, dist - ch.halfCore - 1.0f);
        } else {
            const float oldInL = Wrap360(ch.center - ch.halfCore);
            const float newInR = Wrap360(sampleHue - std::min(ch.falloffR, 8.0f) - 1.0f);
            float span = Wrap360(newInR - oldInL);
            if (span > 240.0f) span = 2.0f;
            span = ClampF(span, 2.0f, 240.0f);
            ch.halfCore = span * 0.5f;
            ch.center = Wrap360(oldInL + ch.halfCore);
            ch.falloffR = std::min(ch.falloffR, std::max(0.0f, SignedAngleDiff(sampleHue, ch.center) - ch.halfCore));
        }
    }
}

inline int FindNearestColorChannel(float hueDeg) {
    const float centers[6] = { 0.0f, 60.0f, 120.0f, 180.0f, 240.0f, 300.0f };
    int best = kChanReds;
    float bestDist = 999.0f;
    for (int i = 0; i < 6; ++i) {
        const float d = std::fabs(SignedAngleDiff(hueDeg, centers[i]));
        if (d < bestDist) {
            bestDist = d;
            best = kChanReds + i;
        }
    }
    return best;
}

struct HueLutEntry {
    float colorHueShift = 0.0f;
    float colorSatShift = 0.0f;
    float colorLumShift = 0.0f;
    float colorizeWeight = 0.0f;
    float colorizeHue = 0.0f;
    float colorizeSat = 0.0f;
    float activeWeight = 0.0f;
    bool hasColorEffect = false;
};

class ColorEngine {
public:
    ChannelParams channels[kChanCount];
    int activeChannel = kChanMaster;
    bool preserveLuma = false;

    ColorEngine() {
        ResetAll();
    }

    void ResetAll() {
        preserveLuma = false;
        for (int i = 0; i < kChanCount; ++i) {
            ResetChannelToDefault(channels[i], i);
        }
        RebuildLut();
    }

    void ResetChannel(int idx) {
        if (idx >= 0 && idx < kChanCount) {
            ResetChannelToDefault(channels[idx], idx);
            RebuildLut();
        }
    }

    bool HasMasterEdits() const { return hasMasterEdits_; }
    bool HasColorEdits() const { return hasColorEdits_; }
    bool HasAnyEdits() const { return hasMasterEdits_ || hasColorEdits_; }

    void RebuildLut() {
        (void)GetSrgbToLinearTable();

        hasMasterEdits_ = channels[kChanMaster].HasEdits();
        hasColorEdits_ = false;
        for (int c = kChanReds; c < kChanCount; ++c) {
            if (channels[c].HasEdits()) {
                hasColorEdits_ = true;
                break;
            }
        }

        masterColorize_ = channels[kChanMaster].colorize;
        masterHue_ = static_cast<float>(channels[kChanMaster].hue);
        masterSat_ = static_cast<float>(channels[kChanMaster].sat) * 0.01f;
        masterLum_ = static_cast<float>(channels[kChanMaster].lum) * 0.01f;

        for (int i = 0; i < kLutSize; ++i) {
            const float deg = static_cast<float>(i) * (360.0f / static_cast<float>(kLutSize));
            float cH = 0.0f, cS = 0.0f, cL = 0.0f;
            float czW = 0.0f, czH = 0.0f, czS = 0.0f;

            if (hasColorEdits_) {
                for (int c = kChanReds; c < kChanCount; ++c) {
                    const ChannelParams& ch = channels[c];
                    if (!ch.HasEdits()) continue;
                    const float w = ComputeChannelWeight(deg, ch);
                    if (w <= 1e-6f) continue;

                    cL += (static_cast<float>(ch.lum) * 0.01f) * w;
                    if (ch.colorize) {
                        if (w > czW) {
                            czW = w;
                            czH = Wrap360(static_cast<float>(ch.hue));
                            czS = ClampF(static_cast<float>(ch.sat) * 0.01f, 0.0f, 1.0f);
                        }
                    } else {
                        cH += static_cast<float>(ch.hue) * w;
                        cS += (static_cast<float>(ch.sat) * 0.01f) * w;
                    }
                }
            }

            lut_[i].colorHueShift = cH;
            lut_[i].colorSatShift = cS;
            lut_[i].colorLumShift = cL;
            lut_[i].colorizeWeight = czW;
            lut_[i].colorizeHue = czH;
            lut_[i].colorizeSat = czS;
            lut_[i].activeWeight = (activeChannel == kChanMaster)
                ? 1.0f
                : ComputeChannelWeight(deg, channels[activeChannel]);
            lut_[i].hasColorEffect = (czW > 1e-5f) ||
                                     (std::fabs(cH) > 1e-4f) ||
                                     (std::fabs(cS) > 1e-5f) ||
                                     (std::fabs(cL) > 1e-5f);
        }
    }

    bool TransformPixel(
        uint8_t sr, uint8_t sg, uint8_t sb,
        uint8_t& dr, uint8_t& dg, uint8_t& db,
        float selectionMask,
        bool renderMask
    ) const {
        const int rI = static_cast<int>(sr);
        const int gI = static_cast<int>(sg);
        const int bI = static_cast<int>(sb);
        const int maxC = std::max(rI, std::max(gI, bI));
        const int minC = std::min(rI, std::min(gI, bI));

        if (maxC == minC) {
            if (renderMask) {
                const uint8_t m = (activeChannel == kChanMaster) ? FloatToByte(selectionMask) : 0;
                dr = dg = db = m;
                return true;
            }
            if (!hasMasterEdits_) {
                dr = sr; dg = sg; db = sb;
                return false;
            }
        }

        float h = 0.0f, s = 0.0f, l = 0.0f;
        if (maxC != minC) {
            RGB8toHSLChromatic(rI, gI, bI, maxC, minC, h, s, l);
        } else {
            l = static_cast<float>(maxC) * (1.0f / 255.0f);
        }

        int idx = static_cast<int>(h * (static_cast<float>(kLutSize) / 360.0f));
        if (idx < 0) idx = 0;
        if (idx >= kLutSize) idx = kLutSize - 1;

        const HueLutEntry& e = lut_[idx];

        if (!renderMask && !hasMasterEdits_ && !e.hasColorEffect) {
            dr = sr; dg = sg; db = sb;
            return false;
        }

        float satGate = 1.0f;
        if (s <= 1e-5f) satGate = 0.0f;
        else if (s < 0.04f) satGate = s * (1.0f / 0.04f);

        if (renderMask) {
            float mw = e.activeWeight;
            if (activeChannel != kChanMaster) {
                mw *= satGate;
            }
            const uint8_t m = FloatToByte(mw * selectionMask);
            dr = dg = db = m;
            return true;
        }

        if (!hasMasterEdits_ && satGate <= 0.0f) {
            dr = sr; dg = sg; db = sb;
            return false;
        }

        float newH = h;
        float newS = s;
        float lShift = masterLum_;

        if (masterColorize_) {
            const float targetH = Wrap360(masterHue_);
            const float targetS = ClampF(masterSat_, 0.0f, 1.0f);
            const float k = selectionMask;
            newH = Wrap360(h + SignedAngleDiff(targetH, h) * k);
            newS = s + (targetS - s) * k;
        } else {
            float hShift = masterHue_;
            float sShift = masterSat_;

            if (e.hasColorEffect && satGate > 0.0f) {
                hShift += e.colorHueShift * satGate;
                sShift = ClampF(sShift + e.colorSatShift * satGate, -1.0f, 1.0f);
                lShift = ClampF(lShift + e.colorLumShift * satGate, -1.0f, 1.0f);
            }

            hShift *= selectionMask;
            sShift *= selectionMask;

            if (e.colorizeWeight <= 1e-5f &&
                std::fabs(hShift) <= 1e-4f &&
                std::fabs(sShift) <= 1e-5f &&
                std::fabs(lShift * selectionMask) <= 1e-5f) {
                dr = sr; dg = sg; db = sb;
                return false;
            }

            newH = Wrap360(h + hShift);
            if (sShift > 0.0f) newS = s + (1.0f - s) * sShift;
            else if (sShift < 0.0f) newS = s * (1.0f + sShift);
            newS = ClampF(newS, 0.0f, 1.0f);
        }

        if (!masterColorize_ && satGate > 0.0f && e.colorizeWeight > 1e-5f) {
            const float cw = e.colorizeWeight * satGate * selectionMask;
            newH = Wrap360(newH + SignedAngleDiff(e.colorizeHue, newH) * cw);
            newS = ClampF(newS + (e.colorizeSat - newS) * cw, 0.0f, 1.0f);
        }

        if (masterColorize_ && e.hasColorEffect && satGate > 0.0f) {
            lShift = ClampF(lShift + e.colorLumShift * satGate, -1.0f, 1.0f);
        }
        lShift *= selectionMask;

        float outR = 0.0f, outG = 0.0f, outB = 0.0f;
        if (preserveLuma) {
            const float* lin = GetSrgbToLinearTable();
            const float origY = 0.2126f * lin[sr] + 0.7152f * lin[sg] + 0.0722f * lin[sb];
            HSLtoRGBPreservingLuma(newH, newS, origY, outR, outG, outB);
        } else {
            HSLtoRGB(newH, newS, l, outR, outG, outB);
        }

        if (lShift > 0.0f) {
            outR = outR + (1.0f - outR) * lShift;
            outG = outG + (1.0f - outG) * lShift;
            outB = outB + (1.0f - outB) * lShift;
        } else if (lShift < 0.0f) {
            const float k = 1.0f + lShift;
            outR *= k; outG *= k; outB *= k;
        }

        dr = FloatToByte(outR);
        dg = FloatToByte(outG);
        db = FloatToByte(outB);
        return (dr != sr || dg != sg || db != sb);
    }

private:
    HueLutEntry lut_[kLutSize]{};
    bool masterColorize_ = false;
    float masterHue_ = 0.0f;
    float masterSat_ = 0.0f;
    float masterLum_ = 0.0f;
    bool hasMasterEdits_ = false;
    bool hasColorEdits_ = false;
};

} // namespace shsl
