#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "TriglavPlugInSDK/TriglavPlugInSDK.h"

#include "ColorMath.h"
#include "DialogUI.h"
#include "Localization.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <vector>

namespace {

constexpr const char* kModuleIDString = "7E4C9A12-3B8F-4D65-91A2-C5E0F84B2D19";
constexpr size_t kTileBatchSize = 32;
HINSTANCE g_hInstance = nullptr;

TriglavPlugInStringObject CreateUniString(TriglavPlugInStringService* svc, const wchar_t* text) {
    TriglavPlugInStringObject obj = nullptr;
    if (svc && text) {
        const auto len = static_cast<TriglavPlugInInt>(std::wcslen(text));
        svc->createWithUnicodeStringProc(&obj, reinterpret_cast<const TriglavPlugInUniChar*>(text), len);
    }
    return obj;
}

struct CachedBlock {
    TriglavPlugInRect rect{};
    std::vector<uint8_t> srcPixels;
    std::vector<uint8_t> effMask;
    bool allFullMask = false;
    bool dstDirty = false;
};

struct BatchWorkContext {
    const CachedBlock* blocks = nullptr;
    std::vector<uint8_t>* scratch = nullptr;
    uint8_t* modified = nullptr;
    const shsl::ColorEngine* engine = nullptr;
    size_t batchStart = 0;
    size_t batchCount = 0;
    bool isCmyk = false;
    bool showMask = false;
    std::atomic<size_t> nextSlot{ 0 };
};

void ComputeTileSlot(const BatchWorkContext& ctx, size_t slot) {
    const CachedBlock& blk = ctx.blocks[ctx.batchStart + slot];
    const int w = blk.rect.right - blk.rect.left;
    const int h = blk.rect.bottom - blk.rect.top;
    const size_t pixelCount = static_cast<size_t>(w) * static_cast<size_t>(h);

    const uint8_t* pSrc = blk.srcPixels.data();
    const uint8_t* pMask = blk.allFullMask ? nullptr : blk.effMask.data();
    uint8_t* pOut = ctx.scratch[slot].data();
    const shsl::ColorEngine& eng = *ctx.engine;
    const bool showMask = ctx.showMask;

    bool anyChanged = false;

    if (!ctx.isCmyk) {
        if (blk.allFullMask) {
            for (size_t i = 0; i < pixelCount; ++i) {
                anyChanged |= eng.TransformPixel(pSrc[0], pSrc[1], pSrc[2], pOut[0], pOut[1], pOut[2], 1.0f, showMask);
                pSrc += 3;
                pOut += 3;
            }
        } else {
            for (size_t i = 0; i < pixelCount; ++i) {
                const uint8_t m = pMask[i];
                if (m == 255) {
                    anyChanged |= eng.TransformPixel(pSrc[0], pSrc[1], pSrc[2], pOut[0], pOut[1], pOut[2], 1.0f, showMask);
                } else if (m > 0) {
                    anyChanged |= eng.TransformPixel(
                        pSrc[0], pSrc[1], pSrc[2],
                        pOut[0], pOut[1], pOut[2],
                        static_cast<float>(m) * (1.0f / 255.0f), showMask
                    );
                }
                pSrc += 3;
                pOut += 3;
            }
        }
    } else {
        for (size_t i = 0; i < pixelCount; ++i) {
            const uint8_t m = pMask ? pMask[i] : 255;
            if (m > 0) {
                const uint8_t c = pSrc[0];
                const uint8_t mg = pSrc[1];
                const uint8_t yv = pSrc[2];
                const uint8_t k = pSrc[3];

                uint8_t sr = 0, sg = 0, sb = 0;
                shsl::CmykToRgb8(c, mg, yv, k, sr, sg, sb);

                uint8_t dr = 0, dg = 0, db = 0;
                const float selW = (m == 255) ? 1.0f : (static_cast<float>(m) * (1.0f / 255.0f));
                const bool changed = eng.TransformPixel(sr, sg, sb, dr, dg, db, selW, showMask);

                if (!changed) {
                    pOut[0] = c; pOut[1] = mg; pOut[2] = yv; pOut[3] = k;
                } else if (showMask) {
                    pOut[0] = 0; pOut[1] = 0; pOut[2] = 0;
                    pOut[3] = static_cast<uint8_t>(255 - dr);
                    anyChanged = true;
                } else {
                    shsl::RgbToCmykPreservingK(dr, dg, db, sr, sg, sb, k, pOut[0], pOut[1], pOut[2], pOut[3]);
                    if (pOut[0] != c || pOut[1] != mg || pOut[2] != yv || pOut[3] != k) {
                        anyChanged = true;
                    }
                }
            }
            pSrc += 4;
            pOut += 4;
        }
    }

    ctx.modified[slot] = anyChanged ? 1u : 0u;
}

VOID CALLBACK TileBatchWorkCallback(PTP_CALLBACK_INSTANCE /*instance*/, PVOID context, PTP_WORK /*work*/) {
    auto* ctx = static_cast<BatchWorkContext*>(context);
    for (;;) {
        const size_t slot = ctx->nextSlot.fetch_add(1, std::memory_order_relaxed);
        if (slot >= ctx->batchCount) break;
        ComputeTileSlot(*ctx, slot);
    }
}

class HostRenderSession {
public:
    TriglavPlugInRecordSuite* recordSuite = nullptr;
    TriglavPlugInHostObject hostObject = nullptr;
    TriglavPlugInOffscreenService* offscreenService = nullptr;
    TriglavPlugInOffscreenObject sourceOffscreen = nullptr;
    TriglavPlugInOffscreenObject destOffscreen = nullptr;
    TriglavPlugInOffscreenObject selectOffscreen = nullptr;
    TriglavPlugInRect selectAreaRect{};
    std::vector<CachedBlock> blocks;
    bool isCmyk = false;
    TriglavPlugInInt srcR = 0, srcG = 1, srcB = 2;
    TriglavPlugInInt dstR = 0, dstG = 1, dstB = 2;
    TriglavPlugInInt srcC = 0, srcM = 1, srcY = 2, srcK = 3;
    TriglavPlugInInt dstC = 0, dstM = 1, dstY = 2, dstK = 3;

    HostRenderSession() {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        workerCount_ = std::clamp(static_cast<size_t>(si.dwNumberOfProcessors), size_t(1), kTileBatchSize);
        if (workerCount_ > 1) {
            poolWork_ = CreateThreadpoolWork(TileBatchWorkCallback, &batchCtx_, nullptr);
        }
    }

    ~HostRenderSession() noexcept {
        if (poolWork_) {
            CloseThreadpoolWork(poolWork_);
            poolWork_ = nullptr;
        }
    }

    HostRenderSession(const HostRenderSession&) = delete;
    HostRenderSession& operator=(const HostRenderSession&) = delete;

    // Triglav invalidates previously returned tile pointers on each getBlock*Proc call,
    // so source pixels and masks are snapshotted up front before interactive preview begins.
    void CacheSourceBlocks(const std::vector<TriglavPlugInRect>& rawRects) {
        if (!offscreenService || !destOffscreen) return;
        blocks.clear();
        blocks.reserve(rawRects.size());

        std::vector<uint8_t> tmpMask;

        for (const TriglavPlugInRect& rect : rawRects) {
            const int w = rect.right - rect.left;
            const int h = rect.bottom - rect.top;
            if (w <= 0 || h <= 0) continue;

            TriglavPlugInPoint pos{ rect.left, rect.top };
            TriglavPlugInRect tempRect{};

            TriglavPlugInPtr alpAddr = nullptr;
            TriglavPlugInInt aRow = 0, aPix = 0;
            TriglavPlugInOffscreenObject alpObj = sourceOffscreen ? sourceOffscreen : destOffscreen;
            offscreenService->getBlockAlphaProc(&alpAddr, &aRow, &aPix, &tempRect, alpObj, &pos);
            if (!alpAddr && alpObj != destOffscreen) {
                offscreenService->getBlockAlphaProc(&alpAddr, &aRow, &aPix, &tempRect, destOffscreen, &pos);
            }
            if (!alpAddr) continue;

            const size_t pixelCount = static_cast<size_t>(w) * static_cast<size_t>(h);
            tmpMask.resize(pixelCount);

            bool anyActive = false;
            bool allFull = true;

            if (!selectOffscreen) {
                const auto* pAlpY = static_cast<const uint8_t*>(alpAddr);
                uint8_t* pM = tmpMask.data();
                for (int y = 0; y < h; ++y) {
                    const uint8_t* pAlpX = pAlpY;
                    for (int x = 0; x < w; ++x) {
                        const uint8_t m = (*pAlpX > 0) ? 255u : 0u;
                        *pM++ = m;
                        if (m != 0) anyActive = true;
                        if (m != 255) allFull = false;
                        pAlpX += aPix;
                    }
                    pAlpY += aRow;
                }
            } else {
                TriglavPlugInPtr selAddr = nullptr;
                TriglavPlugInInt sRow = 0, sPix = 0;
                offscreenService->getBlockSelectAreaProc(&selAddr, &sRow, &sPix, &tempRect, selectOffscreen, &pos);
                if (!selAddr) continue;

                const auto* pAlpY = static_cast<const uint8_t*>(alpAddr);
                const auto* pSelY = static_cast<const uint8_t*>(selAddr);
                uint8_t* pM = tmpMask.data();
                for (int y = 0; y < h; ++y) {
                    const uint8_t* pAlpX = pAlpY;
                    const uint8_t* pSelX = pSelY;
                    for (int x = 0; x < w; ++x) {
                        const uint8_t m = (*pAlpX > 0) ? *pSelX : 0u;
                        *pM++ = m;
                        if (m != 0) anyActive = true;
                        if (m != 255) allFull = false;
                        pAlpX += aPix;
                        pSelX += sPix;
                    }
                    pAlpY += aRow;
                    pSelY += sRow;
                }
            }

            if (!anyActive) continue;

            TriglavPlugInPtr imgAddr = nullptr;
            TriglavPlugInInt rowBytes = 0, pixBytes = 0;
            bool fromSrc = false;

            if (sourceOffscreen) {
                offscreenService->getBlockImageProc(&imgAddr, &rowBytes, &pixBytes, &tempRect, sourceOffscreen, &pos);
                if (imgAddr) fromSrc = true;
            }
            if (!imgAddr) {
                offscreenService->getBlockImageProc(&imgAddr, &rowBytes, &pixBytes, &tempRect, destOffscreen, &pos);
            }
            if (!imgAddr) continue;

            CachedBlock blk{};
            blk.rect = rect;
            blk.allFullMask = allFull;
            if (!allFull) {
                blk.effMask = tmpMask;
            }

            const auto* pSrcY = static_cast<const uint8_t*>(imgAddr);
            if (!isCmyk) {
                const TriglavPlugInInt rI = fromSrc ? srcR : dstR;
                const TriglavPlugInInt gI = fromSrc ? srcG : dstG;
                const TriglavPlugInInt bI = fromSrc ? srcB : dstB;
                blk.srcPixels.resize(pixelCount * 3u);
                uint8_t* pDst = blk.srcPixels.data();

                for (int y = 0; y < h; ++y) {
                    const uint8_t* pSrcX = pSrcY;
                    for (int x = 0; x < w; ++x) {
                        pDst[0] = pSrcX[rI];
                        pDst[1] = pSrcX[gI];
                        pDst[2] = pSrcX[bI];
                        pDst += 3;
                        pSrcX += pixBytes;
                    }
                    pSrcY += rowBytes;
                }
            } else {
                const TriglavPlugInInt cI = fromSrc ? srcC : dstC;
                const TriglavPlugInInt mI = fromSrc ? srcM : dstM;
                const TriglavPlugInInt yI = fromSrc ? srcY : dstY;
                const TriglavPlugInInt kI = fromSrc ? srcK : dstK;
                blk.srcPixels.resize(pixelCount * 4u);
                uint8_t* pDst = blk.srcPixels.data();

                for (int y = 0; y < h; ++y) {
                    const uint8_t* pSrcX = pSrcY;
                    for (int x = 0; x < w; ++x) {
                        pDst[0] = pSrcX[cI];
                        pDst[1] = pSrcX[mI];
                        pDst[2] = pSrcX[yI];
                        pDst[3] = pSrcX[kI];
                        pDst += 4;
                        pSrcX += pixBytes;
                    }
                    pSrcY += rowBytes;
                }
            }

            blocks.push_back(std::move(blk));
        }
    }

    void RenderCanvas(const shsl::ColorEngine& engine, bool showMask, bool forceOriginal) {
        if (!offscreenService || !destOffscreen || blocks.empty()) return;

        const bool passThrough = forceOriginal || (!showMask && !engine.HasAnyEdits());
        bool anyHostRectUpdated = false;

        if (passThrough) {
            for (CachedBlock& blk : blocks) {
                if (!blk.dstDirty) continue;
                BlitBufferToDest(blk, blk.srcPixels.data());
                blk.dstDirty = false;
                TriglavPlugInFilterRunUpdateDestinationOffscreenRect(recordSuite, hostObject, &blk.rect);
                anyHostRectUpdated = true;
            }
        } else {
            const size_t bytesPerPx = isCmyk ? 4u : 3u;
            const size_t totalBlocks = blocks.size();

            batchCtx_.blocks = blocks.data();
            batchCtx_.scratch = scratch_;
            batchCtx_.modified = modifiedFlags_;
            batchCtx_.engine = &engine;
            batchCtx_.isCmyk = isCmyk;
            batchCtx_.showMask = showMask;

            for (size_t batchStart = 0; batchStart < totalBlocks; batchStart += kTileBatchSize) {
                const size_t batchCount = std::min(kTileBatchSize, totalBlocks - batchStart);

                for (size_t s = 0; s < batchCount; ++s) {
                    const CachedBlock& blk = blocks[batchStart + s];
                    const size_t pxCount = static_cast<size_t>(blk.rect.right - blk.rect.left) *
                                           static_cast<size_t>(blk.rect.bottom - blk.rect.top);
                    const size_t needed = pxCount * bytesPerPx;
                    if (scratch_[s].size() < needed) {
                        scratch_[s].resize(needed);
                    }
                }

                batchCtx_.batchStart = batchStart;
                batchCtx_.batchCount = batchCount;
                batchCtx_.nextSlot.store(0, std::memory_order_relaxed);

                const size_t tasks = std::min(workerCount_, batchCount);
                if (tasks > 1 && poolWork_) {
                    for (size_t t = 1; t < tasks; ++t) {
                        SubmitThreadpoolWork(poolWork_);
                    }
                    TileBatchWorkCallback(nullptr, &batchCtx_, nullptr);
                    WaitForThreadpoolWorkCallbacks(poolWork_, FALSE);
                } else {
                    for (size_t s = 0; s < batchCount; ++s) {
                        ComputeTileSlot(batchCtx_, s);
                    }
                }

                for (size_t s = 0; s < batchCount; ++s) {
                    CachedBlock& blk = blocks[batchStart + s];
                    const bool mod = (modifiedFlags_[s] != 0);
                    if (!mod && !blk.dstDirty) continue;

                    BlitBufferToDest(blk, mod ? scratch_[s].data() : blk.srcPixels.data());
                    blk.dstDirty = mod;
                    TriglavPlugInFilterRunUpdateDestinationOffscreenRect(recordSuite, hostObject, &blk.rect);
                    anyHostRectUpdated = true;
                }
            }
        }

        if (anyHostRectUpdated) {
            TriglavPlugInInt procRes = kTriglavPlugInFilterRunProcessResultContinue;
            TriglavPlugInFilterRunProcess(recordSuite, &procRes, hostObject, kTriglavPlugInFilterRunProcessStateContinue);
        }
    }

    static void PreviewThunk(void* userData, const shsl::ColorEngine& engine, bool showMask, bool forceOriginal) {
        static_cast<HostRenderSession*>(userData)->RenderCanvas(engine, showMask, forceOriginal);
    }

private:
    size_t workerCount_ = 1;
    PTP_WORK poolWork_ = nullptr;
    BatchWorkContext batchCtx_{};
    std::vector<uint8_t> scratch_[kTileBatchSize];
    uint8_t modifiedFlags_[kTileBatchSize]{};

    void BlitBufferToDest(const CachedBlock& blk, const uint8_t* pBuf) {
        const int w = blk.rect.right - blk.rect.left;
        const int h = blk.rect.bottom - blk.rect.top;
        TriglavPlugInPoint pos{ blk.rect.left, blk.rect.top };
        TriglavPlugInRect tempRect{};
        TriglavPlugInPtr dstImg = nullptr;
        TriglavPlugInInt dstRow = 0, dstPix = 0;

        offscreenService->getBlockImageProc(&dstImg, &dstRow, &dstPix, &tempRect, destOffscreen, &pos);
        if (!dstImg) return;

        auto* pDstY = static_cast<uint8_t*>(dstImg);
        const uint8_t* pM = blk.allFullMask ? nullptr : blk.effMask.data();

        if (!isCmyk) {
            const TriglavPlugInInt rI = dstR, gI = dstG, bI = dstB;
            if (blk.allFullMask) {
                for (int y = 0; y < h; ++y) {
                    uint8_t* pDstX = pDstY;
                    for (int x = 0; x < w; ++x) {
                        pDstX[rI] = pBuf[0];
                        pDstX[gI] = pBuf[1];
                        pDstX[bI] = pBuf[2];
                        pBuf += 3;
                        pDstX += dstPix;
                    }
                    pDstY += dstRow;
                }
            } else {
                for (int y = 0; y < h; ++y) {
                    uint8_t* pDstX = pDstY;
                    for (int x = 0; x < w; ++x) {
                        if (*pM++ > 0) {
                            pDstX[rI] = pBuf[0];
                            pDstX[gI] = pBuf[1];
                            pDstX[bI] = pBuf[2];
                        }
                        pBuf += 3;
                        pDstX += dstPix;
                    }
                    pDstY += dstRow;
                }
            }
        } else {
            const TriglavPlugInInt cI = dstC, mI = dstM, yI = dstY, kI = dstK;
            if (blk.allFullMask) {
                for (int y = 0; y < h; ++y) {
                    uint8_t* pDstX = pDstY;
                    for (int x = 0; x < w; ++x) {
                        pDstX[cI] = pBuf[0];
                        pDstX[mI] = pBuf[1];
                        pDstX[yI] = pBuf[2];
                        pDstX[kI] = pBuf[3];
                        pBuf += 4;
                        pDstX += dstPix;
                    }
                    pDstY += dstRow;
                }
            } else {
                for (int y = 0; y < h; ++y) {
                    uint8_t* pDstX = pDstY;
                    for (int x = 0; x < w; ++x) {
                        if (*pM++ > 0) {
                            pDstX[cI] = pBuf[0];
                            pDstX[mI] = pBuf[1];
                            pDstX[yI] = pBuf[2];
                            pDstX[kI] = pBuf[3];
                        }
                        pBuf += 4;
                        pDstX += dstPix;
                    }
                    pDstY += dstRow;
                }
            }
        }
    }
};

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInstance = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

void TRIGLAV_PLUGIN_API TriglavPluginCall(
    TriglavPlugInInt* result,
    TriglavPlugInPtr* data,
    const TriglavPlugInInt selector,
    TriglavPlugInServer* pluginServer,
    TriglavPlugInPtr /*reserved*/
) {
    *result = kTriglavPlugInCallResultFailed;
    if (!pluginServer) return;

    switch (selector) {
        case kTriglavPlugInSelectorModuleInitialize: {
            auto* modInit = pluginServer->recordSuite.moduleInitializeRecord;
            auto* stringSvc = pluginServer->serviceSuite.stringService;
            if (!modInit || !stringSvc) return;

            TriglavPlugInInt hostVersion = 0;
            modInit->getHostVersionProc(&hostVersion, pluginServer->hostObject);
            if (hostVersion < kTriglavPlugInNeedHostVersion) return;

            TriglavPlugInStringObject moduleID = nullptr;
            stringSvc->createWithAsciiStringProc(
                &moduleID,
                kModuleIDString,
                static_cast<TriglavPlugInInt>(std::strlen(kModuleIDString))
            );
            modInit->setModuleIDProc(pluginServer->hostObject, moduleID);
            modInit->setModuleKindProc(pluginServer->hostObject, kTriglavPlugInModuleSwitchKindFilter);
            stringSvc->releaseProc(moduleID);

            *data = nullptr;
            *result = kTriglavPlugInCallResultSuccess;
            return;
        }

        case kTriglavPlugInSelectorModuleTerminate: {
            *data = nullptr;
            *result = kTriglavPlugInCallResultSuccess;
            return;
        }

        case kTriglavPlugInSelectorFilterInitialize: {
            auto* recordSuite = &pluginServer->recordSuite;
            auto hostObject = pluginServer->hostObject;
            auto* stringSvc = pluginServer->serviceSuite.stringService;
            if (!TriglavPlugInGetFilterInitializeRecord(recordSuite) || !stringSvc) return;

            const shsl::UiStrings& str = shsl::GetStrings(shsl::DetectAppLanguage());
            TriglavPlugInStringObject catName = CreateUniString(stringSvc, str.menuCategory);
            TriglavPlugInStringObject filterName = CreateUniString(stringSvc, str.menuFilterName);
            TriglavPlugInFilterInitializeSetFilterCategoryName(recordSuite, hostObject, catName, 'c');
            TriglavPlugInFilterInitializeSetFilterName(recordSuite, hostObject, filterName, 's');
            if (catName) stringSvc->releaseProc(catName);
            if (filterName) stringSvc->releaseProc(filterName);

            TriglavPlugInFilterInitializeSetCanPreview(recordSuite, hostObject, kTriglavPlugInBoolFalse);

            TriglavPlugInInt targets[] = {
                kTriglavPlugInFilterTargetKindRasterLayerRGBAlpha,
                kTriglavPlugInFilterTargetKindRasterLayerCMYKAlpha
            };
            TriglavPlugInFilterInitializeSetTargetKinds(recordSuite, hostObject, targets, 2);

            *result = kTriglavPlugInCallResultSuccess;
            return;
        }

        case kTriglavPlugInSelectorFilterTerminate: {
            *result = kTriglavPlugInCallResultSuccess;
            return;
        }

        case kTriglavPlugInSelectorFilterRun: {
            auto* recordSuite = &pluginServer->recordSuite;
            auto hostObject = pluginServer->hostObject;
            auto* offscreenSvc = pluginServer->serviceSuite.offscreenService;
            if (!TriglavPlugInGetFilterRunRecord(recordSuite) || !offscreenSvc) return;

            HostRenderSession session{};
            session.recordSuite = recordSuite;
            session.hostObject = hostObject;
            session.offscreenService = offscreenSvc;

            TriglavPlugInFilterRunGetSourceOffscreen(recordSuite, &session.sourceOffscreen, hostObject);
            TriglavPlugInFilterRunGetDestinationOffscreen(recordSuite, &session.destOffscreen, hostObject);
            TriglavPlugInFilterRunGetSelectAreaRect(recordSuite, &session.selectAreaRect, hostObject);
            TriglavPlugInFilterRunGetSelectAreaOffscreen(recordSuite, &session.selectOffscreen, hostObject);

            // StateStart must run before querying block counts on a newly targeted layer,
            // otherwise destinationOffscreen may still have uninitialized tiles.
            TriglavPlugInInt procRes = kTriglavPlugInFilterRunProcessResultContinue;
            TriglavPlugInFilterRunProcess(recordSuite, &procRes, hostObject, kTriglavPlugInFilterRunProcessStateStart);
            if (procRes == kTriglavPlugInFilterRunProcessResultExit) {
                *result = kTriglavPlugInCallResultSuccess;
                return;
            }

            TriglavPlugInOffscreenObject srcForIdx = session.sourceOffscreen ? session.sourceOffscreen : session.destOffscreen;
            TriglavPlugInInt channelOrder = kTriglavPlugInOffscreenChannelOrderRGBAlpha;
            offscreenSvc->getChannelOrderProc(&channelOrder, session.destOffscreen);
            if (channelOrder == kTriglavPlugInOffscreenChannelOrderCMYKAlpha) {
                session.isCmyk = true;
                offscreenSvc->getCMYKChannelIndexProc(&session.srcC, &session.srcM, &session.srcY, &session.srcK, srcForIdx);
                offscreenSvc->getCMYKChannelIndexProc(&session.dstC, &session.dstM, &session.dstY, &session.dstK, session.destOffscreen);
            } else {
                session.isCmyk = false;
                offscreenSvc->getRGBChannelIndexProc(&session.srcR, &session.srcG, &session.srcB, srcForIdx);
                offscreenSvc->getRGBChannelIndexProc(&session.dstR, &session.dstG, &session.dstB, session.destOffscreen);
            }

            TriglavPlugInOffscreenObject gridObj = session.destOffscreen ? session.destOffscreen : session.sourceOffscreen;
            TriglavPlugInInt blockCount = 0;
            offscreenSvc->getBlockRectCountProc(&blockCount, gridObj, &session.selectAreaRect);
            if (blockCount <= 0 && session.sourceOffscreen && gridObj != session.sourceOffscreen) {
                gridObj = session.sourceOffscreen;
                offscreenSvc->getBlockRectCountProc(&blockCount, gridObj, &session.selectAreaRect);
            }

            std::vector<TriglavPlugInRect> rawRects(static_cast<size_t>(std::max<TriglavPlugInInt>(0, blockCount)));
            for (TriglavPlugInInt i = 0; i < blockCount; ++i) {
                offscreenSvc->getBlockRectProc(&rawRects[static_cast<size_t>(i)], i, gridObj, &session.selectAreaRect);
            }

            session.CacheSourceBlocks(rawRects);
            const auto activeBlocks = static_cast<TriglavPlugInInt>(session.blocks.size());
            TriglavPlugInFilterRunSetProgressTotal(recordSuite, hostObject, activeBlocks);

            shsl::DialogConfig dlgCfg{};
            dlgCfg.hInstance = g_hInstance;
            dlgCfg.onPreview = &HostRenderSession::PreviewThunk;
            dlgCfg.userData = &session;

            shsl::ColorEngine engine;
            const shsl::DialogResult dlgRes = shsl::RunSelectiveHslDialog(dlgCfg, engine);

            if (dlgRes.accepted) {
                session.RenderCanvas(engine, false, false);
                TriglavPlugInFilterRunSetProgressDone(recordSuite, hostObject, activeBlocks);
                TriglavPlugInFilterRunProcess(recordSuite, &procRes, hostObject, kTriglavPlugInFilterRunProcessStateEnd);
            } else {
                if (dlgRes.canvasModified) {
                    session.RenderCanvas(engine, false, true);
                }
                TriglavPlugInFilterRunProcess(recordSuite, &procRes, hostObject, kTriglavPlugInFilterRunProcessStateAbort);
            }

            *result = kTriglavPlugInCallResultSuccess;
            return;
        }
    }
}
