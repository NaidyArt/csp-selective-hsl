#include "Localization.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace shsl {

namespace {

constexpr UiStrings kStringsEn = {
    Lang::En,
    L"Segoe UI",
    L"Tonal Correction",
    L"Selective HSL (by Color)",
    L"Selective HSL (by Color)",
    { L"Master", L"Reds", L"Yellows", L"Greens", L"Cyans", L"Blues", L"Magentas" },
    L"Eyedropper: sample target color from canvas",
    L"Eyedropper (+): expand range to include color",
    L"Eyedropper (-): shrink range to exclude color",
    L"Hue",
    L"Saturation",
    L"Luminosity",
    L"Master (select a color above or use eyedroppers)",
    L"Click on canvas to sample color (Esc to cancel)",
    L"Preview (Space)",
    L"Show mask",
    L"Preserve luma",
    L"Colorize",
    L"Reset",
    L"Reset",
    L"Reset all",
    L"All",
    L"Last",
    L"Cancel",
    L"OK"
};

constexpr UiStrings kStringsEs = {
    Lang::Es,
    L"Segoe UI",
    L"Corrección tonal",
    L"HSL selectivo (por color)",
    L"HSL Selectivo (por color)",
    { L"Todos", L"Rojos", L"Amarillos", L"Verdes", L"Cianes", L"Azules", L"Magentas" },
    L"Cuentagotas: tomar color del lienzo",
    L"Cuentagotas (+): ampliar rango con otro color",
    L"Cuentagotas (-): recortar color fuera del rango",
    L"Tono",
    L"Saturación",
    L"Luminosidad",
    L"Todos (elige un color arriba o usa el cuentagotas)",
    L"Haz clic en el lienzo para tomar el color (Esc cancela)",
    L"Previsualizar (Esp.)",
    L"Mostrar máscara",
    L"Mantener luminancia",
    L"Colorear",
    L"Restablecer",
    L"Reset",
    L"Todo",
    L"Todo",
    L"Último",
    L"Cancelar",
    L"Aceptar"
};

constexpr UiStrings kStringsJa = {
    Lang::Ja,
    L"Yu Gothic UI",
    L"色調補正",
    L"色域別 色相・彩度・明度",
    L"色域別 色相・彩度・明度",
    { L"マスター", L"レッド系", L"イエロー系", L"グリーン系", L"シアン系", L"ブルー系", L"マゼンタ系" },
    L"スポイト: キャンバスから基準色を取得",
    L"スポイト(+): クリックした色を色域に追加",
    L"スポイト(-): クリックした色を色域から除外",
    L"色相",
    L"彩度",
    L"明度",
    L"マスター（上の色またはスポイトで色域指定）",
    L"キャンバス上をクリックして色を取得 (Escで解除)",
    L"プレビュー (Space)",
    L"マスク表示",
    L"輝度を維持",
    L"色彩の統一",
    L"リセット",
    L"リセット",
    L"全リセット",
    L"全体",
    L"前回",
    L"キャンセル",
    L"OK"
};

bool ReadAsciiFileLower(const std::wstring& path, std::string& outLower) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    char buf[1024]{};
    DWORD bytesRead = 0;
    const BOOL ok = ReadFile(hFile, buf, sizeof(buf) - 1, &bytesRead, nullptr);
    CloseHandle(hFile);
    if (!ok || bytesRead == 0) return false;

    outLower.assign(buf, bytesRead);
    std::transform(outLower.begin(), outLower.end(), outLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return true;
}

bool DetectFromCspInstallMetadata(Lang& outLang) {
    wchar_t progData[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_COMMON_APPDATA, nullptr, SHGFP_TYPE_CURRENT, progData))) {
        return false;
    }

    const std::wstring installDir = std::wstring(progData) + L"\\CELSYS\\CLIPStudio\\InstallPath";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((installDir + L"\\paint*.txt").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    std::wstring bestFile;
    FILETIME bestTime{};
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        if (bestFile.empty() || CompareFileTime(&fd.ftLastWriteTime, &bestTime) > 0) {
            bestTime = fd.ftLastWriteTime;
            bestFile = installDir + L"\\" + fd.cFileName;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    if (bestFile.empty()) return false;

    std::string content;
    if (!ReadAsciiFileLower(bestFile, content)) return false;

    if (content.find("\"japanese\"") != std::string::npos) {
        outLang = Lang::Ja;
        return true;
    }
    if (content.find("\"spanish\"") != std::string::npos) {
        outLang = Lang::Es;
        return true;
    }
    if (content.find("\"english\"") != std::string::npos) {
        outLang = Lang::En;
        return true;
    }
    return false;
}

} // namespace

Lang DetectAppLanguage() {
    Lang cspLang = Lang::En;
    if (DetectFromCspInstallMetadata(cspLang)) {
        return cspLang;
    }

    const LANGID uiLang = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(uiLang)) {
        case LANG_JAPANESE: return Lang::Ja;
        case LANG_SPANISH:  return Lang::Es;
        default:            return Lang::En;
    }
}

const UiStrings& GetStrings(Lang lang) {
    switch (lang) {
        case Lang::Es: return kStringsEs;
        case Lang::Ja: return kStringsJa;
        case Lang::En:
        default:       return kStringsEn;
    }
}

} // namespace shsl
