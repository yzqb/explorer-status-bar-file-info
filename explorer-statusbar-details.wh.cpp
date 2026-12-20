// ==WindhawkMod==
// @id                explorer-statusbar-details
// @name              Explorer Status Bar Details
// @name:zh-CN        资源管理器状态栏详细信息
// @description       Zero-config Explorer status bar file details strictly from the Windows Property System (type, date modified, duration, dimensions, video codec, frame rate, bitrate) with native dividers, progressive narrow-window hiding, and validated O(1) LRU cache.
// @description:zh-CN 零配置资源管理器状态栏详细信息扩展，纯 Windows 属性系统驱动（文件类型、修改日期、时长、分辨率、视频编码、帧速率、总比特率），原生分隔线、窄窗口逐段隐藏、O(1) 防过期 LRU 缓存。
// @version           1.0.0
// @author            yzqb
// @github            https://github.com/yzqb
// @include           explorer.exe
// @compilerOptions   -lole32 -loleaut32 -lpropsys -luuid -lgdi32
// @license           MIT
// ==/WindhawkMod==

// ==WindhawkModReadme==
/*
# Explorer Status Bar Details

Zero-config Windows Explorer status bar mod powered strictly by the Windows
Property System. When a single local file is selected, appends key details
right after the native file size:
- **Images**: File type → Date modified → Dimensions
- **Videos**: File type → Date modified → Duration (`HH:MM:SS`) → Dimensions → Video codec (`H.264`, `HEVC`, `AV1`, `VP9`, etc.) → Frame rate → Total bitrate (`kbps`)
- **Audio**: File type → Date modified → Duration (`HH:MM:SS`) → Bitrate (`kbps`)
- **Other files**: File type → Date modified

## Highlights
- **Pure Windows Property System**: Never opens file contents directly and uses no custom binary parsers or third-party dependencies. Every field comes directly from `IShellItem2` and is formatted via `PSFormatForDisplayAlloc` to match Explorer **Properties → Details** verbatim.
- **Zero configuration**: Works out of the box on local & removable drives; safely skips network shares (UNC & mapped drives) and cloud-only placeholder files (`OFFLINE` / `RECALL_ON_OPEN` / `RECALL_ON_DATA_ACCESS`), while supporting local symlinks.
- **Native visual dividers**: Renders separators via Windows' `ShellStatusBarSeparator` (`DrawThemeBackground`, part 1, state 0, `13rp` height).
- **Progressive narrow-window hiding**: When resizing the Explorer window narrower, rightmost detail fields drop off cleanly one by one instead of the entire status bar item disappearing at once.
- **O(1) validated LRU cache**: `std::list` + `std::unordered_map` (1000 entries) validated against `ftLastWriteTime` and file size, plus exact byte-size cross-check against `System.Size` (`propvar`) and visible-tab filtering to prevent cross-tab mismatches.

## Credits
Portions based on [explorer-status-metadata](https://github.com/VitalSkib/explorer-status-metadata) by VitalS (MIT License).

---

# 资源管理器状态栏详细信息

零配置、纯 Windows 属性系统驱动的文件资源管理器状态栏详细信息模组。选中单个本地文件时，在底部状态栏原生「文件大小」右侧自动追加文件详细信息：
- **图片文件**：文件类型 → 修改日期 → 分辨率
- **视频文件**：文件类型 → 修改日期 → 时长（`00:00:00`）→ 分辨率 → 视频编码（`H.264`、`HEVC`、`AV1`、`VP9` 等）→ 帧速率 → 总比特率
- **音频文件**：文件类型 → 修改日期 → 时长（`00:00:00`）→ 比特率
- **其他文件**：文件类型 → 修改日期

## 核心特性
- **纯 Windows 属性系统**：不直接打开文件内容、不含任何手写二进制解析器、零第三方依赖；所有字段均直接取自系统 `IShellItem2` 并经 `PSFormatForDisplayAlloc` 格式化，与右键「属性 → 详细信息」严格一致。
- **零配置、开箱即用**：本地磁盘与可移动设备（U 盘/SD 卡）默认启用；自动跳过网络共享盘（UNC 与映射盘）及 OneDrive 等云端未下载占位文件（`OFFLINE` / `RECALL_ON_OPEN` / `RECALL_ON_DATA_ACCESS`），同时正常支持本地符号链接。
- **系统原生分隔线**：直接调用系统 `ShellStatusBarSeparator` 视觉主题绘制，与资源管理器自带分隔线完全一致。
- **窄窗口逐段隐藏**：拖动缩窄资源管理器窗口时，自动从最右侧一节一节隐藏放不下的字段，不再整段瞬间消失。
- **真 `O(1)` 防过期 LRU 缓存 + 防串台校验**：使用 `std::list + unordered_map`（容量 1000，满容淘汰最旧 1 条），绑定文件修改时间与大小，原地覆盖立即刷新；只查当前可见标签页，并与 `System.Size` 传入的字节大小精确核对，杜绝多标签页串台。

## 致谢
部分基础框架基于 VitalS 的 [explorer-status-metadata](https://github.com/VitalSkib/explorer-status-metadata)（MIT License）。
*/
// ==/WindhawkModReadme==

#include <windows.h>
#include <uxtheme.h>
#include <propsys.h>
#include <shlobj.h>
#include <shlguid.h>
#include <propkey.h>
#include <string>
#include <algorithm>
#include <list>
#include <unordered_map>
#include <vector>

#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif

// ─── Undocumented message to obtain IShellBrowser from a window ──────────────
#define CWM_GETISHELLBROWSER (WM_USER + 7)

// ─── PSFormatForDisplayAlloc / DrawTextW / DrawThemeTextEx hooks ─────────────
typedef HRESULT (WINAPI *PSFormatForDisplayAlloc_t)(
    REFPROPERTYKEY, REFPROPVARIANT, PROPDESC_FORMAT_FLAGS, PWSTR*);
static PSFormatForDisplayAlloc_t g_origPSF = nullptr;

typedef int (WINAPI *DrawTextW_t)(HDC, LPCWSTR, int, LPRECT, UINT);
static DrawTextW_t g_origDrawTextW = nullptr;

typedef BOOL (WINAPI *GetTextExtentPoint32W_t)(HDC, LPCWSTR, int, LPSIZE);
static GetTextExtentPoint32W_t g_origGetTextExtentPoint32W = nullptr;

typedef HRESULT (WINAPI *DrawThemeTextEx_t)(
    HTHEME, HDC, int, int, LPCWSTR, int, DWORD, LPRECT, const DTTOPTS*);
static DrawThemeTextEx_t g_origDrawThemeTextEx = nullptr;

typedef HRESULT (WINAPI *GetThemeTextExtent_t)(
    HTHEME, HDC, int, int, LPCWSTR, int, DWORD, LPCRECT, LPRECT);
static GetThemeTextExtent_t g_origGetThemeTextExtent = nullptr;

// DirectUI (dui70.dll) layout hooks — verified x64 ABI:
// non-static member returning tagSIZE passes SIZE* hidden out-param in RDX.
typedef SIZE* (__fastcall *DUI_UpdateDesiredSize_t)(
    void* pElem, SIZE* outSize, int cxConstraint, int cyConstraint, void* psrf);
static DUI_UpdateDesiredSize_t g_origDuiUpdateDesiredSize = nullptr;

typedef PCWSTR (__fastcall *DUI_GetContentString_t)(void* pElem, void** ppValue);
static DUI_GetContentString_t g_pfnDuiGetContentString = nullptr;

typedef void (__fastcall *DUI_ValueRelease_t)(void* pValue);
static DUI_ValueRelease_t g_pfnDuiValueRelease = nullptr;

typedef void (__fastcall *DUI_InvalidateCachedDS_t)(void* pElem);
static DUI_InvalidateCachedDS_t g_pfnDuiInvalidateCachedDS = nullptr;

typedef void* (__fastcall *DUI_GetParent_t)(void* pElem);
static DUI_GetParent_t g_pfnDuiGetParent = nullptr;

typedef HTHEME (WINAPI *OpenThemeData_t)(HWND, LPCWSTR);
static OpenThemeData_t g_pfnOpenThemeData = nullptr;

typedef HRESULT (WINAPI *CloseThemeData_t)(HTHEME);
static CloseThemeData_t g_pfnCloseThemeData = nullptr;

typedef HRESULT (WINAPI *DrawThemeBackground_t)(
    HTHEME, HDC, int, int, LPCRECT, LPCRECT);
static DrawThemeBackground_t g_pfnDrawThemeBackground = nullptr;

typedef HRESULT (WINAPI *GetThemePartSize_t)(
    HTHEME, HDC, int, int, LPCRECT, THEMESIZE, SIZE*);
static GetThemePartSize_t g_pfnGetThemePartSize = nullptr;

// ─── System.Size PKEY ────────────────────────────────────────────────────────
static const PROPERTYKEY kPKEY_Size = {
    { 0xB725F130,0x47EF,0x101A,{0xA5,0xF1,0x02,0x60,0x8C,0x9E,0xEB,0xAC} }, 12 };

static bool IsSystemSize(REFPROPERTYKEY k) {
    return k.pid == kPKEY_Size.pid && IsEqualGUID(k.fmtid, kPKEY_Size.fmtid);
}

// ─── Native divider sentinel ─────────────────────────────────────────────────
// Zero-width marker placed at the center of padded spaces so DrawTextW /
// DrawThemeTextEx / GetTextExtentPoint32W hooks only activate on our strings.
static constexpr wchar_t kDividerSentinel = L'\u200B';
static constexpr wchar_t kDividerSep[]    = L"   \u200B   ";

// ─── True O(1) validated LRU metadata cache ──────────────────────────────────
// std::list maintains exact recency order (front = LRU, back = MRU);
// std::unordered_map maps path -> list iterator for O(1) lookup, splice, and eviction.
struct FileStamp {
    FILETIME lastWriteTime = {};
    DWORD    sizeHigh      = 0;
    DWORD    sizeLow       = 0;
    bool     isSymlink     = false;

    ULONGLONG fileSize() const {
        return ((ULONGLONG)sizeHigh << 32) | (ULONGLONG)sizeLow;
    }

    bool operator==(const FileStamp& o) const {
        return lastWriteTime.dwLowDateTime  == o.lastWriteTime.dwLowDateTime  &&
               lastWriteTime.dwHighDateTime == o.lastWriteTime.dwHighDateTime &&
               sizeHigh == o.sizeHigh &&
               sizeLow  == o.sizeLow;
    }
};

struct CacheItem {
    std::wstring path;
    FileStamp    stamp;
    std::wstring suffix;
    uint64_t     seq = 0;
};

static CRITICAL_SECTION g_cs;
static std::list<CacheItem> g_lruList;
static std::unordered_map<std::wstring, std::list<CacheItem>::iterator> g_metaCache;
static uint64_t g_cacheGen = 0;
static const size_t MAX_CACHE_SIZE = 1000;

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 1: Video codec property name mapping (Windows Property System only)
//   Translates raw System.Video.Compression GUIDs and System.Video.FourCC
//   values returned by the Windows Property System into readable codec names.
//   Never opens or parses file contents directly.
// ═══════════════════════════════════════════════════════════════════════════════

static std::wstring MapFourCCToCodec(const char fcc[4])
{
    char u[5] = {};
    for (int i = 0; i < 4; ++i) {
        unsigned char c = (unsigned char)fcc[i];
        u[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : (char)c;
    }
    std::string s(u, 4);
    if (s == "H264" || s == "AVC1" || s == "AVC3" || s == "X264" || s == "DAVC" || s == "VSSH") return L"H.264";
    if (s == "HEVC" || s == "HVC1" || s == "HEV1" || s == "X265" || s == "H265")                return L"HEVC";
    if (s == "AV01")                                                                             return L"AV1";
    if (s == "VP90" || s == "VP09")                                                              return L"VP9";
    if (s == "VP80" || s == "VP08")                                                              return L"VP8";
    if (s == "MP4V" || s == "FMP4" || s == "MP4S" || s == "M4S2" || s == "MP43" || s == "MP42") return L"MPEG-4";
    if (s == "XVID")                                                                             return L"Xvid";
    if (s == "DIVX" || s == "DX50" || s == "DIV3" || s == "DIV4")                               return L"DivX";
    if (s == "MPG2" || s == "MPEG" || s == "M2V1")                                              return L"MPEG-2";
    if (s == "MPG1" || s == "M1V1")                                                              return L"MPEG-1";
    if (s == "WVC1" || s == "WMVA" || s == "VC-1")                                              return L"VC-1";
    if (s == "WMV3")                                                                             return L"WMV3";
    if (s == "WMV2")                                                                             return L"WMV2";
    if (s == "WMV1")                                                                             return L"WMV1";
    if (s == "MJPG" || s == "JPEG" || s == "DMB1")                                              return L"MJPEG";
    if (s == "APCH" || s == "APCN" || s == "APCS" || s == "APCO" || s == "AP4H" || s == "AP4X") return L"ProRes";
    if (s == "AVDN")                                                                             return L"DNxHD";
    if (s == "THEO")                                                                             return L"Theora";
    if (s == "H263" || s == "S263" || s == "FLV1")                                              return L"H.263";
    if (s == "VP6F" || s == "VP6A" || s == "VP60")                                              return L"VP6";
    if (s == "RV40" || s == "RV30")                                                              return L"RealVideo";
    if (s == "CFHD")                                                                             return L"CineForm";
    if (s == "FFV1")                                                                             return L"FFV1";
    return L"";
}

static std::wstring MapCompressionPropToCodec(const std::wstring& raw)
{
    if (raw.empty()) return L"";
    std::wstring up = raw;
    std::transform(up.begin(), up.end(), up.begin(), ::towupper);

    if (up.size() >= 38 && up[0] == L'{') {
        if (up == L"{E06D8026-DB46-11CF-B4D1-00805F6CBBEA}") return L"MPEG-2";
        if (up == L"{E436EB86-524F-11CE-9F53-0020AF0BA770}") return L"MPEG-1";
        if (up == L"{8D2D71CB-243F-45E3-B2D8-5FD7967EC09B}") return L"H.264";
        // MFVideoFormat_Base: {XXXXXXXX-0000-0010-8000-00AA00389B71}
        if (up.compare(9, 29, L"-0000-0010-8000-00AA00389B71}") == 0) {
            uint32_t fccVal = 0;
            if (swscanf_s(up.c_str() + 1, L"%8x", &fccVal) == 1) {
                char fcc[4] = {
                    (char)(fccVal & 0xFF),
                    (char)((fccVal >> 8) & 0xFF),
                    (char)((fccVal >> 16) & 0xFF),
                    (char)((fccVal >> 24) & 0xFF)
                };
                std::wstring mapped = MapFourCCToCodec(fcc);
                if (!mapped.empty()) return mapped;
                // Fallback: printable 4-char FourCC
                bool printable = true;
                for (int i = 0; i < 4; ++i) {
                    if ((unsigned char)fcc[i] < 0x20 || (unsigned char)fcc[i] > 0x7E) {
                        printable = false;
                        break;
                    }
                }
                if (printable) {
                    std::wstring s;
                    for (int i = 0; i < 4; ++i)
                        if (fcc[i] != ' ') s.push_back((wchar_t)fcc[i]);
                    if (!s.empty()) return s;
                }
            }
        }
        return L"";
    }

    if (up.find(L"HEVC") != std::wstring::npos || up.find(L"H265") != std::wstring::npos || up.find(L"H.265") != std::wstring::npos) return L"HEVC";
    if (up.find(L"H264") != std::wstring::npos || up.find(L"H.264") != std::wstring::npos || up.find(L"AVC") != std::wstring::npos)  return L"H.264";
    if (up.find(L"AV01") != std::wstring::npos || up.find(L"AV1") != std::wstring::npos)   return L"AV1";
    if (up.find(L"VP9")  != std::wstring::npos || up.find(L"VP09") != std::wstring::npos)  return L"VP9";
    if (up.find(L"VP8")  != std::wstring::npos || up.find(L"VP08") != std::wstring::npos)  return L"VP8";
    if (up.find(L"PRORES") != std::wstring::npos) return L"ProRes";
    if (up.find(L"MPEG-4") != std::wstring::npos || up.find(L"MP4V") != std::wstring::npos) return L"MPEG-4";
    if (up.find(L"MPEG-2") != std::wstring::npos || up.find(L"MPG2") != std::wstring::npos) return L"MPEG-2";
    if (up.find(L"VC-1")   != std::wstring::npos || up.find(L"WVC1") != std::wstring::npos) return L"VC-1";
    if (raw.size() <= 24) return raw;
    return L"";
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 2: Utility helpers
// ═══════════════════════════════════════════════════════════════════════════════

// Returns true if the file at `path` is safe to read synchronously on the
// Explorer UI thread, and populates `outStamp` (zero extra I/O for normal files).
// - Local fixed & removable drives: allowed
// - Network drives (UNC & mapped DRIVE_REMOTE): skipped to prevent UI freezes
// - Cloud-only placeholders (OFFLINE / RECALL_ON_OPEN / RECALL_ON_DATA_ACCESS): skipped
// - Local symlinks / junctions: allowed after verifying target is local and non-cloud
static bool IsSafeToParse(const std::wstring& path, FileStamp& outStamp)
{
    if (path.empty() || path.length() < 3) return false;

    // Skip UNC network paths (\\server\share\...)
    if (path[0] == L'\\' && path[1] == L'\\')
        return false;

    {
        wchar_t root[4] = { path[0], L':', L'\\', L'\0' };
        UINT driveType  = GetDriveTypeW(root);
        if (driveType != DRIVE_FIXED && driveType != DRIVE_REMOVABLE)
            return false;
    }

    constexpr DWORD kCloudFlags =
        FILE_ATTRIBUTE_OFFLINE |
        FILE_ATTRIBUTE_RECALL_ON_OPEN |
        FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;

    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
        return false;
    if (fad.dwFileAttributes == INVALID_FILE_ATTRIBUTES) return false;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    if (fad.dwFileAttributes & kCloudFlags)              return false;

    if (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        // Local symlink/reparse point (non-cloud): resolve target attributes safely
        // without triggering data recall (FILE_READ_ATTRIBUTES only).
        HANDLE hTarget = CreateFileW(
            path.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hTarget == INVALID_HANDLE_VALUE)
            return false;

        bool ok = false;
        wchar_t finalPath[MAX_PATH] = {};
        DWORD finalLen = GetFinalPathNameByHandleW(hTarget, finalPath, MAX_PATH, FILE_NAME_NORMALIZED);
        bool targetIsLocal = false;
        if (finalLen > 0 && finalLen < MAX_PATH) {
            // Skip symlinks pointing to UNC shares (\\?\UNC\...) or remote drives
            if (wcsncmp(finalPath, L"\\\\?\\UNC\\", 8) != 0) {
                const wchar_t* driveStart = (wcsncmp(finalPath, L"\\\\?\\", 4) == 0) ? (finalPath + 4) : finalPath;
                if (driveStart[0] && driveStart[1] == L':') {
                    wchar_t tRoot[4] = { driveStart[0], L':', L'\\', L'\0' };
                    UINT tType = GetDriveTypeW(tRoot);
                    targetIsLocal = (tType == DRIVE_FIXED || tType == DRIVE_REMOVABLE);
                }
            }
        }

        if (targetIsLocal) {
            BY_HANDLE_FILE_INFORMATION bhfi = {};
            if (GetFileInformationByHandle(hTarget, &bhfi) &&
                !(bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(bhfi.dwFileAttributes & kCloudFlags))
            {
                outStamp.lastWriteTime = bhfi.ftLastWriteTime;
                outStamp.sizeHigh      = bhfi.nFileSizeHigh;
                outStamp.sizeLow       = bhfi.nFileSizeLow;
                outStamp.isSymlink     = true;
                ok = true;
            }
        }
        CloseHandle(hTarget);
        return ok;
    }

    outStamp.lastWriteTime = fad.ftLastWriteTime;
    outStamp.sizeHigh      = fad.nFileSizeHigh;
    outStamp.sizeLow       = fad.nFileSizeLow;
    outStamp.isSymlink     = false;
    return true;
}

// Strips Unicode LTR/RTL directional marks (U+200E, U+200F) that Windows
// appends to formatted date strings.
static std::wstring CleanPropString(LPCWSTR src)
{
    if (!src) return L"";
    std::wstring s(src);
    s.erase(std::remove(s.begin(), s.end(), L'\x200e'), s.end());
    s.erase(std::remove(s.begin(), s.end(), L'\x200f'), s.end());
    return s;
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 3: Selection path discovery
// ═══════════════════════════════════════════════════════════════════════════════

// Extracts the filesystem path of the single selected item from an IShellBrowser.
// Uses IFolderView2::GetSelection — avoids IDataObject round-trip.
// GetSelection(FALSE) prevents the folder itself from being returned when
// nothing is selected.
// Returns empty string if zero or more than one item is selected.
static std::wstring ExtractPathFromBrowser(IShellBrowser* pSB)
{
    if (!pSB) return L"";
    IShellView* pSV = nullptr;
    if (FAILED(pSB->QueryActiveShellView(&pSV)) || !pSV) return L"";

    std::wstring path;
    IFolderView2* pFV2 = nullptr;
    if (SUCCEEDED(pSV->QueryInterface(IID_IFolderView2, (void**)&pFV2)) && pFV2) {
        IShellItemArray* pIA = nullptr;
        if (SUCCEEDED(pFV2->GetSelection(FALSE, &pIA)) && pIA) {
            DWORD cnt = 0;
            pIA->GetCount(&cnt);
            if (cnt == 1) {
                IShellItem* pItem = nullptr;
                if (SUCCEEDED(pIA->GetItemAt(0, &pItem)) && pItem) {
                    LPWSTR ps = nullptr;
                    if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &ps)) && ps) {
                        // Skip directories — status bar uses a different path for them
                        DWORD attr = GetFileAttributesW(ps);
                        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
                            path = ps;
                        CoTaskMemFree(ps);
                    }
                    pItem->Release();
                }
            }
            pIA->Release();
        }
        pFV2->Release();
    }
    pSV->Release();
    return path;
}

// Attempts to send CWM_GETISHELLBROWSER to a window of a known-safe class.
// Guards:
//   1. Thread ID — only windows belonging to the current thread; prevents
//      cross-process or cross-window-station SendMessage to a foreign Explorer.
//   2. Class name — only CabinetWClass / ShellTabWindowClass; these are the
//      only classes known to handle WM_USER+7 correctly.
static IShellBrowser* SafeGetShellBrowser(HWND h)
{
    if (!h) return nullptr;
    // Guard 1: must belong to the current process.
    // PSFormatForDisplayAlloc fires on a shell worker thread, not the GUI thread,
    // so GetCurrentThreadId() never matches the window's thread. Process-ID check
    // is sufficient to prevent sending CWM_GETISHELLBROWSER to other processes.
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId())
        return nullptr;
    // Guard 2: must be a known-safe class
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    if (_wcsicmp(cls, L"CabinetWClass")      != 0 &&
        _wcsicmp(cls, L"ShellTabWindowClass") != 0)
        return nullptr;
    return (IShellBrowser*)SendMessageW(h, CWM_GETISHELLBROWSER, 0, 0);
}

// Finds the path of the currently selected file in the Explorer window that
// triggered the current PSFormatForDisplayAlloc call.
//
// PSFormatForDisplayAlloc may fire on a shell worker thread (not the GUI thread
// that owns the Explorer window), so GetGUIThreadInfo may return no window.
// GetForegroundWindow() is the reliable cross-thread fallback: it returns the
// single window the user is actively interacting with, which is the Explorer
// window whose status bar is being updated.
//
// We deliberately do NOT enumerate all CabinetWClass windows: that would risk
// reading a selection from a different Explorer window, which is worse than
// showing nothing.
//
// Strategy 1: Walk up the focus-window hierarchy (safe classes only).
//             GetGUIThreadInfo is tried first; GetForegroundWindow as fallback.
// Strategy 2: ShellTabWindowClass children of the same root window.
//             Covers address bar / search box focus with a tab selection.
// No cross-window fallback. If neither strategy finds a selection, we return
// empty and the status bar shows only the file size (normal Explorer behaviour).
static std::wstring GetSelectedFilePath()
{
    // Prefer the focused window of the current thread (works when called on the
    // UI thread). Fall back to the system foreground window (works from any thread).
    HWND hFocus = NULL;
    GUITHREADINFO gti = {};
    gti.cbSize = sizeof(GUITHREADINFO);
    if (GetGUIThreadInfo(GetCurrentThreadId(), &gti))
        hFocus = gti.hwndFocus ? gti.hwndFocus : gti.hwndActive;
    if (!hFocus) {
        hFocus = GetForegroundWindow();
    }
    if (!hFocus) return L"";

    // Strategy 1: walk up the focus chain, safe-class only
    for (HWND h = hFocus; h; h = GetParent(h)) {
        IShellBrowser* pSB = SafeGetShellBrowser(h);
        if (pSB) {
            std::wstring p = ExtractPathFromBrowser(pSB);
            if (!p.empty()) return p;
        }
    }

    // Strategy 2: visible (active) ShellTabWindowClass child of the same root window.
    // Checking IsWindowVisible prevents reading a background tab's selection in
    // multi-tab Windows 11 Explorer windows.
    HWND hRoot = GetAncestor(hFocus, GA_ROOT);
    if (hRoot) {
        HWND hTab = NULL;
        while ((hTab = FindWindowExW(hRoot, hTab, L"ShellTabWindowClass", NULL)) != NULL) {
            if (!IsWindowVisible(hTab))
                continue;
            IShellBrowser* pSB = SafeGetShellBrowser(hTab);
            if (pSB) {
                std::wstring p = ExtractPathFromBrowser(pSB);
                if (!p.empty()) return p;
            }
        }
    }

    return L"";
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 4: Metadata suffix builder
// ═══════════════════════════════════════════════════════════════════════════════

static bool IsVideoExtension(const std::wstring& ext)
{
    return ext == L"mp4"  || ext == L"mkv"  || ext == L"webm" || ext == L"avi"  ||
           ext == L"mov"  || ext == L"wmv"  || ext == L"m4v"  || ext == L"flv"  ||
           ext == L"ts"   || ext == L"m2ts" || ext == L"mts"  || ext == L"mpg"  ||
           ext == L"mpeg" || ext == L"3gp"  || ext == L"ogv"  || ext == L"rmvb" ||
           ext == L"vob"  || ext == L"asf"  || ext == L"f4v"  || ext == L"mxf";
}

// Builds the status-bar suffix for `filePath`. Called at most once per unique
// (path, mtime, size) version (results are cached by the caller).
//
// Display order (left to right, after native File Size):
//   - Images : File Type | Date Modified | Dimensions
//   - Videos : File Type | Date Modified | Duration (HH:MM:SS) | Dimensions
//              | Video Codec | Frame Rate | Total Bitrate (kbps)
//   - Audio  : File Type | Date Modified | Duration (HH:MM:SS) | Bitrate (kbps)
//   - Others : File Type | Date Modified
static std::wstring BuildMetadataSuffix(const std::wstring& filePath)
{
    IShellItem2* pItem2 = nullptr;
    if (FAILED(SHCreateItemFromParsingName(
            filePath.c_str(), nullptr, IID_PPV_ARGS(&pItem2))) || !pItem2)
        return L"";

    // Extension for video classification fallback
    std::wstring ext;
    size_t dot = filePath.find_last_of(L'.');
    if (dot != std::wstring::npos) {
        ext = filePath.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    }

    // Helper: format a PROPERTYKEY via Windows' own PSFormatForDisplayAlloc
    // so output matches Explorer Properties → Details verbatim in the user's locale.
    auto formatProp = [&](REFPROPERTYKEY pkey) -> std::wstring {
        PROPVARIANT pv; PropVariantInit(&pv);
        std::wstring out;
        if (SUCCEEDED(pItem2->GetProperty(pkey, &pv)) && pv.vt != VT_EMPTY) {
            LPWSTR psz = nullptr;
            if (SUCCEEDED(g_origPSF(pkey, pv, PDFF_DEFAULT, &psz)) && psz) {
                out = CleanPropString(psz);
                CoTaskMemFree(psz);
            }
            PropVariantClear(&pv);
        }
        return out;
    };

    // 1. Date Modified (follows Windows regional format & timezone)
    std::wstring dateStr = formatProp(PKEY_DateModified);

    // 2. Duration (formatted by Windows Property System, e.g. 00:00:45 / 02:31:25)
    ULONGLONG duration100ns = 0;
    bool hasDuration = SUCCEEDED(pItem2->GetUInt64(PKEY_Media_Duration, &duration100ns))
                       && duration100ns > 0;
    std::wstring durStr = hasDuration ? formatProp(PKEY_Media_Duration) : L"";

    // 3. Dimensions (Image or Video, unified with PKEY_Image_Dimensions "W x H" style)
    std::wstring dimStr;
    bool hasVideoDims = false;
    {
        LPWSTR pszDim = nullptr;
        if (SUCCEEDED(pItem2->GetString(PKEY_Image_Dimensions, &pszDim)) && pszDim) {
            dimStr = CleanPropString(pszDim);
            CoTaskMemFree(pszDim);
        }
        if (dimStr.empty()) {
            ULONG fw = 0, fh = 0;
            if (SUCCEEDED(pItem2->GetUInt32(PKEY_Video_FrameWidth,  &fw)) && fw > 0 &&
                SUCCEEDED(pItem2->GetUInt32(PKEY_Video_FrameHeight, &fh)) && fh > 0) {
                hasVideoDims = true;
                wchar_t buf[64];
                swprintf_s(buf, L"%u x %u", fw, fh);
                dimStr = buf;
            }
        }
    }

    // 4. Frame Rate (formatted via Windows Property System to match Properties → Details)
    ULONG fps1000 = 0;
    pItem2->GetUInt32(PKEY_Video_FrameRate, &fps1000);
    std::wstring fpsStr = (fps1000 > 0) ? formatProp(PKEY_Video_FrameRate) : L"";

    // 5. Video total bitrate & Audio bitrate (formatted via Windows Property System)
    ULONG videoTotalBps = 0;
    ULONG audioBps      = 0;
    pItem2->GetUInt32(PKEY_Video_TotalBitrate,    &videoTotalBps);
    pItem2->GetUInt32(PKEY_Audio_EncodingBitrate, &audioBps);
    std::wstring videoTotalBitrateStr = (videoTotalBps > 0) ? formatProp(PKEY_Video_TotalBitrate) : L"";
    std::wstring audioBitrateStr      = (audioBps > 0)      ? formatProp(PKEY_Audio_EncodingBitrate) : L"";

    // 6. Video codec (pure Windows Property System):
    //    Priority 1: PKEY_Video_Compression (Windows native codec GUID / name)
    //    Priority 2: PKEY_Video_FourCC (Windows native FourCC)
    std::wstring codecStr;
    bool isVideo = IsVideoExtension(ext) || hasVideoDims || fps1000 > 0 || videoTotalBps > 0;
    if (isVideo) {
        LPWSTR pszComp = nullptr;
        if (SUCCEEDED(pItem2->GetString(PKEY_Video_Compression, &pszComp)) && pszComp) {
            codecStr = MapCompressionPropToCodec(CleanPropString(pszComp));
            CoTaskMemFree(pszComp);
        }
        if (codecStr.empty()) {
            ULONG fourCC = 0;
            if (SUCCEEDED(pItem2->GetUInt32(PKEY_Video_FourCC, &fourCC)) && fourCC != 0) {
                char fcc[4] = {
                    (char)(fourCC & 0xFF),
                    (char)((fourCC >> 8) & 0xFF),
                    (char)((fourCC >> 16) & 0xFF),
                    (char)((fourCC >> 24) & 0xFF)
                };
                codecStr = MapFourCCToCodec(fcc);
            }
        }
    }

    // 7. File type description (shown first after native file size)
    std::wstring typeStr;
    {
        LPWSTR pszType = nullptr;
        if (SUCCEEDED(pItem2->GetString(PKEY_ItemTypeText, &pszType)) && pszType) {
            typeStr = CleanPropString(pszType);
            CoTaskMemFree(pszType);
        }
        if (typeStr.empty()) {
            SHFILEINFOW sfi = {};
            if (SHGetFileInfoW(filePath.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                               SHGFI_USEFILEATTRIBUTES | SHGFI_TYPENAME) && sfi.szTypeName[0])
                typeStr = CleanPropString(sfi.szTypeName);
        }
    }

    // ── Assemble final suffix in exact left-to-right order ───────────────────
    std::wstring sfx;
    const wchar_t* sep = kDividerSep;

    auto appendField = [&](const std::wstring& val) {
        if (!val.empty()) {
            sfx += sep;
            sfx += val;
        }
    };

    if (isVideo) {
        // Video: File Type → Date Modified → Duration → Dimensions
        //        → Codec → Frame Rate → Total Bitrate
        appendField(typeStr);
        appendField(dateStr);
        appendField(durStr);
        appendField(dimStr);
        appendField(codecStr);
        appendField(fpsStr);
        appendField(videoTotalBitrateStr);
    } else if (hasDuration) {
        // Audio: File Type → Date Modified → Duration → Bitrate
        appendField(typeStr);
        appendField(dateStr);
        appendField(durStr);
        appendField(audioBitrateStr);
    } else {
        // Image & general files: File Type → Date Modified → Dimensions (if image)
        appendField(typeStr);
        appendField(dateStr);
        appendField(dimStr);
    }

    pItem2->Release();
    return sfx;
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 5: PSFormatForDisplayAlloc hook
// ═══════════════════════════════════════════════════════════════════════════════

static bool TryGetPropVarSize(REFPROPVARIANT pv, ULONGLONG& outSize)
{
    switch (pv.vt) {
        case VT_UI8: outSize = pv.uhVal.QuadPart; return true;
        case VT_I8:  if (pv.hVal.QuadPart >= 0) { outSize = (ULONGLONG)pv.hVal.QuadPart; return true; } return false;
        case VT_UI4: outSize = pv.ulVal; return true;
        case VT_I4:  if (pv.lVal >= 0) { outSize = (ULONGLONG)pv.lVal; return true; } return false;
        default:     return false;
    }
}

HRESULT WINAPI Hook_PSF(REFPROPERTYKEY key, REFPROPVARIANT propvar,
                        PROPDESC_FORMAT_FLAGS pdff, PWSTR* ppszDisplay)
{
    HRESULT hr = g_origPSF(key, propvar, pdff, ppszDisplay);

    // Only intercept System.Size
    if (!IsSystemSize(key)) return hr;
    if (FAILED(hr) || !ppszDisplay || !*ppszDisplay) return hr;

    // ── Stack filter: identify the status bar call ────────────────────────────
    // The status bar path goes through SHELL32.dll.
    // The Details column path goes through explorerframe.dll — skip it.
    // Scan 8 frames to handle multiple chained Windhawk hooks cleanly.
    {
        void* frames[8] = {};
        CaptureStackBackTrace(1, 8, frames, nullptr);
        bool isStatusBar = false;
        for (int i = 0; i < 8 && frames[i]; ++i) {
            HMODULE hMod = nullptr;
            if (!GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    (LPCWSTR)frames[i], &hMod) || !hMod)
                continue;
            wchar_t modPath[MAX_PATH] = {};
            if (GetModuleFileNameW(hMod, modPath, MAX_PATH) == 0)
                continue;
            const wchar_t* name = wcsrchr(modPath, L'\\');
            name = name ? name + 1 : modPath;
            if (_wcsicmp(name, L"explorerframe.dll") == 0) return hr; // Details column
            if (_wcsicmp(name, L"SHELL32.dll")       == 0) { isStatusBar = true; break; }
        }
        if (!isStatusBar) return hr;
    }

    // ── Get selected file path ────────────────────────────────────────────────
    std::wstring path = GetSelectedFilePath();
    if (path.empty()) return hr;

    // ── Drive / cloud / symlink safety check + file stamp ────────────────────
    FileStamp stamp;
    if (!IsSafeToParse(path, stamp)) return hr;

    // Cross-check exact byte size against System.Size propvar to guarantee
    // we never attach metadata from the wrong file or background tab.
    ULONGLONG expectedSize = 0;
    if (TryGetPropVarSize(propvar, expectedSize)) {
        ULONGLONG actualSize = stamp.fileSize();
        if (expectedSize != actualSize && !(stamp.isSymlink && expectedSize == 0))
            return hr;
    }

    // ── O(1) LRU cache lookup (validates path + last-write time + file size) ─
    EnterCriticalSection(&g_cs);
    auto it = g_metaCache.find(path);
    if (it != g_metaCache.end() && it->second->stamp == stamp) {
        std::wstring cached = it->second->suffix;
        g_lruList.splice(g_lruList.end(), g_lruList, it->second);
        LeaveCriticalSection(&g_cs);
        if (cached.empty()) return hr;
        std::wstring full = std::wstring(*ppszDisplay) + cached;
        if (auto* s = (PWSTR)CoTaskMemAlloc((full.size() + 1) * sizeof(WCHAR))) {
            wcscpy_s(s, full.size() + 1, full.c_str());
            CoTaskMemFree(*ppszDisplay);
            *ppszDisplay = s;
        }
        return hr;
    }

    // Cache miss or stale entry — record generation before releasing lock
    uint64_t observedGen = g_cacheGen;
    LeaveCriticalSection(&g_cs);

    std::wstring suffix = BuildMetadataSuffix(path);

    EnterCriticalSection(&g_cs);
    it = g_metaCache.find(path);
    if (it == g_metaCache.end()) {
        if (g_metaCache.size() >= MAX_CACHE_SIZE && !g_lruList.empty()) {
            g_metaCache.erase(g_lruList.front().path);
            g_lruList.pop_front();
        }
        g_lruList.push_back(CacheItem{ path, stamp, suffix, ++g_cacheGen });
        auto lit = std::prev(g_lruList.end());
        g_metaCache.emplace(lit->path, lit);
    } else if (it->second->seq <= observedGen) {
        it->second->stamp  = stamp;
        it->second->suffix = suffix;
        it->second->seq    = ++g_cacheGen;
        g_lruList.splice(g_lruList.end(), g_lruList, it->second);
    }
    LeaveCriticalSection(&g_cs);

    if (suffix.empty()) return hr;

    std::wstring full = std::wstring(*ppszDisplay) + suffix;
    if (auto* s = (PWSTR)CoTaskMemAlloc((full.size() + 1) * sizeof(WCHAR))) {
        wcscpy_s(s, full.size() + 1, full.c_str());
        CoTaskMemFree(*ppszDisplay);
        *ppszDisplay = s;
    }
    return hr;
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 6B: Native faint vertical divider renderer (DrawTextW / DrawThemeTextEx)
// ═══════════════════════════════════════════════════════════════════════════════

static thread_local bool g_inDividerDraw = false;
static thread_local int  g_layoutAvailW  = 0;

// Small ring of known PropertyField* parents of our MetadataLabel elements
// (compared only by pointer identity against live elements in _UpdateDesiredSize,
// never dereferenced outside the call).
static CRITICAL_SECTION g_duiParentCs;
static void*            g_trackedParents[16] = {};
static size_t           g_trackedParentIdx   = 0;

static void TrackMetadataParent(void* pParent)
{
    if (!pParent) return;
    EnterCriticalSection(&g_duiParentCs);
    for (void* p : g_trackedParents) {
        if (p == pParent) {
            LeaveCriticalSection(&g_duiParentCs);
            return;
        }
    }
    g_trackedParents[g_trackedParentIdx % 16] = pParent;
    g_trackedParentIdx++;
    LeaveCriticalSection(&g_duiParentCs);
}

static bool IsTrackedMetadataParent(void* pElem)
{
    if (!pElem) return false;
    EnterCriticalSection(&g_duiParentCs);
    bool found = false;
    for (void* p : g_trackedParents) {
        if (p == pElem) { found = true; break; }
    }
    LeaveCriticalSection(&g_duiParentCs);
    return found;
}

static bool ExtractDividerPositions(
    LPCWSTR text, int cchText,
    std::wstring& outCleanText,
    std::vector<size_t>& outPositions)
{
    if (!text) return false;
    size_t len = (cchText < 0) ? wcslen(text) : (size_t)cchText;
    if (len == 0) return false;

    // Fast path: 99.99% of Explorer text does not contain kDividerSentinel
    const wchar_t* first = wmemchr(text, kDividerSentinel, len);
    if (!first) return false;

    outCleanText.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        if (text[i] == kDividerSentinel)
            outPositions.push_back(outCleanText.size());
        else
            outCleanText.push_back(text[i]);
    }
    return !outPositions.empty();
}

// Returns the usable pixel width for the selected-item metadata field inside
// the current Explorer window's StatusBarModuleInner, or 0 if unavailable.
static int GetExplorerStatusBarAvailWidth(HDC hdc)
{
    HWND hRoot = nullptr;
    if (HWND hDc = WindowFromDC(hdc)) {
        hRoot = GetAncestor(hDc, GA_ROOT);
    }
    if (!hRoot) {
        GUITHREADINFO gti = {};
        gti.cbSize = sizeof(GUITHREADINFO);
        if (GetGUIThreadInfo(GetCurrentThreadId(), &gti)) {
            HWND hAct = gti.hwndActive ? gti.hwndActive : gti.hwndFocus;
            if (hAct) hRoot = GetAncestor(hAct, GA_ROOT);
        }
    }
    if (!hRoot) {
        HWND hFg = GetForegroundWindow();
        if (hFg) hRoot = GetAncestor(hFg, GA_ROOT);
    }
    if (!hRoot) return 0;

    DWORD pid = 0;
    GetWindowThreadProcessId(hRoot, &pid);
    if (pid != GetCurrentProcessId()) return 0;

    wchar_t cls[64] = {};
    GetClassNameW(hRoot, cls, 64);
    if (_wcsicmp(cls, L"CabinetWClass") != 0) return 0;

    RECT rc = {};
    if (!GetClientRect(hRoot, &rc)) return 0;
    int winW = rc.right - rc.left;

    int dpiX = 96;
    if (hdc) {
        int d = GetDeviceCaps(hdc, LOGPIXELSX);
        if (d > 0) dpiX = d;
    } else if (HDC hScreen = GetDC(hRoot)) {
        int d = GetDeviceCaps(hScreen, LOGPIXELSX);
        if (d > 0) dpiX = d;
        ReleaseDC(hRoot, hScreen);
    }

    // Reserve horizontal space for sibling status-bar controls:
    // left "N items" + divider (~95rp), right ViewButtonsGroup + margins (~80rp).
    int reserve = MulDiv(175, dpiX, 96);
    int avail = winW - reserve;
    return (avail > 0) ? avail : 1;
}

static int GetEffectiveAvailWidth(HDC hdc)
{
    if (g_layoutAvailW > 0) return g_layoutAvailW;
    return GetExplorerStatusBarAvailWidth(hdc);
}

static int MeasureCleanPrefixWidth(
    HDC hdc,
    const std::wstring& cleanText,
    size_t count,
    UINT format,
    HTHEME hTheme,
    int iPartId,
    int iStateId)
{
    if (count == 0) return 0;
    RECT rc = {};
    UINT calcFlags = (format & ~(DT_CENTER | DT_RIGHT | DT_VCENTER | DT_BOTTOM |
                                 DT_END_ELLIPSIS | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS |
                                 DT_MODIFYSTRING)) | DT_CALCRECT | DT_SINGLELINE;
    if (hTheme && g_origGetThemeTextExtent) {
        if (SUCCEEDED(g_origGetThemeTextExtent(
                hTheme, hdc, iPartId, iStateId,
                cleanText.c_str(), (int)count, calcFlags, nullptr, &rc))) {
            return rc.right - rc.left;
        }
    }
    if (g_origDrawTextW) {
        g_origDrawTextW(hdc, cleanText.c_str(), (int)count, &rc, calcFlags);
        return rc.right - rc.left;
    }
    if (g_origGetTextExtentPoint32W) {
        SIZE sz = {};
        if (g_origGetTextExtentPoint32W(hdc, cleanText.c_str(), (int)count, &sz))
            return sz.cx;
    } else {
        SIZE sz = {};
        if (GetTextExtentPoint32W(hdc, cleanText.c_str(), (int)count, &sz))
            return sz.cx;
    }
    return 0;
}

// Progressively drops rightmost metadata segments (separated by kDividerSep =
// "   \u200B   ") until the remaining string fits within maxWidth.
// Always preserves segment 0 (native "N items selected  <size>").
static void TrimSegmentsToWidth(
    HDC hdc,
    std::wstring& cleanText,
    std::vector<size_t>& positions,
    int maxWidth,
    UINT format,
    HTHEME hTheme,
    int iPartId,
    int iStateId)
{
    if (maxWidth <= 0 || positions.empty()) return;

    size_t keepDivs = positions.size();
    size_t cutLen   = cleanText.size();

    while (keepDivs > 0) {
        int w = MeasureCleanPrefixWidth(hdc, cleanText, cutLen, format, hTheme, iPartId, iStateId);
        if (w <= maxWidth) break;
        --keepDivs;
        size_t sepCenter = positions[keepDivs];
        // kDividerSep has 3 leading spaces before the sentinel
        cutLen = (sepCenter >= 3) ? (sepCenter - 3) : 0;
    }

    if (keepDivs < positions.size()) {
        cleanText.resize(cutLen);
        positions.resize(keepDivs);
    }
}

static void PaintNativeDividers(
    HDC hdc,
    const std::wstring& cleanText,
    const std::vector<size_t>& positions,
    const RECT* lprc,
    UINT format,
    HTHEME hTheme,
    int iPartId,
    int iStateId,
    bool hasExplicitTextColor,
    COLORREF explicitTextColor)
{
    if (!hdc || !lprc || positions.empty()) return;
    if (lprc->right <= lprc->left || lprc->bottom <= lprc->top) return;

    auto measurePrefix = [&](size_t count) -> int {
        return MeasureCleanPrefixWidth(hdc, cleanText, count, format, hTheme, iPartId, iStateId);
    };

    int totalW = measurePrefix(cleanText.size());

    int baseX = lprc->left;
    if (format & DT_CENTER)
        baseX = lprc->left + ((lprc->right - lprc->left) - totalW) / 2;
    else if (format & DT_RIGHT)
        baseX = lprc->right - totalW;

    // Vertical bounds: match shell32.dll's FieldSeparatorInner height
    // (StatusBarModule 24rp minus 6rp top/bottom inset ≈ 13rp, e.g. 20px at 150% DPI),
    // vertically centered within lprc and clamped to its bounds.
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    if (dpiY <= 0) dpiY = 96;
    int divH = MulDiv(13, dpiY, 96);
    if (divH < 8) divH = 8;

    int midY = (lprc->top + lprc->bottom) / 2;
    int topY = midY - divH / 2;
    int botY = topY + divH;
    if (topY < lprc->top)    topY = lprc->top;
    if (botY > lprc->bottom) botY = lprc->bottom;
    int drawH = botY - topY;
    if (drawH <= 0) return;

    bool truncated = (totalW > (lprc->right - lprc->left)) &&
                     (format & (DT_END_ELLIPSIS | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS));
    int maxDivX = truncated ? (lprc->right - 14) : (lprc->right - 1);

    // Render via Windows' exact native visual style used by shell32.dll:
    // dtb(ShellStatusBarSeparator, 1, 0).
    if (g_pfnOpenThemeData && g_pfnCloseThemeData && g_pfnDrawThemeBackground) {
        HWND hwnd = WindowFromDC(hdc);
        HTHEME hSepTheme = g_pfnOpenThemeData(hwnd, L"ShellStatusBarSeparator");
        if (!hSepTheme && hwnd)
            hSepTheme = g_pfnOpenThemeData(nullptr, L"ShellStatusBarSeparator");
        if (hSepTheme) {
            int lineW = 1;
            if (g_pfnGetThemePartSize) {
                SIZE partSz = {};
                if (SUCCEEDED(g_pfnGetThemePartSize(hSepTheme, hdc, 1, 0, nullptr, TS_TRUE, &partSz)) &&
                    partSz.cx > 0) {
                    lineW = partSz.cx;
                }
            }
            for (size_t pos : positions) {
                int xOff = measurePrefix(pos);
                int divX = baseX + xOff;
                if (divX >= lprc->left && divX + lineW <= maxDivX + 1) {
                    RECT rcLine = { divX, topY, divX + lineW, botY };
                    g_pfnDrawThemeBackground(hSepTheme, hdc, 1, 0, &rcLine, nullptr);
                }
            }
            g_pfnCloseThemeData(hSepTheme);
            return;
        }
    }

    // Fallback for Classic / unthemed / High-Contrast mode: subtle 1px hairline
    COLORREF tc = hasExplicitTextColor ? explicitTextColor : GetTextColor(hdc);
    int lum = (GetRValue(tc) * 299 + GetGValue(tc) * 587 + GetBValue(tc) * 114) / 1000;
    bool darkTheme = (lum >= 128);

    BYTE alpha = 32;
    BYTE rgb   = darkTheme ? alpha : 0; // premultiplied BGRA

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = 1;
    bmi.bmiHeader.biHeight      = -1;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    DWORD* pBits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void**)&pBits, nullptr, 0);
    if (!hBmp || !pBits) {
        if (hBmp) DeleteObject(hBmp);
        return;
    }
    *pBits = ((DWORD)alpha << 24) | ((DWORD)rgb << 16) | ((DWORD)rgb << 8) | (DWORD)rgb;

    HDC memDC = CreateCompatibleDC(hdc);
    if (!memDC) {
        DeleteObject(hBmp);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(memDC, hBmp);

    BLENDFUNCTION bf = {};
    bf.BlendOp             = AC_SRC_OVER;
    bf.BlendFlags          = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat         = AC_SRC_ALPHA;

    for (size_t pos : positions) {
        int xOff = measurePrefix(pos);
        int divX = baseX + xOff;
        if (divX >= lprc->left && divX < maxDivX) {
            GdiAlphaBlend(hdc, divX, topY, 1, drawH, memDC, 0, 0, 1, 1, bf);
        }
    }

    SelectObject(memDC, oldBmp);
    DeleteDC(memDC);
    DeleteObject(hBmp);
}

int WINAPI Hook_DrawTextW(HDC hdc, LPCWSTR lpchText, int cchText, LPRECT lprc, UINT format)
{
    if (g_inDividerDraw)
        return g_origDrawTextW(hdc, lpchText, cchText, lprc, format);

    std::wstring cleanText;
    std::vector<size_t> positions;
    if (!ExtractDividerPositions(lpchText, cchText, cleanText, positions))
        return g_origDrawTextW(hdc, lpchText, cchText, lprc, format);

    g_inDividerDraw = true;

    int availW = GetEffectiveAvailWidth(hdc);
    if (format & DT_CALCRECT) {
        if (availW > 0)
            TrimSegmentsToWidth(hdc, cleanText, positions, availW, format, nullptr, 0, 0);
        int ret = g_origDrawTextW(hdc, cleanText.c_str(), (int)cleanText.size(), lprc, format);
        g_inDividerDraw = false;
        return ret;
    }

    int maxW = (lprc && lprc->right > lprc->left) ? ((lprc->right - lprc->left) + 2) : 0;
    if (availW > 0 && (maxW <= 0 || availW < maxW))
        maxW = availW;
    if (maxW > 0)
        TrimSegmentsToWidth(hdc, cleanText, positions, maxW, format, nullptr, 0, 0);

    int ret = (format & DT_MODIFYSTRING)
        ? g_origDrawTextW(hdc, lpchText, cchText, lprc, format)
        : g_origDrawTextW(hdc, cleanText.c_str(), (int)cleanText.size(), lprc, format);
    if (ret != 0) {
        PaintNativeDividers(hdc, cleanText, positions, lprc, format,
                            nullptr, 0, 0, false, 0);
    }
    g_inDividerDraw = false;
    return ret;
}

BOOL WINAPI Hook_GetTextExtentPoint32W(HDC hdc, LPCWSTR lpString, int c, LPSIZE psizl)
{
    if (g_inDividerDraw)
        return g_origGetTextExtentPoint32W(hdc, lpString, c, psizl);

    std::wstring cleanText;
    std::vector<size_t> positions;
    if (!ExtractDividerPositions(lpString, c, cleanText, positions))
        return g_origGetTextExtentPoint32W(hdc, lpString, c, psizl);

    g_inDividerDraw = true;
    int availW = GetEffectiveAvailWidth(hdc);
    if (availW > 0)
        TrimSegmentsToWidth(hdc, cleanText, positions, availW, DT_SINGLELINE, nullptr, 0, 0);
    BOOL ret = g_origGetTextExtentPoint32W(hdc, cleanText.c_str(), (int)cleanText.size(), psizl);
    g_inDividerDraw = false;
    return ret;
}

SIZE* __fastcall Hook_DuiUpdateDesiredSize(
    void* pElem, SIZE* outSize, int cxConstraint, int cyConstraint, void* psrf)
{
    if (pElem && g_pfnDuiInvalidateCachedDS) {
        // 1. If this is a tracked PropertyField parent, invalidate its cached
        //    desired size so it re-measures its child MetadataLabel on resize.
        if (IsTrackedMetadataParent(pElem)) {
            g_pfnDuiInvalidateCachedDS(pElem);
            return g_origDuiUpdateDesiredSize(pElem, outSize, cxConstraint, cyConstraint, psrf);
        }

        // 2. If this element's content string contains our sentinel, invalidate
        //    its cached desired size and pass the live available width down.
        if (g_pfnDuiGetContentString) {
            void* pVal = nullptr;
            PCWSTR content = g_pfnDuiGetContentString(pElem, &pVal);
            bool isOurs = (content && wcschr(content, kDividerSentinel) != nullptr);
            if (pVal && g_pfnDuiValueRelease)
                g_pfnDuiValueRelease(pVal);

            if (isOurs) {
                if (g_pfnDuiGetParent) {
                    if (void* pParent = g_pfnDuiGetParent(pElem)) {
                        TrackMetadataParent(pParent);
                        if (void* pGrandParent = g_pfnDuiGetParent(pParent))
                            TrackMetadataParent(pGrandParent);
                    }
                }
                g_pfnDuiInvalidateCachedDS(pElem);

                int availW = GetExplorerStatusBarAvailWidth(nullptr);
                if (cxConstraint > 0 && cxConstraint < 10000) {
                    if (availW <= 0 || cxConstraint < availW)
                        availW = cxConstraint;
                }
                int prevAvail = g_layoutAvailW;
                g_layoutAvailW = availW;
                SIZE* res = g_origDuiUpdateDesiredSize(pElem, outSize, cxConstraint, cyConstraint, psrf);
                g_layoutAvailW = prevAvail;
                return res;
            }
        }
    }

    return g_origDuiUpdateDesiredSize(pElem, outSize, cxConstraint, cyConstraint, psrf);
}

HRESULT WINAPI Hook_GetThemeTextExtent(
    HTHEME hTheme, HDC hdc, int iPartId, int iStateId,
    LPCWSTR pszText, int cchCharCount, DWORD dwTextFlags,
    LPCRECT pBoundingRect, LPRECT pExtentRect)
{
    if (g_inDividerDraw)
        return g_origGetThemeTextExtent(hTheme, hdc, iPartId, iStateId,
                                        pszText, cchCharCount, dwTextFlags,
                                        pBoundingRect, pExtentRect);

    std::wstring cleanText;
    std::vector<size_t> positions;
    if (!ExtractDividerPositions(pszText, cchCharCount, cleanText, positions))
        return g_origGetThemeTextExtent(hTheme, hdc, iPartId, iStateId,
                                        pszText, cchCharCount, dwTextFlags,
                                        pBoundingRect, pExtentRect);

    g_inDividerDraw = true;
    int availW = GetEffectiveAvailWidth(hdc);
    if (availW > 0)
        TrimSegmentsToWidth(hdc, cleanText, positions, availW, dwTextFlags, hTheme, iPartId, iStateId);
    HRESULT hr = g_origGetThemeTextExtent(hTheme, hdc, iPartId, iStateId,
                                          cleanText.c_str(), (int)cleanText.size(), dwTextFlags,
                                          pBoundingRect, pExtentRect);
    g_inDividerDraw = false;
    return hr;
}

HRESULT WINAPI Hook_DrawThemeTextEx(
    HTHEME hTheme, HDC hdc, int iPartId, int iStateId,
    LPCWSTR pszText, int cchText, DWORD dwTextFlags,
    LPRECT pRect, const DTTOPTS* pOptions)
{
    if (g_inDividerDraw)
        return g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId,
                                     pszText, cchText, dwTextFlags, pRect, pOptions);

    std::wstring cleanText;
    std::vector<size_t> positions;
    if (!ExtractDividerPositions(pszText, cchText, cleanText, positions))
        return g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId,
                                     pszText, cchText, dwTextFlags, pRect, pOptions);

    bool isCalc = (dwTextFlags & DT_CALCRECT) ||
                  (pOptions && (pOptions->dwFlags & DTT_CALCRECT));

    g_inDividerDraw = true;

    int availW = GetEffectiveAvailWidth(hdc);
    if (isCalc) {
        if (availW > 0)
            TrimSegmentsToWidth(hdc, cleanText, positions, availW, dwTextFlags, hTheme, iPartId, iStateId);
        HRESULT hr = g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId,
                                           cleanText.c_str(), (int)cleanText.size(),
                                           dwTextFlags, pRect, pOptions);
        g_inDividerDraw = false;
        return hr;
    }

    int maxW = (pRect && pRect->right > pRect->left) ? ((pRect->right - pRect->left) + 2) : 0;
    if (availW > 0 && (maxW <= 0 || availW < maxW))
        maxW = availW;
    if (maxW > 0)
        TrimSegmentsToWidth(hdc, cleanText, positions, maxW, dwTextFlags, hTheme, iPartId, iStateId);

    HRESULT hr = (dwTextFlags & DT_MODIFYSTRING)
        ? g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId,
                                pszText, cchText, dwTextFlags, pRect, pOptions)
        : g_origDrawThemeTextEx(hTheme, hdc, iPartId, iStateId,
                                cleanText.c_str(), (int)cleanText.size(),
                                dwTextFlags, pRect, pOptions);
    if (SUCCEEDED(hr)) {
        bool hasColor = pOptions && (pOptions->dwFlags & DTT_TEXTCOLOR);
        COLORREF cr = hasColor ? pOptions->crText : 0;
        PaintNativeDividers(hdc, cleanText, positions, pRect, dwTextFlags,
                            hTheme, iPartId, iStateId, hasColor, cr);
    }
    g_inDividerDraw = false;
    return hr;
}

// ═══════════════════════════════════════════════════════════════════════════════
// BLOCK 6: Mod lifecycle
// ═══════════════════════════════════════════════════════════════════════════════

BOOL Wh_ModInit()
{
    Wh_Log(L"Wh_ModInit: starting");

    InitializeCriticalSection(&g_cs);
    InitializeCriticalSection(&g_duiParentCs);

    HMODULE hPS = GetModuleHandleW(L"propsys.dll");
    if (!hPS) hPS = LoadLibraryW(L"propsys.dll");
    if (!hPS) { Wh_Log(L"Wh_ModInit: FAILED — propsys.dll not found"); return FALSE; }

    void* pfn = (void*)GetProcAddress(hPS, "PSFormatForDisplayAlloc");
    if (!pfn) { Wh_Log(L"Wh_ModInit: FAILED — PSFormatForDisplayAlloc not found"); return FALSE; }

    Wh_SetFunctionHook(pfn, (void*)Hook_PSF, (void**)&g_origPSF);

    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        if (void* pfnDT = (void*)GetProcAddress(hUser32, "DrawTextW"))
            Wh_SetFunctionHook(pfnDT, (void*)Hook_DrawTextW, (void**)&g_origDrawTextW);
    }

    if (HMODULE hGdi32 = GetModuleHandleW(L"gdi32.dll")) {
        if (void* pfnGTE32 = (void*)GetProcAddress(hGdi32, "GetTextExtentPoint32W"))
            Wh_SetFunctionHook(pfnGTE32, (void*)Hook_GetTextExtentPoint32W, (void**)&g_origGetTextExtentPoint32W);
    }

    HMODULE hUxTheme = GetModuleHandleW(L"uxtheme.dll");
    if (!hUxTheme) hUxTheme = LoadLibraryW(L"uxtheme.dll");
    if (hUxTheme) {
        g_pfnOpenThemeData       = (OpenThemeData_t)GetProcAddress(hUxTheme, "OpenThemeData");
        g_pfnCloseThemeData      = (CloseThemeData_t)GetProcAddress(hUxTheme, "CloseThemeData");
        g_pfnDrawThemeBackground = (DrawThemeBackground_t)GetProcAddress(hUxTheme, "DrawThemeBackground");
        g_pfnGetThemePartSize    = (GetThemePartSize_t)GetProcAddress(hUxTheme, "GetThemePartSize");
        if (void* pfnGTE = (void*)GetProcAddress(hUxTheme, "GetThemeTextExtent"))
            Wh_SetFunctionHook(pfnGTE, (void*)Hook_GetThemeTextExtent, (void**)&g_origGetThemeTextExtent);
        if (void* pfnDTT = (void*)GetProcAddress(hUxTheme, "DrawThemeTextEx"))
            Wh_SetFunctionHook(pfnDTT, (void*)Hook_DrawThemeTextEx, (void**)&g_origDrawThemeTextEx);
    }

    HMODULE hDui = GetModuleHandleW(L"dui70.dll");
    if (!hDui) hDui = LoadLibraryW(L"dui70.dll");
    if (hDui) {
        g_pfnDuiGetContentString   = (DUI_GetContentString_t)GetProcAddress(hDui, "?GetContentString@Element@DirectUI@@QEAAPEBGPEAPEAVValue@2@@Z");
        g_pfnDuiValueRelease       = (DUI_ValueRelease_t)GetProcAddress(hDui, "?Release@Value@DirectUI@@QEAAXXZ");
        g_pfnDuiInvalidateCachedDS = (DUI_InvalidateCachedDS_t)GetProcAddress(hDui, "?_InvalidateCachedDSConstraints@Element@DirectUI@@KAXPEAV12@@Z");
        g_pfnDuiGetParent          = (DUI_GetParent_t)GetProcAddress(hDui, "?GetParent@Element@DirectUI@@QEAAPEAV12@XZ");
        if (void* pfnUDS = (void*)GetProcAddress(hDui, "?_UpdateDesiredSize@Element@DirectUI@@QEAA?AUtagSIZE@@HHPEAVSurface@2@@Z")) {
            Wh_SetFunctionHook(pfnUDS, (void*)Hook_DuiUpdateDesiredSize, (void**)&g_origDuiUpdateDesiredSize);
        }
    }

    Wh_Log(L"Wh_ModInit: hooks set — OK");
    return TRUE;
}

void Wh_ModUninit()
{
    Wh_Log(L"Wh_ModUninit: unloading");
    EnterCriticalSection(&g_cs);
    g_metaCache.clear();
    g_lruList.clear();
    LeaveCriticalSection(&g_cs);
    DeleteCriticalSection(&g_cs);

    EnterCriticalSection(&g_duiParentCs);
    for (void*& p : g_trackedParents) p = nullptr;
    LeaveCriticalSection(&g_duiParentCs);
    DeleteCriticalSection(&g_duiParentCs);
}
