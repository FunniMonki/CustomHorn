// Custom Horn - a Kerosene addon for GTA VI 1.0.2.1.
//
// Drop sound files into the addon's data folder, get in a car and press the horn: the stock horn is muted while the
// custom sound loops from the car's position. Uses Kerosene's hotkey/input API (1.3) and ViceHook's exported audio
// calls (audioPlayAt / audioMove / audioStop) directly, so it runs on Kerosene 0.13.5+ without needing addon API 1.4.
#define NOMINMAX
#include <windows.h>

#include "kerosene_addon.h"
#include "natives.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

const KeroseneApiV1* g_api = nullptr;
constexpr char kAddonId[] = "kerosene.customhorn";
constexpr char kAddonName[] = "Custom Horn";
constexpr char kAddonVersion[] = "1.0.0";
constexpr int kMaxFiles = 64;
constexpr uint64_t kNativeIsPedHonking = 0x379EC409C764E2E7ull;   // PED::_IS_PED_HONKING(Ped)
constexpr uint64_t kNativeSetHornEnabled = 0xF7A6B2F189297C3Eull;  // AUDIO::SET_HORN_ENABLED(Vehicle, BOOL)
constexpr uint32_t kHornKey = 'E';                                 // GTA VI keyboard horn; L3 on a pad

using AudioPlayAtFn = int (*)(const wchar_t* path, Vector3 pos, float range, float volume, BOOL loop);
using AudioMoveFn = BOOL (*)(int id, Vector3 pos);
using AudioStopFn = BOOL (*)(int id);
using AudioErrorFn = int (*)(char* out, int cap);

AudioPlayAtFn vhAudioPlayAt = nullptr;
AudioMoveFn vhAudioMove = nullptr;
AudioStopFn vhAudioStop = nullptr;
AudioErrorFn vhAudioError = nullptr;

KeroMenu g_page = 0;
KeroItem g_itemSound = 0;

bool g_enabled = true;
bool g_muteDefault = true;
bool g_muteActive = false;
int g_volume = 80;
int g_range = 80;
int g_selected = 0;
int g_audioId = 0;
Vehicle g_mutedVehicle;
Entity g_playingVehicle;
bool g_playFailed = false;
bool g_notifiedError = false;
double g_now = 0.0, g_retryAt = 0.0;

std::string g_dataDir;
std::vector<std::wstring> g_files;
std::vector<std::string> g_labels;
std::vector<const char*> g_optionPtrs;

bool audioReady() { return vhAudioPlayAt && vhAudioMove && vhAudioStop; }

void resolveAudio() {
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return;
    vhAudioPlayAt = reinterpret_cast<AudioPlayAtFn>(GetProcAddress(vh, "audioPlayAt"));
    vhAudioMove = reinterpret_cast<AudioMoveFn>(GetProcAddress(vh, "audioMove"));
    vhAudioStop = reinterpret_cast<AudioStopFn>(GetProcAddress(vh, "audioStop"));
    vhAudioError = reinterpret_cast<AudioErrorFn>(GetProcAddress(vh, "audioError"));
}

void logLine(int level, const char* text) {
    if (g_api) g_api->log(g_api->context, level, text);
}

void notify(const char* text) {
    if (g_api) g_api->notify(g_api->context, text);
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

bool audioExtension(const std::wstring& name) {
    const size_t dot = name.rfind(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = name.substr(dot);
    for (wchar_t& c : ext) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    return ext == L".wav" || ext == L".mp3" || ext == L".flac" || ext == L".wma" || ext == L".m4a" || ext == L".aac";
}

void scanFiles() {
    std::vector<std::wstring> oldFiles = g_files;
    const int oldSelected = g_selected;
    const std::wstring oldSelectedPath = (oldSelected >= 0 && oldSelected < int(oldFiles.size())) ? oldFiles[size_t(oldSelected)] : L"";

    g_files.clear();
    g_labels.clear();
    g_optionPtrs.clear();
    if (g_dataDir.empty()) return;

    const std::wstring dir = widen(g_dataDir);
    std::vector<std::pair<std::wstring, std::wstring>> found;  // lower name, full path
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::wstring name = fd.cFileName;
            if (!audioExtension(name)) continue;
            std::wstring lower = name;
            for (wchar_t& c : lower) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
            found.emplace_back(lower, dir + L"\\" + name);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (int(found.size()) > kMaxFiles) found.resize(kMaxFiles);

    for (const auto& f : found) {
        g_files.push_back(f.second);
        std::wstring name = f.second.substr(f.second.find_last_of(L'\\') + 1);
        std::string label = narrow(name);
        if (label.size() > 95) label.resize(95);
        g_labels.push_back(label);
    }
    for (const std::string& s : g_labels) g_optionPtrs.push_back(s.c_str());

    // Keep the same horn selected after a rescan when it is still there.
    g_selected = 0;
    for (size_t i = 0; i < g_files.size(); ++i)
        if (g_files[i] == oldSelectedPath) { g_selected = int(i); break; }
    if (g_files.empty()) g_selected = 0;
}

void buildPage();

void stopHorn() {
    if (g_audioId > 0 && vhAudioStop) vhAudioStop(g_audioId);
    g_audioId = 0;
    g_playingVehicle = Entity{};
}

void releaseMute() {
    if (g_muteActive && g_mutedVehicle.valid())
        vh::invoke<void>(kNativeSetHornEnabled, g_mutedVehicle, TRUE);
    g_muteActive = false;
    g_mutedVehicle = Entity{};
}

void setMuteFor(const Vehicle& v) {
    if (g_muteActive && g_mutedVehicle == v) return;
    releaseMute();
    if (v.valid()) {
        vh::invoke<void>(kNativeSetHornEnabled, v, FALSE);
        g_mutedVehicle = v;
        g_muteActive = true;
    }
}

void resetAudioState() {
    stopHorn();
    releaseMute();
    g_playFailed = false;
    g_notifiedError = false;
    g_retryAt = 0.0;
}

const wchar_t* selectedPath() {
    if (g_selected < 0 || g_selected >= int(g_files.size())) return nullptr;
    return g_files[size_t(g_selected)].c_str();
}

void onEnabled(void*, int32_t v) {
    g_enabled = v != 0;
    if (!g_enabled) resetAudioState();
}

void onMuteDefault(void*, int32_t v) {
    g_muteDefault = v != 0;
    if (!g_muteDefault) releaseMute();
}

void onSound(void*, int32_t v) {
    if (v < 0 || v >= int(g_files.size())) v = 0;
    if (v == g_selected) return;
    g_selected = v;
    resetAudioState();
}

void onVolume(void*, int32_t v) { g_volume = v < 0 ? 0 : v > 100 ? 100 : v; }
void onRange(void*, int32_t v) { g_range = v < 10 ? 10 : v > 300 ? 300 : v; }

void onRescan(void*) {
    resetAudioState();
    scanFiles();
    buildPage();
    if (g_api) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "Custom Horn: found %zu sound file(s)", g_files.size());
        notify(msg);
    }
}

void onOpenFolderHelp(void*) {
    if (g_api && !g_dataDir.empty()) {
        char msg[320];
        std::snprintf(msg, sizeof(msg), "Put .wav, .mp3 or .flac files in: %s", g_dataDir.c_str());
        notify(msg);
    }
}

void statusText(void*, char* out, uint32_t cap) {
    if (!audioReady()) {
        std::snprintf(out, cap, "ViceHook audio is not available.");
        return;
    }
    if (g_files.empty()) {
        std::snprintf(out, cap, "No sound files - put .wav/.mp3/.flac files in the addon folder, then Rescan.");
        return;
    }
    if (!g_enabled) {
        std::snprintf(out, cap, "Off.");
        return;
    }
    if (g_playFailed) {
        std::snprintf(out, cap, "Could not play %s - see ViceHook.log.", g_labels[size_t(g_selected)].c_str());
        return;
    }
    if (g_audioId > 0) {
        std::snprintf(out, cap, "Playing: %s", g_labels[size_t(g_selected)].c_str());
        return;
    }
    const Ped ped = PLAYER::PLAYER_PED_ID();
    if (ped.valid() && PED::GET_VEHICLE_PED_IS_USING(ped, FALSE).valid())
        std::snprintf(out, cap, "Ready: %s - press the horn.", g_labels[size_t(g_selected)].c_str());
    else
        std::snprintf(out, cap, "Get in a vehicle, then press the horn to play %s.", g_labels[size_t(g_selected)].c_str());
}

void folderText(void*, char* out, uint32_t cap) {
    if (g_dataDir.empty()) std::snprintf(out, cap, "(addon folder unavailable)");
    else std::snprintf(out, cap, "%s", g_dataDir.c_str());
}

void buildPage() {
    if (!g_api) return;
    void* c = g_api->context;
    g_itemSound = 0;
    g_api->menu_clear(c, g_page);

    g_api->add_header(c, g_page, "Horn");
    g_api->item_set_saved(c, g_api->add_toggle(c, g_page, "Custom Horn",
                                               "Replaces your vehicle's horn with the selected sound while you hold the horn.",
                                               1, onEnabled, nullptr), 1);
    g_api->item_set_saved(c, g_api->add_toggle(c, g_page, "Mute Default Horn",
                                               "Mutes the game's horn on the vehicle you drive so only the custom sound plays. Turn off to keep the stock horn underneath.",
                                               1, onMuteDefault, nullptr), 1);

    if (g_files.empty()) {
        g_api->add_info(c, g_page, "Horn Sound", "No .wav, .mp3, .flac, .wma, .m4a or .aac files in the addon folder yet. Drop some in, then press Rescan Horn Files.", nullptr, nullptr);
    } else {
        g_itemSound = g_api->add_list(c, g_page, "Horn Sound", "The sound played while you hold the horn. Files come from the addon folder below.",
                                      g_optionPtrs.data(), uint32_t(g_optionPtrs.size()), g_selected, onSound, nullptr);
        g_api->item_set_saved(c, g_itemSound, 1);
    }

    g_api->add_header(c, g_page, "Sound");
    g_api->item_set_saved(c, g_api->add_int(c, g_page, "Volume", "Volume of the custom horn.", 80, 0, 100, 5, "%d%%", onVolume, nullptr), 1);
    g_api->item_set_saved(c, g_api->add_int(c, g_page, "Range", "How far from the car the horn can be heard.", 80, 10, 300, 10, "%d m", onRange, nullptr), 1);
    g_api->add_info(c, g_page, "Status", "What the custom horn is doing right now.", statusText, nullptr);
    g_api->add_header(c, g_page, "Files");
    g_api->add_info(c, g_page, "Folder", "Put your horn sound files here.", folderText, nullptr);
    g_api->add_action(c, g_page, "Rescan Horn Files", "Looks in the addon folder again for sound files.", onRescan, nullptr);
    g_api->add_action(c, g_page, "Where Is the Folder?", "Shows the addon folder path in a corner message.", onOpenFolderHelp, nullptr);
}

void onTick(void*, double dt) {
    if (dt < 0.0) dt = 0.0;
    if (dt > 0.1) dt = 0.1;
    g_now += dt;

    if (!audioReady()) return;
    const Ped ped = PLAYER::PLAYER_PED_ID();
    if (!ped.valid() || PED::IS_PED_DEAD_OR_DYING(ped, TRUE)) {
        resetAudioState();
        return;
    }

    const Vehicle vehicle = PED::GET_VEHICLE_PED_IS_USING(ped, FALSE);
    const wchar_t* path = selectedPath();
    const bool canUse = g_enabled && path && vehicle.valid() && !g_playFailed;

    if (!canUse) {
        stopHorn();
        releaseMute();
        return;
    }

    if (g_muteDefault) setMuteFor(vehicle);
    else releaseMute();

    // The game's own honk state is the main source. E and L3 are a fallback for when the stock horn is muted and the
    // game's state does not follow, or when the player uses the default controls.
    bool honking = vh::invoke<BOOL>(kNativeIsPedHonking, ped) != FALSE;
    const bool menuOpen = (g_api->get_state(g_api->context) & KEROSENE_STATE_MENU_OPEN) != 0;
    if (!menuOpen) {
        if (g_api->key_state(g_api->context, kHornKey) & KEROSENE_INPUT_DOWN) honking = true;
        KeroPadStateV1 pad = {};
        pad.size = sizeof(pad);
        if (g_api->pad_state(g_api->context, &pad) == KEROSENE_OK && pad.connected && (pad.buttons & KEROSENE_PAD_L3))
            honking = true;
    }

    const Vector3 at = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);
    if (!honking) {
        stopHorn();
        return;
    }

    if (g_audioId <= 0) {
        if (g_now < g_retryAt) return;
        g_playFailed = false;
        g_audioId = vhAudioPlayAt(path, at, float(g_range), float(g_volume) / 100.0f, TRUE);
        if (g_audioId <= 0) {
            g_audioId = 0;
            g_playFailed = true;
            g_retryAt = g_now + 5.0;
            releaseMute();
            char why[160] = "unknown audio error";
            if (vhAudioError) {
                char err[128] = "";
                if (vhAudioError(err, int(sizeof(err))) > 0) std::snprintf(why, sizeof(why), "%s", err);
            }
            char line[320];
            std::snprintf(line, sizeof(line), "could not play horn file: %s", why);
            logLine(KEROSENE_LOG_ERROR, line);
            if (!g_notifiedError) {
                g_notifiedError = true;
                notify("Custom Horn could not play that file - see ViceHook.log");
            }
            return;
        }
        g_notifiedError = false;
        g_playingVehicle = vehicle;
    } else {
        vhAudioMove(g_audioId, at);
    }
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;  // hotkey/key_state/pad_state are API 1.3 (Kerosene 0.13.5 and newer)
    std::snprintf(out->id, sizeof(out->id), "%s", kAddonId);
    std::snprintf(out->name, sizeof(out->name), "%s", kAddonName);
    std::snprintf(out->version, sizeof(out->version), "%s", kAddonVersion);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    if (!KEROSENE_API_HAS(api, key_state) || !KEROSENE_API_HAS(api, pad_state) || !KEROSENE_API_HAS(api, get_data_dir))
        return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;

    g_enabled = true;
    g_muteDefault = true;
    g_volume = 80;
    g_range = 80;
    g_selected = 0;
    g_audioId = 0;
    g_now = 0.0;
    g_retryAt = 0.0;
    g_playFailed = false;
    g_notifiedError = false;
    g_muteActive = false;
    g_mutedVehicle = Entity{};
    g_playingVehicle = Entity{};

    resolveAudio();
    char dir[1024] = "";
    if (api->get_data_dir(c, dir, sizeof(dir)) == KEROSENE_OK) g_dataDir = dir;
    g_files.clear();
    g_labels.clear();
    g_optionPtrs.clear();
    scanFiles();

    g_page = api->menu_create(c, kAddonName);
    buildPage();
    api->register_tick(c, onTick, nullptr);

    if (!audioReady()) logLine(KEROSENE_LOG_ERROR, "ViceHook audio exports (audioPlayAt/audioMove/audioStop) were not found");
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() {
    resetAudioState();
    g_api = nullptr;
}

}  // extern "C"
