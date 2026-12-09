// Dropocalypse for Windows - window, low-latency swap chain, auto-hiding toolbar, settings.
//
// Portable: a single .exe, no installer, no admin rights (the manifest requests "asInvoker").
// Settings and the saved logo live in %APPDATA%\Dropocalypse.

#include "audio.h"
#include "core_logic.h"
#include "key_bindings.h"
#include "log.h"
#include "whats_new_notes.h"
#include "recorder.h"
#include "renderer.h"
#include "milkdrop.h"
#include "milkdrop_bundled.h"
#include "logo_background.h"
#include "remote_json.h"
#include "remote_server.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wrl/client.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "ui3d.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <functional>
#include <ctime>
#include <mutex>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <filesystem>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

using Microsoft::WRL::ComPtr;

// ---------------------------------------------------------------------------------------------
// Settings (UTF-8 "key=value" file in %APPDATA%\Dropocalypse\settings.ini)
// ---------------------------------------------------------------------------------------------

struct AppSettings {
    RenderSettings r;
    CornerLogoInfo corners[kCornerCount];   // venue / sponsor logos in the corners
    bool cornersEnabled = false;            // the "Corner logos" checkbox: shows them and their settings
    std::string audioSource = "loop:"; // default: what the PC is playing
    float sensitivity = audio_tuning::kDefaultSensitivity;
    float beatThreshold = audio_tuning::kDefaultBeatThreshold;
    std::vector<OverlayItemInfo> items; // logos and text, left to right (top to bottom in portrait)
    bool checkForUpdates = true;      // ask GitHub for a newer version once a day
    long long lastUpdateCheck = 0;    // unix time of the last successful check
    std::string latestVersion;        // newest version GitHub reported
    std::string latestUrl;            // its release page
    long long updateSnoozeUntil = 0;  // "Ignore for 24 hours": hide the toolbar button until then
    bool privacyNoticeSeen = false;   // first-run notice about the update check has been answered
    std::string whatsNewLastSeen;     // version whose What's New notes were last shown
    bool controlsDetached = false;    // toolbar lives in its own window (for a second screen)
    int recordQuality = 1;            // 0 = 720p, 1 = 1080p, 2 = 4K
    std::wstring recordFolder;        // empty = the Videos folder
    int frameCap = 0;                 // 0 = the display refresh, otherwise 30 or 60
    std::wstring milkFolder;          // the user's own MilkDrop presets (searched with subfolders)
    bool phoneRemote = false;         // serve the phone remote on the local network
    std::string phoneTokens;          // paired phones (comma separated), so they reconnect after a restart
    std::string phoneAddress;         // network address for the QR code; empty = automatic
};

static std::wstring appDataDir() {
    PWSTR raw = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw))) {
        dir = std::wstring(raw) + L"\\Dropocalypse";
        CoTaskMemFree(raw);
    } else {
        dir = L".\\Dropocalypse";
    }
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static std::string serialize(const AppSettings& s) {
    char buf[4096];
    const RenderSettings& r = s.r;
    std::snprintf(buf, sizeof(buf),
                  "sceneIndex=%d\nautoCycle=%d\ncycleSeconds=%.3f\nshowLogo=%d\nlogoSize=%.4f\npulse=%.4f\n"
                  "squash=%.4f\nbounce=%.4f\nslide=%.4f\nwobble=%.4f\nglow=%.4f\nlogoTint=%.4f\nlogoTrails=%d\n"
                  "beatFlash=%.4f\nbrightness=%.4f\nsensitivity=%.4f\nbeatThreshold=%.4f\n",
                  r.sceneIndex, r.autoCycle ? 1 : 0, r.cycleSeconds, r.showLogo ? 1 : 0, r.logoSize, r.pulse,
                  r.squash, r.bounce, r.slide, r.wobble, r.glow, r.logoTint, r.logoTrails ? 1 : 0, r.beatFlash,
                  r.brightness, s.sensitivity, s.beatThreshold);
    std::string out = buf;
    out += "cycleSkip=" + std::to_string(r.cycleSkip) + "\n";
    out += "layerWave=" + std::to_string(r.layers.wave) + "\n";
    out += "layerExplode=" + std::to_string(r.layers.explode) + "\n";
    out += "layerBands=" + std::to_string(r.layers.bands) + "\n";
    out += "layerScatter=" + std::to_string(r.layers.scatter) + "\n";
    out += std::string("cycleUserPresets=") + (r.cycleUserPresets ? "1" : "0") + "\n";
    out += "milkFolder=" + narrow(s.milkFolder) + "\n";
    out += "audioSource=" + s.audioSource + "\n";
    out += std::string("checkForUpdates=") + (s.checkForUpdates ? "1" : "0") + "\n";
    out += "lastUpdateCheck=" + std::to_string(s.lastUpdateCheck) + "\n";
    out += "latestVersion=" + s.latestVersion + "\n";
    out += "latestUrl=" + s.latestUrl + "\n";
    out += "updateSnoozeUntil=" + std::to_string(s.updateSnoozeUntil) + "\n";
    out += std::string("privacyNoticeSeen=") + (s.privacyNoticeSeen ? "1" : "0") + "\n";
    out += "whatsNewLastSeen=" + s.whatsNewLastSeen + "\n";
    out += std::string("controlsDetached=") + (s.controlsDetached ? "1" : "0") + "\n";
    out += "recordQuality=" + std::to_string(s.recordQuality) + "\n";
    out += "frameCap=" + std::to_string(s.frameCap) + "\n";
    out += std::string("portrait=") + (s.r.portrait ? "1" : "0") + "\n";
    out += "recordFolder=" + narrow(s.recordFolder) + "\n";
    out += std::string("phoneRemote=") + (s.phoneRemote ? "1" : "0") + "\n";
    out += "phoneTokens=" + s.phoneTokens + "\n";
    out += "phoneAddress=" + s.phoneAddress + "\n";
    out += serializeItems(s.items);
    out += serializeCorners(s.corners);
    out += std::string("cornersEnabled=") + (s.cornersEnabled ? "1" : "0") + "\n";
    return out;
}

/// Returns false when there was no settings file yet (a brand-new install).
static bool loadSettings(const std::wstring& path, AppSettings& s) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    std::map<std::string, std::string> kv;
    char line[2048];
    while (std::fgets(line, sizeof(line), f)) {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        auto eq = l.find('=');
        if (eq != std::string::npos) kv[l.substr(0, eq)] = l.substr(eq + 1);
    }
    std::fclose(f);

    auto num = [&](const char* k, float& v, float lo, float hi) {
        auto it = kv.find(k);
        if (it != kv.end()) v = std::min(hi, std::max(lo, std::strtof(it->second.c_str(), nullptr)));
    };
    auto flag = [&](const char* k, bool& v) {
        auto it = kv.find(k);
        if (it != kv.end()) v = it->second == "1";
    };
    RenderSettings& r = s.r;
    if (kv.count("sceneIndex")) r.sceneIndex = std::max(0, std::atoi(kv["sceneIndex"].c_str()));
    flag("autoCycle", r.autoCycle);
    if (kv.count("cycleSkip")) r.cycleSkip = (uint64_t)std::strtoull(kv["cycleSkip"].c_str(), nullptr, 10);
    flag("cycleUserPresets", r.cycleUserPresets);
    if (kv.count("milkFolder")) s.milkFolder = widen(kv["milkFolder"]);
    num("cycleSeconds", r.cycleSeconds, 5, 360);
    flag("showLogo", r.showLogo);
    num("logoSize", r.logoSize, 0.08f, 2.4f);
    num("pulse", r.pulse, 0, 1.5f);
    num("squash", r.squash, 0, 1.5f);
    num("bounce", r.bounce, 0, 1.5f);
    num("slide", r.slide, 0, 1.5f);
    num("wobble", r.wobble, 0, 1.5f);
    num("glow", r.glow, 0, 1.5f);
    num("logoTint", r.logoTint, 0, 1);
    flag("logoTrails", r.logoTrails);
    if (kv.count("layerMode") && !kv.count("layerWave")) { // 1.6.0 had one move at a time
        const int mode = std::atoi(kv["layerMode"].c_str());
        float* moves[4] = {&r.layers.wave, &r.layers.explode, &r.layers.bands, &r.layers.scatter};
        if (mode >= 1 && mode <= 4) *moves[mode - 1] = 50;
    }
    num("layerWave", r.layers.wave, 0, 100);
    num("layerExplode", r.layers.explode, 0, 100);
    num("layerBands", r.layers.bands, 0, 100);
    num("layerScatter", r.layers.scatter, 0, 100);
    num("beatFlash", r.beatFlash, 0, 1);
    num("brightness", r.brightness, 0.4f, 1.6f);
    num("sensitivity", s.sensitivity, audio_tuning::kSensitivitySliderMin, audio_tuning::kSensitivitySliderMax);
    num("beatThreshold", s.beatThreshold, audio_tuning::kBeatThresholdSliderMin, audio_tuning::kBeatThresholdSliderMax);
    if (kv.count("audioSource")) s.audioSource = kv["audioSource"];
    flag("checkForUpdates", s.checkForUpdates);
    if (kv.count("lastUpdateCheck")) s.lastUpdateCheck = std::atoll(kv["lastUpdateCheck"].c_str());
    if (kv.count("latestVersion")) s.latestVersion = kv["latestVersion"];
    if (kv.count("latestUrl")) s.latestUrl = kv["latestUrl"];
    if (kv.count("updateSnoozeUntil")) s.updateSnoozeUntil = std::atoll(kv["updateSnoozeUntil"].c_str());
    flag("privacyNoticeSeen", s.privacyNoticeSeen);
    if (kv.count("whatsNewLastSeen")) s.whatsNewLastSeen = kv["whatsNewLastSeen"];
    flag("controlsDetached", s.controlsDetached);
    flag("phoneRemote", s.phoneRemote);
    if (kv.count("phoneTokens")) s.phoneTokens = kv["phoneTokens"];
    if (kv.count("phoneAddress")) s.phoneAddress = kv["phoneAddress"];
    if (kv.count("recordQuality")) s.recordQuality = std::clamp(std::atoi(kv["recordQuality"].c_str()), 0, 2);
    if (kv.count("frameCap")) {
        int cap = std::atoi(kv["frameCap"].c_str());
        s.frameCap = (cap == 30 || cap == 60) ? cap : 0;
    }
    if (kv.count("portrait")) s.r.portrait = kv["portrait"] == "1";
    if (kv.count("recordFolder")) s.recordFolder = widen(kv["recordFolder"]);
    s.items = parseItems([&](const std::string& k, std::string& v) {
        auto it = kv.find(k);
        if (it == kv.end()) return false;
        v = it->second;
        return true;
    });
    parseCorners([&](const std::string& k, std::string& v) {
        auto it = kv.find(k);
        if (it == kv.end()) return false;
        v = it->second;
        return true;
    }, s.corners);
    if (kv.count("cornersEnabled")) s.cornersEnabled = kv["cornersEnabled"] == "1";
    return true;
}

static void writeFile(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || !f) return;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    std::fclose(f);
    if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    else DeleteFileW(tmp.c_str());
}

static void resetMotion(RenderSettings& r) {
    RenderSettings d;
    r.logoSize = d.logoSize; r.pulse = d.pulse; r.squash = d.squash; r.bounce = d.bounce; r.slide = d.slide;
    r.wobble = d.wobble; r.glow = d.glow; r.logoTrails = d.logoTrails; r.logoTint = d.logoTint;
    r.layers = d.layers;
    r.beatFlash = d.beatFlash; r.brightness = d.brightness;
}

// ---------------------------------------------------------------------------------------------
// App state
// ---------------------------------------------------------------------------------------------

struct App {
    HWND hwnd = nullptr;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain2> swapChain;
    ComPtr<ID3D11RenderTargetView> backbufferRTV;
    HANDLE frameWaitable = nullptr;
    int width = 0, height = 0;
    bool resizePending = false;
    bool occluded = false;
    double frameMs = 0;
    double lastPresent = 0;

    Renderer renderer;
    MilkdropHost milkHost;            // plays MilkDrop presets (projectM)
    MilkCatalog milkCatalog;          // bundled presets, then the user's folder
    bool milkRescan = true;           // look through the presets folder again
    AudioCapture audio;
    Recorder recorder;
    std::mutex recordMutex;
    std::wstring recordNotice;      // "Saved ..." / errors, shown for a few seconds
    double recordNoticeUntil = 0;
    std::wstring lastRecording;
    bool recordNoticePending = false;
    std::wstring pendingNotice;
    std::vector<AudioSource> sources;
    AppSettings settings;
    std::wstring dataDir, settingsPath;
    std::string lastSaved;
    std::wstring errorMessage;
    std::vector<LogoImage> itemImages; // one per settings.items entry, as the renderer shows them
    LogoImage cornerImages[kCornerCount]; // the corner logos' pictures (empty: none chosen)
    int pendingReplace = -1;           // the next chosen image replaces this item instead of adding one

    // Toolbar auto-hide.
    float dpi = 1.0f;
    bool fontsDirty = true;
    bool toolbarVisible = true;
    float toolbarAnim = 1.0f;
    double lastActivity = 0, lastMouseMove = 0;
    bool anyPopupOpen = false;
    bool settingsExisted = false;       // settings.ini was there at launch (not a first run)
    bool whatsNewOpen = false;          // the What's New window is showing
    std::vector<int> whatsNewShown;     // which kWhatsNew entries it lists
    bool pointerOverToolbar = false;

    // Detached controls window: its own Win32 window, swap chain and Dear ImGui context, so the
    // toolbar can sit on the main screen while the visuals run full screen on another display.
    float mainDpi = 1.0f;
    ImGuiContext* mainCtx = nullptr;
    HWND ctrlHwnd = nullptr;
    ImGuiContext* ctrlCtx = nullptr;
    ComPtr<IDXGISwapChain1> ctrlSwap;
    ComPtr<ID3D11RenderTargetView> ctrlRTV;
    int ctrlW = 0, ctrlH = 0;
    bool ctrlResizePending = false;
    float ctrlDpi = 1.0f;
    bool ctrlFontsDirty = true;
    int wantDetach = -1;          // deferred: 1 = open the controls window, 0 = close it

    // Full screen.
    bool fullscreen = false;
    WINDOWPLACEMENT prevPlacement{sizeof(WINDOWPLACEMENT)};
};

static App g;

// ---------------------------------------------------------------------------------------------
// Update check: one HTTPS request to GitHub for the latest release (at most once a day). If it's
// newer than this copy, the toolbar offers Update now. Nothing is downloaded until the user asks,
// and nothing about the user is sent.

static const char* kReleasesPage = "https://github.com/allenrobberson/dropocalypse/releases/latest";

struct UpdateState {
    std::mutex m;
    std::atomic<bool> checking{false};
    bool resultReady = false;
    bool userInitiated = false;
    bool ok = false;
    std::string version, url, error;
    std::string message;   // shown in the Updates menu after "Check now"
};
static UpdateState gUpdate;

static bool isDevVersion(const char* v) {
    return std::string(v).find("dev") != std::string::npos || std::string(v) == "0.0.0";
}

/// HTTPS GET of a full URL (redirects followed). `progress(done, total)` is optional.
static bool httpsGetUrl(const std::string& url, std::string& out, std::string& error, size_t maxBytes,
                        const std::function<void(uint64_t, uint64_t)>& progress = nullptr,
                        const wchar_t* extraHeaders = nullptr) {
    std::wstring wurl = widen(url);
    URL_COMPONENTS uc{sizeof(uc)};
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2047;
    wchar_t extra[2048] = {};
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2047;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        error = "Bad download address.";
        return false;
    }
    std::wstring fullPath = std::wstring(path) + extra;
    if (!isTrustedUpdateHost(narrow(host))) { error = "Refused to download from outside GitHub."; return false; }
    HINTERNET session = WinHttpOpen(L"Dropocalypse-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { error = "Couldn't start the network request."; return false; }
    WinHttpSetTimeouts(session, 10000, 10000, 20000, 30000);
    HINTERNET connect = WinHttpConnect(session, host, uc.nPort, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", fullPath.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                : nullptr;
    bool ok = request &&
              WinHttpSendRequest(request, extraHeaders ? extraHeaders : WINHTTP_NO_ADDITIONAL_HEADERS,
                                 extraHeaders ? (DWORD)-1L : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(request, nullptr);
    if (!ok) error = "Couldn't reach GitHub. Check your internet connection.";
    uint64_t total = 0;
    if (ok) {   // after redirects, the file must still come from GitHub
        DWORD urlLen = 0;
        WinHttpQueryOption(request, WINHTTP_OPTION_URL, nullptr, &urlLen);
        std::wstring finalUrl(urlLen / sizeof(wchar_t) + 1, L'\0');
        if (urlLen && WinHttpQueryOption(request, WINHTTP_OPTION_URL, finalUrl.data(), &urlLen)) {
            finalUrl.resize(wcslen(finalUrl.c_str()));
            if (!isTrustedUpdateHost(httpsHostOf(narrow(finalUrl)))) { ok = false; error = "Refused to download from outside GitHub."; }
        }
    }
    if (ok) {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) { ok = false; error = "GitHub didn't answer (" + std::to_string(status) + "). Try again later."; }
        wchar_t len[32] = {};
        DWORD lenSize = sizeof(len);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, len, &lenSize,
                                WINHTTP_NO_HEADER_INDEX))
            total = _wcstoui64(len, nullptr, 10);
    }
    while (ok) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0) break;
        std::string buf(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, buf.data(), avail, &read)) { ok = false; error = "Download interrupted."; break; }
        out.append(buf.data(), read);
        if (progress) progress(out.size(), total);
        if (out.size() > maxBytes) { ok = false; error = "Download was larger than expected."; break; }
    }
    if (ok && total > 0 && out.size() != total) { ok = false; error = "Download was cut off. Try again."; }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

static bool httpsGet(const wchar_t* host, const wchar_t* path, std::string& out, std::string& error) {
    return httpsGetUrl("https://" + narrow(host) + narrow(path), out, error, 2'000'000, nullptr,
                       L"Accept: application/vnd.github+json\r\n");
}

/// Pulls a string value out of GitHub's JSON without a full parser: "key": "value".
static std::string jsonString(const std::string& json, const char* key) {
    std::string k = std::string("\"") + key + "\"";
    size_t p = json.find(k);
    if (p == std::string::npos) return {};
    p = json.find(':', p + k.size());
    if (p == std::string::npos) return {};
    p = json.find('"', p);
    if (p == std::string::npos) return {};
    size_t e = json.find('"', p + 1);
    return e == std::string::npos ? std::string() : json.substr(p + 1, e - p - 1);
}

#ifdef STORE_EDITION
static constexpr bool kStoreEdition = true;    // Microsoft Store build: the Store installs updates
#else
static constexpr bool kStoreEdition = false;
#endif

static void startUpdateCheck(bool userInitiated) {
    if (kStoreEdition) return;
    if (gUpdate.checking.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lock(gUpdate.m);
        gUpdate.userInitiated = userInitiated;
        if (userInitiated) gUpdate.message = "Checking...";
    }
    std::thread([] {
        std::string body, error;
        bool ok = httpsGet(L"api.github.com", L"/repos/allenrobberson/dropocalypse/releases/latest", body, error);
        std::string tag = ok ? jsonString(body, "tag_name") : std::string();
        if (ok && tag.empty()) { ok = false; error = "Unexpected answer from GitHub."; }
        std::lock_guard<std::mutex> lock(gUpdate.m);
        gUpdate.ok = ok;
        gUpdate.version = (!tag.empty() && tag[0] == 'v') ? tag.substr(1) : tag;
        gUpdate.url = ok ? jsonString(body, "html_url") : std::string();
        if (gUpdate.url.empty()) gUpdate.url = kReleasesPage;
        gUpdate.error = error;
        gUpdate.resultReady = true;
        gUpdate.checking = false;
    }).detach();
}

/// Called once per frame on the UI thread: stores a finished check's result.
static void pollUpdateCheck() {
    std::lock_guard<std::mutex> lock(gUpdate.m);
    if (!gUpdate.resultReady) return;
    gUpdate.resultReady = false;
    AppSettings& s = g.settings;
    if (gUpdate.ok) logInfo("update check: latest release is %s (this is %s)", gUpdate.version.c_str(), APP_VERSION_STR);
    else logWarning("update check failed: %s", gUpdate.error.c_str());
    if (gUpdate.ok) {
        s.lastUpdateCheck = (long long)std::time(nullptr);
        s.latestVersion = gUpdate.version;
        s.latestUrl = gUpdate.url;
    }
    if (gUpdate.userInitiated) {
        if (!gUpdate.ok) gUpdate.message = gUpdate.error;
        else if (versionIsNewer(gUpdate.version, APP_VERSION_STR)) gUpdate.message = "Version " + gUpdate.version + " is available!";
        else gUpdate.message = "You're up to date.";
    }
}

static bool updateAvailable() {
    if (kStoreEdition) return false;
    return !g.settings.latestVersion.empty() && versionIsNewer(g.settings.latestVersion, APP_VERSION_STR);
}

static void openDownloadPage() {
    std::string url = g.settings.latestUrl.rfind("https://github.com/", 0) == 0 ? g.settings.latestUrl : kReleasesPage;
    ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------------------------------------
// Update now: download the new portable zip, check it against the release's SHA256SUMS.txt,
// and, once this copy itself is Authenticode-signed, require the new exe to be signed by the
// same publisher. A helper process then waits until this process has exited (and terminates
// it if it is still alive) before replacing files and starting the new version. Replacing
// files or launching the new exe from here left the old process running beside the new one.
// Any failure before the helper starts leaves the current version untouched. Unsigned builds
// keep updating on the checksum alone.

enum class InstallPhase { Idle, Downloading, Verifying, Installing, ReadyToRelaunch, Failed };
struct InstallState {
    std::atomic<InstallPhase> phase{InstallPhase::Idle};
    std::atomic<float> progress{0};
    std::mutex m;
    std::string error;
};
static InstallState gInstall;
struct PendingUpdate {
    std::wstring source; // unpacked Dropocalypse\ folder
    std::wstring dest;   // folder this exe is running from
    std::wstring work;   // temp dir the helper deletes after a successful swap
};
static PendingUpdate gPendingUpdate;

static bool installBusy() {
    InstallPhase p = gInstall.phase;
    return p == InstallPhase::Downloading || p == InstallPhase::Verifying || p == InstallPhase::Installing ||
           p == InstallPhase::ReadyToRelaunch;
}

static std::wstring exePath() {
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return buf;
}
static std::wstring dirOf(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"." : p.substr(0, s);
}

/// Opens a text file that ships beside the program (LICENSE.txt, THIRD-PARTY-NOTICES.txt),
/// or the license on GitHub when it isn't there (a build run from the build folder).
static void openLicenseDoc(const char* name) {
    std::wstring path = dirOf(exePath()) + L"\\" + widen(name);
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else
        ShellExecuteW(nullptr, L"open", L"https://github.com/allenrobberson/dropocalypse/blob/main/LICENSE", nullptr,
                      nullptr, SW_SHOWNORMAL);
}

/// Trusted Authenticode signature and the signing certificate's simple display name (the publisher).
struct AuthenticodeResult {
    bool hasSignature = false;
    bool trusted = false;
    std::string publisher;
};

static AuthenticodeResult queryAuthenticode(const std::wstring& path) {
    AuthenticodeResult result;
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = path.c_str();

    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE; // a CRL outage must not block an update
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &fileInfo;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;

    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(nullptr, &action, &trust);
    if (status == ERROR_SUCCESS) {
        result.hasSignature = true;
        result.trusted = true;
    } else if (status != TRUST_E_NOSIGNATURE) {
        result.hasSignature = true;
    }

    if (trust.hWVTStateData) {
        if (CRYPT_PROVIDER_DATA* prov = WTHelperProvDataFromStateData(trust.hWVTStateData)) {
            if (prov->csSigners > 0) {
                result.hasSignature = true;
                if (CRYPT_PROVIDER_SGNR* sgnr = WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0)) {
                    if (sgnr->csCertChain > 0 && sgnr->pasCertChain && sgnr->pasCertChain[0].pCert) {
                        PCCERT_CONTEXT cert = sgnr->pasCertChain[0].pCert;
                        const DWORD n = CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, nullptr, 0);
                        if (n > 1) {
                            std::wstring name(n, L'\0');
                            CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name.data(), n);
                            if (!name.empty() && name.back() == L'\0') name.pop_back();
                            result.publisher = narrow(name);
                        }
                    }
                }
            }
        }
        trust.dwStateAction = WTD_STATEACTION_CLOSE;
        WinVerifyTrust(nullptr, &action, &trust);
    }
    return result;
}

static std::string sha256Hex(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char digest[32] = {};
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
            BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0);
            if (BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
                char b[3];
                for (unsigned char c : digest) { std::snprintf(b, sizeof(b), "%02x", c); hex += b; }
            }
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return hex;
}

/// Every "browser_download_url" value in GitHub's release JSON.
static std::vector<std::string> assetUrls(const std::string& json) {
    std::vector<std::string> urls;
    const std::string key = "\"browser_download_url\"";
    size_t p = 0;
    while ((p = json.find(key, p)) != std::string::npos) {
        size_t q = json.find('"', json.find(':', p + key.size()));
        size_t e = q == std::string::npos ? q : json.find('"', q + 1);
        if (e == std::string::npos) break;
        urls.push_back(json.substr(q + 1, e - q - 1));
        p = e;
    }
    return urls;
}

static bool runHidden(const std::wstring& cmdline, DWORD& exitCode) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmdline;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 120000);
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

static void failInstall(const std::string& why) {
    logWarning("update install failed: %s", why.c_str());
    std::lock_guard<std::mutex> lock(gInstall.m);
    gInstall.error = why;
    gInstall.phase = InstallPhase::Failed;
}

static void installWorker() {
    // 1. Latest release and its files.
    std::string json, err;
    if (!httpsGet(L"api.github.com", L"/repos/allenrobberson/dropocalypse/releases/latest", json, err))
        return failInstall(err);
    std::string tag = jsonString(json, "tag_name");
    std::string version = (!tag.empty() && tag[0] == 'v') ? tag.substr(1) : tag;
    if (!versionIsNewer(version, APP_VERSION_STR)) return failInstall("You already have the latest version.");
    std::string zipUrl, sumsUrl;
    for (const auto& u : assetUrls(json)) {
        if (u.size() > 21 && u.compare(u.size() - 21, 21, "-Windows-portable.zip") == 0) zipUrl = u;
        if (u.size() > 15 && u.compare(u.size() - 15, 15, "/SHA256SUMS.txt") == 0) sumsUrl = u;
    }
    if (zipUrl.empty()) return failInstall("This release has no Windows download. Use the download page.");
    if (sumsUrl.empty()) return failInstall("This release has no checksums, so it can't be installed automatically. Use the download page.");
    std::string zipName = zipUrl.substr(zipUrl.find_last_of('/') + 1);

    // 2. Checksums, then the zip.
    std::string sums;
    if (!httpsGetUrl(sumsUrl, sums, err, 100000)) return failInstall(err);
    std::string expected = checksumFor(zipName, sums);
    if (expected.size() != 64) return failInstall("Couldn't read the release checksums.");
    std::string zip;
    gInstall.progress = 0;
    if (!httpsGetUrl(zipUrl, zip, err, 200'000'000, [](uint64_t done, uint64_t total) {
            if (total > 0) gInstall.progress = (float)done / (float)total;
        }))
        return failInstall(err);

    // 3. Verify.
    gInstall.phase = InstallPhase::Verifying;
    std::string actual = sha256Hex(zip);
    std::string want = expected;
    std::transform(want.begin(), want.end(), want.begin(), [](char c) { return (char)std::tolower((unsigned char)c); });
    if (actual.empty() || actual != want) return failInstall("The download didn't match its checksum, so it wasn't installed. Try again.");

    // 4. Unpack into a temp folder (tar.exe ships with Windows 10 and 11; PowerShell as a fallback).
    gInstall.phase = InstallPhase::Installing;
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring work = std::wstring(tmp) + L"DropocalypseUpdate-" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(work.c_str(), nullptr);
    std::wstring zipPath = work + L"\\update.zip";
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, zipPath.c_str(), L"wb") != 0 || !f) return failInstall("Couldn't save the download.");
        bool wrote = std::fwrite(zip.data(), 1, zip.size(), f) == zip.size();
        std::fclose(f);
        if (!wrote) return failInstall("Couldn't save the download.");
    }
    std::wstring outDir = work + L"\\files";
    CreateDirectoryW(outDir.c_str(), nullptr);
    wchar_t sysDir[MAX_PATH] = {};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    DWORD code = 1;
    bool unpacked = runHidden(L"\"" + std::wstring(sysDir) + L"\\tar.exe\" -xf \"" + zipPath + L"\" -C \"" + outDir + L"\"", code) && code == 0;
    if (!unpacked) {
        auto psQuote = [](const std::wstring& s) {
            std::wstring out;
            out.reserve(s.size());
            for (wchar_t ch : s) {
                if (ch == L'\'') out += L"''";
                else out.push_back(ch);
            }
            return out;
        };
        code = 1;
        unpacked = runHidden(L"powershell.exe -NoProfile -NonInteractive -Command \"Expand-Archive -LiteralPath '" +
                                 psQuote(zipPath) + L"' -DestinationPath '" + psQuote(outDir) + L"' -Force\"", code) &&
                   code == 0;
    }
    std::wstring newDir = outDir + L"\\Dropocalypse";
    std::wstring newExe = newDir + L"\\Dropocalypse.exe";
    if (!unpacked || GetFileAttributesW(newExe.c_str()) == INVALID_FILE_ATTRIBUTES)
        return failInstall("Unpacking the update failed. Use the download page.");

    // Signature: enforced only when the running exe is already trusted-signed, so unsigned
    // builds (today, until SignPath signing lands) keep updating on the checksum alone.
    gInstall.phase = InstallPhase::Verifying;
    const AuthenticodeResult running = queryAuthenticode(exePath());
    const AuthenticodeResult update = queryAuthenticode(newExe);
    UpdateSignatureFacts signature;
    signature.runningIsSigned = running.trusted;
    signature.runningPublisher = running.publisher;
    signature.updateIsSigned = update.hasSignature;
    signature.updateTrusted = update.trusted;
    signature.updatePublisher = update.publisher;
    if (const char* why = updateSignatureRefusal(signature)) return failInstall(why);

    // Leave the new files in the temp folder. The helper copies them only after this
    // process is gone, so the exe is not locked and a second window is not opened first.
    if (planWindowsUpdateHandoff().replaceFilesWhileRunning)
        return failInstall("Couldn't install the update. Use the download page.");
    {
        std::lock_guard<std::mutex> lock(gInstall.m);
        gPendingUpdate.source = newDir;
        gPendingUpdate.dest = dirOf(exePath());
        gPendingUpdate.work = work;
    }
    gInstall.phase = InstallPhase::ReadyToRelaunch;
}

static void startInstall() {
    if (kStoreEdition) return; // the Store replaces the package; this exe must not
    if (installBusy()) return;
    if (isDevVersion(APP_VERSION_STR)) return failInstall("This is a development build. Use the download page.");
    gInstall.phase = InstallPhase::Downloading;
    gInstall.progress = 0;
    std::thread(installWorker).detach();
}

static bool writeExact(const std::wstring& path, const char* bytes) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    const size_t n = std::strlen(bytes);
    const bool ok = n == 0 || std::fwrite(bytes, 1, n, f) == n;
    std::fclose(f);
    return ok;
}

/// Helper is a separate process so it can outlive us, wait on our PID, and kill us if
/// teardown (WASAPI join, the detached install thread, D3D/ImGui) never returns.
static bool spawnUpdateHelper() {
    const WindowsUpdateHandoff handoff = planWindowsUpdateHandoff();
    if (handoff.replaceFilesWhileRunning || handoff.launchReplacementWhileOldAlive) return false;
    PendingUpdate pending;
    {
        std::lock_guard<std::mutex> lock(gInstall.m);
        pending = gPendingUpdate;
    }
    if (pending.source.empty() || pending.dest.empty() || pending.work.empty()) return false;
    if (pending.source.find(L'"') != std::wstring::npos || pending.dest.find(L'"') != std::wstring::npos)
        return false;
    const std::wstring scriptPath = pending.work + L"\\apply-update.ps1";
    if (!writeExact(scriptPath, windowsUpdateHelperScript())) return false;

    wchar_t winDir[MAX_PATH] = {};
    GetWindowsDirectoryW(winDir, MAX_PATH);
    const std::wstring ps = std::wstring(winDir) + L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe";
    std::wstring cmd = L"\"" + ps + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
                       scriptPath + L"\" -ProcessId " + std::to_wstring(GetCurrentProcessId()) + L" -WaitMs " +
                       std::to_wstring(handoff.waitForExitMs) + L" -Source \"" + pending.source + L"\" -Dest \"" +
                       pending.dest + L"\"";
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    // The helper is not a thread of this process, so ExitProcess does not stop it.
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        pending.work.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

/// Once the new files are unpacked: save settings, hand off to the helper, and leave.
/// ExitProcess (not returning from wWinMain) so a detached install thread cannot deadlock
/// CRT shutdown and keep this process alive next to the new one.
static bool relaunchIfUpdated() {
    if (gInstall.phase != InstallPhase::ReadyToRelaunch) return false;
    static bool started = false;
    if (started) return true;
    writeFile(g.settingsPath, serialize(g.settings));
    g.lastSaved = serialize(g.settings);
    if (!spawnUpdateHelper()) {
        failInstall("The update was downloaded, but it couldn't be applied. Nothing was changed. Use the download page.");
        return false;
    }
    started = true;
    if (g.hwnd) ShowWindow(g.hwnd, SW_HIDE);
    if (g.ctrlHwnd) ShowWindow(g.ctrlHwnd, SW_HIDE);
    return true;
}

/// After an older update the previous .exe may still be "<name>.exe.old". Delete it once it is unlocked.
static void cleanupOldExe() {
    std::thread([] {
        std::wstring old = exePath() + L".old";
        for (int i = 0; i < 40; ++i) {
            if (GetFileAttributesW(old.c_str()) == INVALID_FILE_ATTRIBUTES || DeleteFileW(old.c_str())) return;
            Sleep(250);
        }
    }).detach();
}

/// First launch: say plainly what goes over the network and let the user turn it off before
/// anything is sent. (Audio never leaves the computer.)
static void drawPrivacyNotice() {
    if (g.settings.privacyNoticeSeen || kStoreEdition) return;   // the Store edition never contacts GitHub
    if (!ImGui::IsPopupOpen("Welcome to Dropocalypse")) ImGui::OpenPopup("Welcome to Dropocalypse");
    ImGuiIO& io = ImGui::GetIO();
    // Near the top, so the logo in the middle stays in view for the preview.
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 70 * g.dpi), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(460 * g.dpi, 0));
    if (ImGui::BeginPopupModal("Welcome to Dropocalypse", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::TextWrapped("Your audio is analyzed live on this computer and never sent anywhere. It's only saved if you press Record.");
        ImGui::Spacing();
        ImGui::TextWrapped("To tell you about new versions, Dropocalypse asks GitHub once a day for the latest version number, "
                           "and downloads an update only when you click Update now. Nothing about you is sent. "
                           "You can change this any time in the Updates menu.");
        ImGui::Spacing();
        if (ui3d::smallButton("Read the privacy policy"))
            ShellExecuteW(nullptr, L"open", L"https://github.com/allenrobberson/dropocalypse/blob/main/PRIVACY.md",
                          nullptr, nullptr, SW_SHOWNORMAL);
        ImGui::Separator();
        if (ui3d::button("OK, check for updates")) {
            g.settings.privacyNoticeSeen = true;
            g.settings.checkForUpdates = true;
            ImGui::CloseCurrentPopup();
            if (!isDevVersion(APP_VERSION_STR)) startUpdateCheck(false);
        }
        ImGui::SameLine();
        if (ui3d::button("Don't check for updates")) {
            g.settings.privacyNoticeSeen = true;
            g.settings.checkForUpdates = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

/// What's New: opens once, the first time the app starts after an update (and from the Updates
/// menu). The notes come from docs/whats-new.md via whats_new_notes.h.
static std::vector<std::string> whatsNewVersions() {
    std::vector<std::string> v;
    for (int i = 0; i < kWhatsNewCount; ++i) v.push_back(kWhatsNew[i].version);
    return v;
}

static void initWhatsNew() {
    const std::string cur = APP_VERSION_STR;
    if (shouldShowWhatsNew(g.settings.whatsNewLastSeen, cur, g.settingsExisted)) {
        g.whatsNewShown = whatsNewEntries(whatsNewVersions(), g.settings.whatsNewLastSeen, cur);
        g.whatsNewOpen = true;
    } else if (g.settings.whatsNewLastSeen.empty() && !isDevVersion(APP_VERSION_STR)) {
        g.settings.whatsNewLastSeen = cur;   // first install: the next update shows its notes
    }
}

/// From the Updates menu: the latest few versions up to this one.
static void showWhatsNew() {
    g.whatsNewShown = whatsNewEntries(whatsNewVersions(), "0", APP_VERSION_STR, 3);
    g.whatsNewOpen = true;
}

static void drawWhatsNew() {
    if (!g.whatsNewOpen) return;
    if (!g.settings.privacyNoticeSeen && !kStoreEdition) return;   // the welcome notice comes first
    const char* id = "What's new in Dropocalypse###whatsnew";
    if (!ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
    ImGuiIO& io = ImGui::GetIO();
    // Near the top, so the logo in the middle stays in view for the preview.
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 70 * g.dpi), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(std::min(520 * g.dpi, io.DisplaySize.x - 40), 0));
    if (ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        const ImVec4 accent(1.0f, 0.45f, 0.75f, 1);
        ImGui::TextDisabled("Version %s", APP_VERSION_STR);
        ImGui::Separator();
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, std::min(380 * g.dpi, io.DisplaySize.y * 0.6f)));
        ImGui::BeginChild("notes", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
        if (g.whatsNewShown.empty())
            ImGui::TextWrapped("Dropocalypse has been updated to version %s. The full list of changes is in the changelog.",
                               APP_VERSION_STR);
        for (int idx : g.whatsNewShown) {
            const WhatsNewEntry& e = kWhatsNew[idx];
            if (g.whatsNewShown.size() > 1) {
                ImGui::Spacing();
                ImGui::TextColored(accent, "Version %s", e.version);
            }
            for (int k = 0; k < e.count; ++k) {
                const WhatsNewItem& it = e.items[k];
                ImGui::Spacing();
                ImGui::Bullet();
                ImGui::SameLine();
                if (it.title[0]) {
                    ImGui::PushStyleColor(ImGuiCol_Text, accent);
                    ImGui::TextWrapped("%s", it.title);
                    ImGui::PopStyleColor();
                    ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
                    ImGui::TextWrapped("%s", it.body);
                    ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
                } else {
                    ImGui::TextWrapped("%s", it.body);
                }
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        if (ui3d::button("Full changelog")) ShellExecuteW(nullptr, L"open", L"https://github.com/allenrobberson/dropocalypse/wiki/Changelog", nullptr, nullptr, SW_SHOWNORMAL);
        ImGui::SameLine();
        if (ui3d::button("Got it") || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            g.whatsNewOpen = false;
            if (!isDevVersion(APP_VERSION_STR)) g.settings.whatsNewLastSeen = APP_VERSION_STR;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

/// The popup shown from the toolbar's Update button.
static void drawUpdatePopupBody() {
    InstallPhase phase = gInstall.phase;
    if (phase == InstallPhase::Downloading) {
        ImGui::ProgressBar(gInstall.progress, ImVec2(-1, 0), "Downloading...");
        return;
    }
    if (phase == InstallPhase::Verifying) { ImGui::TextUnformatted("Checking the download..."); return; }
    if (phase == InstallPhase::Installing || phase == InstallPhase::ReadyToRelaunch) {
        ImGui::TextUnformatted("Installing and restarting...");
        return;
    }
    if (phase == InstallPhase::Failed) {
        std::lock_guard<std::mutex> lock(gInstall.m);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.7f, 0.3f, 1));
        ImGui::TextWrapped("%s", gInstall.error.c_str());
        ImGui::PopStyleColor();
    } else {
        ImGui::TextDisabled("You have version %s.", APP_VERSION_STR);
        ImGui::TextWrapped("Update now downloads it, installs it and reopens Dropocalypse. Your logo and settings are kept.");
    }
    ImGui::Spacing();
    if (ui3d::button(phase == InstallPhase::Failed ? "Try again" : "Update now")) startInstall();
    ImGui::SameLine();
    if (ui3d::button("Download page")) { openDownloadPage(); ImGui::CloseCurrentPopup(); }
    if (phase != InstallPhase::Failed) {
        ImGui::SameLine();
        if (ui3d::button("Ignore for 24 hours")) {
            g.settings.updateSnoozeUntil = (long long)std::time(nullptr) + 24 * 3600;
            ImGui::CloseCurrentPopup();
        }
    }
}

static double nowSeconds() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

static constexpr double kHideDelay = 2.5;
static float toolbarHeight() { return 50.0f * g.dpi; }

static void noteActivity(bool reveal) {
    g.lastActivity = nowSeconds();
    if (reveal) g.toolbarVisible = true;
}

// ---------------------------------------------------------------------------------------------
// Logo handling
// ---------------------------------------------------------------------------------------------

static std::wstring fileNameOf(const std::wstring& path) {
    auto p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

static std::wstring extensionOf(const std::wstring& path) {
    auto name = fileNameOf(path);
    auto p = name.find_last_of(L'.');
    return p == std::wstring::npos ? L"" : name.substr(p);
}

static bool copyItemFile(const std::wstring& from, const std::wstring& to) {
    return _wcsicmp(from.c_str(), to.c_str()) == 0 || CopyFileW(from.c_str(), to.c_str(), FALSE) != 0;
}

static void deleteItemFile(const std::wstring& path) { DeleteFileW(path.c_str()); }

static std::wstring dataPath(const std::wstring& name) { return g.dataDir + L"\\" + name; }

/// Only files Dropocalypse copied into its own data folder are ever deleted.
static bool isOwnItemFile(const OverlayItemInfo& it) {
    if (it.isText || it.file.empty()) return false;
    std::wstring f = widen(it.file), dir = g.dataDir;
    return f.size() > dir.size() && f.compare(0, dir.size(), dir) == 0;
}

static LogoImage imageForItem(const OverlayItemInfo& it, std::wstring* error = nullptr) {
    LogoImage img;
    if (it.isText) {
        img = renderTextLogo(it.text, it.font, it.color);
        if (img.width <= 0 && error) *error = L"Couldn't draw that text: no usable font was found.";
        return img;
    }
    std::wstring err;
    if (!loadLogoImage(widen(it.file), img, err) && error) *error = err;
    return img;
}

/// Sends the current images to the renderer (an empty list shows the "YOUR LOGO" placeholder).
static void applyItems() {
    std::vector<LogoImage> list;
    for (const LogoImage& img : g.itemImages)
        if (img.width > 0) list.push_back(img);
    g.renderer.setItems(list);
}

/// At launch: load every saved item. Items whose image file has gone missing are dropped.
static void loadItems() {
    std::vector<OverlayItemInfo> kept;
    g.itemImages.clear();
    for (const OverlayItemInfo& it : g.settings.items) {
        LogoImage img = imageForItem(it);
        if (img.width <= 0) continue;
        kept.push_back(it);
        g.itemImages.push_back(std::move(img));
    }
    g.settings.items = kept;
    applyItems();
}

/// "Make the background transparent?" after adding a picture with a solid background (drawn by
/// drawBackgroundPrompt). While it's open the item shows the result live on the visuals.
struct BackgroundPrompt {
    bool active = false;
    bool previewing = false;   // false: asking; true: showing the transparent version
    bool holes = false;        // also clear enclosed areas (inside letters)
    std::string file;          // the item it's for (found again by its file, in case items moved)
    int corner = -1;           // or the corner logo it's for (0 top left .. 3 bottom right)
    LogoImage original;
    std::vector<uint8_t> clear;   // the transparent version, straight RGBA
};
static BackgroundPrompt gBg;

/// Adds an image as a new item, or replaces the item picked with Replace... When all four slots
/// are full, a new image replaces the last one. Pictures with a solid background get the offer to
/// make it transparent (not ones from the phone, which already asked).
static void loadLogoFrom(const std::wstring& path, bool askBackground = true) {
    int slot = g.pendingReplace;
    g.pendingReplace = -1;
    LogoImage img;
    std::wstring err;
    if (!loadLogoImage(path, img, err)) {
        g.errorMessage = err;
        return;
    }
    // Keep a private copy so the logo survives the original being moved or deleted.
    static unsigned counter = 0;
    std::wstring dest = dataPath(L"logo-" + std::to_wstring((long long)std::time(nullptr)) + L"-" +
                                 std::to_wstring(++counter) + extensionOf(path));
    if (!copyItemFile(path, dest)) dest = path;
    OverlayItemInfo it;
    it.file = narrow(dest);
    it.name = narrow(fileNameOf(path));
    int n = (int)g.settings.items.size();
    if (slot < 0 || slot >= n) slot = n < kMaxOverlayItems ? n : n - 1;
    if (slot < n) {
        if (isOwnItemFile(g.settings.items[slot])) deleteItemFile(widen(g.settings.items[slot].file));
        g.settings.items[slot] = it;
        g.itemImages[slot] = std::move(img);
    } else {
        g.settings.items.push_back(it);
        g.itemImages.push_back(std::move(img));
    }
    g.settings.r.showLogo = true;
    g.errorMessage.clear();
    const LogoImage& added = g.itemImages[slot];
    if (askBackground && added.width > 0 &&
        !logo_has_transparency(added.rgba.data(), added.width, added.height)) {
        gBg = BackgroundPrompt();
        gBg.active = true;
        gBg.file = it.file;
        gBg.original = added;
    }
    applyItems();
}

static void addTextItem() {
    if ((int)g.settings.items.size() >= kMaxOverlayItems) return;
    OverlayItemInfo it;
    it.isText = true;
    it.text = it.name = "YOUR TEXT";
    it.font = 1;
    std::wstring err;
    LogoImage img = imageForItem(it, &err);
    if (img.width <= 0) {
        g.errorMessage = err;
        return;
    }
    g.settings.items.push_back(it);
    g.itemImages.push_back(std::move(img));
    g.settings.r.showLogo = true;
    g.errorMessage.clear();
    applyItems();
}

/// Redraws a text item after its text, font or color changed.
static void refreshTextItem(int i) {
    if (i < 0 || i >= (int)g.settings.items.size() || !g.settings.items[i].isText) return;
    OverlayItemInfo& it = g.settings.items[i];
    it.name = cleanItemText(it.text);
    if (it.name.empty()) return;   // keep showing the last text until something is typed
    LogoImage img = imageForItem(it);
    if (img.width <= 0) return;
    g.itemImages[i] = std::move(img);
    applyItems();
}

static void removeItem(int i) {
    if (i < 0 || i >= (int)g.settings.items.size()) return;
    if (isOwnItemFile(g.settings.items[i])) deleteItemFile(widen(g.settings.items[i].file));
    g.settings.items.erase(g.settings.items.begin() + i);
    g.itemImages.erase(g.itemImages.begin() + i);
    g.errorMessage.clear();
    applyItems();
}

static void clearLogo() {
    while (!g.settings.items.empty()) removeItem((int)g.settings.items.size() - 1);
}

static void moveItem(int i, int delta) {
    int j = i + delta;
    int n = (int)g.settings.items.size();
    if (i < 0 || i >= n || j < 0 || j >= n) return;
    std::swap(g.settings.items[i], g.settings.items[j]);
    std::swap(g.itemImages[i], g.itemImages[j]);
    applyItems();
}

// ---- Corner logos: a still picture in each corner you turn on (venue, sponsors).

/// Only copies in Dropocalypse's own data folder are ever deleted.
static bool isOwnDataFile(const std::string& file) {
    if (file.empty()) return false;
    std::wstring f = widen(file), dir = g.dataDir;
    return f.size() > dir.size() && f.compare(0, dir.size(), dir) == 0;
}

static void applyCorner(int c) {
    const LogoImage& img = g.cornerImages[c];
    g.renderer.setCorner(c, img.width > 0 ? &img : nullptr);
}

/// At launch: load each corner's saved picture. One that has gone missing is forgotten.
static void loadCorners() {
    for (int c = 0; c < kCornerCount; ++c) {
        CornerLogoInfo& ci = g.settings.corners[c];
        g.cornerImages[c] = LogoImage();
        if (!ci.file.empty()) {
            std::wstring err;
            if (!loadLogoImage(widen(ci.file), g.cornerImages[c], err)) {
                g.cornerImages[c] = LogoImage();
                ci.file.clear();
                ci.name.clear();
                ci.on = false;
            }
        }
        applyCorner(c);
    }
}

/// Gives a corner a new picture (a private copy) and turns that corner on.
static void setCornerLogoFrom(int c, const std::wstring& path) {
    if (c < 0 || c >= kCornerCount) return;
    LogoImage img;
    std::wstring err;
    if (!loadLogoImage(path, img, err)) {
        g.errorMessage = err;
        return;
    }
    static unsigned counter = 0;
    std::wstring dest = dataPath(L"corner-" + std::to_wstring(c) + L"-" + std::to_wstring((long long)std::time(nullptr)) +
                                 L"-" + std::to_wstring(++counter) + extensionOf(path));
    if (!copyItemFile(path, dest)) dest = path;
    CornerLogoInfo& ci = g.settings.corners[c];
    if (isOwnDataFile(ci.file) && widen(ci.file) != dest) deleteItemFile(widen(ci.file));
    ci.file = narrow(dest);
    ci.name = narrow(fileNameOf(path));
    ci.on = true;
    g.cornerImages[c] = std::move(img);
    g.errorMessage.clear();
    applyCorner(c);
    const LogoImage& added = g.cornerImages[c];
    if (!logo_has_transparency(added.rgba.data(), added.width, added.height)) {
        gBg = BackgroundPrompt();
        gBg.active = true;
        gBg.file = ci.file;
        gBg.corner = c;
        gBg.original = added;
    }
}

/// "Remove background" next to a corner logo: straight to the preview of the transparent version.
static void clearCornerBackground(int c) {
    if (c < 0 || c >= kCornerCount || g.cornerImages[c].width <= 0) return;
    gBg = BackgroundPrompt();
    gBg.active = true;
    gBg.file = g.settings.corners[c].file;
    gBg.corner = c;
    gBg.original = g.cornerImages[c];
    gBg.previewing = true;
}

static void removeCornerLogo(int c) {
    if (c < 0 || c >= kCornerCount) return;
    CornerLogoInfo& ci = g.settings.corners[c];
    if (isOwnDataFile(ci.file)) deleteItemFile(widen(ci.file));
    ci.file.clear();
    ci.name.clear();
    ci.on = false;
    g.cornerImages[c] = LogoImage();
    applyCorner(c);
}

static void chooseLogo() {
    if (g.pendingReplace < 0 && (int)g.settings.items.size() >= kMaxOverlayItems) {
        g.errorMessage = L"That's the most: 4 logos or text items at once. Remove one to add another.";
        return;
    }
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    COMDLG_FILTERSPEC filters[] = {
        {L"Images", L"*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.webp;*.heic;*.ico"},
        {L"All files", L"*.*"},
    };
    dlg->SetFileTypes(2, filters);
    dlg->SetTitle(g.pendingReplace >= 0 ? L"Choose a logo to replace this one"
                                        : L"Add a logo (PNG with a transparent background works best)");
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(dlg->Show(g.hwnd)) && SUCCEEDED(dlg->GetResult(&item)) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        loadLogoFrom(path);
        CoTaskMemFree(path);
    }
    g.pendingReplace = -1;   // cancelled: the next image is added, not swapped in
}

static void chooseCornerLogo(int c) {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    COMDLG_FILTERSPEC filters[] = {
        {L"Images", L"*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.webp;*.heic;*.ico"},
        {L"All files", L"*.*"},
    };
    dlg->SetFileTypes(2, filters);
    const std::wstring title = L"Choose the " + widen(cornerName(c)) + L" corner logo";
    dlg->SetTitle(title.c_str());
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(dlg->Show(g.ctrlHwnd ? g.ctrlHwnd : g.hwnd)) && SUCCEEDED(dlg->GetResult(&item)) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        setCornerLogoFrom(c, path);
        CoTaskMemFree(path);
    }
}

// ---------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------

static double nowSeconds();

static std::wstring defaultRecordFolder() {
    PWSTR raw = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &raw))) dir = raw;
    if (raw) CoTaskMemFree(raw);
    return dir.empty() ? g.dataDir : dir;
}

static std::wstring recordFolder() {
    return g.settings.recordFolder.empty() ? defaultRecordFolder() : g.settings.recordFolder;
}

static void showRecordNotice(const std::wstring& msg) {
    g.recordNotice = msg;
    g.recordNoticeUntil = nowSeconds() + 7.0;
}

static void startRecording() {
    if (g.recorder.isRecording()) return;
    std::wstring dir = recordFolder();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    wchar_t name[64];
    wcsftime(name, 64, L"Dropocalypse %Y-%m-%d at %H.%M.%S.mp4", &tm);
    std::wstring path = dir + L"\\" + name;
    std::wstring err;
    if (!g.recorder.start(path, g.settings.recordQuality, g.settings.r.portrait, err)) {
        logError("recording: couldn't start: %s", narrow(err).c_str());
        showRecordNotice(L"Couldn't start recording: " + err);
        return;
    }
    logInfo("recording: started %s", narrow(path).c_str());
    g.audio.setRecordSink([](const float* stereo, uint32_t frames, uint32_t rate) {
        g.recorder.pushAudio(stereo, frames, rate);
    });
}

static void stopRecording() {
    if (!g.recorder.isRecording()) return;
    g.audio.setRecordSink(nullptr);
    showRecordNotice(L"Finishing the video...");
    g.recorder.stop([](const std::wstring& path, bool ok) {
        if (ok) logInfo("recording: saved %s", narrow(path).c_str());
        else logError("recording: failed while saving %s", narrow(path).c_str());
        std::lock_guard<std::mutex> lock(g.recordMutex);
        if (ok) g.lastRecording = path;
        size_t slash = path.find_last_of(L"\\/");
        std::wstring file = slash == std::wstring::npos ? path : path.substr(slash + 1);
        g.pendingNotice = ok ? L"Saved " + file : L"Recording failed while saving " + file;
        g.recordNoticePending = true;
    });
}

static void toggleRecording() {
    if (g.recorder.isRecording()) stopRecording();
    else startRecording();
}

static void showInExplorer(const std::wstring& path) {
    std::wstring args = L"/select,\"" + path + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

static void openRecordFolder() {
    std::wstring dir = recordFolder();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static void chooseRecordFolder() {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Choose where to save recordings");
    ComPtr<IShellItem> start;
    if (SUCCEEDED(SHCreateItemFromParsingName(recordFolder().c_str(), nullptr, IID_PPV_ARGS(&start))))
        dlg->SetFolder(start.Get());
    if (FAILED(dlg->Show(g.ctrlHwnd ? g.ctrlHwnd : g.hwnd))) return;
    ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(&item))) return;
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        g.settings.recordFolder = path;
        CoTaskMemFree(path);
    }
}

// ---- MilkDrop presets: where they live on this computer.

/// The bundled presets are unpacked here (see milkdrop_bundled.h).
static std::filesystem::path milkBundledDir() { return std::filesystem::path(appDataDir()) / L"milkdrop"; }
static std::filesystem::path milkUserDir() {
    return g.settings.milkFolder.empty() ? std::filesystem::path() : std::filesystem::path(g.settings.milkFolder);
}
static std::filesystem::path milkLibraryDir() { return std::filesystem::path(dirOf(exePath())); }

static void chooseMilkFolder() {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Choose the folder with your MilkDrop presets (.milk files)");
    if (!g.settings.milkFolder.empty()) {
        ComPtr<IShellItem> start;
        if (SUCCEEDED(SHCreateItemFromParsingName(g.settings.milkFolder.c_str(), nullptr, IID_PPV_ARGS(&start))))
            dlg->SetFolder(start.Get());
    }
    if (FAILED(dlg->Show(g.ctrlHwnd ? g.ctrlHwnd : g.hwnd))) return;
    ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(&item))) return;
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        g.settings.milkFolder = path;
        g.milkRescan = true;
        CoTaskMemFree(path);
    }
}

static void openMilkFolder() {
    if (!g.settings.milkFolder.empty())
        ShellExecuteW(nullptr, L"open", g.settings.milkFolder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static std::string recordTimeLabel() {
    int sec = (int)g.recorder.elapsedSeconds();
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%02d", sec / 60, sec % 60);
    return buf;
}

/// Recording settings, shown in the toolbar's drop-down and in the controls window.
static void recordSettingsBody() {
    ImGui::TextUnformatted("Video size");
    ImGui::BeginDisabled(g.recorder.isRecording());
    {
        const char* labels[3] = {Recorder::kQualities[0].label, Recorder::kQualities[1].label, Recorder::kQualities[2].label};
        int q = std::clamp(g.settings.recordQuality, 0, 2);
        if (ui3d::segmented("quality", labels, 3, &q)) g.settings.recordQuality = q;
        const RecordingPixels px = recordingPixels(q, g.settings.r.portrait);
        ImGui::TextDisabled("%d x %d, %d frames a second", px.width, px.height, Recorder::kQualities[q].fps);
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    ImGui::TextUnformatted("Save recordings to");
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", narrow(recordFolder()).c_str());
    ImGui::PopTextWrapPos();
    if (ui3d::button("Change folder...")) chooseRecordFolder();
    ImGui::SameLine();
    if (ui3d::button("Open folder")) openRecordFolder();
    if (!g.settings.recordFolder.empty()) {
        ImGui::SameLine();
        if (ui3d::button("Use Videos")) g.settings.recordFolder.clear();
    }
    std::wstring last;
    {
        std::lock_guard<std::mutex> lock(g.recordMutex);
        last = g.lastRecording;
    }
    if (!last.empty() && ui3d::button("Show last recording")) showInExplorer(last);
    ImGui::TextDisabled("Records the visuals and the music, without the toolbar. Landscape follows the window. Portrait records the centered 9:16 frame (set under Look).");
}

/// Record key (red dot), or a red stop key with the running time while recording.
static void recordButton(const ImVec2& size = ImVec2(0, 0)) {
    const bool rec = g.recorder.isRecording();
    const std::string label = rec ? "Stop  " + recordTimeLabel() : std::string("Record");
    ui3d::KeyOpts o;
    o.glyph = rec ? ui3d::Glyph::Stop : ui3d::Glyph::Dot;
    o.look = rec ? ui3d::Look::Recording : ui3d::Look::Normal;
    o.tooltip = rec ? "Stop recording and save the video (R)" : "Record the visuals and music to a video (R)";
    ImVec2 sz = size;
    if (sz.x <= 0) sz.x = sz.x < 0 ? ImGui::GetContentRegionAvail().x : ui3d::keyWidth(label.c_str(), true);
    if (sz.y <= 0) sz.y = ui3d::buttonHeight();
    if (ui3d::key("##recbtn", label.c_str(), sz, o)) toggleRecording();
}

// ---------------------------------------------------------------------------------------------
// Window / swap chain
// ---------------------------------------------------------------------------------------------

static void createBackbufferRTV() {
    ComPtr<ID3D11Texture2D> back;
    if (SUCCEEDED(g.swapChain->GetBuffer(0, IID_PPV_ARGS(&back))))
        g.device->CreateRenderTargetView(back.Get(), nullptr, &g.backbufferRTV);
}

static bool createDevice(std::wstring& error) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                  D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 4, D3D11_SDK_VERSION,
                                   &g.device, nullptr, &g.ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, 4, D3D11_SDK_VERSION,
                               &g.device, nullptr, &g.ctx);
    }
    if (FAILED(hr)) {
        error = L"Couldn't start Direct3D 11. Please update your graphics driver.";
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    g.device.As(&dxgiDevice);
    dxgiDevice->GetAdapter(&adapter);
    adapter->GetParent(IID_PPV_ARGS(&factory));
    if (!factory) {
        error = L"Couldn't create the display swap chain (DXGI 1.2 is required).";
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT; // recording reads it
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Scaling = DXGI_SCALING_NONE;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    ComPtr<IDXGISwapChain1> sc1;
    hr = factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &sd, nullptr, nullptr, &sc1);
    if (FAILED(hr)) {
        // Older systems: fall back to FLIP_SEQUENTIAL / stretch scaling.
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sd.Scaling = DXGI_SCALING_STRETCH;
        hr = factory->CreateSwapChainForHwnd(g.device.Get(), g.hwnd, &sd, nullptr, nullptr, &sc1);
    }
    if (FAILED(hr) || FAILED(sc1.As(&g.swapChain))) {
        error = L"Couldn't create the display swap chain.";
        return false;
    }
    factory->MakeWindowAssociation(g.hwnd, DXGI_MWA_NO_ALT_ENTER);
    // One queued frame: the picture on screen is never more than a frame behind the audio.
    g.swapChain->SetMaximumFrameLatency(1);
    g.frameWaitable = g.swapChain->GetFrameLatencyWaitableObject();
    createBackbufferRTV();
    return true;
}

static void handleResize() {
    if (!g.swapChain || g.width <= 0 || g.height <= 0) return;
    g.backbufferRTV.Reset();
    g.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    g.ctx->Flush();
    g.swapChain->ResizeBuffers(0, g.width, g.height, DXGI_FORMAT_UNKNOWN,
                               DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    createBackbufferRTV();
}

static void toggleFullscreen() {
    HWND h = g.hwnd;
    if (!g.fullscreen) {
        g.prevPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(h, &g.prevPlacement);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(h, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
        g.fullscreen = true;
    } else {
        SetWindowLongPtrW(h, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPlacement(h, &g.prevPlacement);
        SetWindowPos(h, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g.fullscreen = false;
    }
}

// ---- Displays: "Show visuals on" picks the screen the visuals go full screen on.
struct DisplayInfo {
    HMONITOR handle;
    RECT rect;
    bool primary;
    std::string name;
};

static std::vector<DisplayInfo> listDisplays() {
    std::vector<DisplayInfo> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
        auto* list = reinterpret_cast<std::vector<DisplayInfo>*>(p);
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(m, &mi)) return TRUE;
        DisplayInfo d{m, mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0, {}};
        char buf[96];
        std::snprintf(buf, sizeof(buf), "Display %d  (%ld x %ld)%s", (int)list->size() + 1,
                      mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                      d.primary ? "  - main" : "");
        d.name = buf;
        list->push_back(d);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&out));
    return out;
}

/// Moves the visuals window to a display and makes it full screen there.
static void showVisualsOn(const DisplayInfo& d) {
    HWND h = g.hwnd;
    if (g.fullscreen) {
        SetWindowPos(h, HWND_TOP, d.rect.left, d.rect.top, d.rect.right - d.rect.left, d.rect.bottom - d.rect.top,
                     SWP_NOOWNERZORDER);
        return;
    }
    RECT wr;
    GetWindowRect(h, &wr);
    int w = std::min<int>(wr.right - wr.left, d.rect.right - d.rect.left);
    int hh = std::min<int>(wr.bottom - wr.top, d.rect.bottom - d.rect.top);
    SetWindowPos(h, nullptr, d.rect.left + (d.rect.right - d.rect.left - w) / 2,
                 d.rect.top + (d.rect.bottom - d.rect.top - hh) / 2, w, hh, SWP_NOZORDER | SWP_NOOWNERZORDER);
    toggleFullscreen();
}

static HMONITOR visualsMonitor() { return MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST); }

static void nextScene(int delta) {
    int n = (int)allScenes().size();
    g.settings.r.sceneIndex = ((g.settings.r.sceneIndex + delta) % n + n) % n;
    logDebug("style %d of %d", g.settings.r.sceneIndex + 1, n);
}

/// Builds the MilkDrop part of the style list again: bundled presets, then the user's folder.
static void refreshMilkdrop() {
    g.milkRescan = false;
    if (g.milkHost.available()) {
        extractBundledMilk(kBundledMilkFiles, milkBundledDir());
        g.milkCatalog.rebuild(milkBundledDir() / "presets", milkUserDir());
    } else {
        g.milkCatalog = MilkCatalog();
    }
    setMilkdropScenes(g.milkCatalog.names());
    RenderSettings& r = g.settings.r;
    r.userPresetStart = g.milkCatalog.userCount() > 0 ? kBuiltInSceneCount + g.milkCatalog.bundledCount : -1;
    g.renderer.setMilkdrop(&g.milkHost, &g.milkCatalog, milkUserDir());
}

static void startAudio() {
    logInfo("audio: starting \"%s\"", g.settings.audioSource.empty() ? "default" : g.settings.audioSource.c_str());
    g.audio.start(g.settings.audioSource);
}

/// The input list. Linux asks PulseAudio, which can take a few seconds, so that runs off the
/// UI thread and the list fills in when it's ready (pollSources, every frame).
static std::mutex gSourcesMutex;
static std::vector<AudioSource> gSourcesReady;
static std::atomic<bool> gSourcesBusy{false}, gSourcesDone{false};

static void refreshSources() {
#ifdef _WIN32
    g.sources = AudioCapture::listSources();
#else
    if (gSourcesBusy.exchange(true)) return;
    std::thread([] {
        std::vector<AudioSource> list = AudioCapture::listSources();
        {
            std::lock_guard<std::mutex> lock(gSourcesMutex);
            gSourcesReady = std::move(list);
        }
        gSourcesDone = true;
        gSourcesBusy = false;
    }).detach();
#endif
}

static void pollSources() {
    if (!gSourcesDone.exchange(false)) return;
    std::lock_guard<std::mutex> lock(gSourcesMutex);
    g.sources = std::move(gSourcesReady);
}

// ---------------------------------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------------------------------

static void rebuildFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x205E, 0x2190, 0x21FF, 0x2300, 0x23FF, 0};
    wchar_t winDir[MAX_PATH] = L"C:\\Windows";
    GetWindowsDirectoryW(winDir, MAX_PATH);
    std::string font = narrow(std::wstring(winDir) + L"\\Fonts\\segoeui.ttf");
    ImFont* f = nullptr;
    if (GetFileAttributesA(font.c_str()) != INVALID_FILE_ATTRIBUTES)
        f = io.Fonts->AddFontFromFileTTF(font.c_str(), 16.0f * g.dpi, nullptr, ranges);
    if (!f) {
        ImFontConfig cfg;
        cfg.SizePixels = 13.0f * g.dpi;
        io.Fonts->AddFontDefault(&cfg);
    }

    ImGuiStyle style;
    ui3d::applyTheme(style);
    style.ScaleAllSizes(g.dpi);
    ImGui::GetStyle() = style;
    ui3d::setScale(g.dpi);

    ImGui_ImplDX11_InvalidateDeviceObjects();
}

/// A labelled mixer-style fader (see ui3d.h).
static bool slider(const char* label, float* v, float lo, float hi, const char* fmt = "%.2f") {
    return ui3d::fader(label, v, lo, hi, fmt);
}

static void beginPanel(const char* title) {
    ImGui::PushTextWrapPos(280.0f * g.dpi);
    ImGui::TextUnformatted(title);
    ImGui::Separator();
    ImGui::PushItemWidth(260.0f * g.dpi);
}

static void endPanel() {
    ImGui::PopItemWidth();
    ImGui::PopTextWrapPos();
}

static std::string ellipsize(const std::string& s, float maxWidth) {
    if (ImGui::CalcTextSize(s.c_str()).x <= maxWidth) return s;
    std::string t = s;
    while (!t.empty() && ImGui::CalcTextSize((t + "...").c_str()).x > maxWidth) {
        t.pop_back();
        while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80) t.pop_back();   // whole UTF-8 characters
        if (!t.empty() && (unsigned char)t.back() >= 0xC0) t.pop_back();
    }
    return t.empty() ? std::string() : t + "...";
}

/// The logos and text items: add, replace, remove, reorder, and each text item's words, font and
/// color. Used by the toolbar's Logo menu and the detached controls window.
static void itemsEditor(float width) {
    std::vector<OverlayItemInfo>& items = g.settings.items;
    const int n = (int)items.size();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight();
    const bool portrait = g.settings.r.portrait;
    int removeAt = -1, moveFrom = -1, moveBy = 0, replaceAt = -1;
    if (n == 0) ImGui::TextDisabled("No logo yet: add an image or some text.");
    for (int i = 0; i < n; ++i) {
        OverlayItemInfo& it = items[i];
        ImGui::PushID(i);
        const float x0 = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d.", i + 1);
        ImGui::SameLine();
        const float indent = ImGui::GetCursorPosX() - x0;
        // Right side: earlier, later, remove.
        const float removeW = ui3d::keyWidth("Remove");
        const float right = ui3d::buttonHeight() * 2 + removeW + st.ItemSpacing.x * 3;
        const float field = std::max(60 * g.dpi, x0 + width - ImGui::GetCursorPosX() - right);
        if (it.isText) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "%s", it.text.c_str());
            ImGui::SetNextItemWidth(field);
            if (ImGui::InputTextWithHint("##text", "Type your text", buf, sizeof(buf))) {
                it.text = buf;
                refreshTextItem(i);
            }
        } else {
            const float replaceW = ui3d::keyWidth("Replace...");
            const float nameW = std::max(20 * g.dpi, field - replaceW - st.ItemSpacing.x);
            const float y = ImGui::GetCursorPosY();
            ImGui::TextUnformatted(ellipsize(it.name.empty() ? std::string("Logo") : it.name, nameW).c_str());
            if (ImGui::IsItemHovered() && !it.name.empty()) ImGui::SetTooltip("%s", it.name.c_str());
            ImGui::SameLine(x0 + indent + nameW + st.ItemSpacing.x);
            ImGui::SetCursorPosY(y);
            if (ui3d::button("Replace...")) replaceAt = i;
        }
        ImGui::SameLine(x0 + width - right + st.ItemSpacing.x);
        ImGui::BeginDisabled(i == 0);
        if (ui3d::arrowKey("##earlier", portrait ? ImGuiDir_Up : ImGuiDir_Left)) { moveFrom = i; moveBy = -1; }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(portrait ? "Move up" : "Move left");
        ImGui::SameLine();
        ImGui::BeginDisabled(i == n - 1);
        if (ui3d::arrowKey("##later", portrait ? ImGuiDir_Down : ImGuiDir_Right)) { moveFrom = i; moveBy = 1; }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(portrait ? "Move down" : "Move right");
        ImGui::SameLine();
        if (ui3d::button("Remove")) removeAt = i;

        if (it.isText) {
            ImGui::SetCursorPosX(x0 + indent);
            ImGui::SetNextItemWidth(std::max(90 * g.dpi, ImGui::CalcTextSize("Heavy").x + fh * 2));
            if (ui3d::beginCombo("##font", textFontName(it.font))) {
                for (int f = 0; f < kTextFontCount; ++f)
                    if (ImGui::Selectable(textFontName(f), f == it.font) && f != it.font) {
                        it.font = f;
                        refreshTextItem(i);
                    }
                ImGui::EndCombo();
            }
            for (int c = 0; c < kTextColorCount; ++c) {
                ImGui::SameLine(0, c == 0 ? st.ItemSpacing.x * 2 : st.ItemSpacing.x * 0.6f);
                const std::uint32_t rgb = textColorRGB(c);
                const ImVec4 col(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, 1);
                const bool picked = it.color == c;
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, picked ? 2.5f * g.dpi : 0.0f);
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 1));
                ImGui::PushID(c);
                if (ImGui::ColorButton("##color", col, ImGuiColorEditFlags_NoTooltip, ImVec2(fh, fh)) && !picked) {
                    it.color = c;
                    refreshTextItem(i);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", textColorName(c));
                ImGui::PopID();
                ImGui::PopStyleColor();
                ImGui::PopStyleVar();
            }
        }
        // This item's own size, under its row.
        ImGui::Indent(indent);
        float pct = clampItemScale(it.scale) * 100.0f;
        if (slider("Size##item", &pct, kItemScaleMin * 100.0f, kItemScaleMax * 100.0f, "%.0f%%"))
            it.scale = clampItemScale(pct / 100.0f);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("This one's own size. 100%% matches Size (all); a bigger one also gets more room "
                              "next to the others.");
        ImGui::Unindent(indent);
        if (i + 1 < n) ImGui::Spacing();
        ImGui::PopID();
    }
    if (replaceAt >= 0) {
        g.pendingReplace = replaceAt;
        chooseLogo();
    }
    if (moveFrom >= 0) moveItem(moveFrom, moveBy);
    if (removeAt >= 0) removeItem(removeAt);

    ImGui::Spacing();
    const bool full = (int)items.size() >= kMaxOverlayItems;
    const float half = (width - st.ItemSpacing.x) * 0.5f;
    ImGui::BeginDisabled(full);
    if (ui3d::button("Add image... (L)", ImVec2(half, 0))) chooseLogo();
    ImGui::SameLine();
    if (ui3d::button("Add text", ImVec2(half, 0))) addTextItem();
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled(full ? "That's the most: 4 at once. Remove one to add another."
                             : "Up to 4. They sit side by side, or top to bottom in Portrait.");
    ImGui::PopTextWrapPos();
}

// ---- Phone remote: the web server (shared/remote), its QR code, and the options it can change.
// The phone page is built from shared/remote/schema.json; every id there is read in
// remoteValues() and written in remoteSet() / remoteAct() (scripts/check-remote-schema.py checks).
struct PhoneRemote {
    RemoteServer* server = nullptr;
    bool failed = false;
    std::string error;
    std::map<std::string, std::string> sent;   // id -> the JSON value the phones last got
    std::string stylesKey;                      // describes the style list the phones last got
    double lastSync = 0;
    std::string qrFor;
    std::vector<unsigned char> qr;
    int qrSize = 0;
    bool showQr = false;   // hidden until asked for, so an audience can't scan it off the big screen
    std::string qrCode;    // the pairing code the QR shows; a new one means a phone just paired
    std::vector<std::pair<std::string, std::string>> addresses;   // this computer's networks
    double addressesAt = -10;
    int replaceSlot = -1;   // the phone's next picture replaces this item (its Replace... button)
};
static PhoneRemote gRemote;

static const char* remotePlatform() {
#ifdef _WIN32
    return "windows";
#else
    return "linux";
#endif
}

/// The value of every option the phone shows, as JSON.
static void remoteValues(std::vector<std::pair<std::string, std::string>>& out) {
    RenderSettings& r = g.settings.r;
    const auto& scenes = allScenes();
    const int n = (int)scenes.size();
    const int bundledEnd = std::min(n, kBuiltInSceneCount + g.milkCatalog.bundledCount);
    auto num = [&](const char* id, float v) { out.emplace_back(id, jsonNumber(v)); };
    auto flag = [&](const char* id, bool v) { out.emplace_back(id, v ? "true" : "false"); };
    out.emplace_back("style.index", std::to_string(((r.sceneIndex % n) + n) % n));
    flag("style.autoCycle", r.autoCycle);
    num("style.cycleSeconds", r.cycleSeconds);
    std::string cycle;
    for (int i = 0; i < bundledEnd; ++i) cycle += r.inCycle(i) ? '1' : '0';
    out.emplace_back("style.cycle", jsonQuote(cycle));
    std::string milk = "{\"available\":" + std::string(g.milkHost.available() ? "true" : "false");
    milk += ",\"error\":" + jsonQuote(g.milkHost.available() ? "" : g.milkHost.error().empty()
                                          ? "The MilkDrop engine isn't available." : g.milkHost.error());
    milk += ",\"folder\":" + jsonQuote(narrow(g.settings.milkFolder));
    milk += ",\"count\":" + std::to_string(g.settings.milkFolder.empty() ? 0 : g.milkCatalog.userCount());
    milk += std::string(",\"truncated\":") + (g.milkCatalog.userTruncated ? "true" : "false") + ",\"scanning\":false}";
    out.emplace_back("milk.status", milk);
    flag("milk.cycleUser", r.cycleUserPresets);
    num("motion.pulse", r.pulse);
    num("motion.squash", r.squash);
    num("motion.bounce", r.bounce);
    num("motion.slide", r.slide);
    num("motion.wobble", r.wobble);
    num("layers.wave", r.layers.wave);
    num("layers.explode", r.layers.explode);
    num("layers.bands", r.layers.bands);
    num("layers.scatter", r.layers.scatter);

    // Logos and text, and Logo look.
    std::string items = "[";
    for (size_t i = 0; i < g.settings.items.size(); ++i) {
        const OverlayItemInfo& it = g.settings.items[i];
        items += std::string(i ? "," : "") + "{\"kind\":" + (it.isText ? "\"text\"" : "\"image\"") +
                 ",\"name\":" + jsonQuote(it.name) + ",\"text\":" + jsonQuote(it.text) +
                 ",\"font\":" + std::to_string(it.font) + ",\"color\":" + std::to_string(it.color) +
                 ",\"scale\":" + std::to_string(clampItemScale(it.scale)) + "}";
    }
    out.emplace_back("items.list", items + "]");
    flag("logo.show", r.showLogo);
    num("logo.size", r.logoSize);
    num("logo.glow", r.glow);
    num("logo.tint", r.logoTint);
    flag("logo.trails", r.logoTrails);

    // Audio.
    std::string sources = "[", curKey;
    bool found = false;
    for (const auto& src : g.sources) {
        const std::string k = src.key();
        if (k == g.settings.audioSource) found = true;
        sources += std::string(sources.size() > 1 ? "," : "") + "{\"key\":" + jsonQuote(k) + ",\"name\":" + jsonQuote(narrow(src.name)) + "}";
    }
    if (!found) sources += std::string(sources.size() > 1 ? "," : "") + "{\"key\":" + jsonQuote(g.settings.audioSource) +
                           ",\"name\":\"System audio (what this PC is playing)\"}";
    out.emplace_back("audio.sources", sources + "]");
    out.emplace_back("audio.source", jsonQuote(g.settings.audioSource));
    flag("audio.running", g.audio.isRunning());
    out.emplace_back("audio.status", jsonQuote(narrow(g.audio.status())));
    num("audio.sensitivity", g.settings.sensitivity);
    num("audio.beatThreshold", g.settings.beatThreshold);

    // Look.
    num("look.beatFlash", r.beatFlash);
    num("look.brightness", r.brightness);
    out.emplace_back("look.portrait", r.portrait ? "1" : "0");
    flag("look.frameLocked", g.recorder.isRecording());
    out.emplace_back("look.frameCap", std::to_string(g.settings.frameCap));
}

/// A "set" from the phone.
static void remoteSet(const std::string& id, const FlatJson& m) {
    RenderSettings& r = g.settings.r;
    const double v = m.n("v");
    auto clampTo = [&](float& f, float lo, float hi) { f = std::min(hi, std::max(lo, (float)v)); };
    struct Slider { const char* id; float* f; float lo, hi; };
    const Slider sliders[] = {
        {"style.cycleSeconds", &r.cycleSeconds, 5, 360},
        {"motion.pulse", &r.pulse, 0, 1.5f},       {"motion.squash", &r.squash, 0, 1.5f},
        {"motion.bounce", &r.bounce, 0, 1.5f},     {"motion.slide", &r.slide, 0, 1.5f},
        {"motion.wobble", &r.wobble, 0, 1.5f},     {"layers.wave", &r.layers.wave, 0, 100},
        {"layers.explode", &r.layers.explode, 0, 100}, {"layers.bands", &r.layers.bands, 0, 100},
        {"layers.scatter", &r.layers.scatter, 0, 100},
        {"logo.size", &r.logoSize, 0.08f, 2.4f},   {"logo.glow", &r.glow, 0, 1.5f},
        {"logo.tint", &r.logoTint, 0, 1},
        {"audio.sensitivity", &g.settings.sensitivity, audio_tuning::kSensitivitySliderMin, audio_tuning::kSensitivitySliderMax},
        {"audio.beatThreshold", &g.settings.beatThreshold, audio_tuning::kBeatThresholdSliderMin, audio_tuning::kBeatThresholdSliderMax},
        {"look.beatFlash", &r.beatFlash, 0, 1},    {"look.brightness", &r.brightness, 0.4f, 1.6f},
    };
    for (const auto& s : sliders)
        if (id == s.id) { clampTo(*s.f, s.lo, s.hi); return; }
    if (id == "style.index") {
        const int n = (int)allScenes().size();
        r.sceneIndex = std::clamp((int)v, 0, n - 1);
    } else if (id == "style.autoCycle") r.autoCycle = v != 0;
    else if (id == "milk.cycleUser") r.cycleUserPresets = v != 0;
    else if (id == "logo.show") r.showLogo = v != 0;
    else if (id == "logo.trails") r.logoTrails = v != 0;
    else if (id == "audio.source") {
        const std::string key = m.s("v");
        if (!key.empty() && key != g.settings.audioSource) {
            g.settings.audioSource = key;
            startAudio();
        }
    } else if (id == "look.portrait") {
        if (!g.recorder.isRecording()) r.portrait = v != 0;
    } else if (id == "look.frameCap") {
        const int cap = (int)v;
        g.settings.frameCap = (cap == 30 || cap == 60) ? cap : 0;
    }
}

/// An "act" (a button) from the phone.
static void remoteAct(const std::string& id, const FlatJson& m) {
    RenderSettings& r = g.settings.r;
    if (id == "style.prev") nextScene(-1);
    else if (id == "style.next") nextScene(1);
    else if (id == "style.cycleAll") r.cycleSkip = 0;
    else if (id == "style.cycleNone") {
        const int n = (int)allScenes().size();
        const int bundledEnd = kBuiltInSceneCount + g.milkCatalog.bundledCount;
        const int fixed = std::min(n, 64);
        r.cycleSkip = fixed >= 64 ? ~0ull : ((1ull << std::min(fixed, bundledEnd)) - 1);
    } else if (id == "style.setCycle") r.setInCycle((int)m.n("i", -1), m.n("v") != 0);
    else if (id == "milk.choose") chooseMilkFolder();
    else if (id == "milk.open") openMilkFolder();
    else if (id == "milk.rescan") g.milkRescan = true;
    else if (id == "milk.remove") { g.settings.milkFolder.clear(); g.milkRescan = true; }
    else if (id == "motion.reset") resetMotion(r);
    else if (id == "audio.refresh") refreshSources();
    else if (id == "audio.restart") startAudio();
    else {
        // Logos and text.
        const int i = (int)m.n("i", -1), n = (int)g.settings.items.size();
        if (id == "items.addText") addTextItem();
        else if (i < 0 || i >= n) return;
        else if (id == "items.remove") removeItem(i);
        else if (id == "items.move") moveItem(i, m.n("v") < 0 ? -1 : 1);
        else if (id == "items.replace") gRemote.replaceSlot = i;
        else if (id == "items.setSize") g.settings.items[i].scale = clampItemScale((float)m.n("v", 1));
        else if (g.settings.items[i].isText) {
            OverlayItemInfo& it = g.settings.items[i];
            if (id == "items.setText") { it.text = cleanItemText(m.s("v")); refreshTextItem(i); }
            else if (id == "items.setFont") { it.font = std::clamp((int)m.n("v"), 0, kTextFontCount - 1); refreshTextItem(i); }
            else if (id == "items.setColor") { it.color = std::clamp((int)m.n("v"), 0, kTextColorCount - 1); refreshTextItem(i); }
        }
    }
}

/// A picture sent from the phone: added like a dropped file (or swapped in after Replace...).
static void remoteUpload(int client, const std::string& bytes, const std::string& name) {
    auto tell = [&](const std::string& text) {
        const std::string m = "{\"t\":\"toast\",\"text\":" + jsonQuote(text) + "}";
        remote_send(gRemote.server, client, m.data(), m.size());
    };
    const int slot = gRemote.replaceSlot;
    gRemote.replaceSlot = -1;
    if (slot < 0 && (int)g.settings.items.size() >= kMaxOverlayItems) {
        tell("That's the most: 4 at once. Remove one to add another.");
        return;
    }
    std::string ext = ".png";
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && name.size() - dot <= 5) ext = name.substr(dot);
    for (auto& c : ext) c = (char)std::tolower((unsigned char)c);
    if (ext.find_first_not_of(".abcdefghijklmnopqrstuvwxyz0123456789") != std::string::npos) ext = ".png";
    const std::wstring tmp = dataPath(L"phone-upload" + widen(ext));
    writeFile(tmp, bytes);
    g.pendingReplace = slot;
    const size_t before = g.settings.items.size();
    const std::string firstFile = slot >= 0 && slot < (int)before ? g.settings.items[slot].file : "";
    g.errorMessage.clear();
    loadLogoFrom(tmp, false);   // the phone already offered to clear the background
    deleteItemFile(tmp);
    const bool added = g.settings.items.size() > before ||
                       (slot >= 0 && slot < (int)g.settings.items.size() && g.settings.items[slot].file != firstFile);
    if (!added) {
        tell(g.errorMessage.empty() ? "Couldn't open that picture. Try a PNG or JPG." : narrow(g.errorMessage));
        g.errorMessage.clear();
        return;
    }
    // Name it after the phone's file, not the temporary copy.
    const int at = slot >= 0 ? slot : (int)g.settings.items.size() - 1;
    std::string shown = name.empty() ? "Photo" : name;
    if (shown.size() > 80) shown.resize(80);
    g.settings.items[at].name = shown;
}

static std::string remoteStylesMessage() {
    const auto& scenes = allScenes();
    std::string m = "{\"t\":\"styles\",\"builtIn\":" + std::to_string(kBuiltInSceneCount) +
                    ",\"bundledEnd\":" + std::to_string(kBuiltInSceneCount + g.milkCatalog.bundledCount) +
                    ",\"userStart\":" + std::to_string(g.settings.r.userPresetStart) + ",\"names\":[";
    for (size_t i = 0; i < scenes.size(); ++i) m += (i ? "," : "") + jsonQuote(scenes[i].name);
    return m + "]}";
}

/// Runs every frame: starts / stops the server, applies what the phones changed and sends them
/// what changed in the app (about ten times a second).
static void remoteTick() {
    if (!g.settings.phoneRemote) {
        if (gRemote.server) remote_stop(gRemote.server);
        gRemote = PhoneRemote();
        return;
    }
    if (!gRemote.server) {
        if (gRemote.failed) return;
        gRemote.server = remote_start(47800, remotePlatform());
        if (!gRemote.server) {
            gRemote.failed = true;
            gRemote.error = remote_last_error();
            return;
        }
        remote_set_tokens(gRemote.server, g.settings.phoneTokens.c_str());
        remote_set_address(gRemote.server, g.settings.phoneAddress.c_str());
    }
    {   // save the paired phones (a new phone, or Disconnect)
        std::string tokens = remote_tokens(gRemote.server);
        for (auto& c : tokens) if (c == '\n') c = ',';
        if (!tokens.empty()) tokens.pop_back();
        if (tokens != g.settings.phoneTokens) g.settings.phoneTokens = tokens;
    }
    if (std::getenv("DROPOCALYPSE_REMOTE_LOG")) {   // for testing: print each new pairing address
        static std::string logged;
        const std::string url = remote_pair_url(gRemote.server);
        if (url != logged) { logged = url; std::fprintf(stderr, "phone remote: %s\n", url.c_str()); std::fflush(stderr); }
    }
    RemoteEvent ev;
    bool fresh = false;
    while (remote_next_event(gRemote.server, &ev)) {
        if (ev.type == REMOTE_EVENT_CONNECTED) {
            const std::string styles = remoteStylesMessage();
            remote_send(gRemote.server, ev.client, styles.data(), styles.size());
            std::vector<std::pair<std::string, std::string>> vals;
            remoteValues(vals);
            std::string m = "{\"t\":\"state\",\"v\":{";
            for (size_t i = 0; i < vals.size(); ++i) m += (i ? "," : "") + jsonQuote(vals[i].first) + ":" + vals[i].second;
            m += "}}";
            remote_send(gRemote.server, ev.client, m.data(), m.size());
        } else if (ev.type == REMOTE_EVENT_MESSAGE) {
            FlatJson msg;
            if (!parseFlatJson(std::string(ev.data, ev.size), msg)) continue;
            const std::string t = msg.s("t"), id = msg.s("id");
            if (t == "set") remoteSet(id, msg);
            else if (t == "act") remoteAct(id, msg);
            g.lastActivity = nowSeconds();
            fresh = true;
        } else if (ev.type == REMOTE_EVENT_UPLOAD) {
            remoteUpload(ev.client, std::string(ev.data, ev.size), ev.name ? ev.name : "");
            fresh = true;
        }
    }
    const double now = nowSeconds();
    if (!fresh && now - gRemote.lastSync < 0.1) return;
    gRemote.lastSync = now;
    if (remote_client_count(gRemote.server) == 0) {
        gRemote.sent.clear();
        gRemote.stylesKey.clear();
        return;
    }
    const auto& scenes = allScenes();
    const std::string key = std::to_string(scenes.size()) + "/" + std::to_string(g.settings.r.userPresetStart) +
                            "/" + std::to_string(g.milkCatalog.bundledCount) + "/" +
                            (scenes.empty() ? "" : scenes.back().name);
    if (key != gRemote.stylesKey) {
        gRemote.stylesKey = key;
        const std::string styles = remoteStylesMessage();
        remote_send(gRemote.server, -1, styles.data(), styles.size());
    }
    std::vector<std::pair<std::string, std::string>> vals;
    remoteValues(vals);
    std::string diff;
    for (const auto& kv : vals) {
        auto it = gRemote.sent.find(kv.first);
        if (it != gRemote.sent.end() && it->second == kv.second) continue;
        gRemote.sent[kv.first] = kv.second;
        diff += (diff.empty() ? "" : ",") + jsonQuote(kv.first) + ":" + kv.second;
    }
    if (diff.empty()) return;
    const std::string m = "{\"t\":\"state\",\"v\":{" + diff + "}}";
    remote_send(gRemote.server, -1, m.data(), m.size());
}

/// The Phone remote panel: the switch, the QR code to scan and the connected phones.
static void phonePanelBody() {
    if (ui3d::toggle("Phone remote", &g.settings.phoneRemote) && g.settings.phoneRemote) gRemote.failed = false;
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Control Dropocalypse from your phone's web browser. No app to install.");
    if (!g.settings.phoneRemote) { ImGui::PopTextWrapPos(); return; }
    if (!gRemote.server) {
        ImGui::TextColored(ui3d::col::red, "%s", gRemote.error.empty() ? "Starting..." : gRemote.error.c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    const std::string url = remote_pair_url(gRemote.server);
    const std::string code = remote_pair_code(gRemote.server);
    if (code != gRemote.qrCode) {   // a phone just used the code: hide the new one again
        if (!gRemote.qrCode.empty()) gRemote.showQr = false;
        gRemote.qrCode = code;
    }
    if (url.empty()) {
        ImGui::TextColored(ui3d::col::red, "No local network found. Connect this computer to Wi-Fi (or to your "
                                           "phone's hotspot) to use the phone remote.");
    } else if (!gRemote.showQr) {
        if (ui3d::button("Show QR code to pair a phone")) gRemote.showQr = true;
        ImGui::TextDisabled("Hidden so an audience can't scan it off the screen. Paired phones reconnect on "
                            "their own.");
    } else {
        if (url != gRemote.qrFor) {
            gRemote.qrFor = url;
            gRemote.qr.assign(177 * 177, 0);
            gRemote.qrSize = remote_qr(url.c_str(), gRemote.qr.data(), (int)gRemote.qr.size());
        }
        if (gRemote.qrSize > 0) {
            const float side = 190 * g.dpi, quiet = 4;
            const float cell = side / (gRemote.qrSize + quiet * 2);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + side, p.y + side), IM_COL32(255, 255, 255, 255), 6 * g.dpi);
            for (int y = 0; y < gRemote.qrSize; ++y)
                for (int x = 0; x < gRemote.qrSize; ++x)
                    if (gRemote.qr[y * gRemote.qrSize + x]) {
                        const float x0 = p.x + (x + quiet) * cell, y0 = p.y + (y + quiet) * cell;
                        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + cell + 0.5f, y0 + cell + 0.5f), IM_COL32(0, 0, 0, 255));
                    }
            ImGui::Dummy(ImVec2(side, side));
        }
        ImGui::TextUnformatted("Scan with your phone's camera.");
        ImGui::TextDisabled("Or open %s", url.c_str());
        ImGui::TextDisabled("The code works once; each phone gets a new one.");
        if (ui3d::button("Hide QR code")) gRemote.showQr = false;
    }
    // Several networks (Ethernet and Wi-Fi, a VPN): choose the one the phone is on.
    if (nowSeconds() - gRemote.addressesAt > 3) {
        gRemote.addressesAt = nowSeconds();
        gRemote.addresses.clear();
        const std::string all = remote_addresses(gRemote.server);
        size_t a = 0;
        while (a < all.size()) {
            size_t b = all.find('\n', a), tab = all.find('\t', a);
            if (b == std::string::npos) break;
            if (tab > b) tab = b;
            gRemote.addresses.emplace_back(all.substr(a, tab - a), tab < b ? all.substr(tab + 1, b - tab - 1) : "");
            a = b + 1;
        }
    }
    if (gRemote.addresses.size() > 1 || !g.settings.phoneAddress.empty()) {
        ImGui::TextDisabled("Network:");
        auto label = [](const std::pair<std::string, std::string>& e) {
            return e.second.empty() ? e.first : e.first + "  (" + e.second + ")";
        };
        const std::string cur = g.settings.phoneAddress.empty()
                                    ? "Automatic (" + std::string(remote_local_ip(gRemote.server)) + ")"
                                    : g.settings.phoneAddress;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ui3d::beginCombo("##phonenet", cur.c_str())) {
            if (ImGui::Selectable("Automatic", g.settings.phoneAddress.empty())) {
                g.settings.phoneAddress.clear();
                remote_set_address(gRemote.server, "");
            }
            for (const auto& e : gRemote.addresses)
                if (ImGui::Selectable(label(e).c_str(), e.first == g.settings.phoneAddress)) {
                    g.settings.phoneAddress = e.first;
                    remote_set_address(gRemote.server, e.first.c_str());
                }
            ImGui::EndCombo();
        }
    }
    ImGui::TextDisabled("The phone and this computer must be on the same Wi-Fi (or this computer joins the "
                        "phone's hotspot).");
#ifdef _WIN32
    ImGui::TextDisabled("If Windows asks, allow Dropocalypse on private networks.");
#endif
    ImGui::Spacing();
    const std::string phones = remote_clients(gRemote.server);
    if (phones.empty()) {
        ImGui::TextDisabled("No phones connected.");
        if (!g.settings.phoneTokens.empty() && ui3d::button("Forget paired phones"))
            remote_disconnect_all(gRemote.server);
    } else {
        ImGui::TextUnformatted("Connected:");
        size_t a = 0;
        while (a < phones.size()) {
            size_t b = phones.find('\n', a);
            ImGui::BulletText("%s", phones.substr(a, b - a).c_str());
            a = b + 1;
        }
        if (ui3d::button("Disconnect phones")) remote_disconnect_all(gRemote.server);
        ImGui::TextDisabled("Disconnected phones need to scan a new QR code.");
    }
    ImGui::PopTextWrapPos();
}

// ---- "Make the background transparent?" (shared/remote/logo_background.cpp does the work).
/// Corner logos are slots kCornerSlot + corner.
constexpr int kCornerSlot = 100;
static int backgroundPromptSlot() {
    if (gBg.corner >= 0)
        return gBg.corner < kCornerCount && g.settings.corners[gBg.corner].file == gBg.file ? kCornerSlot + gBg.corner : -1;
    for (size_t i = 0; i < g.settings.items.size(); ++i)
        if (!g.settings.items[i].isText && g.settings.items[i].file == gBg.file) return (int)i;
    return -1;
}

/// Shows the transparent version on the visuals (premultiplied, as the renderer wants it).
static void showClearBackground(int slot) {
    const LogoImage& o = gBg.original;
    if (o.anim) {
        // Animated GIF: every frame loses the same background color (logo_anim.h).
        LogoImage img;
        std::wstring err;
        if (!loadLogoImage(widen(gBg.file), img, err, gBg.holes ? 2 : 1)) return;
        if (slot >= kCornerSlot) {
            g.cornerImages[slot - kCornerSlot] = std::move(img);
            applyCorner(slot - kCornerSlot);
            return;
        }
        g.itemImages[slot] = std::move(img);
        applyItems();
        return;
    }
    // Loaded logos are premultiplied RGBA; un-premultiply into straight alpha before removing the
    // background so edge colors aren't darkened twice and saved PNGs carry standard straight alpha.
    std::vector<uint8_t> straight = o.rgba;
    for (size_t p = 0; p + 3 < straight.size(); p += 4) {
        const unsigned a = straight[p + 3];
        if (a > 0 && a < 255) {
            for (int c = 0; c < 3; ++c) straight[p + c] = (uint8_t)std::min(255u, (straight[p + c] * 255u + a / 2u) / a);
        }
    }
    gBg.clear.resize(straight.size());
    logo_remove_background(straight.data(), gBg.clear.data(), o.width, o.height, gBg.holes ? 1 : 0);
    LogoImage img;
    img.width = o.width;
    img.height = o.height;
    img.rgba = gBg.clear;
    for (size_t p = 0; p + 3 < img.rgba.size(); p += 4) {
        const unsigned a = img.rgba[p + 3];
        for (int c = 0; c < 3; ++c) img.rgba[p + c] = (uint8_t)((img.rgba[p + c] * a + 127) / 255);
    }
    if (slot >= kCornerSlot) {
        g.cornerImages[slot - kCornerSlot] = std::move(img);
        applyCorner(slot - kCornerSlot);
        return;
    }
    g.itemImages[slot] = std::move(img);
    applyItems();
}

/// Keeps the transparent version (saved as a PNG, so it stays after a restart) or goes back.
static void finishBackgroundPrompt(int slot, bool keep) {
    if (gBg.original.anim && slot >= 0) {
        // Animated GIF: keep a copy of the original named ".clear1.gif"/".clear2.gif"; it's made
        // transparent again each time it loads (GIF can't store the soft edges).
        std::string& file = slot >= kCornerSlot ? g.settings.corners[slot - kCornerSlot].file : g.settings.items[slot].file;
        const std::string dest = narrow(dataPath(fileNameOf(widen(gifClearName(file, gBg.holes)))));
        if (keep && (dest == file || copyItemFile(widen(file), widen(dest)))) {
            const bool own = slot >= kCornerSlot ? isOwnDataFile(file) : isOwnItemFile(g.settings.items[slot]);
            if (own && dest != file) deleteItemFile(widen(file));
            file = dest;
        } else if (slot >= kCornerSlot) {
            g.cornerImages[slot - kCornerSlot] = gBg.original;
            applyCorner(slot - kCornerSlot);
        } else {
            g.itemImages[slot] = gBg.original;
            applyItems();
        }
        gBg = BackgroundPrompt();
        return;
    }
    if (slot >= kCornerSlot) {
        const int c = slot - kCornerSlot;
        CornerLogoInfo& ci = g.settings.corners[c];
        size_t size = 0;
        uint8_t* png = keep && !gBg.clear.empty()
                           ? logo_encode_png(gBg.clear.data(), gBg.original.width, gBg.original.height, &size)
                           : nullptr;
        if (png) {
            static unsigned counter = 0;
            const std::wstring dest = dataPath(L"corner-" + std::to_wstring(c) + L"-" +
                                               std::to_wstring((long long)std::time(nullptr)) + L"-clear-" +
                                               std::to_wstring(++counter) + L".png");
            writeFile(dest, std::string((const char*)png, size));
            logo_free(png);
            if (isOwnDataFile(ci.file)) deleteItemFile(widen(ci.file));
            ci.file = narrow(dest);
        } else {
            g.cornerImages[c] = gBg.original;
            applyCorner(c);
        }
        gBg = BackgroundPrompt();
        return;
    }
    if (slot >= 0) {
        if (keep && !gBg.clear.empty()) {
            size_t size = 0;
            uint8_t* png = logo_encode_png(gBg.clear.data(), gBg.original.width, gBg.original.height, &size);
            static unsigned counter = 0;
            const std::wstring dest = dataPath(L"logo-" + std::to_wstring((long long)std::time(nullptr)) + L"-clear-" +
                                               std::to_wstring(++counter) + L".png");
            if (png) {
                writeFile(dest, std::string((const char*)png, size));
                logo_free(png);
                OverlayItemInfo& it = g.settings.items[slot];
                if (isOwnItemFile(it)) deleteItemFile(widen(it.file));
                it.file = narrow(dest);
            }
        } else {
            g.itemImages[slot] = gBg.original;
            applyItems();
        }
    }
    gBg = BackgroundPrompt();
}

static void drawBackgroundPrompt() {
    if (!gBg.active) return;
    const int slot = backgroundPromptSlot();
    if (slot < 0) { gBg = BackgroundPrompt(); return; }   // the item was removed meanwhile
    ImGuiIO& io = ImGui::GetIO();
    const float w = std::min(420 * g.dpi, io.DisplaySize.x - 32 * g.dpi);
    // Near the top, so the logo in the middle stays in view for the preview.
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 70 * g.dpi), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::Begin("Transparent background", nullptr,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushTextWrapPos(0);
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (!gBg.previewing) {
        ImGui::TextUnformatted("This picture has a solid background. Make the background transparent?");
        ImGui::TextDisabled("Works best for logos on a plain color.");
        if (ui3d::button("No, keep it", ImVec2(half, 0))) finishBackgroundPrompt(slot, false);
        ImGui::SameLine();
        if (ui3d::button("Yes", ImVec2(half, 0))) {
            gBg.previewing = true;
            showClearBackground(slot);
        }
    } else {
        ImGui::TextUnformatted("Here's how it looks on the visuals.");
        if (ui3d::toggle("Also clear enclosed areas (like inside letters)", &gBg.holes)) showClearBackground(slot);
        if (ui3d::button("Use the original", ImVec2(half, 0))) finishBackgroundPrompt(slot, false);
        ImGui::SameLine();
        if (ui3d::button("Use it", ImVec2(half, 0))) finishBackgroundPrompt(slot, true);
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

// ---- Panel contents, shared by the toolbar's drop-downs and the detached controls window.
static void motionPanelBody(RenderSettings& r) {
    ui3d::beginWell();
    slider("Pulse", &r.pulse, 0, 1.5f);
    slider("Squash & stretch", &r.squash, 0, 1.5f);
    slider("Bounce", &r.bounce, 0, 1.5f);
    slider("Slide", &r.slide, 0, 1.5f);
    slider("Wobble", &r.wobble, 0, 1.5f);
    ui3d::endWell();
    ImGui::TextUnformatted("Logo layers");
    ui3d::beginWell();
    slider("Wave", &r.layers.wave, 0, 100, "%.0f");
    slider("Explode", &r.layers.explode, 0, 100, "%.0f");
    slider("Bands", &r.layers.bands, 0, 100, "%.0f");
    slider("Scatter", &r.layers.scatter, 0, 100, "%.0f");
    ui3d::endWell();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Each separate shape in your logo (a letter, an icon) moves on its own. 0 = still, "
                        "100 = super wild; mix as many as you like. Wave: hops left to right. Explode: bursts "
                        "outward. Bands: rides the bass/mid/treble. Scatter: flies every which way.");
    ImGui::PopTextWrapPos();
    if (ui3d::button("Reset to defaults")) resetMotion(r);
}

/// Corner logos: one row per corner with its switch, picture and its own Size.
static void cornersEditor(float width) {
    ImGui::Spacing();
    ui3d::toggle("Corner logos (venue, sponsors)##cornersOn", &g.settings.cornersEnabled);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Still pictures that stay put in the corners. Turn on to show them and their settings.");
    if (!g.settings.cornersEnabled) return;
    ImGui::TextDisabled("Still pictures that stay put in the corners. Pick the corners you want:");
    const ImGuiStyle& st = ImGui::GetStyle();
    for (int c = 0; c < kCornerCount; ++c) {
        CornerLogoInfo& ci = g.settings.corners[c];
        ImGui::PushID(1000 + c);
        const float x0 = ImGui::GetCursorPosX();
        bool on = ci.on;
        if (ui3d::toggle(cornerName(c), &on)) {
            if (on && ci.file.empty()) chooseCornerLogo(c);   // turns on once a picture is chosen
            else ci.on = on;
        }
        const float labelEnd = x0 + ui3d::px(42) + st.ItemInnerSpacing.x +
                               ImGui::CalcTextSize("Bottom right").x + st.ItemSpacing.x * 2;
        const char* pick = ci.file.empty() ? "Choose..." : "Replace...";
        const float pickW = ui3d::keyWidth(pick), removeW = ci.file.empty() ? 0 : ui3d::keyWidth("Remove");
        const float right = pickW + (removeW > 0 ? removeW + st.ItemSpacing.x : 0);
        const float nameW = std::max(20 * g.dpi, x0 + width - labelEnd - right - st.ItemSpacing.x);
        ImGui::SameLine(labelEnd);
        ImGui::AlignTextToFramePadding();
        if (ci.file.empty()) ImGui::TextDisabled("%s", ellipsize("No picture", nameW).c_str());
        else ImGui::TextUnformatted(ellipsize(ci.name.empty() ? std::string("Logo") : ci.name, nameW).c_str());
        if (ImGui::IsItemHovered() && !ci.name.empty()) ImGui::SetTooltip("%s", ci.name.c_str());
        ImGui::SameLine(x0 + width - right);
        if (ui3d::button(pick)) chooseCornerLogo(c);
        if (!ci.file.empty()) {
            ImGui::SameLine();
            if (ui3d::button("Remove")) removeCornerLogo(c);
        }
        if (!ci.file.empty()) {
            ImGui::Indent(ui3d::px(50));
            ImGui::BeginDisabled(gBg.active);
            if (ui3d::button("Remove background..."))
                clearCornerBackground(c);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Make a plain-colored background transparent. You see it before you keep it.");
            float pct = clampCornerSize(ci.size) * 100.0f;
            if (slider("Size##corner", &pct, kCornerSizeMin * 100.0f, kCornerSizeMax * 100.0f, "%.0f%%"))
                ci.size = clampCornerSize(pct / 100.0f);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Its longer side, as a share of the screen's height. The gap to the edges "
                                  "stays the same at every size.");
            ImGui::Unindent(ui3d::px(50));
        }
        ImGui::PopID();
    }
}

static void logoPanelBody(RenderSettings& r) {
    ui3d::beginWell();
    slider("Size (all)", &r.logoSize, 0.08f, 2.4f);
    slider("Glow", &r.glow, 0, 1.5f);
    slider("Color tint", &r.logoTint, 0, 1);
    ui3d::endWell();
    ui3d::toggle("Logo trails (feeds into the visuals)", &r.logoTrails);
    ui3d::toggle("Show logos (G)", &r.showLogo);
}

static void audioPanelBody() {
    std::string curName = "System audio (what this PC is playing)";
    for (const auto& s : g.sources)
        if (s.key() == g.settings.audioSource) curName = narrow(s.name);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ui3d::beginCombo("##source", curName.c_str())) {
        for (const auto& s : g.sources) {
            std::string k = s.key();
            if (ImGui::Selectable(narrow(s.name).c_str(), k == g.settings.audioSource)) {
                g.settings.audioSource = k;
                startAudio();
            }
        }
        ImGui::EndCombo();
    }
    if (ui3d::button("Refresh devices")) refreshSources();
    ImGui::SameLine();
    if (ui3d::button("Restart audio")) startAudio();
    ui3d::beginWell();
    slider("Sensitivity", &g.settings.sensitivity, audio_tuning::kSensitivitySliderMin, audio_tuning::kSensitivitySliderMax);
    slider("Beat threshold", &g.settings.beatThreshold, audio_tuning::kBeatThresholdSliderMin,
           audio_tuning::kBeatThresholdSliderMax, "%.2fx");
    ui3d::endWell();
    ImGui::TextDisabled("%s", narrow(g.audio.status()).c_str());
}

static void lookPanelBody(RenderSettings& r) {
    ui3d::beginWell();
    slider("Beat flash", &r.beatFlash, 0, 1);
    slider("Brightness", &r.brightness, 0.4f, 1.6f);
    ui3d::endWell();
    ImGui::TextUnformatted("Frame");
    ImGui::BeginDisabled(g.recorder.isRecording());
    {
        const char* frames[2] = {"Landscape", "Portrait (9:16)"};
        int f = r.portrait ? 1 : 0;
        if (ui3d::segmented("frame", frames, 2, &f)) r.portrait = f == 1;
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped(r.portrait
                           ? "Portrait centers a vertical frame. Recordings are 720x1280, 1080x1920, or 2160x3840."
                           : "Landscape fills the window.");
    ImGui::TextUnformatted("Frame rate");
    {
        const char* rates[3] = {"Display", "60", "30"};
        int f = g.settings.frameCap == 60 ? 1 : g.settings.frameCap == 30 ? 2 : 0;
        if (ui3d::segmented("rate", rates, 3, &f)) g.settings.frameCap = f == 1 ? 60 : f == 2 ? 30 : 0;
    }
    ImGui::TextDisabled("Display matches the monitor. 60 and 30 use less CPU.");
}


/// Copyright, license summary and buttons for the full texts, at the bottom of the Updates menu.
static void aboutBody() {
    ImGui::Separator();
    ImGui::TextDisabled("Copyright (c) 2026 Allen Robberson");
    ImGui::TextWrapped("Free to use, including at paid gigs, venues and streams. Not for resale. "
                       "License: PolyForm Noncommercial 1.0.0 with an extra permission for shows.");
    if (ui3d::smallButton("License")) openLicenseDoc("LICENSE.txt");
    ImGui::SameLine();
    if (ui3d::smallButton("Third-party notices")) openLicenseDoc("THIRD-PARTY-NOTICES.txt");
}

/// The Updates menu: version, check now, automatic checks, and installing a new version.
static void updatesPanelBody() {
    if (kStoreEdition) {
        ImGui::TextUnformatted("Updates come automatically from the Microsoft Store.");
        ImGui::TextDisabled("Version %s", APP_VERSION_STR);
        if (ui3d::button("What's new")) showWhatsNew();
        aboutBody();
        return;
    }
    if (updateAvailable() && !g.settings.latestVersion.empty()) {
        ImGui::TextUnformatted(("Dropocalypse " + g.settings.latestVersion + " is available").c_str());
        drawUpdatePopupBody();
        ImGui::Separator();
    } else {
        ImGui::TextUnformatted("You have the latest version.");
    }
    if (ui3d::toggle("Check for updates automatically", &g.settings.checkForUpdates) && g.settings.checkForUpdates)
        startUpdateCheck(false);
    if (ui3d::button(gUpdate.checking ? "Checking..." : "Check now") && !gUpdate.checking) startUpdateCheck(true);
    ImGui::SameLine();
    if (ui3d::button("What's new")) showWhatsNew();
    ImGui::SameLine();
    ImGui::TextDisabled("Version %s", APP_VERSION_STR);
    {
        std::lock_guard<std::mutex> lock(gUpdate.m);
        if (!gUpdate.message.empty()) ImGui::TextUnformatted(gUpdate.message.c_str());
    }
    aboutBody();
}

static void styleRow(RenderSettings& r, int i, int cur) {
    const auto& scenes = allScenes();
    ImGui::PushID(i);
    const bool user = r.userPresetStart >= 0 && i >= r.userPresetStart;
    if (!user) {
        bool on = r.inCycle(i);
        if (ImGui::Checkbox("##cycle", &on)) r.setInCycle(i, on);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Include %s in auto-cycle", scenes[i].name);
        ImGui::SameLine();
    }
    char label[160];
    if (user) std::snprintf(label, sizeof(label), "%s", scenes[i].name);
    else std::snprintf(label, sizeof(label), "%d. %s", i + 1, scenes[i].name);
    if (ImGui::Selectable(label, i == cur)) r.sceneIndex = i;
    if (user && ImGui::IsItemHovered() && i - kBuiltInSceneCount < (int)g.milkCatalog.presets.size())
        ImGui::SetTooltip("%s", pathUtf8(g.milkCatalog.presets[i - kBuiltInSceneCount].path).c_str());
    ImGui::PopID();
}

/// The user's own MilkDrop presets: the folder, whether they join auto-cycle, and a searchable list.
static void milkFolderBody(RenderSettings& r, int cur) {
    ImGui::SeparatorText("Your MilkDrop presets");
    if (!g.milkHost.available()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", g.milkHost.error().empty() ? "The MilkDrop engine isn't available."
                                                              : g.milkHost.error().c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::PushTextWrapPos(0);
    if (g.settings.milkFolder.empty())
        ImGui::TextDisabled("Pick a folder of .milk files (subfolders too), for example a MilkDrop or "
                            "NestDrop \"Presets\" folder. A \"Textures\" folder next to it is used as well.");
    else
        ImGui::TextDisabled("%s", narrow(g.settings.milkFolder).c_str());
    ImGui::PopTextWrapPos();
    if (ui3d::button(g.settings.milkFolder.empty() ? "Choose folder..." : "Change folder...")) chooseMilkFolder();
    if (!g.settings.milkFolder.empty()) {
        ImGui::SameLine();
        if (ui3d::button("Open")) openMilkFolder();
        ImGui::SameLine();
        if (ui3d::button("Rescan")) g.milkRescan = true;
        ImGui::SameLine();
        if (ui3d::button("Remove")) {
            g.settings.milkFolder.clear();
            g.milkRescan = true;
        }
    }
    if (g.settings.milkFolder.empty()) return;

    const int count = g.milkCatalog.userCount();
    if (count == 0) {
        ImGui::TextDisabled("No .milk files found in this folder.");
        return;
    }
    ImGui::TextDisabled(g.milkCatalog.userTruncated ? "First %d presets" : "%d presets", count);
    ui3d::toggle("Include these in auto-cycle", &r.cycleUserPresets);

    static char filter[96] = "";
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##milkfilter", "Search presets", filter, sizeof(filter));
    static std::vector<int> shown;
    static std::string lastFilter = "\x01";
    static size_t lastCount = (size_t)-1;
    if (lastFilter != filter || lastCount != (size_t)count) {
        lastFilter = filter;
        lastCount = (size_t)count;
        shown.clear();
        const std::string needle = milkLower(filter);
        for (int k = 0; k < count; ++k) {
            const MilkPreset& p = g.milkCatalog.presets[g.milkCatalog.bundledCount + k];
            if (needle.empty() || milkLower(p.name).find(needle) != std::string::npos)
                shown.push_back(r.userPresetStart + k);
        }
    }
    if (ImGui::BeginChild("##milklist", ImVec2(0, 220 * g.dpi), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clip;
        clip.Begin((int)shown.size());
        while (clip.Step())
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; ++k) styleRow(r, shown[k], cur);
    }
    ImGui::EndChild();
    if (shown.empty()) ImGui::TextDisabled("No presets match.");
}

static void styleListBody(RenderSettings& r, int cur) {
    const int n = (int)allScenes().size();
    const int bundledEnd = kBuiltInSceneCount + g.milkCatalog.bundledCount;
    const int fixed = std::min(n, 64); // styles with their own auto-cycle checkbox
    // How long each style stays up, then the list: click a name to show it; checkboxes pick
    // which styles auto-cycle rotates through.
    ui3d::beginWell();
    slider("Change style every", &r.cycleSeconds, 5, 360, "%.0f s");
    ui3d::endWell();
    ui3d::toggle("Auto-cycle (A)", &r.autoCycle);
    ImGui::TextDisabled("Checked = included in auto-cycle");
    if (ui3d::smallButton("All")) r.cycleSkip = 0;
    ImGui::SameLine();
    if (ui3d::smallButton("None"))
        r.cycleSkip = fixed >= 64 ? ~0ull : ((1ull << std::min(fixed, bundledEnd)) - 1);
    ImGui::Separator();
    for (int i = 0; i < std::min(n, kBuiltInSceneCount); ++i) styleRow(r, i, cur);
    if (bundledEnd > kBuiltInSceneCount) {
        ImGui::SeparatorText("MilkDrop");
        for (int i = kBuiltInSceneCount; i < bundledEnd && i < n; ++i) styleRow(r, i, cur);
    }
    milkFolderBody(r, cur);
    ImGui::Separator();
    int checked = 0, cycling = 0;
    for (int i = 0; i < std::min(n, bundledEnd); ++i) {
        ++cycling;
        if (r.inCycle(i)) ++checked;
    }
    if (checked == 0) ImGui::TextDisabled("Nothing checked: auto-cycle uses every style");
    else ImGui::TextDisabled("Auto-cycle: %d of %d styles%s", checked, cycling,
                             (r.userPresetStart >= 0 && r.cycleUserPresets) ? ", plus your presets" : "");
}

static void keysPanelBody() {
    for (const KeyHelp& row : kKeyHelp) {   // shared/core/key_bindings.h
        ImGui::TextUnformatted(row.keys);
        ImGui::SameLine(110 * g.dpi);
        ImGui::TextDisabled("%s", row.what);
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Move the mouse to the top edge to bring the toolbar back. On a small screen the menus "
                        "show single letters: hold the mouse over one to see its name.");
}

/// Runs a keyboard shortcut (see shared/core/key_bindings.h). Returns false when the key should
/// go on to the window as usual.
static bool runKeyAction(KeyAction action) {
    switch (action) {
    case KeyAction::NextStyle: nextScene(1); return true;
    case KeyAction::PreviousStyle: nextScene(-1); return true;
    case KeyAction::ToggleFullscreen: toggleFullscreen(); return true;
    case KeyAction::Escape:
        if (g.toolbarVisible && !g.anyPopupOpen && !g.settings.controlsDetached) g.toolbarVisible = false;
        else if (g.fullscreen) toggleFullscreen();
        return true;
    case KeyAction::ToggleToolbar:
        if (g.settings.controlsDetached) return false;
        g.toolbarVisible = !g.toolbarVisible;
        g.lastActivity = nowSeconds();
        return true;
    case KeyAction::ToggleDetach: g.wantDetach = g.settings.controlsDetached ? 0 : 1; return true;
    case KeyAction::ToggleRecording: toggleRecording(); return true;
    case KeyAction::ChooseLogo: chooseLogo(); return true;
    case KeyAction::ToggleLogo: g.settings.r.showLogo = !g.settings.r.showLogo; return true;
    case KeyAction::ToggleAutoCycle: g.settings.r.autoCycle = !g.settings.r.autoCycle; return true;
    case KeyAction::Quit: return false;   // handled by each platform's handleKey
    }
    return false;
}

/// The toolbar over the visuals (it slides away when idle). Left: the style with its arrows,
/// auto-cycle, the menus and record. Right: Detach, Screen, Updates and Keys. The menus show
/// their full names when there's room and single letters (with the name on hover) when there isn't.
static void drawToolbar(float dt) {
    ImGuiIO& io = ImGui::GetIO();
    ui3d::setScale(g.dpi);
    RenderSettings& r = g.settings.r;
    float target = g.toolbarVisible ? 1.0f : 0.0f;
    g.toolbarAnim += (target - g.toolbarAnim) * std::min(1.0f, dt * 14.0f);
    if (g.toolbarAnim < 0.01f && !g.toolbarVisible) return;

    const float h = toolbarHeight();
    ImGui::SetNextWindowPos(ImVec2(0, -h * (1.0f - g.toolbarAnim)));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, h));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##toolbar", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar();
    {   // a raised edge along the bottom of the bar
        const ImVec2 p = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddRectFilled({p.x, p.y + h - 3 * g.dpi}, {p.x + io.DisplaySize.x, p.y + h},
                                                  ImGui::GetColorU32(ui3d::col::keyBase));
    }

    const auto& scenes = allScenes();
    const int n = (int)scenes.size();
    const int cur = ((r.sceneIndex % n) + n) % n;
    const bool rec = g.recorder.isRecording();
    const bool highlight = updateAvailable() &&
                           (installBusy() || (long long)std::time(nullptr) >= g.settings.updateSnoozeUntil);

    using ui3d::BarItem;
    using ui3d::Glyph;
    using ui3d::Look;
    std::vector<BarItem> bar;
    auto add = [&](BarItem it) {
        bar.push_back(std::move(it));
        return (int)bar.size() - 1;
    };
    auto menuKey = [&](const char* id, const char* word, const char* letter, const char* name, bool right = false) {
        BarItem it;
        it.id = id;
        it.word = word;
        it.letter = letter;
        it.name = name;
        it.caret = true;
        it.right = right;
        it.look = ImGui::IsPopupOpen(id + 2) ? Look::On : Look::Normal;   // "##motion" -> "motion"
        return add(it);
    };
    BarItem divider;
    divider.divider = true;

    BarItem it;
    it.id = "##prev"; it.name = "Previous style (Left arrow)"; it.glyph = Glyph::Left; it.square = true;
    const int iPrev = add(it);
    it = BarItem();
    it.id = "##stylename"; it.word = scenes[cur].name; it.letter = scenes[cur].name; it.name = "Pick a style";
    it.look = ImGui::IsPopupOpen("stylelist") ? Look::On : Look::Name;
    it.wordWidth = 180 * g.dpi; it.letterWidth = 128 * g.dpi;
    const int iName = add(it);
    it = BarItem();
    it.id = "##next"; it.name = "Next style (Right arrow)"; it.glyph = Glyph::Right; it.square = true;
    const int iNext = add(it);
    it = BarItem();
    it.id = "##auto"; it.word = "Auto"; it.letter = " "; it.glyph = Glyph::Cycle;
    it.name = r.autoCycle ? "Auto-cycle is on (A). Click the style name to set how often it changes."
                          : "Auto-cycle is off (A). Click the style name to set how often it changes.";
    it.look = r.autoCycle ? Look::Lit : Look::Normal; it.spin = r.autoCycle;
    const int iAuto = add(it);
    add(divider);
    const int iLogo = menuKey("##logos", "Logo", "L", "Logos and text");
    const int iMotion = menuKey("##motion", "Motion", "M", "Motion");
    const int iAudio = menuKey("##audio", g.audio.isRunning() ? "Audio" : "Audio (off)", "A",
                               g.audio.isRunning() ? "Audio" : "Audio (off)");
    if (!g.audio.isRunning() && bar[iAudio].look == Look::Normal) bar[iAudio].look = Look::Alert;
    const int iLook = menuKey("##look", "Look", "V", "Look");
    add(divider);
    const std::string recTime = rec ? recordTimeLabel() : std::string();
    it = BarItem();
    it.id = "##record"; it.word = rec ? "Stop " + recTime : "Record"; it.letter = rec ? recTime : " ";
    it.name = rec ? "Stop recording and save the video (R)" : "Record the visuals and music to a video (R)";
    it.glyph = rec ? Glyph::Stop : Glyph::Dot; it.look = rec ? Look::Recording : Look::Normal;
    const int iRec = add(it);
    it = BarItem();
    it.id = "##recopts"; it.letter = " "; it.glyph = Glyph::Down; it.name = "Recording settings";
    it.wordWidth = it.letterWidth = 26 * g.dpi;
    it.look = ImGui::IsPopupOpen("recopts") ? Look::On : Look::Normal;
    const int iRecOpts = add(it);
    it = BarItem();
    it.id = "##detach"; it.word = "Detach"; it.right = true;   // always the full word: easy to find
    it.name = "Move the controls into their own window (for a second screen)";
    const int iDetach = add(it);
    const int iPhone = menuKey("##phone", "Phone", "P", "Phone remote", true);
    if (g.settings.phoneRemote && gRemote.server && remote_client_count(gRemote.server) > 0) bar[iPhone].look = Look::Lit;
    const int iScreen = menuKey("##screen", "Screen", "S", "Screen", true);
    std::string updWord = installBusy() ? "Updating " + std::to_string((int)(gInstall.progress * 100)) + "%"
                          : highlight   ? "Update " + g.settings.latestVersion
                                        : std::string("Updates");
    const int iUpd = menuKey("##update", "", "U", highlight ? "Update available" : "Updates", true);
    bar[iUpd].word = updWord;
    if (highlight) bar[iUpd].look = Look::On;
    const int iKeys = menuKey("##keys", "Keys", "?", "Keyboard shortcuts", true);

    char frameLabel[32] = {};
    if (g.frameMs > 0) std::snprintf(frameLabel, sizeof(frameLabel), "  ·  %.1f ms", g.frameMs);
    const std::string status = narrow(g.audio.status()) + frameLabel;
    ui3d::toolbar(bar, 10 * g.dpi, io.DisplaySize.x - 10 * g.dpi, 0, status.c_str());

    if (bar[iPrev].clicked) nextScene(-1);
    if (bar[iNext].clicked) nextScene(1);
    if (bar[iName].clicked) ui3d::openUnder("stylelist", bar[iName]);
    if (bar[iAuto].clicked) r.autoCycle = !r.autoCycle;
    if (bar[iLogo].clicked) ui3d::openUnder("logos", bar[iLogo]);
    if (bar[iMotion].clicked) ui3d::openUnder("motion", bar[iMotion]);
    if (bar[iAudio].clicked) ui3d::openUnder("audio", bar[iAudio]);
    if (bar[iLook].clicked) ui3d::openUnder("look", bar[iLook]);
    if (bar[iRec].clicked) toggleRecording();
    if (bar[iRecOpts].clicked) ui3d::openUnder("recopts", bar[iRecOpts]);
    if (bar[iDetach].clicked) g.wantDetach = 1;
    if (bar[iPhone].clicked) ui3d::openUnder("phone", bar[iPhone]);
    if (bar[iScreen].clicked) ui3d::openUnder("screen", bar[iScreen]);
    if (bar[iUpd].clicked) ui3d::openUnder("update", bar[iUpd]);
    if (bar[iKeys].clicked) ui3d::openUnder("keys", bar[iKeys]);

    // ---- The drop-down menus, each titled with its full name.
    const float menuW = 320 * g.dpi;
    auto body = [&](float w) {
        ImGui::Dummy(ImVec2(w, 0));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
    };
    if (ui3d::beginMenu("stylelist", "Styles", "Click a name to show it")) {
        body(menuW);
        styleListBody(r, cur);
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("logos", "Logos and text")) {
        body(430 * g.dpi);
        itemsEditor(430 * g.dpi);
        ImGui::Separator();
        logoPanelBody(r);
        cornersEditor(430 * g.dpi);
        if (!g.settings.items.empty() && ui3d::button("Remove all")) clearLogo();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("motion", "Motion", "Your logo's moves, driven by the bass")) {
        body(menuW);
        motionPanelBody(r);
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("audio", "Audio", "What Dropocalypse listens to")) {
        body(menuW);
        audioPanelBody();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("look", "Look")) {
        body(menuW);
        lookPanelBody(r);
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("recopts", "Recording")) {
        body(menuW);
        recordSettingsBody();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("phone", "Phone remote", "Control Dropocalypse from your phone")) {
        body(280 * g.dpi);
        phonePanelBody();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("screen", "Screen")) {
        body(280 * g.dpi);
        ImGui::TextDisabled("Show the visuals full screen on:");
        HMONITOR cur = visualsMonitor();
        for (const auto& d : listDisplays()) {
            bool here = d.handle == cur && g.fullscreen;
            if (ImGui::MenuItem(d.name.c_str(), nullptr, here)) showVisualsOn(d);
        }
        ImGui::Spacing();
        if (ui3d::button(g.fullscreen ? "Exit full screen (F)" : "Full screen (F)", ImVec2(-FLT_MIN, 0))) {
            toggleFullscreen();
            ImGui::CloseCurrentPopup();
        }
        if (ui3d::button("Detach the controls (D)", ImVec2(-FLT_MIN, 0))) {
            g.wantDetach = 1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("update", "Updates")) {
        body(menuW);
        updatesPanelBody();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }
    if (ui3d::beginMenu("keys", "Keyboard shortcuts")) {
        body(menuW);
        keysPanelBody();
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
    }

    ImGui::End();
}

// ---- Detached controls window: everything stacked top to bottom, sections shown in place.
static void drawControlsPanel() {
    ImGuiIO& io = ImGui::GetIO();
    ui3d::setScale(g.dpi);
    RenderSettings& r = g.settings.r;
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * g.dpi, 12 * g.dpi));
    ImGui::Begin("##controls", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    ImGui::PushItemWidth(-FLT_MIN);
    const float full = -FLT_MIN;

    // Updates: its own section; highlighted and open when a new version is out.
    {
        bool highlight = updateAvailable() &&
                         (installBusy() || (long long)std::time(nullptr) >= g.settings.updateSnoozeUntil);
        std::string title = highlight ? "Updates - " + g.settings.latestVersion + " available###updates"
                                      : std::string("Updates###updates");
        if (highlight) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
        if (ui3d::section(title.c_str(), 0, highlight)) updatesPanelBody();
    }

    // Visuals: screen + full screen
    ImGui::SeparatorText("Visuals");
    {
        HMONITOR cur = visualsMonitor();
        std::string curName = "Choose a screen...";
        auto displays = listDisplays();
        for (const auto& d : displays) if (d.handle == cur) curName = d.name;
        ImGui::TextDisabled("Show the visuals full screen on:");
        ImGui::SetNextItemWidth(full);
        if (ui3d::beginCombo("##screen", curName.c_str())) {
            for (const auto& d : displays)
                if (ImGui::Selectable(d.name.c_str(), d.handle == cur && g.fullscreen)) showVisualsOn(d);
            ImGui::EndCombo();
        }
        if (ui3d::button(g.fullscreen ? "Exit full screen" : "Full screen", ImVec2(full, 0))) toggleFullscreen();
    }

    // Record
    ImGui::SeparatorText("Record");
    recordButton(ImVec2(full, 0));
    if (nowSeconds() < g.recordNoticeUntil) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(narrow(g.recordNotice).c_str());
        ImGui::PopTextWrapPos();
    }
    if (ui3d::section("Recording settings")) recordSettingsBody();

    // Logos and text
    ImGui::SeparatorText("Logos and text");
    itemsEditor(ImGui::GetContentRegionAvail().x);
    ui3d::toggle("Show logos (G)", &r.showLogo);
    cornersEditor(ImGui::GetContentRegionAvail().x);

    // Style
    ImGui::SeparatorText("Style");
    {
        const auto& scenes = allScenes();
        int n = (int)scenes.size();
        int cur = ((r.sceneIndex % n) + n) % n;
        float bw = ui3d::buttonHeight();
        if (ui3d::arrowKey("##prevstyle", ImGuiDir_Left)) nextScene(-1);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x);
        if (ui3d::beginCombo("##style2", scenes[cur].name, ImGuiComboFlags_HeightLargest)) {
            ImGuiListClipper clip; // the user's presets folder can hold thousands
            clip.Begin(n);
            while (clip.Step())
                for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i)
                    if (ImGui::Selectable(scenes[i].name, i == cur)) r.sceneIndex = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ui3d::arrowKey("##nextstyle", ImGuiDir_Right)) nextScene(1);
        if (ui3d::section("Styles and auto-cycle", ImGuiTreeNodeFlags_DefaultOpen)) styleListBody(r, cur);
    }

    // Sections
    ImGui::Spacing();
    if (ui3d::section("Motion", ImGuiTreeNodeFlags_DefaultOpen)) motionPanelBody(r);
    if (ui3d::section("Logo look")) logoPanelBody(r);
    if (ui3d::section(g.audio.isRunning() ? "Audio" : "Audio (off)", ImGuiTreeNodeFlags_DefaultOpen))
        audioPanelBody();
    if (ui3d::section("Look")) lookPanelBody(r);
    if (ui3d::section("Keyboard shortcuts")) keysPanelBody();
    if (ui3d::section("Phone remote", g.settings.phoneRemote ? ImGuiTreeNodeFlags_DefaultOpen : 0)) phonePanelBody();

    ImGui::Spacing();
    ImGui::Separator();
    if (ui3d::button("Attach controls to the visuals", ImVec2(full, 0))) g.wantDetach = 0;
    ImGui::PopItemWidth();
    ImGui::End();
    drawBackgroundPrompt();   // here, not on the audience's screen
}

static void drawNotices() {
    std::wstring msg;
    {
        std::lock_guard<std::mutex> lock(g.recordMutex);
        if (g.recordNoticePending) {
            g.recordNoticePending = false;
            showRecordNotice(g.pendingNotice);
        }
    }
    // With the controls detached, recording messages show there instead of on the audience's screen.
    if (nowSeconds() < g.recordNoticeUntil && !g.settings.controlsDetached) msg = g.recordNotice;
    else if (!g.errorMessage.empty()) msg = g.errorMessage;
    else if (!g.audio.isRunning()) msg = g.audio.status();
    if (msg.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 24 * g.dpi), ImGuiCond_Always,
                            ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.7f);
    ImGui::Begin("##notice", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs);
    ImGui::PushTextWrapPos(520 * g.dpi);
    ImGui::TextUnformatted(narrow(msg).c_str());
    ImGui::PopTextWrapPos();
    ImGui::End();
}

// ---------------------------------------------------------------------------------------------
// Window procedure
// ---------------------------------------------------------------------------------------------

static bool cursorShouldHide() {
    return !g.toolbarVisible && !g.anyPopupOpen && nowSeconds() - g.lastMouseMove > kHideDelay;
}

/// Keyboard shortcuts shared by the visuals window and the controls window.
/// The table itself is shared/core/key_bindings.h; this turns a Windows virtual-key code into the
/// table's portable code. Ctrl+Q is not a shortcut on Windows (Alt+F4 closes the window).
static bool handleKey(WPARAM key) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    int portable = kKeyNone;
    switch (key) {
    case VK_RIGHT: portable = kKeyRight; break;
    case VK_LEFT: portable = kKeyLeft; break;
    case VK_F11: portable = kKeyF11; break;
    case VK_ESCAPE: portable = kKeyEscape; break;
    default: if (key >= 'A' && key <= 'Z') portable = (int)key; break;   // VK_A..VK_Z are ASCII
    }
    const KeyBinding* b = findKeyBinding(portable, ctrl);
    if (!b) return false;
    const bool handled = runKeyAction(b->action);
    if (handled) logDebug("key %d -> action %d", portable, (int)b->action);
    return handled;
}

static LRESULT MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT && cursorShouldHide()) {
        SetCursor(nullptr);
        return TRUE;
    }
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return TRUE;

    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            g.width = LOWORD(lParam);
            g.height = HIWORD(lParam);
            g.resizePending = true;
        }
        return 0;

    case WM_GETMINMAXINFO: {
        auto mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = (LONG)(640 * g.dpi);
        mmi->ptMinTrackSize.y = (LONG)(400 * g.dpi);
        return 0;
    }

    case WM_DPICHANGED: {
        g.mainDpi = HIWORD(wParam) / 96.0f;
        g.fontsDirty = true;
        if (g.fullscreen) {   // moved to a screen with another scale: stay exactly full screen
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowPos(hWnd, nullptr, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        auto rc = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hWnd, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_MOUSEMOVE: {
        g.lastMouseMove = nowSeconds();
        float y = (float)(short)HIWORD(lParam);
        noteActivity(y < 90.0f * g.dpi);
        break;
    }

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MOUSEWHEEL:
        g.lastMouseMove = nowSeconds();
        noteActivity(true);
        break;

    case WM_DROPFILES: {
        HDROP drop = (HDROP)wParam;
        wchar_t path[MAX_PATH * 4];
        UINT files = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < files && i < (UINT)kMaxOverlayItems; ++i)
            if (DragQueryFileW(drop, i, path, (UINT)(sizeof(path) / sizeof(path[0])))) loadLogoFrom(path);
        DragFinish(drop);
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard) break;
        if (handleKey(wParam)) return 0;
        break;

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0; // no beep / menu on Alt
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

/// Every message is handled with the visuals window's ImGui context current (a modal dialog opened
/// from the controls window can deliver messages here mid-frame).
static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ImGuiContext* prev = ImGui::GetCurrentContext();
    if (g.mainCtx) ImGui::SetCurrentContext(g.mainCtx);
    LRESULT res = MainWndProc(hWnd, msg, wParam, lParam);
    ImGui::SetCurrentContext(prev);
    return res;
}

static LRESULT ControlsWndProcImpl(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return TRUE;
    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            g.ctrlW = LOWORD(lParam);
            g.ctrlH = HIWORD(lParam);
            g.ctrlResizePending = true;
        }
        return 0;
    case WM_GETMINMAXINFO: {
        auto mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = (LONG)(300 * g.ctrlDpi);
        mmi->ptMinTrackSize.y = (LONG)(360 * g.ctrlDpi);
        return 0;
    }
    case WM_DPICHANGED: {
        g.ctrlDpi = HIWORD(wParam) / 96.0f;
        g.ctrlFontsDirty = true;
        auto rc = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hWnd, nullptr, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wParam;
        wchar_t path[MAX_PATH * 4];
        UINT files = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < files && i < (UINT)kMaxOverlayItems; ++i)
            if (DragQueryFileW(drop, i, path, (UINT)(sizeof(path) / sizeof(path[0])))) loadLogoFrom(path);
        DragFinish(drop);
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard) break;
        if (handleKey(wParam)) return 0;
        break;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:
        g.wantDetach = 0;   // closing the controls window puts the toolbar back on the visuals
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static LRESULT CALLBACK ControlsWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g.ctrlCtx);
    LRESULT res = ControlsWndProcImpl(hWnd, msg, wParam, lParam);
    ImGui::SetCurrentContext(prev);
    return res;
}

static void createControlsRTV() {
    ComPtr<ID3D11Texture2D> back;
    if (SUCCEEDED(g.ctrlSwap->GetBuffer(0, IID_PPV_ARGS(&back))))
        g.device->CreateRenderTargetView(back.Get(), nullptr, &g.ctrlRTV);
}

static void openControlsWindow() {
    if (g.ctrlHwnd) { SetForegroundWindow(g.ctrlHwnd); return; }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = ControlsWndProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        wc.hIconSm = wc.hIcon;
        wc.lpszClassName = L"DropocalypseControls";
        RegisterClassExW(&wc);
        registered = true;
    }
    // A tall panel on the main (primary) screen, near its right edge.
    POINT origin{0, 0};
    HMONITOR mon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    g.ctrlDpi = ImGui_ImplWin32_GetDpiScaleForMonitor(mon);
    int w = (int)(360 * g.ctrlDpi);
    int h = std::min<int>((int)(820 * g.ctrlDpi), mi.rcWork.bottom - mi.rcWork.top - (int)(40 * g.ctrlDpi));
    int x = mi.rcWork.right - w - (int)(24 * g.ctrlDpi);
    int y = mi.rcWork.top + (int)(24 * g.ctrlDpi);
    g.ctrlHwnd = CreateWindowExW(0, L"DropocalypseControls", L"Dropocalypse Controls",
                                 WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, x, y, w, h, nullptr, nullptr, inst, nullptr);
    if (!g.ctrlHwnd) return;
    DragAcceptFiles(g.ctrlHwnd, TRUE);

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    g.device.As(&dxgiDevice);
    dxgiDevice->GetAdapter(&adapter);
    adapter->GetParent(IID_PPV_ARGS(&factory));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    HRESULT hr = factory ? factory->CreateSwapChainForHwnd(g.device.Get(), g.ctrlHwnd, &sd, nullptr, nullptr, &g.ctrlSwap)
                         : E_FAIL;
    if (FAILED(hr) && factory) {
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        hr = factory->CreateSwapChainForHwnd(g.device.Get(), g.ctrlHwnd, &sd, nullptr, nullptr, &g.ctrlSwap);
    }
    if (FAILED(hr)) { DestroyWindow(g.ctrlHwnd); g.ctrlHwnd = nullptr; return; }
    factory->MakeWindowAssociation(g.ctrlHwnd, DXGI_MWA_NO_ALT_ENTER);
    createControlsRTV();

    ImGuiContext* prev = ImGui::GetCurrentContext();
    g.ctrlCtx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g.ctrlCtx);
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(g.ctrlHwnd);
    ImGui_ImplDX11_Init(g.device.Get(), g.ctx.Get());
    ImGui::SetCurrentContext(prev);
    g.ctrlFontsDirty = true;

    RECT rc;
    GetClientRect(g.ctrlHwnd, &rc);
    g.ctrlW = rc.right - rc.left;
    g.ctrlH = rc.bottom - rc.top;
    g.ctrlResizePending = true;
    ShowWindow(g.ctrlHwnd, SW_SHOW);
    g.settings.controlsDetached = true;
    g.toolbarVisible = false;
}

static void closeControlsWindow() {
    g.settings.controlsDetached = false;
    if (!g.ctrlHwnd) return;
    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(g.ctrlCtx);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(g.ctrlCtx);
    ImGui::SetCurrentContext(prev == g.ctrlCtx ? g.mainCtx : prev);
    g.ctrlCtx = nullptr;
    g.ctrlRTV.Reset();
    g.ctrlSwap.Reset();
    HWND h = g.ctrlHwnd;
    g.ctrlHwnd = nullptr;
    DestroyWindow(h);
    noteActivity(true);
}

/// Draws one frame of the controls window (if it's open).
static void renderControlsWindow() {
    if (!g.ctrlHwnd || !g.ctrlSwap || IsIconic(g.ctrlHwnd)) return;
    ImGui::SetCurrentContext(g.ctrlCtx);
    g.dpi = g.ctrlDpi;
    if (g.ctrlResizePending && g.ctrlW > 0 && g.ctrlH > 0) {
        g.ctrlResizePending = false;
        g.ctrlRTV.Reset();
        g.ctx->OMSetRenderTargets(0, nullptr, nullptr);
        g.ctrlSwap->ResizeBuffers(0, g.ctrlW, g.ctrlH, DXGI_FORMAT_UNKNOWN, 0);
        createControlsRTV();
    }
    if (g.ctrlFontsDirty) { rebuildFonts(); g.ctrlFontsDirty = false; }
    if (g.ctrlRTV) {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        drawControlsPanel();
        ImGui::Render();
        ID3D11RenderTargetView* rtv = g.ctrlRTV.Get();
        const float bg[4] = {0.06f, 0.06f, 0.08f, 1.0f};
        g.ctx->ClearRenderTargetView(rtv, bg);
        g.ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g.ctrlSwap->Present(0, 0);
    }
    ImGui::SetCurrentContext(g.mainCtx);
    g.dpi = g.mainDpi;
}

// ---------------------------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------------------------

static constexpr wchar_t kWindowClass[] = L"DropocalypseWindow";
// Held until process exit. The kernel releases it when we die, including TerminateProcess.
static HANDLE gInstanceMutex = nullptr;

static bool commandLineHasUpdatedFlag(PWSTR cmdLine) {
    if (cmdLine && wcsstr(cmdLine, L"--updated")) return true;
    const wchar_t* full = GetCommandLineW();
    return full && wcsstr(full, L"--updated");
}

static void focusExistingDropocalypse() {
    HWND hwnd = FindWindowW(kWindowClass, nullptr);
    if (!hwnd) return;
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    HWND fore = GetForegroundWindow();
    DWORD foreThread = fore ? GetWindowThreadProcessId(fore, nullptr) : 0;
    DWORD thisThread = GetCurrentThreadId();
    const bool attached = foreThread && foreThread != thisThread && AttachThreadInput(thisThread, foreThread, TRUE);
    SetForegroundWindow(hwnd);
    BringWindowToTop(hwnd);
    if (attached) AttachThreadInput(thisThread, foreThread, FALSE);
}

/// False: this process should exit (an existing window was focused, or the relaunch gave up).
static bool becomeTheOnlyInstance(bool updaterRelaunch) {
    const WindowsUpdateHandoff handoff = planWindowsUpdateHandoff();
    const int sliceMs = 100;
    const int attempts = updaterRelaunch ? std::max(1, handoff.relaunchMutexWaitMs / sliceMs) : 1;
    for (int i = 0; i < attempts; ++i) {
        SetLastError(0);
        HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\DropocalypseSingleInstance");
        if (!mutex) return true; // don't refuse to run if the mutex cannot be created
        const bool held = GetLastError() == ERROR_ALREADY_EXISTS;
        const InstanceLaunch plan = planInstanceLaunch(held, updaterRelaunch);
        if (plan == InstanceLaunch::BecomePrimary) {
            gInstanceMutex = mutex;
            return true;
        }
        CloseHandle(mutex);
        if (plan == InstanceLaunch::FocusExisting) {
            focusExistingDropocalypse();
            return false;
        }
        Sleep(sliceMs);
    }
    focusExistingDropocalypse();
    return false;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int nCmdShow) {
    if (!becomeTheOnlyInstance(commandLineHasUpdatedFlag(cmdLine))) return 0;
    ImGui_ImplWin32_EnableDpiAwareness();
    timeBeginPeriod(1); // 1 ms timer resolution for the audio thread's waits
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    cleanupOldExe();
    g.dataDir = appDataDir();
    setLogFile(narrow(g.dataDir + L"\\dropocalypse.log"));   // last run only, for bug reports
    logInfo("Dropocalypse %s%s starting", APP_VERSION_STR, kStoreEdition ? " (Microsoft Store)" : "");
    g.settingsPath = g.dataDir + L"\\settings.ini";
    g.settingsExisted = loadSettings(g.settingsPath, g.settings);
    logInfo("settings: %s", g.settingsExisted ? "loaded" : "first run, using defaults");
    g.lastSaved = serialize(g.settings);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    POINT origin{0, 0};
    g.dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY));
    int w = (int)(1280 * g.dpi), h = (int)(720 * g.dpi);
    g.hwnd = CreateWindowExW(0, kWindowClass, L"Dropocalypse", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                             CW_USEDEFAULT, w, h, nullptr, nullptr, hInst, nullptr);
    if (!g.hwnd) return 1;
    g.dpi = g.mainDpi = ImGui_ImplWin32_GetDpiScaleForHwnd(g.hwnd);
    DragAcceptFiles(g.hwnd, TRUE);

    std::wstring error;
    if (!createDevice(error)) {
        logError("graphics: %s", narrow(error).c_str());
        MessageBoxW(nullptr, error.c_str(), L"Dropocalypse", MB_ICONERROR);
        return 1;
    }
    if (!g.renderer.init(g.device.Get(), g.ctx.Get(), error)) {
        logError("renderer: %s", narrow(error).c_str());
        MessageBoxW(nullptr, error.c_str(), L"Dropocalypse", MB_ICONERROR);
        return 1;
    }
    {
        std::wstring recErr;
        g.recorder.init(g.device.Get(), g.ctx.Get(), recErr);
    }
    // MilkDrop presets: optional. Without projectM next to the exe the styles just don't appear.
    if (!g.milkHost.init(g.device.Get(), g.ctx.Get(), milkLibraryDir(), milkBundledDir() / "textures"))
        logWarning("MilkDrop presets unavailable: %s", g.milkHost.error().c_str());
    refreshMilkdrop();

    IMGUI_CHECKVERSION();
    g.mainCtx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // portable: no imgui.ini next to the exe
    ImGui_ImplWin32_Init(g.hwnd);
    ImGui_ImplDX11_Init(g.device.Get(), g.ctx.Get());

    ShowWindow(g.hwnd, nCmdShow);
    UpdateWindow(g.hwnd);
    RECT rc;
    GetClientRect(g.hwnd, &rc);
    g.width = rc.right - rc.left;
    g.height = rc.bottom - rc.top;
    handleResize();

    loadItems();
    loadCorners();

    g.sources = AudioCapture::listSources();
    startAudio();
    if (g.settings.checkForUpdates && g.settings.privacyNoticeSeen && !isDevVersion(APP_VERSION_STR) &&
        (long long)std::time(nullptr) - g.settings.lastUpdateCheck > 20 * 3600)
        startUpdateCheck(false);
    initWhatsNew();
    noteActivity(true);
    if (g.settings.controlsDetached) openControlsWindow();

    double lastFrame = nowSeconds();
    double lastSaveCheck = lastFrame;
    bool running = true;

    while (running) {
        pollUpdateCheck();
        if (relaunchIfUpdated()) ExitProcess(0);
        // Wait until DXGI is ready for a new frame, *then* read input and audio, so what we draw is
        // as fresh as possible when it reaches the screen.
        const bool iconic = IsIconic(g.hwnd) != FALSE;
        const int hiddenSleep = hiddenFrameSleepMs(iconic, g.occluded);
        if (g.frameWaitable && hiddenSleep == 0) WaitForSingleObjectEx(g.frameWaitable, 100, TRUE);

        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        if (hiddenSleep > 0) {
            Sleep(hiddenSleep);
            if (g.occluded && g.swapChain->Present(0, DXGI_PRESENT_TEST) != DXGI_STATUS_OCCLUDED) g.occluded = false;
            if (IsIconic(g.hwnd) || g.occluded) continue;
        }
        if (g.settings.frameCap == 30 || g.settings.frameCap == 60) {
            const double minDt = 1.0 / g.settings.frameCap;
            const double elapsed = nowSeconds() - g.lastPresent;
            if (g.lastPresent > 0 && elapsed < minDt) {
                Sleep((DWORD)std::max(1.0, (minDt - elapsed) * 1000.0));
                continue;
            }
        }
        if (g.resizePending) {
            g.resizePending = false;
            handleResize();
        }
        if (g.wantDetach >= 0) {
            int want = g.wantDetach;
            g.wantDetach = -1;
            if (want == 1) openControlsWindow();
            else closeControlsWindow();
        }
        ImGui::SetCurrentContext(g.mainCtx);
        g.dpi = g.mainDpi;
        if (g.fontsDirty) { rebuildFonts(); g.fontsDirty = false; }
        if (!g.backbufferRTV) { Sleep(10); continue; }

        double now = nowSeconds();
        float dt = (float)(now - lastFrame);
        lastFrame = now;
        if (dt > 0 && dt < 0.1) g.frameMs += ((dt * 1000.0) - g.frameMs) * 0.08;

        // Feed settings to the audio thread.
        g.audio.analysis.sensitivity.store(g.settings.sensitivity);
        g.audio.analysis.beatThreshold.store(g.settings.beatThreshold);

        pollSources();  // a device list that finished loading
        remoteTick();   // the phone remote

        // Visualizer. Each item's own Size goes along with the settings.
        for (int k = 0; k < kMaxOverlayItems; ++k)
            g.settings.r.itemScale[k] = k < (int)g.settings.items.size() ? clampItemScale(g.settings.items[k].scale) : 1.0f;
        for (int c = 0; c < kCornerCount; ++c) {
            g.settings.r.cornerOn[c] = g.settings.cornersEnabled && g.settings.corners[c].on &&
                                       g.cornerImages[c].width > 0;
            g.settings.r.cornerSize[c] = clampCornerSize(g.settings.corners[c].size);
        }
        if (g.milkRescan) refreshMilkdrop();
        g.renderer.render(g.backbufferRTV.Get(), g.width, g.height, g.audio.analysis, g.audio.sampleRate.load(),
                          g.settings.r);
        if (g.recorder.isRecording()) {   // grab the visuals before the toolbar is drawn on top
            ComPtr<ID3D11Texture2D> back;
            if (SUCCEEDED(g.swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
                const ContentRect frame = fitContentRect((float)g.width, (float)g.height, g.settings.r.portrait);
                const float uw = std::max(1.0f, (float)g.width);
                const float uh = std::max(1.0f, (float)g.height);
                g.recorder.captureFrame(back.Get(), frame.x / uw, frame.y / uh, frame.width / uw, frame.height / uh);
            }
        }

        if (g.settings.controlsDetached) g.toolbarVisible = false;
        const bool notice = nowSeconds() < g.recordNoticeUntil || !g.errorMessage.empty() || !g.audio.isRunning() ||
                            gBg.active || g.whatsNewOpen;
        const bool needUi = uiFrameNeeded(g.toolbarVisible || g.toolbarAnim >= 0.01f, false, notice,
                                          !g.settings.privacyNoticeSeen && !kStoreEdition);
        if (!needUi) {
            renderControlsWindow();
            if (now - lastSaveCheck > 0.5) {
                lastSaveCheck = now;
                std::string s = serialize(g.settings);
                if (s != g.lastSaved) {
                    writeFile(g.settingsPath, s);
                    g.lastSaved = s;
                }
            }
            HRESULT hr = g.swapChain->Present(1, 0);
            g.lastPresent = nowSeconds();
            if (hr == DXGI_STATUS_OCCLUDED) g.occluded = true;
            continue;
        }

        // Toolbar auto-hide.
        if (cursorShouldHide()) io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        else io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        g.anyPopupOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        if (g.settings.controlsDetached) g.toolbarVisible = false;
        g.pointerOverToolbar = g.toolbarVisible && io.MousePos.y >= 0 && io.MousePos.y < toolbarHeight();
        if (g.anyPopupOpen || g.pointerOverToolbar) g.lastActivity = now;
        if (g.toolbarVisible && now - g.lastActivity > kHideDelay) g.toolbarVisible = false;

        if (!g.settings.controlsDetached) drawToolbar(dt);
        drawPrivacyNotice();
        drawWhatsNew();
        if (!g.settings.controlsDetached) drawBackgroundPrompt();
        drawNotices();

        ImGui::Render();
        ID3D11RenderTargetView* rtv = g.backbufferRTV.Get();
        g.ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (cursorShouldHide()) {
            POINT pt;
            GetCursorPos(&pt);
            if (WindowFromPoint(pt) == g.hwnd) SetCursor(nullptr);
        }

        HRESULT hr = g.swapChain->Present(1, 0);
        g.lastPresent = nowSeconds();
        if (hr == DXGI_STATUS_OCCLUDED) g.occluded = true;

        renderControlsWindow();

        // Save settings when something changed (checked twice a second).
        if (now - lastSaveCheck > 0.5) {
            lastSaveCheck = now;
            std::string s = serialize(g.settings);
            if (s != g.lastSaved) {
                writeFile(g.settingsPath, s);
                g.lastSaved = s;
            }
        }
    }

    if (g.recorder.isRecording()) stopRecording();
    g.recorder.waitIdle();
    bool keepDetached = g.settings.controlsDetached;
    closeControlsWindow();
    g.settings.controlsDetached = keepDetached;   // reopen detached next time
    writeFile(g.settingsPath, serialize(g.settings));
    g.audio.stop();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    timeEndPeriod(1);
    CoUninitialize();
    return 0;
}
