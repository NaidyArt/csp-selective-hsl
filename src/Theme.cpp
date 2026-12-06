#include "Theme.h"

#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>

namespace shsl {

namespace {

int ClampByte(int v) {
    return (v < 0) ? 0 : ((v > 255) ? 255 : v);
}

UiTheme BuildDarkTheme(int baseGray) {
    const int bg = std::clamp(baseGray, 34, 82);
    UiTheme t{};
    t.isDark = true;
    t.bg = RGB(bg, bg, bg);
    t.panel = RGB(ClampByte(bg - 17), ClampByte(bg - 17), ClampByte(bg - 17));
    t.border = RGB(ClampByte(bg + 28), ClampByte(bg + 28), ClampByte(bg + 28));
    t.tabBg = RGB(ClampByte(bg + 12), ClampByte(bg + 12), ClampByte(bg + 12));
    t.tabActive = RGB(62, 118, 198);
    t.tabActiveBorder = RGB(115, 168, 242);
    t.btnBg = RGB(ClampByte(bg + 14), ClampByte(bg + 14), ClampByte(bg + 14));
    t.btnOk = RGB(54, 120, 212);
    t.text = RGB(232, 232, 232);
    t.textDim = RGB(170, 170, 170);
    t.textOnAccent = RGB(255, 255, 255);
    t.editedMark = RGB(255, 210, 75);
    t.rangeCore = RGB(178, 198, 228);
    t.rangeFalloff = RGB(98, 114, 136);
    t.handleFill = RGB(245, 245, 245);
    t.handleOuterFill = RGB(196, 196, 196);
    t.handleBorder = RGB(22, 22, 22);
    return t;
}

UiTheme BuildLightTheme(int baseGray) {
    const int bg = std::clamp(baseGray, 196, 242);
    UiTheme t{};
    t.isDark = false;
    t.bg = RGB(bg, bg, bg);
    t.panel = RGB(250, 250, 250);
    t.border = RGB(ClampByte(bg - 56), ClampByte(bg - 56), ClampByte(bg - 56));
    t.tabBg = RGB(ClampByte(bg + 12), ClampByte(bg + 12), ClampByte(bg + 12));
    t.tabActive = RGB(58, 118, 206);
    t.tabActiveBorder = RGB(38, 92, 174);
    t.btnBg = RGB(ClampByte(bg + 14), ClampByte(bg + 14), ClampByte(bg + 14));
    t.btnOk = RGB(52, 116, 208);
    t.text = RGB(32, 32, 32);
    t.textDim = RGB(96, 96, 96);
    t.textOnAccent = RGB(255, 255, 255);
    t.editedMark = RGB(216, 128, 8);
    t.rangeCore = RGB(94, 142, 212);
    t.rangeFalloff = RGB(164, 184, 212);
    t.handleFill = RGB(255, 255, 255);
    t.handleOuterFill = RGB(120, 120, 120);
    t.handleBorder = RGB(40, 40, 40);
    return t;
}

std::wstring FindCspConfigSqlitePath() {
    wchar_t appData[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appData))) {
        return L"";
    }

    const std::wstring celsysDir = std::wstring(appData) + L"\\CELSYSUserData\\CELSYS";
    const std::wstring pattern = celsysDir + L"\\CLIPStudioPaintVer*";

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return L"";
    }

    std::wstring bestPath;
    FILETIME bestTime{};

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        const std::wstring candidate = celsysDir + L"\\" + fd.cFileName + L"\\Preference\\Config.sqlite";
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        if (GetFileAttributesExW(candidate.c_str(), GetFileExInfoStandard, &attr)) {
            if (bestPath.empty() || CompareFileTime(&attr.ftLastWriteTime, &bestTime) > 0) {
                bestTime = attr.ftLastWriteTime;
                bestPath = candidate;
            }
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
    return bestPath;
}

bool ReadThemeFromCspSqlite(bool& outIsDark, int& outBaseGray) {
    const std::wstring dbPath = FindCspConfigSqlitePath();
    if (dbPath.empty()) return false;

    // Copy Config.sqlite before opening so we don't contend with CSP's file lock.
    wchar_t tempDir[MAX_PATH]{};
    wchar_t tempFile[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, tempDir) || !GetTempFileNameW(tempDir, L"csp", 0, tempFile)) {
        return false;
    }

    if (!CopyFileW(dbPath.c_str(), tempFile, FALSE)) {
        DeleteFileW(tempFile);
        return false;
    }

    HMODULE hSql = LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!hSql) {
        DeleteFileW(tempFile);
        return false;
    }

    using sqlite3 = struct sqlite3;
    using sqlite3_stmt = struct sqlite3_stmt;

    using pfn_open_v2 = int (__cdecl*)(const char*, sqlite3**, int, const char*);
    using pfn_prepare_v2 = int (__cdecl*)(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
    using pfn_step = int (__cdecl*)(sqlite3_stmt*);
    using pfn_column_int = int (__cdecl*)(sqlite3_stmt*, int);
    using pfn_finalize = int (__cdecl*)(sqlite3_stmt*);
    using pfn_close = int (__cdecl*)(sqlite3*);

    auto fnOpen = reinterpret_cast<pfn_open_v2>(GetProcAddress(hSql, "sqlite3_open_v2"));
    auto fnPrepare = reinterpret_cast<pfn_prepare_v2>(GetProcAddress(hSql, "sqlite3_prepare_v2"));
    auto fnStep = reinterpret_cast<pfn_step>(GetProcAddress(hSql, "sqlite3_step"));
    auto fnColInt = reinterpret_cast<pfn_column_int>(GetProcAddress(hSql, "sqlite3_column_int"));
    auto fnFinalize = reinterpret_cast<pfn_finalize>(GetProcAddress(hSql, "sqlite3_finalize"));
    auto fnClose = reinterpret_cast<pfn_close>(GetProcAddress(hSql, "sqlite3_close"));

    bool ok = false;
    if (fnOpen && fnPrepare && fnStep && fnColInt && fnFinalize && fnClose) {
        int utf8Len = WideCharToMultiByte(CP_UTF8, 0, tempFile, -1, nullptr, 0, nullptr, nullptr);
        if (utf8Len > 0) {
            std::string utf8Path(static_cast<size_t>(utf8Len), '\0');
            WideCharToMultiByte(CP_UTF8, 0, tempFile, -1, &utf8Path[0], utf8Len, nullptr, nullptr);

            sqlite3* db = nullptr;
            constexpr int kSqliteOpenReadOnly = 0x00000001;
            constexpr int kSqliteRow = 100;

            if (fnOpen(utf8Path.c_str(), &db, kSqliteOpenReadOnly, nullptr) == 0 && db) {
                const char* sql =
                    "SELECT ApplicationThemeColor, ApplicationThemeColorLightDensity, ApplicationThemeColorDarkDensity "
                    "FROM Interface LIMIT 1;";
                sqlite3_stmt* stmt = nullptr;
                if (fnPrepare(db, sql, -1, &stmt, nullptr) == 0 && stmt) {
                    if (fnStep(stmt) == kSqliteRow) {
                        const int themeColor = fnColInt(stmt, 0); // 1 = Light, 2 = Dark
                        const int lightDensity = fnColInt(stmt, 1);
                        const int darkDensity = fnColInt(stmt, 2);

                        outIsDark = (themeColor == 2);
                        if (outIsDark) {
                            outBaseGray = std::clamp(55 - darkDensity * 6, 36, 78);
                        } else {
                            outBaseGray = std::clamp(220 + lightDensity * 6, 198, 240);
                        }
                        ok = true;
                    }
                    fnFinalize(stmt);
                }
                fnClose(db);
            }
        }
    }

    FreeLibrary(hSql);
    DeleteFileW(tempFile);
    return ok;
}

// Config.sqlite only flushes on exit, so also check the live toolbar strip in case the user switched theme mid-session.
bool SampleLiveCspToolbarGray(HWND hOwner, int& outGray) {
    if (!hOwner || !IsWindowVisible(hOwner) || IsIconic(hOwner)) {
        return false;
    }

    DWORD ownerPid = 0;
    GetWindowThreadProcessId(hOwner, &ownerPid);
    if (ownerPid == 0) return false;

    RECT rcClient{};
    if (!GetClientRect(hOwner, &rcClient) || (rcClient.right - rcClient.left) < 300) {
        return false;
    }

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;

    const int sampleXs[] = { 40, 90, 160, 240 };
    int validSamples[4]{};
    int validCount = 0;

    for (int sx : sampleXs) {
        if (sx >= rcClient.right - 20) continue;
        POINT pt{ sx, 10 };
        if (!ClientToScreen(hOwner, &pt)) continue;

        HWND hit = WindowFromPoint(pt);
        if (!hit) continue;
        DWORD hitPid = 0;
        GetWindowThreadProcessId(hit, &hitPid);
        if (hitPid != ownerPid) continue;

        COLORREF c = GetPixel(hdcScreen, pt.x, pt.y);
        if (c == CLR_INVALID) continue;

        const int r = GetRValue(c);
        const int g = GetGValue(c);
        const int b = GetBValue(c);
        const int chroma = std::max({ r, g, b }) - std::min({ r, g, b });
        if (chroma <= 14) {
            validSamples[validCount++] = (r + g + b) / 3;
        }
    }

    ReleaseDC(nullptr, hdcScreen);

    if (validCount < 2) return false;
    std::sort(validSamples, validSamples + validCount);
    outGray = validSamples[validCount / 2];
    return true;
}

} // namespace

UiTheme DetectCspTheme(HWND hOwnerWindow) {
    bool dbDark = true;
    int dbGray = 55;
    const bool haveDb = ReadThemeFromCspSqlite(dbDark, dbGray);

    int liveGray = 0;
    if (SampleLiveCspToolbarGray(hOwnerWindow, liveGray)) {
        const bool liveDark = (liveGray < 128);
        if (!haveDb || liveDark != dbDark) {
            return liveDark ? BuildDarkTheme(liveGray) : BuildLightTheme(liveGray);
        }
        return liveDark ? BuildDarkTheme(dbGray) : BuildLightTheme(dbGray);
    }

    if (haveDb) {
        return dbDark ? BuildDarkTheme(dbGray) : BuildLightTheme(dbGray);
    }

    return BuildDarkTheme(55);
}

void ApplyWindowTitleBarTheme(HWND hwnd, bool isDark) {
    if (!hwnd) return;
    HMODULE hDwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!hDwm) return;

    using DwmSetWindowAttributeProc = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = reinterpret_cast<DwmSetWindowAttributeProc>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (fn) {
        BOOL darkMode = isDark ? TRUE : FALSE;
        if (FAILED(fn(hwnd, 20, &darkMode, sizeof(darkMode)))) {
            fn(hwnd, 19, &darkMode, sizeof(darkMode));
        }
    }
    FreeLibrary(hDwm);
}

} // namespace shsl
