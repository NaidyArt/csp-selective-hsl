#include "../src/ColorMath.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
        ++g_failures;
    }
}

#define EXPECT_TRUE(expr) Check((expr), #expr, __LINE__)

void TestWrapAndAngles() {
    EXPECT_TRUE(std::fabs(shsl::Wrap360(0.0f) - 0.0f) < 1e-5f);
    EXPECT_TRUE(std::fabs(shsl::Wrap360(360.0f) - 0.0f) < 1e-5f);
    EXPECT_TRUE(std::fabs(shsl::Wrap360(-15.0f) - 345.0f) < 1e-5f);
    EXPECT_TRUE(std::fabs(shsl::Wrap360(725.0f) - 5.0f) < 1e-4f);
    EXPECT_TRUE(std::fabs(shsl::Wrap360(-725.0f) - 355.0f) < 1e-4f);

    EXPECT_TRUE(std::fabs(shsl::SignedAngleDiff(5.0f, 355.0f) - 10.0f) < 1e-4f);
    EXPECT_TRUE(std::fabs(shsl::SignedAngleDiff(355.0f, 5.0f) + 10.0f) < 1e-4f);
}

void TestRgbHslEquivalenceAndRoundTrip() {
    // Verify fast integer-assisted RGB8toHSLChromatic matches reference float RGBtoHSL across RGB grid
    for (int r = 0; r <= 255; r += 15) {
        for (int g = 0; g <= 255; g += 15) {
            for (int b = 0; b <= 255; b += 15) {
                float hRef = 0.0f, sRef = 0.0f, lRef = 0.0f;
                shsl::RGBtoHSL(r / 255.0f, g / 255.0f, b / 255.0f, hRef, sRef, lRef);

                const int maxC = std::max(r, std::max(g, b));
                const int minC = std::min(r, std::min(g, b));
                if (maxC != minC) {
                    float hFast = 0.0f, sFast = 0.0f, lFast = 0.0f;
                    shsl::RGB8toHSLChromatic(r, g, b, maxC, minC, hFast, sFast, lFast);
                    EXPECT_TRUE(std::fabs(shsl::SignedAngleDiff(hFast, hRef)) < 1e-3f);
                    EXPECT_TRUE(std::fabs(sFast - sRef) < 1e-5f);
                    EXPECT_TRUE(std::fabs(lFast - lRef) < 1e-5f);
                }

                // Verify HSL -> RGB round-trip within +/- 1 LSB
                float rr = 0.0f, gg = 0.0f, bb = 0.0f;
                shsl::HSLtoRGB(hRef, sRef, lRef, rr, gg, bb);
                EXPECT_TRUE(std::abs(static_cast<int>(shsl::FloatToByte(rr)) - r) <= 1);
                EXPECT_TRUE(std::abs(static_cast<int>(shsl::FloatToByte(gg)) - g) <= 1);
                EXPECT_TRUE(std::abs(static_cast<int>(shsl::FloatToByte(bb)) - b) <= 1);
            }
        }
    }
}

void TestZeroDeltaAndSelectiveIsolation() {
    shsl::ColorEngine eng;
    EXPECT_TRUE(eng.activeChannel == shsl::kChanMaster);
    EXPECT_TRUE(!eng.HasAnyEdits());

    // Identity when no edits exist
    uint8_t dr = 0, dg = 0, db = 0;
    EXPECT_TRUE(!eng.TransformPixel(210, 45, 90, dr, dg, db, 1.0f, false));
    EXPECT_TRUE(dr == 210 && dg == 45 && db == 90);

    // Edit Reds only (+60 deg -> shifts pure red to yellow); pure blue and gray must remain untouched
    eng.channels[shsl::kChanReds].hue = 60;
    eng.RebuildLut();

    EXPECT_TRUE(eng.TransformPixel(240, 20, 20, dr, dg, db, 1.0f, false));
    EXPECT_TRUE(dr > 200 && dg > 200 && db < 40); // Shifted to yellow

    // Crimson at 355 deg (wrapping across 0/360) must also get 100% Reds core weight
    EXPECT_TRUE(eng.TransformPixel(240, 20, 38, dr, dg, db, 1.0f, false));
    EXPECT_TRUE(dg > 180);

    // Pure blue (240 deg) must fast-exit untouched (modified == false)
    EXPECT_TRUE(!eng.TransformPixel(25, 40, 230, dr, dg, db, 1.0f, false));
    EXPECT_TRUE(dr == 25 && dg == 40 && db == 230);

    // Neutral gray must fast-exit untouched via integer path
    EXPECT_TRUE(!eng.TransformPixel(128, 128, 128, dr, dg, db, 1.0f, false));
    EXPECT_TRUE(dr == 128 && dg == 128 && db == 128);
}

void TestEyedropperRangeExpandAndShrink() {
    shsl::ChannelParams ch{};
    shsl::ResetChannelToDefault(ch, shsl::kChanBlues); // center=240, halfCore=15, falloff=30

    // Sample cyan-blue at 200 deg: initially outside core
    EXPECT_TRUE(shsl::ComputeChannelWeight(200.0f, ch) < 1.0f);
    shsl::ExpandChannelRangeToHue(ch, 200.0f);
    EXPECT_TRUE(std::fabs(shsl::ComputeChannelWeight(200.0f, ch) - 1.0f) < 1e-4f);
    EXPECT_TRUE(std::fabs(shsl::ComputeChannelWeight(255.0f, ch) - 1.0f) < 1e-4f);

    // Shrink away from 205 deg: weight at 205 deg must drop to 0
    shsl::ShrinkChannelRangeFromHue(ch, 205.0f);
    EXPECT_TRUE(shsl::ComputeChannelWeight(205.0f, ch) <= 1e-4f);
}

void TestPreserveLumaInvariance() {
    shsl::ColorEngine eng;
    eng.preserveLuma = true;
    eng.channels[shsl::kChanMaster].hue = 180; // Shift yellow (high luma) -> blue (low intrinsic luma)
    eng.RebuildLut();

    const uint8_t sr = 230, sg = 220, sb = 40;
    uint8_t dr = 0, dg = 0, db = 0;
    EXPECT_TRUE(eng.TransformPixel(sr, sg, sb, dr, dg, db, 1.0f, false));

    const float origY = shsl::Rec709LinearLuma(sr / 255.0f, sg / 255.0f, sb / 255.0f);
    const float newY  = shsl::Rec709LinearLuma(dr / 255.0f, dg / 255.0f, db / 255.0f);
    EXPECT_TRUE(std::fabs(origY - newY) < 0.025f);
}

void TestCmykPreservingK() {
    const uint8_t c0 = 180, m0 = 90, y0 = 20, k0 = 60;
    uint8_t r0 = 0, g0 = 0, b0 = 0;
    shsl::CmykToRgb8(c0, m0, y0, k0, r0, g0, b0);

    // Feeding identical RGB back must recover K and close CMY
    uint8_t c1 = 0, m1 = 0, y1 = 0, k1 = 0;
    shsl::RgbToCmykPreservingK(r0, g0, b0, r0, g0, b0, k0, c1, m1, y1, k1);
    EXPECT_TRUE(std::abs(static_cast<int>(k1) - static_cast<int>(k0)) <= 1);

    uint8_t r1 = 0, g1 = 0, b1 = 0;
    shsl::CmykToRgb8(c1, m1, y1, k1, r1, g1, b1);
    EXPECT_TRUE(std::abs(static_cast<int>(r1) - static_cast<int>(r0)) <= 2);
    EXPECT_TRUE(std::abs(static_cast<int>(g1) - static_cast<int>(g0)) <= 2);
    EXPECT_TRUE(std::abs(static_cast<int>(b1) - static_cast<int>(b0)) <= 2);
}

void RunThroughputBenchmark() {
    // Simulate a 22-megapixel mixed illustration (50% lineart/paper grays, 35% non-target hues, 15% target blues)
    constexpr size_t kPixels = 22'000'000;
    std::vector<uint8_t> src(kPixels * 3u);
    for (size_t i = 0; i < kPixels; ++i) {
        const size_t mod = i % 20;
        if (mod < 10) {
            const auto v = static_cast<uint8_t>((i * 13) & 0xFF);
            src[i * 3 + 0] = v; src[i * 3 + 1] = v; src[i * 3 + 2] = v;
        } else if (mod < 17) {
            src[i * 3 + 0] = 220; src[i * 3 + 1] = 140; src[i * 3 + 2] = 95; // Warm skin tone
        } else {
            src[i * 3 + 0] = 45;  src[i * 3 + 1] = 95;  src[i * 3 + 2] = 225; // Blue clothing/eyes
        }
    }

    shsl::ColorEngine eng;
    eng.channels[shsl::kChanBlues].hue = -35;
    eng.channels[shsl::kChanBlues].sat = 20;
    eng.RebuildLut();

    uint8_t dr = 0, dg = 0, db = 0;
    size_t changedCount = 0;

    const auto t0 = std::chrono::steady_clock::now();
    const uint8_t* p = src.data();
    for (size_t i = 0; i < kPixels; ++i) {
        if (eng.TransformPixel(p[0], p[1], p[2], dr, dg, db, 1.0f, false)) {
            ++changedCount;
        }
        p += 3;
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double mpixPerSec = (static_cast<double>(kPixels) / 1e6) / (ms / 1000.0);

    EXPECT_TRUE(changedCount == (kPixels / 20) * 3);
    std::printf("[BENCH] Single-core selective 22 MP pass: %.2f ms (%.0f MP/s), modified=%zu\n",
                ms, mpixPerSec, changedCount);
}

} // namespace

int main() {
    TestWrapAndAngles();
    TestRgbHslEquivalenceAndRoundTrip();
    TestZeroDeltaAndSelectiveIsolation();
    TestEyedropperRangeExpandAndShrink();
    TestPreserveLumaInvariance();
    TestCmykPreservingK();
    RunThroughputBenchmark();

    if (g_failures == 0) {
        std::printf("[OK] All ColorMath unit tests passed.\n");
        return 0;
    }
    std::fprintf(stderr, "[FAILED] %d assertion(s) failed.\n", g_failures);
    return 1;
}
