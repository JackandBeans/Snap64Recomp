#include "settings.h"
#include "steam_deck.h"
#include "hle/rt64_snap_diag.h"

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>

// The presented-frame capture's count of presents still to photograph
// (lib/rt64 rt64_present_queue.cpp), armed here by F12 under SNAP_PCAP_KEY.
extern "C" std::atomic<int32_t> snap_frame_dump_pending;
#include <span>
#include <string>
#include <system_error>

#include <SDL2/SDL_scancode.h>

#include "json/json.hpp"
#include "librecomp/files.hpp"
#include "input.h"
#include "paths.h"
#include "photo_export.h"
#include "ultramodern/config.hpp"
#include "recomp.h"

namespace snap {
// overlay_hook.cpp
extern std::atomic<bool> g_hold_in_course;


static Settings s_settings;
static std::mutex s_settings_mutex;
// What the settings file said about fullscreen when it was read (load_settings).
static bool s_boot_fullscreen = false;
// The same, until the restore has set the live field (main.cpp): a file
// written in between keeps its own fullscreen. A file from before a field
// existed is rewritten at the first flush, which came before the restore,
// and every such upgrade lost its fullscreen that way (seen Oct 10 2026).
static bool s_boot_fullscreen_pending = false;
static const char* SETTINGS_FILE = "snapsettings.json";
// The names recomp::write_file_with_backup derives from SETTINGS_FILE.
static const char* SETTINGS_BACKUP_SUFFIX = ".bak";
static const char* SETTINGS_TEMP_SUFFIX = ".temp";

// Dirtiness is a pair of generation counters rather than a flag, so an edit
// that lands while a write is in flight is never cleared by that write:
// save_settings reads the edit generation before it copies the struct, and a
// mark that arrives later leaves the two unequal, which is what dirty means.
// The failed generation keeps a write that cannot succeed from being retried
// on every main-loop iteration; the next mark, F5 or the exit tries again.
// save_settings itself runs on the main thread only (F5, the debounced flush
// and the exit), so the saved and failed generations have one writer.
static std::atomic<uint64_t> s_edit_gen{0};
static std::atomic<uint64_t> s_saved_gen{0};
static std::atomic<uint64_t> s_failed_gen{0};
static std::atomic<std::chrono::steady_clock::rep> s_last_mark{0};

// A slider notch on the GRAPHICS or SOUND page marks the settings once per
// accepted step; the write waits this long after the last of them.
static constexpr std::chrono::milliseconds SETTINGS_DEBOUNCE{750};

// Set by the overlay hook on first call; used for game-memory pokes.
uint8_t* g_rdram = nullptr;

// Snap's own audio-quality flag (src/sys/audio.c). 0 halves the sample rate.
static constexpr uint32_t AU_SOUND_QUALITY = 0x800423C0;

Settings& settings() { return s_settings; }

std::mutex& settings_mutex() { return s_settings_mutex; }

// The last file read lacked a field this version writes (read_settings_file).
static bool s_fields_missing = false;

void settings_mark_dirty() {
    // The timestamp goes first and the generation is released after it, so a
    // flush that sees the new generation also sees when it was marked.
    s_last_mark.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    s_edit_gen.fetch_add(1, std::memory_order_release);
}

void settings_flush_soon() {
    // Marked as settings_mark_dirty marks, with the debounce already spent,
    // so the main loop's next settings_flush_if_due writes.
    const auto spent = std::chrono::steady_clock::now() - SETTINGS_DEBOUNCE;
    s_last_mark.store(spent.time_since_epoch().count(), std::memory_order_relaxed);
    s_edit_gen.fetch_add(1, std::memory_order_release);
}

bool settings_dirty() {
    return s_edit_gen.load(std::memory_order_acquire) != s_saved_gen.load(std::memory_order_relaxed);
}

enum class SettingsRead { Ok, Unopenable, Rejected };

// Reads path into out, starting from the fields out already holds so a key
// the file lacks keeps its value. Unopenable covers a missing file as well as
// one that cannot be read; Rejected is nlohmann refusing it -- a syntax
// error, an empty file, or a key holding the wrong type -- with why set to
// its message. out is untouched unless the whole file was accepted.
static SettingsRead read_settings_file(const std::filesystem::path& path, Settings& out, std::string& why,
                                       Bindings& keys_out, bool& keys_present,
                                       bool& carried_render_to_ram) {
    std::ifstream f(path);
    if (!f.good()) {
        return SettingsRead::Unopenable;
    }
    try {
        nlohmann::json j;
        f >> j;
        Settings s = out;
        // Read so that load_settings can keep it aside for the restore after
        // the window opens (s_boot_fullscreen); the struct's own field is
        // cleared there, since the window is never created fullscreen. Until
        // 1.0.6 this line was missing: the key was never read, the saved
        // value was always false, and the restore 1.0.5 promised ran only on
        // a Steam Deck, whose default is fullscreen.
        s.fullscreen         = j.value("fullscreen", s.fullscreen);
        s.window_maximized   = j.value("window_maximized", s.window_maximized);
        s.widescreen         = j.value("widescreen", s.widescreen);
        s.msaa               = j.value("msaa", s.msaa);
        s.fps_mode           = j.value("fps_mode", s.fps_mode);
        s.fps_manual_target  = j.value("fps_manual_target", s.fps_manual_target);
        s.graphics_api       = std::clamp(j.value("graphics_api", s.graphics_api), 0, 1);
        // "stereo" is the honest name; "hq_sound" was the same flag before
        // the SOUND page existed, so an old file still reads correctly.
        s.stereo             = j.value("stereo", j.value("hq_sound", s.stereo));
        s.master_volume      = std::clamp(j.value("master_volume", s.master_volume), 0, 100);
        s.music_volume       = std::clamp(j.value("music_volume", s.music_volume), 0, 100);
        s.sfx_volume         = std::clamp(j.value("sfx_volume", s.sfx_volume), 0, 100);
        s.shutter_volume     = std::clamp(j.value("shutter_volume", s.shutter_volume), 0, 100);
        s.mute_unfocused     = j.value("mute_unfocused", s.mute_unfocused);
        s.three_point_filtering = j.value("three_point_filtering", s.three_point_filtering);
        s.downsample         = j.value("downsample", s.downsample);
        s.color_depth        = j.value("color_depth", s.color_depth);
        s.triple_buffering   = j.value("triple_buffering", s.triple_buffering);
        s.resolution_scale   = std::clamp(j.value("resolution_scale", s.resolution_scale), 0, 8);
        s.present_filter     = std::clamp(j.value("present_filter", s.present_filter), 0, 2);
        s.upscale_2d         = std::clamp(j.value("upscale_2d", s.upscale_2d), 0, 2);
        s.dither_noise       = j.value("dither_noise", s.dither_noise);
        s.interpolate_camera = j.value("interpolate_camera", s.interpolate_camera);
        // render_to_ram is not read: it is a session-only diagnostic (see
        // settings.h), and a file written before it became one may still
        // carry the key. load_settings drops it by rewriting the file.
        carried_render_to_ram = j.contains("render_to_ram");
        s.ubershaders_only   = j.value("ubershaders_only", s.ubershaders_only);
        s.crop_enabled       = j.value("crop_enabled", s.crop_enabled);
        // Bounded here as well as at the consumer: half of each axis always
        // survives, whatever the file says.
        s.crop_left          = std::clamp(j.value("crop_left", s.crop_left), 0, 80);
        s.crop_right         = std::clamp(j.value("crop_right", s.crop_right), 0, 80);
        s.crop_top           = std::clamp(j.value("crop_top", s.crop_top), 0, 60);
        s.crop_bottom        = std::clamp(j.value("crop_bottom", s.crop_bottom), 0, 60);
        s.intro_fix          = j.value("intro_fix", s.intro_fix);
        s.photo_detail       = j.value("photo_detail", s.photo_detail);
        s.jynx_vc            = j.value("jynx_vc", s.jynx_vc);
        s.wide_hud           = j.value("wide_hud", s.wide_hud);
        s.pokemon_detail     = j.value("pokemon_detail", s.pokemon_detail);
        s.hud                = std::clamp(j.value("hud", s.hud), 0, 2);
        s.snap_station       = j.value("snap_station", s.snap_station);
        s.save_file          = std::clamp(j.value("save_file", s.save_file), 1, 4);
        s.autosave           = j.value("autosave", s.autosave);
        s.mouse_aim          = j.value("mouse_aim", s.mouse_aim);
        s.custom_pointer     = j.value("custom_pointer", s.custom_pointer);
        s.pointer_always     = j.value("pointer_always", s.pointer_always);
        // rumble_strength, written by 1.0.1, is read by nothing: the
        // cartridge never rumbles. A file that still carries it loads as
        // before, and the key is not written back.
        s.pad_enabled        = j.value("pad_enabled", s.pad_enabled);
        s.pad_layout         = std::clamp(j.value("pad_layout", s.pad_layout), 0, 2);
        s.pad_presets.clear();
        if (j.contains("pad_presets") && j["pad_presets"].is_object()) {
            for (const auto& [ids, value] : j["pad_presets"].items()) {
                if (value.is_number_integer() && (ids.size() <= 32)) {
                    s.pad_presets[ids] = std::clamp(value.get<int>(), 0, 2);
                }
            }
        }
        s.pad_sticks_swapped = j.value("pad_sticks_swapped", s.pad_sticks_swapped);
        s.pad_deadzone       = std::clamp(j.value("pad_deadzone", s.pad_deadzone), 0, 40);
        s.fast_forward_speed = std::clamp(j.value("fast_forward_speed", s.fast_forward_speed), 1, 4);
        // Fast Forward became Off as shipped on Nov 29 2026. A file written
        // before that holds the old default 3 for a player who never chose
        // a speed, and 3 for one who chose 3x: one change of a stored 3 to
        // Off, once, marked in the file (fast_forward_reset), which every
        // later save writes. 2 and 4, and Slow Motion, are kept as stored.
        if (!j.value("fast_forward_reset", false) && (s.fast_forward_speed == 3)) {
            s.fast_forward_speed = 1;
            printf("[SNAP-CFG] Fast Forward's stored 3x, the old default, is Off now (once); a speed chosen on the Controls page is kept\n");
        }
        s.fast_forward_reset = true;
        {
            const int slow = j.value("slow_motion_speed", s.slow_motion_speed);
            s.slow_motion_speed = (slow < 2) ? 1 : ((slow < 4) ? 2 : 4);
        }
        s.mouse_sensitivity  = std::clamp(j.value("mouse_sensitivity", s.mouse_sensitivity), 0.05f, 10.0f);
        s.mouse_invert_y     = j.value("mouse_invert_y", s.mouse_invert_y);
        s.mouse_zoom_speed   = std::clamp(j.value("mouse_zoom_speed", s.mouse_zoom_speed), 0.25f, 1.0f);
        s.gyro_aim           = std::clamp(j.value("gyro_aim", s.gyro_aim), 0, 2);
        s.gyro_sensitivity   = std::clamp(j.value("gyro_sensitivity", s.gyro_sensitivity), 0.05f, 4.0f);
        s.touch_controls     = std::clamp(j.value("touch_controls", s.touch_controls), 0, 2);
        s.touch_size         = std::clamp(j.value("touch_size", s.touch_size), 50, 150);
        s.touch_opacity      = std::clamp(j.value("touch_opacity", s.touch_opacity), 20, 100);
        s.touch_mirror       = j.value("touch_mirror", s.touch_mirror);
        s.touch_fade         = j.value("touch_fade", s.touch_fade);
        // Where Move Buttons put the buttons: a string, kept as it is within
        // a sane length (Snap64TouchOverlay.java reads it and skips what it
        // cannot).
        if (j.contains("touch_layout") && j["touch_layout"].is_string()) {
            s.touch_layout = j["touch_layout"].get<std::string>();
            if (s.touch_layout.size() > 512) {
                s.touch_layout.clear();
            }
        }
        // The binding table: "keys" maps an input's name to a key or mouse
        // name, or to a list of them. Handed to input.cpp whole; it reports
        // and skips what it cannot resolve (input.h).
        keys_out.clear();
        if (j.contains("keys") && j["keys"].is_object()) {
            for (const auto& [name, value] : j["keys"].items()) {
                std::vector<std::string> sources;
                if (value.is_string()) {
                    sources.push_back(value.get<std::string>());
                } else if (value.is_array()) {
                    for (const auto& v : value) {
                        if (v.is_string()) sources.push_back(v.get<std::string>());
                    }
                }
                keys_out[name] = std::move(sources);
            }
            keys_present = true;
        }
        // A file from before a field existed is complete once rewritten;
        // the next write puts the new names in it to edit.
        // Any field the file has never carried marks it for rewriting, so an
        // upgraded file gains the new keys (and keys_help) on the next flush
        // rather than staying silent about them.
        s_fields_missing = !j.contains("window_maximized") || !j.contains("wide_hud") || !j.contains("pokemon_detail") || !j.contains("hud") || !j.contains("save_file") || !j.contains("gyro_aim") || !j.contains("pad_enabled") ||
                           !j.contains("keys_help") || !j.contains("pad_layout") || !j.contains("pad_presets") ||
                           !j.contains("pad_sticks_swapped") || !j.contains("pad_deadzone") ||
                           !j.contains("fast_forward_speed") || !j.contains("fast_forward_reset") || !j.contains("slow_motion_speed") || !j.contains("autosave");
        out = s;
        return SettingsRead::Ok;
    } catch (const std::exception& e) {
        why = e.what();
        return SettingsRead::Rejected;
    }
}

void load_settings() {
    const std::filesystem::path primary = base_path(SETTINGS_FILE);
    const std::string backup_name = std::string(SETTINGS_FILE) + SETTINGS_BACKUP_SUFFIX;
    const std::filesystem::path backup = base_path(backup_name);

    Settings loaded;
    {
        std::lock_guard<std::mutex> lock(s_settings_mutex);
        loaded = s_settings;
    }
    // A Steam Deck has no mouse, and mouse aim there only puts a pointer on
    // top of the game and takes the cursor for the whole of a course. The
    // default has to be decided here rather than as the fallback of the
    // file's own key: on a first boot there is no file to parse, and that is
    // the only case this exists for. A file that names mouse_aim still wins,
    // so a docked player with a real mouse keeps their choice.
    if (snap::is_steam_deck()) {
        loaded.mouse_aim = false;
    }
    bool carried_render_to_ram = false;
    Bindings keys;
    bool keys_present = false;
    std::string why;
    const SettingsRead primary_read = read_settings_file(primary, loaded, why, keys, keys_present, carried_render_to_ram);
    if (primary_read != SettingsRead::Ok) {
        // The backup is what recomp::write_file_with_backup left of the
        // previous file. It is consulted only when the primary is unusable:
        // absent (a crash between the write's two renames) or rejected by
        // the parser (a truncated or hand-broken file). A primary that
        // parses is taken as it is, however old the backup.
        const char* primary_why = (primary_read == SettingsRead::Rejected) ? why.c_str() : "cannot be opened";
        std::string backup_why_text;
        const SettingsRead backup_read = read_settings_file(backup, loaded, backup_why_text, keys, keys_present, carried_render_to_ram);
        if (backup_read == SettingsRead::Ok) {
            fprintf(stderr, "[SNAP-CFG] %s unusable (%s); loaded %s instead\n",
                    SETTINGS_FILE, primary_why, backup_name.c_str());
        } else if (primary_read == SettingsRead::Rejected || backup_read == SettingsRead::Rejected) {
            const char* backup_why = (backup_read == SettingsRead::Rejected) ? backup_why_text.c_str() : "cannot be opened";
            fprintf(stderr, "[SNAP-CFG] no usable settings file (%s: %s; %s: %s); using defaults\n",
                    SETTINGS_FILE, primary_why, backup_name.c_str(), backup_why);
        }
        // Neither file can be opened: the first boot. Nothing to say.
    }

    {
        std::lock_guard<std::mutex> lock(s_settings_mutex);
        s_settings = loaded;
        // The window is never created fullscreen: one created that way comes
        // up with broken chrome -- no close, no minimize, no resize -- so
        // every launch starts windowed, and fullscreen is entered through
        // the live path (the GRAPHICS page, F11). A saved fullscreen is
        // kept aside here and restored
        // through that same path a moment after the window opens
        // (main.cpp), as the Steam Deck's default already was: 1.0.4 forgot
        // it on every launch (issue #13, dCo3lh0 on Linux).
        s_boot_fullscreen = loaded.fullscreen;
        s_boot_fullscreen_pending = loaded.fullscreen;
        s_settings.fullscreen = false;
        // Render-to-RAM is a session-only diagnostic that the file never
        // decides: every boot starts with it on, because photo scoring reads
        // the framebuffer it copies back (see settings.h).
        s_settings.render_to_ram = true;
    }
    // The binding table goes to input.cpp whole; absent from the file, the
    // defaults apply and the next write puts every name in the file to edit.
    input_set_bindings(keys_present ? keys : input_default_bindings());
    if (!keys_present || s_fields_missing) {
        settings_mark_dirty();
    }
    if (carried_render_to_ram) {
        printf("[SNAP-CFG] the settings file carries a render_to_ram key; it is a session-only diagnostic now, so the key was ignored and the next write drops it\n");
        fflush(stdout);
        settings_mark_dirty();
    }
}

// What the filesystem shows after recomp::write_file_with_backup has failed.
// librecomp prints the OS error on its own [files] line; this names the
// stage, which that line does not. The noexcept status overloads answer
// "not a directory" / "not a file" for a path they cannot examine, which
// lands on the generic wording rather than a wrong specific one.
static std::string describe_write_failure() {
    const std::string temp_name = std::string(SETTINGS_FILE) + SETTINGS_TEMP_SUFFIX;
    const std::string backup_name = std::string(SETTINGS_FILE) + SETTINGS_BACKUP_SUFFIX;
    std::error_code ec;
    if (std::filesystem::is_directory(base_path(temp_name), ec)) {
        return temp_name + " is a directory, so the temporary file could not be created";
    }
    if (!std::filesystem::is_regular_file(base_path(temp_name), ec)) {
        return "the temporary file " + temp_name + " could not be written";
    }
    if (std::filesystem::is_directory(base_path(SETTINGS_FILE), ec)) {
        return std::string(SETTINGS_FILE) + " is a directory, so it could not be moved aside";
    }
    if (std::filesystem::is_directory(base_path(backup_name), ec)) {
        return backup_name + " is a directory, so the old file could not become the backup";
    }
    return "the temporary file was written but could not be renamed into place";
}

bool save_settings() {
    // Read before the copy: a mark that lands after this leaves the
    // generations unequal, so the edit it announces is written again later
    // even when this copy already contains it. Losing an edit is the failure
    // this ordering rules out; an extra write is the price.
    const uint64_t gen = s_edit_gen.load(std::memory_order_acquire);
    Settings copy;
    {
        std::lock_guard<std::mutex> lock(s_settings_mutex);
        copy = s_settings;
    }
    // render_to_ram is deliberately absent: session-only, see settings.h.
    nlohmann::json keys = nlohmann::json::object();
    for (const auto& entry : input_bindings()) {
        keys[entry.first] = entry.second;
    }
    // JSON carries no comments, and the table above shows only what IS bound,
    // never what COULD be. So the file lists the names it accepts, right next
    // to the table: a player never has to leave the file, or find the README,
    // to learn how to write the button they want. Written, never read back.
    const nlohmann::json keys_help{
        {"note", "Each input lists what presses it: one name or several. Remove a name to unbind it."},
        {"page", "the Buttons row of the Controls page, on the game's Option screen, sets all of this without editing the file"},
        {"keyboard", "any SDL key name, for example: X, Z, Left Shift, Return, Space, Up, F1, Keypad 5"},
        {"mouse", "Mouse Left, Mouse Right, Mouse Middle, Mouse X1, Mouse X2, Wheel Up, Wheel Down"},
        {"controller", "the word Pad and one of: A, B, X, Y, Back, Guide, Start, LeftStick, RightStick, "
                       "LeftShoulder, RightShoulder, DPUp, DPDown, DPLeft, DPRight, LeftTrigger, RightTrigger"},
        {"fast_forward", "not an N64 input: the port's own key, held to run the game at the Controls page's "
                         "Fast Forward speed; Tab and Pad RightShoulder as shipped"},
        {"slow_motion", "not an N64 input: the port's own key, held to run the game at the Controls page's "
                        "Slow Motion speed; Space and Pad LeftStick (the left stick pressed in) as shipped"},
        {"photo", "not an N64 input: the port's own key, which saves the photo on screen to a file; "
                  "P and Pad RightStick (the right stick pressed in) as shipped"},
        {"example", "\"z\": [\"Left Shift\", \"Pad LeftTrigger\"] puts Z on the left trigger"},
        {"unknown_names", "reported in snap64.log and skipped; an input left with nothing keeps its default"},
        {"not_bindable", "the sticks themselves: the left stick aims and the right stick works the C buttons"},
    };
    const nlohmann::json j{
        {"fullscreen",            copy.fullscreen || s_boot_fullscreen_pending},
        {"window_maximized",      copy.window_maximized},
        {"widescreen",            copy.widescreen},
        {"msaa",                  copy.msaa},
        {"fps_mode",              copy.fps_mode},
        {"fps_manual_target",     copy.fps_manual_target},
        {"graphics_api",          copy.graphics_api},
        {"stereo",                copy.stereo},
        {"master_volume",         copy.master_volume},
        {"music_volume",          copy.music_volume},
        {"sfx_volume",            copy.sfx_volume},
        {"shutter_volume",        copy.shutter_volume},
        {"mute_unfocused",        copy.mute_unfocused},
        {"three_point_filtering", copy.three_point_filtering},
        {"downsample",            copy.downsample},
        {"color_depth",           copy.color_depth},
        {"triple_buffering",      copy.triple_buffering},
        {"resolution_scale",      copy.resolution_scale},
        {"present_filter",        copy.present_filter},
        {"upscale_2d",            copy.upscale_2d},
        {"dither_noise",          copy.dither_noise},
        {"interpolate_camera",    copy.interpolate_camera},
        {"ubershaders_only",      copy.ubershaders_only},
        {"crop_enabled",          copy.crop_enabled},
        {"crop_left",             copy.crop_left},
        {"crop_right",            copy.crop_right},
        {"crop_top",              copy.crop_top},
        {"crop_bottom",           copy.crop_bottom},
        {"intro_fix",             copy.intro_fix},
        {"photo_detail",          copy.photo_detail},
        {"jynx_vc",               copy.jynx_vc},
        {"wide_hud",              copy.wide_hud},
        {"pokemon_detail",        copy.pokemon_detail},
        {"hud",                   copy.hud},
        {"snap_station",          copy.snap_station},
        {"save_file",             copy.save_file},
        {"autosave",              copy.autosave},
        {"mouse_aim",             copy.mouse_aim},
        {"custom_pointer",        copy.custom_pointer},
        {"pointer_always",        copy.pointer_always},
        {"pad_enabled",           copy.pad_enabled},
        {"pad_layout",            copy.pad_layout},
        {"pad_presets",           copy.pad_presets},
        {"pad_sticks_swapped",    copy.pad_sticks_swapped},
        {"pad_deadzone",          copy.pad_deadzone},
        {"fast_forward_speed",    copy.fast_forward_speed},
        {"fast_forward_reset",    copy.fast_forward_reset},
        {"slow_motion_speed",     copy.slow_motion_speed},
        {"mouse_sensitivity",     copy.mouse_sensitivity},
        {"mouse_invert_y",        copy.mouse_invert_y},
        {"mouse_zoom_speed",      copy.mouse_zoom_speed},
        {"gyro_aim",              copy.gyro_aim},
        {"gyro_sensitivity",      copy.gyro_sensitivity},
        {"touch_controls",        copy.touch_controls},
        {"touch_size",            copy.touch_size},
        {"touch_opacity",         copy.touch_opacity},
        {"touch_mirror",          copy.touch_mirror},
        {"touch_fade",            copy.touch_fade},
        {"touch_layout",          copy.touch_layout},
        {"keys",                  keys},
        {"keys_help",             keys_help},
    };
    // dump() throws only for a string that is not valid UTF-8; the key
    // names above came through the parser or are this file's own.
    std::string text = j.dump(2);
    text += '\n';
    // Temporary file, forced to disk, then two atomic renames: the previous
    // file becomes snapsettings.json.bak and the temporary file takes the
    // name, so a crash at any point leaves a complete file under one of the
    // two names. The .bak beside the file is that mechanism's side effect,
    // and what load_settings falls back to.
    if (!recomp::write_file_with_backup(base_path(SETTINGS_FILE),
                                        std::span<const char>(text.data(), text.size()))) {
        s_failed_gen.store(gen, std::memory_order_relaxed);
        fprintf(stderr, "[SNAP-CFG] failed to save %s: %s (the [files] line above has the OS error)\n",
                SETTINGS_FILE, describe_write_failure().c_str());
        return false;
    }
    s_saved_gen.store(gen, std::memory_order_relaxed);
    printf("[SNAP-CFG] saved %s\n", SETTINGS_FILE);
    fflush(stdout);
    return true;
}

bool settings_flush_if_due(std::chrono::steady_clock::time_point now) {
    const uint64_t gen = s_edit_gen.load(std::memory_order_acquire);
    if (gen == s_saved_gen.load(std::memory_order_relaxed) ||
        gen == s_failed_gen.load(std::memory_order_relaxed)) {
        return false;
    }
    const std::chrono::steady_clock::time_point last_mark{
        std::chrono::steady_clock::duration{s_last_mark.load(std::memory_order_relaxed)}};
    // A mark that landed after the caller sampled now makes this negative,
    // which reads as "not yet" and is right.
    if (now - last_mark < SETTINGS_DEBOUNCE) {
        return false;
    }
    return save_settings();
}

void apply_graphics_settings() {
    namespace ren = ultramodern::renderer;
    ren::GraphicsConfig cfg = ren::get_graphics_config();

    cfg.res_option = ren::Resolution::Auto;
    cfg.wm_option  = s_settings.fullscreen ? ren::WindowMode::Fullscreen
                                           : ren::WindowMode::Windowed;
    cfg.ar_option  = s_settings.widescreen ? ren::AspectRatio::Expand
                                           : ren::AspectRatio::Original;
    switch (s_settings.msaa) {
        case 8:  cfg.msaa_option = ren::Antialiasing::MSAA8X; break;
        case 4:  cfg.msaa_option = ren::Antialiasing::MSAA4X; break;
        case 2:  cfg.msaa_option = ren::Antialiasing::MSAA2X; break;
        default: cfg.msaa_option = ren::Antialiasing::None;   break;
    }
    switch (s_settings.fps_mode) {
        case 1:  cfg.rr_option = ren::RefreshRate::Display;  break;
        case 2:  cfg.rr_option = ren::RefreshRate::Manual;   break;
        default: cfg.rr_option = ren::RefreshRate::Original; break;
    }
    cfg.rr_manual_value = s_settings.fps_manual_target;
    cfg.ds_option = s_settings.downsample;
    // RT64's developer mode, for whoever makes a texture pack: its texture
    // dump is the only source of the hashes a pack is keyed on. A launch-time
    // environment switch, never a setting, and off for every player; RT64
    // takes F1 to F4 for its own panels while it is on (README, "Mods and
    // texture packs").
    cfg.developer_mode = (getenv("SNAP_DEV") != nullptr);

    ren::set_graphics_config(cfg);
    printf("[SNAP-CFG] applied: %s, %s, MSAA %dx, fps mode %d\n",
           s_settings.fullscreen ? "fullscreen" : "windowed",
           s_settings.widescreen ? "widescreen" : "4:3",
           s_settings.msaa, s_settings.fps_mode);
    menu_mailbox_sync();
}

void apply_game_settings(uint8_t* rdram) {
    if (rdram == nullptr) {
        return;
    }
    // MEM_W-equivalent write of the 32-bit flag (sign-extended address form).
    // Zero makes auThreadMain average every L/R pair of the finished mix --
    // the game's own Stereo/Mono option, owned by the SOUND page now.
    MEM_W(0, (gpr)(int32_t)AU_SOUND_QUALITY) = s_settings.stereo ? 1 : 0;
}

// Flips one flag under the settings lock and returns its new value.
bool settings_boot_fullscreen() {
    return s_boot_fullscreen;
}

void settings_boot_fullscreen_applied() {
    s_boot_fullscreen_pending = false;
}

static bool toggle_locked(bool Settings::*flag) {
    std::lock_guard<std::mutex> lock(s_settings_mutex);
    s_settings.*flag = !(s_settings.*flag);
    return s_settings.*flag;
}

// Steps mouse_sensitivity through kMouseSpeedSteps: the nearest step,
// then one over in `dir`. Returns the new percentage.
static int step_mouse_speed(int dir) {
    std::lock_guard<std::mutex> lock(s_settings_mutex);
    const int pct = int(std::lround(s_settings.mouse_sensitivity * 100.0f));
    int best = kMouseSpeedStepDefault;
    for (int i = 0; i < kMouseSpeedStepCount; i++) {
        if (std::abs(kMouseSpeedSteps[i] - pct) < std::abs(kMouseSpeedSteps[best] - pct)) best = i;
    }
    best = std::clamp(best + dir, 0, kMouseSpeedStepCount - 1);
    s_settings.mouse_sensitivity = kMouseSpeedSteps[best] / 100.0f;
    return kMouseSpeedSteps[best];
}

// See settings.h. 256 until the renderer has drawn a list.
static std::atomic<uint32_t> s_view_wide_q8{256};

void set_view_wide_q8(uint32_t q8) {
    const uint32_t before = s_view_wide_q8.exchange(q8, std::memory_order_relaxed);
    if (before != q8) {
        printf("[SNAP-CFG] view widening q8=%u (%s)\n", q8,
               (q8 > 256) ? "a course: the culling patch widens by it" : "none: a 4:3 screen, or Widescreen off");
        fflush(stdout);
    }
}

uint32_t view_wide_q8() {
    return s_view_wide_q8.load(std::memory_order_relaxed);
}

bool handle_settings_hotkey(int scancode) {
    switch (scancode) {
        case SDL_SCANCODE_LEFTBRACKET:
        case SDL_SCANCODE_RIGHTBRACKET: {
            // The one setting a mouse player tunes mid-course; the same
            // steps as the Controls page's Mouse Speed row.
            const int pct = step_mouse_speed((scancode == SDL_SCANCODE_RIGHTBRACKET) ? 1 : -1);
            settings_mark_dirty();
            menu_mailbox_sync();
            menu_speed_readout(pct);   // shown in a course only
            printf("[SNAP-CFG] mouse speed: %d\n", pct);
            return true;
        }
        case SDL_SCANCODE_F11:
            toggle_locked(&Settings::fullscreen);
            apply_graphics_settings();
            settings_mark_dirty();
            return true;
        case SDL_SCANCODE_F10:
            toggle_locked(&Settings::widescreen);
            apply_graphics_settings();
            settings_mark_dirty();
            return true;
        case SDL_SCANCODE_F9:
            {
                // One level up, or off after the highest the card can make
                // (fit_msaa, issue #39): a step the fit holds back is the
                // top, and the next press wraps as it does after 8x.
                std::lock_guard<std::mutex> lock(s_settings_mutex);
                const int now = s_settings.msaa;
                int next = 0;
                for (int level = (now == 0) ? 2 : now * 2; level <= 8; level *= 2) {
                    const int fitted = fit_msaa(level);
                    if (fitted > now) {
                        next = fitted;
                        break;
                    }
                }
                s_settings.msaa = next;
            }
            apply_graphics_settings();
            settings_mark_dirty();
            return true;
        case SDL_SCANCODE_F8:
            {
                std::lock_guard<std::mutex> lock(s_settings_mutex);
                s_settings.fps_mode = (s_settings.fps_mode + 1) % 3;
            }
            apply_graphics_settings();
            settings_mark_dirty();
            return true;
        case SDL_SCANCODE_F7: {
            const bool stereo = toggle_locked(&Settings::stereo);
            apply_game_settings(g_rdram);
            settings_mark_dirty();
            printf("[SNAP-CFG] speaker output: %s\n", stereo ? "stereo" : "mono");
            return true;
        }
        case SDL_SCANCODE_F3: {
            const bool on = toggle_locked(&Settings::ubershaders_only);
            settings_mark_dirty();
            printf("[SNAP-CFG] ubershaders only: %s\n", on ? "on" : "off");
            return true;
        }
        case SDL_SCANCODE_F4: {
            const bool on = toggle_locked(&Settings::interpolate_camera);
            settings_mark_dirty();
            printf("[SNAP-CFG] camera interpolation: %s\n", on ? "on" : "off");
            return true;
        }
        case SDL_SCANCODE_F6: {
            // A diagnostic key for diagnostic runs. With render-to-RAM off the
            // game's framebuffer readback never happens and every photo
            // scores zero without a word from the game, so the key is inert
            // unless the run was started for diagnostics, and the flag is
            // never marked dirty: it does not reach the file (settings.h).
            if (!snapdiag::statsEnabled()) {
                printf("[SNAP-CFG] F6 (render to RAM) is a diagnostic key and needs SNAP_STATS=1; ignored\n");
                fflush(stdout);
                return true;
            }
            const bool on = toggle_locked(&Settings::render_to_ram);
            printf("[SNAP-CFG] render to RAM: %s (this session only; never saved)\n", on ? "on" : "off");
            fflush(stdout);
            return true;
        }
        case SDL_SCANCODE_F5:
            // Writes now, dirty or not: the key exists to force the file out.
            save_settings();
            return true;
        case SDL_SCANCODE_END: {
            // Naming of the effect system's rectangles. Off by default until
            // the name is proven to identify one particle rather than a group
            // of them; interpolating on a name that does not is what smears
            // the leaves into each other.
            const bool on = !snapdiag::fxTaggingEnabled().load(std::memory_order_relaxed);
            snapdiag::fxTaggingEnabled().store(on, std::memory_order_relaxed);
            printf("[SNAP-CFG] effect sprite naming: %s\n", on ? "ON" : "off");
            fflush(stdout);
            return true;
        }
        case SDL_SCANCODE_HOME: {
            // Screen-space rectangle interpolation. See the note in
            // rt64_snap_diag.h: this says which half of the renderer an
            // artifact lives in, which reading the code has repeatedly failed
            // to settle.
            const bool on = !snapdiag::rectInterpolationEnabled().load(std::memory_order_relaxed);
            snapdiag::rectInterpolationEnabled().store(on, std::memory_order_relaxed);
            printf("[SNAP-CFG] 2D rectangle interpolation: %s\n", on ? "ON" : "off");
            fflush(stdout);
            return true;
        }
        case SDL_SCANCODE_F1: {
            // Frame holds inside a course. See the note in overlay_hook.cpp:
            // the gate refuses every verdict raised during a course's opening
            // movie, and whether that is a fault is a question for the eye
            // rather than the log.
            const bool held = !snap::g_hold_in_course.load(std::memory_order_relaxed);
            snap::g_hold_in_course.store(held, std::memory_order_relaxed);
            printf("[SNAP-CFG] frame holds inside a course: %s\n", held ? "ON" : "off");
            fflush(stdout);
            return true;
        }
        case SDL_SCANCODE_F12:
            // Marks the moment. The statistics are averaged over about two
            // seconds, which is long enough to dilute a fault lasting a few
            // frames into nothing; this ends the interval here so the report
            // that follows describes what was on screen just now.
            snapdiag::markRequestCounter().fetch_add(1, std::memory_order_relaxed);
            snapdiag::pairDumpPending().store(2, std::memory_order_relaxed);
            printf("[SNAP-CFG] marked -- see the [SNAP-MARK] report below (needs SNAP_STATS=1)\n");
            // SNAP_PCAP_KEY=1: the key also photographs the next presents
            // (SNAP_PCAP_BURST of them, 24 unless set) into snap_frame_dumps/,
            // so a moment only a hand can reach is captured from a live
            // session. The capture's schedule gate (rt64_present_queue.cpp,
            // snapPcapScheduled) wants one of the schedule variables set:
            // SNAP_PCAP_AT at a reading never reached does.
            if (std::getenv("SNAP_PCAP_KEY") != nullptr) {
                const char* burstEnv = std::getenv("SNAP_PCAP_BURST");
                const int32_t burst = (burstEnv != nullptr) ? std::max(1, std::atoi(burstEnv)) : 24;
                snap_frame_dump_pending.store(burst, std::memory_order_relaxed);
                printf("[SNAP-PCAP] F12: photographing the next %d presents\n", burst);
            }
            fflush(stdout);
            return true;
        case SDL_SCANCODE_F2: {
            const bool on = toggle_locked(&Settings::crop_enabled);
            settings_mark_dirty();
            printf("[SNAP-CFG] overscan crop: %s\n", on ? "on" : "off");
            return true;
        }
        default: {
            // A key the photo entry has (P as shipped) saves the photo on
            // screen (photo_export.h). Not a setting: nothing is marked
            // dirty. A held key repeats at the OS rate and main.cpp hands
            // every repeat here, so a press within a short window of the
            // last one is the same press; a second photo of the same screen
            // is one deliberate press away.
            if (!input_photo_key(scancode)) {
                return false;
            }
            static std::chrono::steady_clock::time_point last{};
            const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
            if (now - last < std::chrono::milliseconds(300)) {
                return true;
            }
            last = now;
            export_photo(g_rdram);
            return true;
        }
    }
}

} // namespace snap

