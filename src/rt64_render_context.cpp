/**
 * @file rt64_render_context.cpp
 * @brief RT64 RendererContext implementation for Snap64 Recomp.
 *
 * Wraps the RT64::Application into an ultramodern::renderer::RendererContext
 * subclass so that the N64ModernRuntime can drive display list submission,
 * screen updates, and shutdown through a uniform interface.
 */

#include "rt64_render_context.h"

#include <cstdio>
#include <cassert>
#include <algorithm>
#include <SDL2/SDL.h>

#include "ultramodern/renderer_context.hpp"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/config.hpp"

#include "paths.h"
#include "settings.h"
#include "steam_deck.h"
#include "hle/rt64_snap_diag.h"

// Time the game thread lost inside osCreateThread (ultramodern/src/threads.cpp).
// The display-list walk is only ever entered from the game thread, so a
// plain counter is enough for it.
static int64_t snap_display_list_nanos = 0;

// How long this thread was handed off to other guest threads, and how often
// (ultramodern/src/threads.cpp).
namespace snap {
    extern std::atomic<bool> g_app_level_resident;           // overlay_hook.cpp
    extern std::atomic<bool> g_hold_in_course;                   // overlay_hook.cpp
}

// How many logic steps the game ran for the frame it is submitting now
// (src/frame_cost.cpp). Taken and reset here, so it describes this frame.
extern "C" uint32_t snap_take_logic_steps();

// The game's own frame, split by src/frame_cost.cpp on the game's own
// thread. The handoff counters those two halves report cannot be read from
// here: they are thread_local, and this runs on a host thread the game's
// scheduling never touches, so taking them here returned zero by
// construction and refuted a hypothesis that had never been tested.
extern "C" std::atomic<int64_t>  snap_game_update_nanos;
extern "C" std::atomic<uint32_t> snap_game_update_count;
extern "C" std::atomic<int64_t>  snap_game_parked_nanos;
extern "C" std::atomic<uint32_t> snap_game_parked_count;
extern "C" std::atomic<int64_t>  snap_game_draw_nanos;
extern "C" std::atomic<uint32_t> snap_game_draw_count;
extern "C" std::atomic<int64_t>  snap_block_change_nanos;
extern "C" std::atomic<int64_t>  snap_spawn_nanos;
extern "C" std::atomic<uint32_t> snap_spawn_count;

// Time the game thread spent copying out of the ROM (librecomp/src/pi.cpp).
extern "C" std::atomic<int64_t> snap_rom_read_nanos;
extern "C" std::atomic<uint64_t> snap_rom_read_bytes;
extern "C" std::atomic<uint32_t> snap_rom_read_count;

// How long THIS thread was blocked waiting for a message, taken and reset
// together (ultramodern/src/mesgqueue.cpp).

extern "C" std::atomic<int64_t> snap_thread_create_nanos;
extern "C" std::atomic<uint32_t> snap_thread_create_count;
// Per-guest-thread running time between ticks, keyed by entrypoint
// (ultramodern threads.cpp). Take resets the table.
extern "C" uint32_t snap_run_table_take(uint32_t* entries, int64_t* nanos, uint32_t* wakes, uint32_t cap);
#include <chrono>
#include <cstdlib>
#include <thread>
#include <cmath>

#if defined(_WIN32)
#include <unknwn.h>
#include <objidl.h>
#endif
#include "hle/rt64_application.h"
#include "render/rt64_texture_cache.h"
#include "common/rt64_replacement_database.h"
#include "hle/rt64_workload_queue.h"
#include "hle/rt64_present_queue.h"

#include <filesystem>
#include <fstream>

// ---------------------------------------------------------------------------
// Static dummy buffers required by RT64 (must persist for the lifetime of app)
// ---------------------------------------------------------------------------

// ROM header placeholder -- RT64 reads the first 0x40 bytes for cartridge info.
// We don't need real header data for HLE rendering.
static uint8_t s_dummy_rom_header[0x40] = {};

// SP DMEM/IMEM -- RT64's RSP HLE doesn't use these but the core struct must be
// non-null to avoid null-dereferences inside RT64's state setup paths.
static uint8_t s_DMEM[0x1000] = {};
static uint8_t s_IMEM[0x1000] = {};

// RDP / MI register storage -- RT64 may read/write these during HLE rendering.
// Providing real zero-initialized storage prevents nullptr dereferences.
static unsigned int s_MI_INTR_REG     = 0;
static unsigned int s_DPC_START_REG   = 0;
static unsigned int s_DPC_END_REG     = 0;
static unsigned int s_DPC_CURRENT_REG = 0;
static unsigned int s_DPC_STATUS_REG  = 0;
static unsigned int s_DPC_CLOCK_REG   = 0;
static unsigned int s_DPC_BUFBUSY_REG = 0;
static unsigned int s_DPC_PIPEBUSY_REG= 0;
static unsigned int s_DPC_TMEM_REG    = 0;

// No-op interrupt check -- the recompiler runtime handles interrupts itself.
static void dummy_check_interrupts() {}

// ---------------------------------------------------------------------------
// RT64 RendererContext subclass
// ---------------------------------------------------------------------------

namespace snap {

extern std::atomic<bool> g_focus_dot_visible;                // focus_dot.cpp
extern std::atomic<bool> g_world_rebased;                    // matrix_tags.cpp
extern float g_world_rebase_delta[3];                        // matrix_tags.cpp

// The live application, for the stall report's look at the renderer's
// queues (snap_render_queue_state, below); null before it is up and once
// it is ending.
static std::atomic<RT64::Application*> s_live_app{ nullptr };

// The swap chain's size as last seen by send_dl (width in the high half),
// for the window's thread (snap_render_surface_size), when it changed, and
// whether the Deck warning about it has been given.
static std::atomic<uint32_t> s_surface_size{ 0 };
static std::atomic<uint64_t> s_device_memory{ 0 };     // the renderer's device's dedicated memory, once it exists
static std::atomic<uint32_t> s_msaa_offered{ 0 };      // the sample counts it offers for the color and depth targets, as the sum of the counts; 0 until it exists
static std::atomic<bool> s_color_16{ false };          // its color targets are 16 bits a channel (Color Depth High, or Auto on a card that prefers it)
static std::chrono::steady_clock::time_point s_surface_since;
static bool s_surface_warned = false;

class RT64Context : public ultramodern::renderer::RendererContext {
public:
    RT64Context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
        // Both of these live in the base class with no initializers, and the
        // caller reads chosen_api BEFORE it asks whether setup succeeded. Every
        // path out of this constructor has to leave them defined -- including
        // the ones that give up early, and the one where something throws.
        setup_result = ultramodern::renderer::SetupResult::DynamicLibrariesNotFound;
        chosen_api = ultramodern::renderer::GraphicsApi::Auto;

        // Populate the RT64 core struct from the emulated hardware state.
        RT64::Application::Core core{};

        // The RDRAM pointer is the base of the emulated N64 memory.
        core.RDRAM = rdram;

        // Use the static dummy header -- real ROM header bytes are not needed for HLE.
        core.HEADER = s_dummy_rom_header;

        // DMEM/IMEM must be non-null; RT64 may reference them during state init.
        core.DMEM = s_DMEM;
        core.IMEM = s_IMEM;

        // Wire up a no-op interrupt callback. The ultramodern runtime owns
        // interrupt delivery; RT64 does not need to trigger them directly.
        core.checkInterrupts = dummy_check_interrupts;

        // RDP / MI registers -- provide real storage so RT64 can read/write safely.
        core.MI_INTR_REG      = &s_MI_INTR_REG;
        core.DPC_START_REG    = &s_DPC_START_REG;
        core.DPC_END_REG      = &s_DPC_END_REG;
        core.DPC_CURRENT_REG  = &s_DPC_CURRENT_REG;
        core.DPC_STATUS_REG   = &s_DPC_STATUS_REG;
        core.DPC_CLOCK_REG    = &s_DPC_CLOCK_REG;
        core.DPC_BUFBUSY_REG  = &s_DPC_BUFBUSY_REG;
        core.DPC_PIPEBUSY_REG = &s_DPC_PIPEBUSY_REG;
        core.DPC_TMEM_REG     = &s_DPC_TMEM_REG;

        // VI register pointers: RT64 reads these from RDRAM to determine framebuffer.
        // The ultramodern runtime sets up VI registers at known addresses.
        // We obtain the VI registers from the ultramodern runtime.
        auto* vi_regs = ultramodern::renderer::get_vi_regs();
        core.VI_STATUS_REG          = &vi_regs->VI_STATUS_REG;
        core.VI_ORIGIN_REG          = &vi_regs->VI_ORIGIN_REG;
        core.VI_WIDTH_REG           = &vi_regs->VI_WIDTH_REG;
        core.VI_INTR_REG            = &vi_regs->VI_INTR_REG;
        core.VI_V_CURRENT_LINE_REG  = &vi_regs->VI_V_CURRENT_LINE_REG;
        core.VI_TIMING_REG          = &vi_regs->VI_TIMING_REG;
        core.VI_V_SYNC_REG          = &vi_regs->VI_V_SYNC_REG;
        core.VI_H_SYNC_REG          = &vi_regs->VI_H_SYNC_REG;
        core.VI_LEAP_REG            = &vi_regs->VI_LEAP_REG;
        core.VI_H_START_REG         = &vi_regs->VI_H_START_REG;
        core.VI_V_START_REG         = &vi_regs->VI_V_START_REG;
        core.VI_V_BURST_REG         = &vi_regs->VI_V_BURST_REG;
        core.VI_X_SCALE_REG         = &vi_regs->VI_X_SCALE_REG;
        core.VI_Y_SCALE_REG         = &vi_regs->VI_Y_SCALE_REG;

        // Set up the SDL window for RT64.
#if defined(_WIN32)
        core.window = window_handle.window;
#elif defined(__APPLE__)
        core.window.window = window_handle.window;
        core.window.view   = window_handle.view;
#else
        // Linux / Android: WindowHandle IS SDL_Window*
        core.window = window_handle;
#endif

        // Configure the RT64 application.
        RT64::ApplicationConfiguration app_config{};
        app_config.appId = "pokemonsnap";
        // The shader blob cache, the driver pipeline library and the
        // seen-shader list (rt64_application.cpp) go next to the executable
        // like everything else the port writes (paths.h). RT64's own default
        // is %LOCALAPPDATA%\<appId> (rt64_user_paths.cpp), which is where
        // earlier builds left them; with the path given, appId is unused.
        app_config.detectDataPath = false;
        app_config.dataPath = snap::base_path("cache");
        // The seen-shader list ships beside the executable (cache/, the
        // CMakeLists) and grows in the data directory's cache/ as the game
        // meets shaders not on it. On Linux the two can be different folders
        // (paths.h): a data directory with no list yet takes the shipped one
        // first, so that boot warms the shaders it names, as a boot on
        // Windows does. A list already there is left alone; it grows on its
        // own.
        if (snap::base_dir() != snap::exe_dir()) {
            const std::filesystem::path shipped = snap::exe_path("cache/rt64-seen-shaders.bin");
            const std::filesystem::path own = app_config.dataPath / "rt64-seen-shaders.bin";
            std::error_code ec;
            if (std::filesystem::is_regular_file(shipped, ec) && !std::filesystem::exists(own, ec)) {
                std::filesystem::create_directories(app_config.dataPath, ec);
                std::filesystem::copy_file(shipped, own, ec);
            }
        }
        // Disable config file I/O -- we manage settings ourselves.
        app_config.useConfigurationFile = false;

        // Create the RT64 application.
        app_ = std::make_unique<RT64::Application>(core, app_config);
        s_live_app.store(app_.get(), std::memory_order_release);

        // Enable developer/debug mode if requested.
        app_->userConfig.developerMode = developer_mode;

        // The backend, chosen before setup creates the device: Direct3D 12
        // unless the settings file asks for Vulkan (settings.h, graphics_api).
        // Off Windows there is one backend, whatever the file says: Metal on
        // a Mac, Vulkan elsewhere.
#if defined(_WIN32)
        app_->userConfig.graphicsAPI = (snap::settings().graphics_api == 1)
            ? RT64::UserConfiguration::GraphicsAPI::Vulkan
            : RT64::UserConfiguration::GraphicsAPI::D3D12;
        printf("[SNAP] graphics API: %s\n", (snap::settings().graphics_api == 1) ? "Vulkan (settings)" : "Direct3D 12");
#elif defined(__APPLE__)
        app_->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Metal;
        printf("[SNAP] graphics API: Metal\n");
#else
        app_->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan;
        printf("[SNAP] graphics API: Vulkan\n");
#endif

        // Boot with the saved graphics settings rather than defaults: the
        // antialiasing level in particular tears down and rebuilds the whole
        // shader cache when changed after setup, so starting at the saved
        // level makes that cost never happen. Config file I/O is off, so
        // these writes are the configuration. The level is the saved one,
        // or a lower one where the mark says the saved one failed (fit_msaa;
        // what the device offers is known only after setup, below).
        switch (snap::fit_msaa(snap::settings().msaa)) {
            case 8: app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA8X; break;
            case 4: app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA4X; break;
            case 2: app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA2X; break;
            default: app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None; break;
        }
        app_->userConfig.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
        app_->userConfig.resolutionMultiplierCap = double(std::clamp(snap::settings().resolution_scale, 0, 8));

        // Boot-time-only choices: the shader library and every render target
        // are built around the internal color format, and the swap chain is
        // created once with its image count -- neither has a rebuild path
        // after setup, so the saved values must be in place here.
        switch (snap::settings().color_depth) {
            case 1:  app_->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Standard; break;
            case 2:  app_->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::High; break;
            default: app_->userConfig.internalColorFormat = RT64::UserConfiguration::InternalColorFormat::Automatic; break;
        }
        app_->userConfig.displayBuffering = snap::settings().triple_buffering
            ? RT64::UserConfiguration::DisplayBuffering::Triple
            : RT64::UserConfiguration::DisplayBuffering::Double;
        // Super sampling: renders at this multiple of the chosen scale and
        // averages down. It is the lever every other N64 project leans on for
        // texture aliasing, because this game never enables the hardware's own
        // texture LOD and so has no mip chain to filter with. RT64 accepts far
        // more than the 4 this was pinned to.
        app_->userConfig.downsampleMultiplier = std::clamp(snap::settings().downsample, 1, 8);
        app_->userConfig.threePointFiltering = snap::settings().three_point_filtering;
        app_->userConfig.validate();

#if defined(_WIN32)
        // The adapter has to build Shader Model 6.3 pipelines. One that
        // cannot is refused here, with its driver named, where it used to
        // crash at the first pipeline it had failed to make (gpu_check.cpp).
        if (app_->userConfig.graphicsAPI == RT64::UserConfiguration::GraphicsAPI::D3D12) {
            std::string why;
            if (!snap::d3d12_adapter_check(why)) {
                setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
                s_live_app.store(nullptr, std::memory_order_release);
                app_.reset();
                return;
            }
        }
#elif defined(__ANDROID__)
        // The phone's GPU has to offer Vulkan 1.2 and a swap chain; one that
        // does not is refused here, named, with a message (gpu_check.cpp).
        {
            std::string why;
            if (!snap::vulkan_device_check(why)) {
                setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
                s_live_app.store(nullptr, std::memory_order_release);
                app_.reset();
                return;
            }
        }
#endif

        // The super sampling is no more than the card's memory carries at the
        // screen's size with the sample count chosen (issue #28): a saved 8x
        // with MSAA 8x on a 2560-wide window asked Direct3D for some 40 GB,
        // got E_OUTOFMEMORY and crashed on the null, at every start. Known
        // only after the adapter check above has met the adapter.
        {
            const int wanted = std::clamp(snap::settings().downsample, 1, 8);
            const int fitted = snap::fit_super_sampling(wanted, snap::settings().msaa);
            if (fitted != wanted) {
                {
                    std::lock_guard<std::mutex> lock(snap::settings_mutex());
                    snap::settings().downsample = fitted;
                }
                snap::save_settings();
            }
            app_->userConfig.downsampleMultiplier = fitted;
            app_->userConfig.validate();
        }

        // Attempt setup.
        auto result = app_->setup(0);

        switch (result) {
            case RT64::Application::SetupResult::Success:
                setup_result = ultramodern::renderer::SetupResult::Success;
                break;
            case RT64::Application::SetupResult::DynamicLibrariesNotFound:
                setup_result = ultramodern::renderer::SetupResult::DynamicLibrariesNotFound;
                break;
            case RT64::Application::SetupResult::InvalidGraphicsAPI:
                setup_result = ultramodern::renderer::SetupResult::InvalidGraphicsAPI;
                break;
            case RT64::Application::SetupResult::GraphicsAPINotFound:
                setup_result = ultramodern::renderer::SetupResult::GraphicsAPINotFound;
                break;
            case RT64::Application::SetupResult::GraphicsDeviceNotFound:
                setup_result = ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
                break;
        }

        if (result != RT64::Application::SetupResult::Success) {
            app_.reset();
            return;
        }

        // Map the API that RT64 actually chose.
        switch (app_->chosenGraphicsAPI) {
            case RT64::UserConfiguration::GraphicsAPI::D3D12:
                chosen_api = ultramodern::renderer::GraphicsApi::D3D12;
                break;
            case RT64::UserConfiguration::GraphicsAPI::Vulkan:
                chosen_api = ultramodern::renderer::GraphicsApi::Vulkan;
                break;
            case RT64::UserConfiguration::GraphicsAPI::Metal:
                chosen_api = ultramodern::renderer::GraphicsApi::Metal;
                break;
            default:
                chosen_api = ultramodern::renderer::GraphicsApi::Vulkan;
                break;
        }

        printf("[SNAP-RT64] Renderer context created (result=%d, api=%d)\n",
               static_cast<int>(result), static_cast<int>(chosen_api));

        // The device exists: its memory and the anti-aliasing it offers are
        // known, so the saved level is held to them here and written back
        // when held (issue #39), as Super Sampling is above. RT64's own
        // setup turned a level the device does not offer off; the first
        // configuration below asks for the fitted one.
        learn_device();
        {
            const int wanted = snap::settings().msaa;
            const int fitted = snap::fit_msaa(wanted);
            if (fitted != wanted) {
                {
                    std::lock_guard<std::mutex> lock(snap::settings_mutex());
                    snap::settings().msaa = fitted;
                }
                snap::save_settings();
            }
        }

        // Load any texture packs sitting in texture_packs/ next to the
        // executable. RT64's replacement subsystem is complete -- database,
        // .rtz archives, DDS and PNG, streaming, its own VRAM pool -- and was
        // only ever reachable from a developer-mode file dialog. A pack is
        // either a .rtz archive or a loose directory carrying an rt64.json.
        // Loading blocks, which is why it happens here at boot and never
        // mid-course; ordering is alphabetical, and later packs override
        // earlier ones where they collide. The folder is next to the
        // executable like everything else (paths.h) -- a bare relative name
        // here resolved against the working directory, which a shortcut or
        // a launcher sets elsewhere, and found nothing -- and is created
        // empty so a player can see where a pack goes.
        {
            std::vector<RT64::ReplacementDirectory> packs;
            const std::filesystem::path packRoot = snap::base_path("texture_packs");
            std::error_code ec;
            std::filesystem::create_directories(packRoot, ec);
            if (std::filesystem::is_directory(packRoot, ec)) {
                std::vector<std::filesystem::path> found;
                for (const auto &entry : std::filesystem::directory_iterator(packRoot, ec)) {
                    if (entry.is_regular_file() &&
                        RT64::ReplacementDatabase::toLower(entry.path().extension().string()) == RT64::ReplacementPackExtension) {
                        found.push_back(entry.path());
                    }
                    else if (entry.is_directory() &&
                             std::filesystem::exists(entry.path() / RT64::ReplacementDatabaseFilename, ec)) {
                        found.push_back(entry.path());
                    }
                }
                std::sort(found.begin(), found.end());
                for (const auto &path : found) {
                    packs.emplace_back(RT64::ReplacementDirectory(path));
                }
            }
            if (!packs.empty()) {
                const bool loaded = app_->textureCache->loadReplacementDirectories(packs);
                printf("[SNAP-TEX] %u texture pack(s) in texture_packs/: %s\n",
                    uint32_t(packs.size()), loaded ? "loaded" : "FAILED to load");
            }
        }
    }

    ~RT64Context() override {
        s_live_app.store(nullptr, std::memory_order_release);
        if (app_) {
            app_->end();
        }
    }

    // Before the game has started, the runtime ticks a dummy VI and asks for a
    // workload drawn into that framebuffer, so a launcher rendered by RT64 has
    // frames to present. This port boots straight into the game and draws no
    // launcher, so there is nothing to render; when a front end is added it
    // goes here.
    void send_dummy_workload(uint32_t fb_address) override {
        (void)fb_address;
    }

    bool valid() override {
        return setup_result == ultramodern::renderer::SetupResult::Success && app_ != nullptr;
    }

    bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                       const ultramodern::renderer::GraphicsConfig& new_config) override {
        (void)old_config;
        if (!app_) return false;
        namespace ren = ultramodern::renderer;

        // Aspect: Expand = true widescreen (extended FOV), applied to both the
        // primary and extended-origin framebuffers -- and only in a course
        // (apply_aspect below). The setting is read from the port's own
        // copy; new_config.ar_option carries the same bit.
        apply_aspect(wide_wanted());

        // Read before the new setting lands below: 1.0.4 read it after,
        // so the count never differed from itself and the rebuild never
        // ran -- a change of anti-aliasing in the Graphics page was a
        // no-op until the next launch (seen in a Steam Deck's log, the
        // renderer at one sample with the setting at 8x, 2026-09-12).
        const uint32_t prevSamples = app_->userConfig.msaaSampleCount();
        // The level asked for, held to what the device offers and below a
        // level the mark says failed on it (fit_msaa, issue #39). The file's
        // level and the Graphics page's both come through here, and until
        // 1.1.7 a level the device could not make was asked for all the same.
        learn_device();
        int wantedSamples = 0;
        switch (new_config.msaa_option) {
            case ren::Antialiasing::MSAA8X: wantedSamples = 8; break;
            case ren::Antialiasing::MSAA4X: wantedSamples = 4; break;
            case ren::Antialiasing::MSAA2X: wantedSamples = 2; break;
            default:                        wantedSamples = 0; break;
        }
        switch (snap::fit_msaa(wantedSamples)) {
            case 8:  app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA8X; break;
            case 4:  app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA4X; break;
            case 2:  app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::MSAA2X; break;
            default: app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;   break;
        }

        switch (new_config.rr_option) {
            case ren::RefreshRate::Display: app_->userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Display; break;
            case ren::RefreshRate::Manual:  app_->userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Manual;  break;
            default:                        app_->userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Original; break;
        }
        app_->userConfig.refreshRateTarget = new_config.rr_manual_value;
        // Fitted here too: the first configuration pushed at the start carries
        // the file's own value, read before the start's fit could hold it
        // (settings.cpp set_graphics_config), and the Graphics page's value
        // comes through the same way.
        app_->userConfig.downsampleMultiplier = snap::fit_super_sampling(std::clamp(new_config.ds_option, 1, 8), snap::settings().msaa);
        app_->userConfig.threePointFiltering = snap::settings().three_point_filtering;

        // Render scale: zero follows the window as before; a nonzero value
        // is a CEILING on the window-derived multiplier, so a small window
        // still renders small but a huge one stops at what the machine can
        // hold. Measured here: 280 fps at 4x, collapse at the ~6x a 1440p
        // window asks for. Presentation scales any render size to fit.
        app_->userConfig.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
        app_->userConfig.resolutionMultiplierCap = double(std::clamp(snap::settings().resolution_scale, 0, 8));

        // The present filter and the 2D-resolution choice apply live; the
        // dither noise rides the emulator config below.
        switch (snap::settings().present_filter) {
            case 0: app_->userConfig.filtering = RT64::UserConfiguration::Filtering::Nearest; break;
            case 1: app_->userConfig.filtering = RT64::UserConfiguration::Filtering::Linear; break;
            default: app_->userConfig.filtering = RT64::UserConfiguration::Filtering::AntiAliasedPixelScaling; break;
        }
        switch (snap::settings().upscale_2d) {
            case 0: app_->userConfig.upscale2D = RT64::UserConfiguration::Upscale2D::Original; break;
            case 2: app_->userConfig.upscale2D = RT64::UserConfiguration::Upscale2D::All; break;
            default: app_->userConfig.upscale2D = RT64::UserConfiguration::Upscale2D::ScaledOnly; break;
        }
        app_->userConfig.snapPhotoDetail = snap::settings().photo_detail;
        app_->userConfig.snapJynxVC = snap::settings().jynx_vc;
        app_->userConfig.snapNearDetail = snap::settings().pokemon_detail;

        // Changing the sample count is the one setting that has to rebuild
        // the render targets and the shader cache; RT64 only did that from
        // its own developer inspector, so the setting was applied and then
        // never consumed -- antialiasing has been a no-op switch since the
        // port began. Rebuilt only on an actual change: it is a full teardown
        // and costs a visible pause.
        app_->userConfig.validate();
        const bool msaaChanged = (app_->userConfig.msaaSampleCount() != prevSamples);
        app_->updateUserConfig(true);
        if (msaaChanged) {
            app_->updateMultisampling();
            printf("[SNAP-CFG] anti-aliasing: %u sample(s), the render targets rebuilt\n", app_->userConfig.msaaSampleCount());
            fflush(stdout);
        }

        // The console's own dither noise: a look choice, not a defect.
        app_->emulatorConfig.dither.postBlendNoise = snap::settings().dither_noise;
        app_->updateEmulatorConfig();

        // Overscan crop: hide the dead margins the game leaves in its
        // framebuffer, the way the CRTs it was authored for did. See
        // settings.h for the measurements behind the defaults. Bounded so a
        // hand-edited config cannot zoom the picture into nonsense: half the
        // axis stays, which also keeps the scaled viewport far inside the
        // graphics API's coordinate limits.
        const bool cropOn = snap::settings().crop_enabled;
        const auto boundedCrop = [cropOn](int value, int limit) {
            return cropOn ? uint32_t(std::clamp(value, 0, limit)) : 0u;
        };
        app_->enhancementConfig.presentation.crop[0] = boundedCrop(snap::settings().crop_left, 80);
        app_->enhancementConfig.presentation.crop[1] = boundedCrop(snap::settings().crop_right, 80);
        app_->enhancementConfig.presentation.crop[2] = boundedCrop(snap::settings().crop_top, 60);
        app_->enhancementConfig.presentation.crop[3] = boundedCrop(snap::settings().crop_bottom, 60);
        app_->updateEnhancementConfig();

        // Applied unconditionally: the first push after startup compares
        // equal to the defaults, so a saved fullscreen setting would never
        // reach the window otherwise.
        app_->setFullScreen(new_config.wm_option == ren::WindowMode::Fullscreen);
        return true;
    }

    void enable_instant_present() override {
        if (!app_) return;
        // Enable present-early mode for minimal latency (matches reference).
        app_->enhancementConfig.presentation.mode =
            RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
        app_->updateEnhancementConfig();
    }

    // Until August 2026 the runtime called enable_instant_present at the
    // first task after the game had started; since then it leaves the
    // presentation mode to the port, so the port does the same thing at the
    // same moment. The pacing work (rt64_present_queue.cpp) assumes it.
    bool instant_present_on_ = false;

    void send_dl(const OSTask* task) override {
        if (!instant_present_on_) {
            instant_present_on_ = true;
            enable_instant_present();
        }
        if (!app_) return;

        // The start's first frames: once thirty display lists have been
        // taken, the start mark goes (settings.h, graphics_safe_start); a
        // start that dies before that is counted by the next one.
        // SNAP_EARLY_DEATH_TEST ends the run at the first list as a crash
        // would, with no word and no mark cleared (release_check.py
        // safestart).
        if (first_lists_ < 30) {
            if ((first_lists_ == 0) && (std::getenv("SNAP_EARLY_DEATH_TEST") != nullptr)) {
                printf("[SNAP-CFG] SNAP_EARLY_DEATH_TEST: ending before the first frame, as a crash would\n");
                fflush(stdout);
                std::_Exit(9);
            }
            if (++first_lists_ == 30) {
                snap::graphics_start_reached();
            }
        }

        // task->t.ucode / ucode_data / data_ptr are PTR(u64) = int32_t holding
        // N64 KSEG0 virtual addresses (e.g. 0x80XXXXXX).
        // RT64 expects physical byte offsets into the RDRAM buffer.
        // Masking with 0x3FFFFFF strips the KSEG0/KSEG1 high bits and gives
        // the physical address within the N64's 64MB address space.
        uint32_t ucode_phys      = static_cast<uint32_t>(task->t.ucode)      & 0x3FFFFFFu;
        uint32_t ucode_data_phys = static_cast<uint32_t>(task->t.ucode_data) & 0x3FFFFFFu;
        uint32_t dl_start_phys   = static_cast<uint32_t>(task->t.data_ptr)   & 0x3FFFFFFu;

        // Reset the RSP state machine before processing each new display list.
        // REQUIRED: removing this leaks matrix/vertex state across frames and
        // shreds terrain geometry (tested 2026-08-15). The texture flashing is
        // NOT caused by this reset.
        // Kept in sync every list so F6 takes effect immediately.
        app_->state->setRenderToRAM(snap::settings().render_to_ram ? 1 : 0);
        app_->workloadQueue->snapInterpolateCamera.store(snap::settings().interpolate_camera, std::memory_order_relaxed);
        app_->workloadQueue->ubershadersOnly = snap::settings().ubershaders_only;

        // Widescreen widens the course and nothing else. Decided here, per
        // list, because a course begins and ends between two lists: the
        // course's code arriving or being replaced (overlay_hook.cpp) is
        // the boundary, and the renderer takes the change at its next
        // workload. The push discards the render targets, as every edit on
        // the Graphics page does; a course boundary is a scene change, so
        // nothing on screen depends on what they held.
        {
            const bool wide = wide_wanted();
            if (wide != wide_applied_) {
                apply_aspect(wide);
                app_->updateUserConfig(true);
            }
        }

        // What the game's culling patch needs to know: how much wider than
        // 4:3 the renderer is drawing. RT64's Expand rule, from the window
        // it draws into (rt64_workload_queue.cpp: target = max(swap chain
        // w/h, source), source = the VI's 4:3); Original widens nothing.
        // The pair of sizes can tear for one list during a resize; the
        // next list corrects it and the patch clamps what it reads.
        {
            uint32_t q8 = 256;
            uint32_t swapW = 0;
            uint32_t swapH = 0;
            if (app_->presentQueue) {
                const auto* shared = app_->presentQueue->ext.sharedResources;
                swapW = shared->swapChainWidth;
                swapH = shared->swapChainHeight;
            }
            if (wide_applied_ && (swapW > 0) && (swapH > 0)) {
                const float scale = std::max(float(swapW) / float(swapH), 4.0f / 3.0f) / (4.0f / 3.0f);
                q8 = uint32_t(std::lround(scale * 256.0f));
            }
            snap::set_view_wide_q8(q8);

            // The surface's size, said whenever it changes, and kept for
            // the window's thread (snap_render_surface_size). On a Steam Deck
            // in Gaming Mode the port draws into whatever screen gamescope
            // gave the shortcut -- a 3840x2160 one on my OLED Deck
            // until the port asked for the display's own size (main.cpp,
            // create_window), which gamescope answers by resizing the screen
            // and then the fullscreen window, each a moment after the other.
            // So a single early look lied (it saw the windowed 1280x960 in
            // between); the sequence is logged instead, and the warning that
            // names the fallback waits until a surface that is not the panel
            // has stood for three seconds.
            if ((swapW > 0) && (swapH > 0)) {
                const uint32_t known = s_surface_size.load(std::memory_order_relaxed);
                const uint32_t now = (swapW << 16) | (swapH & 0xFFFFu);
                if (known != now) {
                    s_surface_size.store(now, std::memory_order_relaxed);
                    s_surface_since = std::chrono::steady_clock::now();
                    printf("[SNAP] surface is %ux%u\n", swapW, swapH);
                    fflush(stdout);
                }
                else if (!s_surface_warned && snap::settings().fullscreen && snap::is_steam_deck() && snap::in_gamescope() &&
                         ((swapW != 1280) || (swapH != 800)) &&
                         (std::chrono::steady_clock::now() - s_surface_since >= std::chrono::seconds(3))) {
                    s_surface_warned = true;
                    printf("[SNAP] the surface has been %ux%u for three seconds, not the Deck's 1280x800 panel, although gamescope was asked for the display's size at start: it scales the picture with bars. The fallback is the shortcut's Game Resolution set to Native\n", swapW, swapH);
                    fflush(stdout);
                }
            }
        }

        // The crop follows edits to the settings file like the toggles above
        // do, instead of waiting for an unrelated graphics-config change to
        // re-run update_config. Pushed only when it actually changed; the
        // push is a mutex and a struct copy.
        {
            const bool cropOn = snap::settings().crop_enabled;
            const auto boundedCrop = [cropOn](int value, int limit) {
                return cropOn ? uint32_t(std::clamp(value, 0, limit)) : 0u;
            };
            const uint32_t crop[4] = {
                boundedCrop(snap::settings().crop_left, 80),
                boundedCrop(snap::settings().crop_right, 80),
                boundedCrop(snap::settings().crop_top, 60),
                boundedCrop(snap::settings().crop_bottom, 60),
            };
            uint32_t (&applied)[4] = app_->enhancementConfig.presentation.crop;
            if ((crop[0] != applied[0]) || (crop[1] != applied[1]) || (crop[2] != applied[2]) || (crop[3] != applied[3])) {
                for (uint32_t i = 0; i < 4; i++) {
                    applied[i] = crop[i];
                }
                app_->updateEnhancementConfig();
            }
        }

        app_->state->rsp->reset();

        // Tell the HLE interpreter which GBI microcode variant to use.
        // This must be called before processDisplayLists() or hleGBI will be null.
        app_->interpreter->loadUCodeGBI(ucode_phys, ucode_data_phys, true);

        // The game's focus indicator (red dot in the camera crosshair) is
        // written by the CPU directly into the framebuffer in RDRAM after the
        // frame's render task completes (PokemonDetector_PostProcessImage).
        // On hardware the VI scans RDRAM so the dot shows; RT64 presents its
        // GPU render target instead, so the CPU's scribble is never visible.
        // Instead, ask RT64 to draw the dot as the frame's final draws right
        // before G_RDPFULLSYNC (see snapFocusDotRequest in rt64_state.h).
        // The game draws its focus indicator into the framebuffer in RDRAM,
        // which HLE presentation never shows. src/focus_dot.cpp watches the
        // game's own draw and reports it here, so the condition, its timing
        // and the state behind it all stay the game's (see
        // State::snapFocusDotRequest).
        //
        // Nothing else gates this. It used to be qualified with the in-level
        // overlay being resident, from an earlier design where this code read
        // .app_level bss directly and needed those addresses to mean
        // something. It does not any more, and the qualifier was never true
        // during play in any case: the flag is only set for the overlay whose
        // ROM start is 0x46270, and it is cleared again by any load covering
        // the level code region, which the 0x05F050 overlay does every time it
        // comes in. So the indicator was suppressed even on the frames the
        // game had drawn it. The observation is self-gating -- the hook only
        // runs when the game runs it, and it clears itself below.
        // Taken with an exchange: read and cleared in one step, so a set the
        // game made between the read and the clear is not swallowed and the
        // indicator does not drop out for a frame.
        app_->state->snapFocusDotRequest = snap::g_focus_dot_visible.exchange(false, std::memory_order_relaxed);

        // Crossing into the next world block moves the origin everything is
        // expressed about, so this frame cannot be blended with the last one.
        // Written onto the workload this display list is about to fill, so the
        // rebase travels with its own frame. The queue's write slot was begun at
        // the end of the previous list, so nothing resets it between here and
        // the renderer reading it.
        // How much of the world's motion this drawn frame stands for. The game
        // updates twice per drawn frame normally, and three times when it could
        // not take the graphics context and skipped a draw. The renderer spreads
        // this frame's motion over real time, so it has to be told which.
        {
            RT64::Workload &workload = app_->workloadQueue->workloads[app_->workloadQueue->writeCursor];
            workload.snapLogicSteps = snap_take_logic_steps();
            workload.snapCutscene = !snap::g_app_level_resident.load(std::memory_order_relaxed) ||
            snap::g_hold_in_course.load(std::memory_order_relaxed);
        }

        // Taken with an exchange so the flag and the deltas it refers to are
        // consumed together and exactly once.
        if (snap::g_world_rebased.exchange(false, std::memory_order_acquire)) {
            RT64::Workload &workload = app_->workloadQueue->workloads[app_->workloadQueue->writeCursor];
            workload.snapOriginRebased = true;
            workload.snapOriginDelta = hlslpp::float3(
                snap::g_world_rebase_delta[0],
                snap::g_world_rebase_delta[1],
                snap::g_world_rebase_delta[2]);
        }

        // The camera cut-transit hold travels in-band instead: word3 of the
        // camera's matrix group packet, read onto the workload while the
        // display list below is processed (rt64_gbi_extended.cpp).

        // The clear that used to be here is part of the exchange above now.
        // It has to be consumed, or the indicator latches on -- with render to
        // RAM enabled the frame RT64 drew, dot included, is copied back over
        // the framebuffer in RDRAM, so the pixel the hook samples would already
        // be the dot color before the game had decided anything. Doing it as a
        // separate write here also let it land on a value the game had set in
        // the meantime, which dropped the indicator for a frame.

        // Process the display list. Pass 0 for dlEndAddress -- RT64 will walk
        // the list until it encounters a G_ENDDL command.
        // Walked on the game thread, so it is part of the tick the slow-frame
        // line reports and not part of the renderer wait below.
        const auto dlStart = std::chrono::steady_clock::now();
        app_->processDisplayLists(
            app_->core.RDRAM,
            dl_start_phys,
            0,    // end address: 0 means walk until G_ENDDL
            true  // HLE mode
        );
        snap_display_list_nanos += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - dlStart).count();

        // Wait for this frame's workload to finish rendering before letting the
        // game continue. Snap runs at 60fps with only two framebuffers; without
        // this backpressure the game runs ahead of the async render queue and a
        // later workload can repaint the render target for a framebuffer while
        // the present thread is displaying it, which showed up as random black
        // frames and layer flicker in the intro forest and beach rock wall.
        // How much of a game frame is the game's own work and how much is this
        // wait. The game thread is held here until its frame has been rendered,
        // so a slow render shows up as a slow game frame, and a slow game frame
        // starves the interpolation of anything new to show. Separating them
        // says whether a hitch at a Pokemon spawn is the game doing the work
        // the console also did, or the port charging it for rendering.
        {
            static std::chrono::steady_clock::time_point lastTickStart;
            const auto waitStart = std::chrono::steady_clock::now();
            app_->workloadQueue->waitForWorkloadId(app_->state->workloadId);
            const auto waitEnd = std::chrono::steady_clock::now();
            const uint32_t gameFrame = snapdiag::gameFrameCounter().fetch_add(1, std::memory_order_relaxed);
            // SNAP_TICK_DELAY_MS=<n> makes every tick n ms longer, a slow
            // machine on a fast one: with it, the scoring replay falls out
            // of step after its ride, exactly as on GitHub's virtual Mac
            // (2026-09-27), so a tape's limits can be studied here.
            {
                static const int tickDelayMs = [] {
                    const char* e = std::getenv("SNAP_TICK_DELAY_MS");
                    return (e != nullptr) ? std::atoi(e) : 0;
                }();
                if (tickDelayMs > 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(tickDelayMs));
                }
            }

            if (snapdiag::statsEnabled() && (lastTickStart.time_since_epoch().count() != 0)) {
                const double tickMs = std::chrono::duration<double, std::milli>(waitEnd - lastTickStart).count();
                const double waitMs = std::chrono::duration<double, std::milli>(waitEnd - waitStart).count();
                if (tickMs > 40.0) {
                    // Where the frame went. The renderer-wait figure only
                    // covers the wait for the render thread, so everything
                    // else the port does on this thread has read as the game
                    // being slow. The residual is the point as much as the
                    // parts: whatever no probe claims is the recompiled game
                    // itself, and that decides whether there is anything
                    // worth removing at all.
                    const double threadMs = double(snap_thread_create_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const uint32_t threadCount = snap_thread_create_count.load(std::memory_order_relaxed);
                    const double dlMs = double(snap_display_list_nanos) / 1.0e6;
                    const double fbMs = double(snapdiag::rdramCheckNanos().load(std::memory_order_relaxed)) / 1.0e6;
                    const uint32_t fbUploads = snapdiag::rdramUploadCounter().load(std::memory_order_relaxed);
                    printf("[SNAP-SLOWTICK] f%u took %.1f ms, of which %.1f ms waiting for the renderer\n", gameFrame, tickMs, waitMs);
                    const double romMs = double(snap_rom_read_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const unsigned long long romKB = (unsigned long long)(snap_rom_read_bytes.load(std::memory_order_relaxed) / 1024);
                    const double animMs = double(snapdiag::animHookNanos().load(std::memory_order_relaxed)) / 1.0e6;
                    const double updateMs = double(snap_game_update_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const double parkedMs = double(snap_game_parked_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const double drawMs = double(snap_game_draw_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const double blockMs = double(snap_block_change_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    const double spawnMs = double(snap_spawn_nanos.load(std::memory_order_relaxed)) / 1.0e6;
                    printf("[SNAP-SLOWTICK]   port: host threads %.1f ms (%u), display list %.1f ms (fb %.1f/%u), rom %.1f ms (%llu KB), step detector %.1f ms (%u trees)\n",
                        threadMs, threadCount, dlMs, fbMs, fbUploads, romMs, romKB,
                        animMs, snapdiag::animHookCounter().load(std::memory_order_relaxed));
                    // The game's own frame, split by its own main loop. Update
                    // and draw are the two halves; parked is the part of the
                    // update this thread spent waiting for another of the
                    // game's threads rather than working, which is the port's
                    // thread model rather than the game's cost. Block change
                    // and spawning are nested inside update, not additional.
                    printf("[SNAP-SLOWTICK]   game: update %.1f ms x%u (parked %.1f ms in %u handoffs), draw %.1f ms x%u, block change %.1f ms, spawned %u pokemon in %.1f ms, unaccounted %.1f ms\n",
                        updateMs, snap_game_update_count.load(std::memory_order_relaxed),
                        parkedMs, snap_game_parked_count.load(std::memory_order_relaxed),
                        drawMs, snap_game_draw_count.load(std::memory_order_relaxed),
                        blockMs,
                        snap_spawn_count.load(std::memory_order_relaxed), spawnMs,
                        tickMs - waitMs - threadMs - dlMs - romMs - animMs - updateMs - drawMs);
                    // Who owned the tick: running time per guest thread
                    // entrypoint, from the scheduler's own handoff points
                    // (ultramodern threads.cpp). This covers the object
                    // processes and loaders the main-thread meters cannot see.
                    {
                        uint32_t rtEntry[48]; int64_t rtNanos[48]; uint32_t rtWakes[48];
                        uint32_t rtCount = snap_run_table_take(rtEntry, rtNanos, rtWakes, 48);
                        for (uint32_t a = 0; a + 1 < rtCount; a++) {
                            for (uint32_t b = a + 1; b < rtCount; b++) {
                                if (rtNanos[b] > rtNanos[a]) {
                                    std::swap(rtNanos[a], rtNanos[b]);
                                    std::swap(rtEntry[a], rtEntry[b]);
                                    std::swap(rtWakes[a], rtWakes[b]);
                                }
                            }
                        }
                        double shownMs = 0.0, totalMs = 0.0;
                        char line[256] = {0}; int pos = 0;
                        for (uint32_t i = 0; i < rtCount; i++) {
                            totalMs += double(rtNanos[i]) / 1.0e6;
                        }
                        for (uint32_t i = 0; i < rtCount && i < 6; i++) {
                            const double ms = double(rtNanos[i]) / 1.0e6;
                            shownMs += ms;
                            pos += snprintf(line + pos, sizeof(line) - pos, "%s%08X %.1f/%u",
                                (i == 0) ? "" : ", ", rtEntry[i], ms, rtWakes[i]);
                        }
                        printf("[SNAP-SLOWTICK]   ran: %s, other %.1f ms (guest total %.1f ms)\n",
                            line, totalMs - shownMs, totalMs);
                    }
                    fflush(stdout);
                }
            }
            // The totals describe one tick, slow or not.
            {
                // Drain the run table every tick so a slow one reports only
                // its own span.
                uint32_t rtEntry[48]; int64_t rtNanos[48]; uint32_t rtWakes[48];
                snap_run_table_take(rtEntry, rtNanos, rtWakes, 48);
            }
            snap_game_update_nanos.store(0, std::memory_order_relaxed);
            snap_game_update_count.store(0, std::memory_order_relaxed);
            snap_game_parked_nanos.store(0, std::memory_order_relaxed);
            snap_game_parked_count.store(0, std::memory_order_relaxed);
            snap_game_draw_nanos.store(0, std::memory_order_relaxed);
            snap_game_draw_count.store(0, std::memory_order_relaxed);
            snap_block_change_nanos.store(0, std::memory_order_relaxed);
            snap_spawn_nanos.store(0, std::memory_order_relaxed);
            snap_spawn_count.store(0, std::memory_order_relaxed);
            snap_thread_create_nanos.store(0, std::memory_order_relaxed);
            snap_thread_create_count.store(0, std::memory_order_relaxed);
            snapdiag::animHookNanos().store(0, std::memory_order_relaxed);
            snapdiag::animHookCounter().store(0, std::memory_order_relaxed);
            snap_rom_read_nanos.store(0, std::memory_order_relaxed);
            snap_rom_read_bytes.store(0, std::memory_order_relaxed);
            snap_rom_read_count.store(0, std::memory_order_relaxed);
            snapdiag::rdramCheckNanos().store(0, std::memory_order_relaxed);
            snapdiag::rdramUploadCounter().store(0, std::memory_order_relaxed);
            snap_display_list_nanos = 0;
            lastTickStart = waitEnd;
        }


    }

    void update_screen() override {
        if (app_) {
            app_->updateScreen();
        }
    }

    void shutdown() override {
        s_live_app.store(nullptr, std::memory_order_release);
        if (app_) {
            app_->end();
            app_.reset();
        }
    }

    uint32_t get_display_framerate() const override {
        if (app_ && app_->presentQueue) {
            return app_->presentQueue->ext.sharedResources->swapChainRate;
        }
        // Pokemon Snap targets 30fps (NTSC) -- use as fallback.
        return 30;
    }

    float get_resolution_scale() const override {
        // ultramodern asks for this only to size things the port does not
        // let it size: RT64 is told the resolution directly (above), so the
        // answer is deliberately 1.
        return 1.0f;
    }

private:
    // Widescreen is a course's option. The title, Oak's lab, the album, the
    // reports and the credits are 4:3 screens: their art is 320 wide with
    // nothing behind it, and the lab's island and the title's scene are
    // framed for that width. Under Expand they were drawn into a wide
    // target whose margins nothing repainted, so the last frame of a course
    // stayed beside the lab after quitting one, and the island spread past
    // the panel that frames it. The course's code being resident is the
    // port's one test for "in a course" (overlay_hook.cpp); the attract
    // demo is a course by it, which is right, since it is one.
    bool wide_wanted() const {
        return snap::settings().widescreen &&
               snap::g_app_level_resident.load(std::memory_order_relaxed);
    }

    // Writes the choice into the configuration the next push carries;
    // wide_applied_ is what the last push carried, so a list can tell
    // whether a push is due.
    void apply_aspect(bool wide) {
        const auto ar = wide ? RT64::UserConfiguration::AspectRatio::Expand
                             : RT64::UserConfiguration::AspectRatio::Original;
        app_->userConfig.aspectRatio = ar;
        app_->userConfig.extAspectRatio = ar;
        wide_applied_ = wide;
    }

    // What the device says of itself, kept for the two fits
    // (fit_super_sampling, fit_msaa), which the game's thread runs too: its
    // memory, and the sample counts it offers for both render target formats.
    // Said once in the log, so a report names what the card can do.
    void learn_device() {
        if (device_learned_ || !app_ || !app_->device) {
            return;
        }
        device_learned_ = true;
        // An integrated GPU (the Steam Deck, a laptop's, a phone's) reports a
        // small carve-out as its dedicated memory while its targets live in
        // the system's RAM: its budget is half of that RAM, if more.
        const auto& description = app_->device->getDescription();
        uint64_t memory = description.dedicatedVideoMemory;
        if (description.type == decltype(description.type)::INTEGRATED) {
            memory = std::max(memory, uint64_t(std::max(SDL_GetSystemRAM(), 0)) << 20 >> 1);
        }
        s_device_memory.store(memory, std::memory_order_relaxed);

        const bool hdr = (app_->shaderLibrary != nullptr) && app_->shaderLibrary->usesHDR;
        const uint32_t color = app_->device->getSampleCountsSupported(RT64::RenderTarget::colorBufferFormat(hdr));
        const uint32_t depth = app_->device->getSampleCountsSupported(RT64::RenderTarget::depthBufferFormat());
        // The count of one is every device's; it marks the answer as known.
        const uint32_t offered = (color & depth) | 1u;
        s_msaa_offered.store(offered, std::memory_order_relaxed);
        s_color_16.store(hdr, std::memory_order_relaxed);
        {
            printf("[SNAP-CFG] anti-aliasing the card offers for its render targets:%s%s%s%s (color %s, mask 0x%X; depth mask 0x%X)\n",
                   (offered & 2u) ? " 2x" : "", (offered & 4u) ? " 4x" : "", (offered & 8u) ? " 8x" : "",
                   ((offered & 14u) == 0) ? " none" : "", hdr ? "16 bits a channel" : "8 bits a channel", color, depth);
            fflush(stdout);
        }
    }

    std::unique_ptr<RT64::Application> app_;
    bool wide_applied_ = false;
    bool device_learned_ = false;
    int first_lists_ = 0;          // display lists taken so far, counted to thirty
};

// ---------------------------------------------------------------------------
// Factory function
// ---------------------------------------------------------------------------

std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(
    uint8_t* rdram,
    ultramodern::renderer::WindowHandle window_handle,
    bool developer_mode
) {
    auto ctx = std::make_unique<RT64Context>(rdram, window_handle, developer_mode);
    if (!ctx->valid()) {
        fprintf(stderr, "[SNAP-RT64] Failed to create render context (result=%d)\n",
                static_cast<int>(ctx->get_setup_result()));
    }

    // Returned even when setup failed, because the caller asks what happened
    // before it asks whether anything happened: ultramodern reads
    // get_chosen_api() one line ABOVE its valid() check (events.cpp:333-334).
    // Handing back nullptr made every graphics failure -- no compatible adapter,
    // a missing D3D12 or Vulkan runtime, a driver reset during startup -- a null
    // dereference on the graphics thread, which is also the only thread that
    // reports the failure. The report was unreachable from the one situation
    // that produces it.
    return ctx;
}

// The renderer's queues for the stall report (main.cpp, update_gfx): what
// the game wrote, what the render thread took, what was presented. Each
// figure is read under its own lock when the lock can be had at once, and
// named as held when it cannot: a lock the stuck thread holds must not
// stop the reporter as well.
// The surface's size as the renderer last saw it, zero before the first
// display list; for update_gfx's look at whether fullscreen took the screen.
extern "C" void snap_render_surface_size(uint32_t* w, uint32_t* h) {
    const uint32_t packed = snap::s_surface_size.load(std::memory_order_relaxed);
    *w = packed >> 16;
    *h = packed & 0xFFFFu;
}

// Super sampling and the sample count multiply the render targets: a 2560 by
// 1369 surface at 8x with MSAA 8x is 224 million samples a target, and the
// first target Direct3D cannot make comes back as E_OUTOFMEMORY with a null
// the renderer then reads (issue #28, KlingeSean: a crash on changing the
// Graphics page, then no start at all with the setting saved). The
// multiplier is held to what the card's memory carries, measured on a
// The mark of a setting that failed anyway: snap64.gpu_failed in the data
// folder, written by snap_render_target_failed with the multiplier, the
// sample count and the card's memory it failed on. Read at every fit:
// on the same card the multiplier stays below the one that failed, at
// that sample count or more. A new card (another memory figure) starts
// afresh. (Oct 17 2026: in place of the unclean-session rule, which
// lowered a saved setting after any kill from outside.)
namespace {
struct GpuFailed {
    int downsample = 0;
    int msaa = 0;
    uint64_t memory = 0;
};

std::filesystem::path gpu_failed_mark() {
    return snap::base_path("snap64.gpu_failed");
}

GpuFailed gpu_failed_read() {
    GpuFailed f;
    std::ifstream in(gpu_failed_mark());
    if (in.is_open()) {
        unsigned long long memory = 0;
        std::string word;
        in >> word >> f.downsample >> word >> f.msaa >> word >> memory;
        f.memory = memory;
        if (!in || (f.downsample < 1)) {
            f = GpuFailed();
        }
    }
    return f;
}

void gpu_failed_write(int downsample, int msaa, uint64_t memory) {
    std::ofstream out(gpu_failed_mark(), std::ios::trunc);
    out << "downsample " << downsample << " msaa " << msaa << " memory " << (unsigned long long) memory << "\n";
}
} // namespace

// 16 GB card at 2560 by 1369 (Oct 16 2026: 4x with MSAA 8x removed the
// device; 3x with 8x, 4x with 4x and 6x with none ran): about two and a
// half targets of (8 + 8 x samples) bytes a pixel against four tenths of
// the dedicated memory, and no one target over 2.5 GB; and never the
// multiplier the mark says failed on this card, or above it. The surface
// is the one in force, or the desktop before there is one; with no
// memory figure nothing is held. SNAP_VRAM_TEST=<MB> stands in for the
// card's memory, so the suite can exercise this (release_check.py vram).
int fit_super_sampling(int wanted, int msaa) {
    const int ds0 = std::clamp(wanted, 1, 8);
    const int samples = std::max(1, msaa);
    uint64_t memory = s_device_memory.load(std::memory_order_relaxed);
    if (memory == 0) {
        memory = snap::d3d12_adapter_memory();
    }
    if (const char* fake = std::getenv("SNAP_VRAM_TEST")) {
        const unsigned long long mb = std::strtoull(fake, nullptr, 10);
        if (mb > 0) {
            static bool said = false;
            memory = uint64_t(mb) << 20;
            if (!said) {
                said = true;
                printf("[SNAP-CFG] SNAP_VRAM_TEST: the card answers %llu MB\n", mb);
            }
        }
    }
    uint32_t w = s_surface_size.load(std::memory_order_relaxed) >> 16;
    uint32_t h = s_surface_size.load(std::memory_order_relaxed) & 0xFFFFu;
    if ((w == 0) || (h == 0)) {
        SDL_DisplayMode mode{};
        if (SDL_GetDesktopDisplayMode(0, &mode) == 0) {
            w = uint32_t(std::max(mode.w, 0));
            h = uint32_t(std::max(mode.h, 0));
        }
    }
    if ((memory == 0) || (w == 0) || (h == 0)) {
        return ds0;
    }
    const uint64_t budget = memory / 10 * 4;
    const uint64_t one_target = 2500ull << 20;
    int ds = ds0;
    const GpuFailed failed = gpu_failed_read();
    if ((failed.downsample > 1) && (failed.memory == memory) && (samples >= std::max(1, failed.msaa)) && (ds >= failed.downsample)) {
        ds = failed.downsample - 1;
        printf("[SNAP-CFG] super sampling %dx with MSAA %dx failed on this card before (snap64.gpu_failed): held to %dx\n",
               failed.downsample, failed.msaa, ds);
        fflush(stdout);
    }
    uint64_t bytes = 0;
    for (;;) {
        const uint64_t pixels = uint64_t(w) * h * uint64_t(ds) * uint64_t(ds);
        bytes = pixels * (8u + 8u * uint64_t(samples)) * 5 / 2;
        if (((bytes <= budget) && (pixels * 8u * uint64_t(samples) <= one_target)) || (ds <= 1)) {
            break;
        }
        ds--;
    }
    if (ds != ds0) {
        printf("[SNAP-CFG] super sampling %dx at %ux%u with MSAA %dx would take about %llu MB and the card has %llu MB: held to %dx\n",
               ds0, w, h, samples, (unsigned long long)(uint64_t(w) * h * uint64_t(ds0) * uint64_t(ds0) * (8u + 8u * uint64_t(samples)) * 5 / 2 >> 20),
               (unsigned long long)(memory >> 20), ds);
        fflush(stdout);
    }
    return ds;
}

// The anti-aliasing level one below a level: 8x, 4x, 2x, off (0).
static int msaa_below(int msaa) {
    return (msaa >= 8) ? 4 : (msaa >= 4) ? 2 : 0;
}

// The anti-aliasing the card can make its render targets with (issue #39,
// doctoroftardis: a phone asked for 8x could not make the color target, and
// with Super Sampling at 1x the catch below had nothing to lower, so every
// start ended on the same message). The level wanted, or the highest lower
// one the device offers for both the color and the depth target (known once
// the device exists), and below a level the mark says failed on this card
// with Super Sampling at 1x, where the sample count is all that is left to
// blame. Before the device exists its memory is not known either, and the
// mark is taken as this card's. 0 is off. A held level is said in the log,
// once for each. SNAP_MSAA_TEST=<n> stands in for the device's answer
// ("up to nx"), so the suite can exercise this (release_check.py msaafit).
int fit_msaa(int wanted) {
    const int want = (wanted >= 8) ? 8 : (wanted >= 4) ? 4 : (wanted >= 2) ? 2 : 0;
    if (want == 0) {
        return 0;
    }
    uint32_t offered = s_msaa_offered.load(std::memory_order_relaxed);
    if (const char* fake = std::getenv("SNAP_MSAA_TEST")) {
        const int top = std::atoi(fake);
        if (top >= 1) {
            static std::atomic<bool> said{ false };
            offered = 1u | ((top >= 2) ? 2u : 0u) | ((top >= 4) ? 4u : 0u) | ((top >= 8) ? 8u : 0u);
            if (!said.exchange(true)) {
                printf("[SNAP-CFG] SNAP_MSAA_TEST: the card offers anti-aliasing up to %dx\n", (top >= 8) ? 8 : (top >= 4) ? 4 : (top >= 2) ? 2 : 1);
                fflush(stdout);
            }
        }
    }
    // The highest level at or below `level` that the device offers; with no
    // answer from a device yet, the level itself.
    const auto offered_at_most = [offered](int level) {
        while ((offered != 0) && (level >= 2) && ((offered & uint32_t(level)) == 0)) {
            level = msaa_below(level);
        }
        return level;
    };
    int held = offered_at_most(want);

    uint64_t memory = s_device_memory.load(std::memory_order_relaxed);
    if (memory == 0) {
        memory = snap::d3d12_adapter_memory();
    }
    const GpuFailed failed = gpu_failed_read();
    bool marked = false;
    // A mark made, or read, while the card's memory was not known cannot be
    // told from another card's, and is taken as this one's.
    if ((failed.downsample == 1) && (failed.msaa >= 2) && (held >= failed.msaa) &&
        ((memory == 0) || (failed.memory == 0) || (failed.memory == memory))) {
        held = offered_at_most(msaa_below(failed.msaa));
        marked = true;
    }

    if (held != want) {
        // Said once for each pair: the fit runs at every configuration.
        static std::atomic<int> saidPair{ -1 };
        const int pair = want * 16 + held + (marked ? 256 : 0);
        if (saidPair.exchange(pair) != pair) {
            char to[16];
            if (held >= 2) {
                snprintf(to, sizeof(to), "%dx", held);
            } else {
                snprintf(to, sizeof(to), "off");
            }
            if (marked) {
                printf("[SNAP-CFG] anti-aliasing %dx failed on this card before (snap64.gpu_failed): held to %s\n", failed.msaa, to);
            } else {
                printf("[SNAP-CFG] anti-aliasing %dx is not offered by this card for its render targets: held to %s\n", want, to);
            }
            fflush(stdout);
        }
    }
    return held;
}

// A render target the card could not make, from the renderer's worker
// (lib/rt64 rt64_render_target.cpp; plume gives nothing back for it):
// the fits' models were wrong for this card. Said in the log and in a box,
// the setting that failed marked for every later fit, one saved setting
// lowered, and the run ended as a refused start is, not as a crash (issue
// #28). One setting is lowered at each failure, the first of these that has
// anything left to give, so a start that ends here is never the same start
// again (issue #39: until 1.1.7 only Super Sampling was lowered, so a failure
// at 1x changed nothing and came back at every start): Super Sampling by
// one while it is above 1x; then the anti-aliasing by one level; then Color
// Depth to Standard while the color targets are 16 bits a channel (twice
// the memory, and a format a Vulkan device need not offer); then Render
// Scale to half of the scale in force. With all four at their lowest nothing
// is lowered, and the message says so.
extern "C" void snap_render_target_failed(uint32_t width, uint32_t height, uint32_t samples, const char* what) {
    int wanted = 1;
    int msaa = 0;
    int colorDepth = 0;
    {
        std::lock_guard<std::mutex> lock(snap::settings_mutex());
        wanted = std::clamp(snap::settings().downsample, 1, 8);
        msaa = snap::settings().msaa;
        colorDepth = snap::settings().color_depth;
    }
    msaa = (msaa >= 8) ? 8 : (msaa >= 4) ? 4 : (msaa >= 2) ? 2 : 0;
    const bool color16 = s_color_16.load(std::memory_order_relaxed) || (colorDepth == 2);
    // The scale the targets are made at: the failed target's height over the
    // console's 240 lines, or the renderer's own figure if that is more (it
    // is 1 until the renderer has sized its first frame).
    int scale = int(height / 240u);
    if (RT64::Application* app = snap::s_live_app.load(std::memory_order_acquire)) {
        if (app->sharedQueueResources != nullptr) {
            const float sy = app->sharedQueueResources->resolutionScale.y * 1.0f;
            scale = std::max(scale, int(sy + 0.5f));
        }
    }
    uint64_t memory = s_device_memory.load(std::memory_order_relaxed);
    if (memory == 0) {
        memory = snap::d3d12_adapter_memory();
    }
    char msg[512];
    if (wanted > 1) {
        const int held = wanted - 1;
        snprintf(msg, sizeof(msg),
                 "The card could not make a %s render target of %ux%u with MSAA %ux: Super Sampling %dx is more than its memory carries. "
                 "It is set to %dx now. Start Snap64 Recomp again.",
                 what, width, height, std::max(1u, samples), wanted, held);
        printf("[SNAP-GPU] %s (memory %llu MB; the setting is marked in snap64.gpu_failed)\n", msg, (unsigned long long)(memory >> 20));
        fflush(stdout);
        gpu_failed_write(wanted, msaa, memory);
        {
            std::lock_guard<std::mutex> lock(snap::settings_mutex());
            snap::settings().downsample = held;
        }
    } else if (msaa >= 2) {
        const int held = msaa_below(msaa);
        char to[16];
        if (held >= 2) {
            snprintf(to, sizeof(to), "%dx", held);
        } else {
            snprintf(to, sizeof(to), "Off");
        }
        snprintf(msg, sizeof(msg),
                 "The card could not make a %s render target of %ux%u with Anti-Aliasing at %dx. "
                 "Anti-Aliasing is set to %s now. Start Snap64 Recomp again.",
                 what, width, height, msaa, to);
        printf("[SNAP-GPU] %s (memory %llu MB; the setting is marked in snap64.gpu_failed)\n", msg, (unsigned long long)(memory >> 20));
        fflush(stdout);
        gpu_failed_write(1, msaa, memory);
        {
            std::lock_guard<std::mutex> lock(snap::settings_mutex());
            snap::settings().msaa = held;
        }
    } else if (color16) {
        snprintf(msg, sizeof(msg),
                 "The card could not make a %s render target of %ux%u at 16 bits a channel. "
                 "Color Depth is set to Standard now. Start Snap64 Recomp again.",
                 what, width, height);
        printf("[SNAP-GPU] %s (memory %llu MB)\n", msg, (unsigned long long)(memory >> 20));
        fflush(stdout);
        {
            std::lock_guard<std::mutex> lock(snap::settings_mutex());
            snap::settings().color_depth = 1;
        }
    } else if (scale > 1) {
        const int held = std::clamp(scale / 2, 1, 8);
        snprintf(msg, sizeof(msg),
                 "The card could not make a %s render target of %ux%u. "
                 "Render Scale is set to %dx now. Start Snap64 Recomp again.",
                 what, width, height, held);
        printf("[SNAP-GPU] %s (memory %llu MB; the scale in force was %dx)\n", msg, (unsigned long long)(memory >> 20), scale);
        fflush(stdout);
        {
            std::lock_guard<std::mutex> lock(snap::settings_mutex());
            snap::settings().resolution_scale = held;
        }
    } else {
        snprintf(msg, sizeof(msg),
                 "The card could not make a %s render target of %ux%u. Super Sampling, Anti-Aliasing, Color Depth and "
                 "Render Scale are already at their lowest, so nothing was changed. snap64.log says more.",
                 what, width, height);
        printf("[SNAP-GPU] %s (memory %llu MB; no setting was left to lower)\n", msg, (unsigned long long)(memory >> 20));
        fflush(stdout);
    }
    snap::save_settings();
    snap::fatal_now(msg);
}

extern "C" int snap_render_queue_state(char* buf, size_t cap) {
    RT64::Application* app = snap::s_live_app.load(std::memory_order_acquire);
    if ((app == nullptr) || (app->workloadQueue == nullptr) || (app->presentQueue == nullptr)) {
        snprintf(buf, cap, "not up");
        return 0;
    }
    RT64::WorkloadQueue& wq = *app->workloadQueue;
    RT64::PresentQueue& pq = *app->presentQueue;
    char workloads[96] = "cursors held";
    if (wq.cursorMutex.try_lock()) {
        snprintf(workloads, sizeof(workloads), "written %d, taken %d", wq.writeCursor, wq.threadCursor);
        wq.cursorMutex.unlock();
    }
    char ids[96] = "ids held";
    if (wq.workloadIdMutex.try_lock()) {
        snprintf(ids, sizeof(ids), "id %llu, last presented %llu", (unsigned long long)wq.workloadId, (unsigned long long)wq.lastPresentId);
        wq.workloadIdMutex.unlock();
    }
    char presents[96] = "cursors held";
    if (pq.cursorMutex.try_lock()) {
        snprintf(presents, sizeof(presents), "written %d, taken %d", pq.writeCursor, pq.threadCursor);
        pq.cursorMutex.unlock();
    }
    char presentId[64] = "id held";
    if (pq.presentIdMutex.try_lock()) {
        snprintf(presentId, sizeof(presentId), "id %llu", (unsigned long long)pq.presentId);
        pq.presentIdMutex.unlock();
    }
    snprintf(buf, cap, "workloads %s (%s); presents %s (%s)", workloads, ids, presents, presentId);
    return 1;
}

} // namespace snap



