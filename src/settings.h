/**
 * @file settings.h
 * @brief Persistent user settings for Snap64 Recomp.
 *
 * Loaded from snapsettings.json next to the executable (paths.h; the same
 * place saves/ goes, whatever the working directory); applied through
 * ultramodern's GraphicsConfig (which reaches RT64 via update_config) and
 * through direct game-memory pokes for game-side options (HQ audio).
 */
#ifndef SNAP_SETTINGS_H
#define SNAP_SETTINGS_H

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace snap {

struct Settings {
    bool  fullscreen        = false;
    // The window was maximized when the port last saw it, and opens
    // maximized again: the windowed way to fill the screen, remembered as
    // fullscreen is. The window events in src/main.cpp keep it; a
    // fullscreen window's own size changes are not the player's and leave
    // it alone. SNAP_WINDOW=WxH in the environment wins over it.
    bool  window_maximized  = false;
    bool  widescreen        = false;  // RT64 Expand: a true wider FOV, the window's own shape, not a stretch
    int   msaa              = 0;      // 0, 2, 4, 8
    // 0 = Original (native rate), 1 = Display refresh, 2 = Manual.
    //
    // Defaults to Original, and should stay there for normal play.
    //
    // Original is the console's rate, which is reason enough under the
    // covenant. This game also reads back its own rendered framebuffer:
    // photo scoring re-renders and counts pixels, and the focus indicator
    // copies tiles of the color buffer after each Pokemon draws. Measured
    // Sep 2026 with Display interpolation on: five photos scored and the
    // game's own pixel counts were reproduced exactly, because the readback
    // runs on the frames the game draws, not on the synthetic presents
    // between them. The focus indicator under interpolation has not been
    // re-measured since the port's focus-dot work; treat it as unverified.
    int   fps_mode          = 0;
    int   fps_manual_target = 120;
    // Which of RT64's backends draws: 0 Direct3D 12, the default on
    // Windows; 1 Vulkan, the Linux build's only backend, run on Windows
    // too through the replays on an AMD card (Sep 2026), and kept as the
    // escape hatch for a machine whose D3D12 path
    // fails. Read once at start-up (rt64_render_context.cpp), so a change
    // takes effect at the next launch; no row on the Graphics page.
    int   graphics_api      = 0;
    // The game's auSoundQuality flag IS its Stereo/Mono option: zero makes
    // the audio thread average every L/R pair of the finished mix. The
    // port's SOUND page owns it now (the old name for this was hq_sound).
    bool  stereo            = true;

    // The SOUND page. Volumes are percentages in steps of ten. Master is a
    // host-side multiply on the final stream; music, effects and shutter
    // scale inside the game through patched setters that read the sound
    // mailbox bank. Background mute silences the stream while another
    // window holds focus, by zero-filling -- never by pausing the device,
    // because the game paces itself against the queue's backlog.
    int   master_volume     = 100;
    int   music_volume      = 100;
    int   sfx_volume        = 100;
    int   shutter_volume    = 100;
    bool  mute_unfocused    = false;

    bool  three_point_filtering = true;
    // Session-only diagnostic, never a saved setting. RT64 writes each
    // rendered frame back into RDRAM, and this game needs that: photo
    // scoring reads the framebuffer it just drew, and the camera's focus
    // indicator is drawn into that same framebuffer (src/focus_dot.cpp can
    // only see the dot because the rendered frame was copied back first).
    // With this off the readback never runs, every photo scores zero and
    // the indicator vanishes, and the game says nothing about either. So:
    // it is never written to snapsettings.json and never read from it (a
    // key left in an old file is ignored, and the next write drops it);
    // every boot starts with it on; and F6, which flips it to test whether
    // the readback is behind an artifact, only works when
    // snapdiag::statsEnabled() is true (SNAP_STATS=1) -- without that it
    // prints one line saying it is a diagnostic key and does nothing. While
    // it is off the window title carries " - render-to-RAM OFF (F6)".
    bool  render_to_ram     = true;
    // Overscan crop, in framebuffer pixels per side. The game never draws its
    // full 320x240 buffer: gameplay leaves dead margins (measured left 14,
    // right 16, top 12, bottom 8) and the intro's cinematics up to 30 on the
    // left, black in scenes and stale bytes in menus. Its single VI mode
    // never compensates, because every CRT it was authored for cropped the
    // picture's edges.
    //
    // Off by default: the port shows every pixel the game draws, margins
    // included, and hiding rows is an opt-in. The GRAPHICS page's Overscan
    // Crop row (mailbox byte 0x80C00014) and F2 both flip it live;
    // rt64_render_context.cpp reads the flag on every display list. The
    // per-side values are what the crop hides when it is on: the gameplay
    // margins completely, matching the classic 288x216 safe area, while the
    // intro's cinematic frame keeps a slim authored border, as it did on
    // original hardware. They stay in the file so a custom measurement
    // survives turning the crop off and on.
    bool  crop_enabled      = false;
    int   crop_left         = 16;
    int   crop_right        = 16;
    int   crop_top          = 12;
    int   crop_bottom       = 12;
    // The Beach and River intros' hand-off to first person, as the ROM
    // scripts it, eases the camera into the eye position one retrace before
    // it deletes the player model. The ease steps every retrace and the game
    // draws every other one, so the console drew one frame from inside the
    // back of Todd's head (measured: 150 drawn frames off, 149 on). Off, the
    // port draws it too, as shipped. On, the game-side patches
    // (patches/src/beach_intro_patch.c and river_intro_patch.c) end the ease
    // two poses early and land the eye pose in the hand-off's own tick. Off
    // by default: that frame is the game's own. Each patch reads this once,
    // as its intro starts, from
    // mailbox byte 0x80C00015 -- seeded from here and edited by the GRAPHICS
    // page's Cutscene Fix row.
    // The same row covers the title screen's two movers, Pikachu and the
    // ZERO-ONE with Todd: the ROM hides each sprite at once when its x
    // reaches -32, with up to 20 columns of it still on screen. On,
    // patches/src/title_exit_patch.c runs each on until the sprite is wholly
    // past the left edge (-45 for Pikachu, -60 for the ZERO-ONE); it reads
    // the same byte once as each mover starts.
    // And the opening movie's river: the water's texture scripts scroll for
    // their first cycle of 100 frames only, so the ROM's water stands still
    // from 3.3 seconds in. On, patches/src/movie_water_patch.c starts each
    // script again at the end of its cycle, as the River course plays the
    // same water; it reads the byte once as the movie starts.
    bool  intro_fix         = false;
    // The game shows every photo -- the review window after a shot, Oak's
    // check, the album -- by rendering it into a 320x210 buffer in RAM at
    // twice the sprite's size, halving it on the CPU (each sprite pixel the
    // average of a 2x2 block) into the sprite's own bitmap, and drawing that
    // bitmap. Off, the port draws that bitmap as the console did: the halved
    // pixels, scaled. On, the renderer recognizes the bitmap as the halving
    // of a render it made and serves the sprite from a 2x2-averaged copy of
    // its own full-resolution render instead (lib/rt64/src/hle/
    // rt64_snap_photo_detail.h), so the picture Oak holds up is as sharp as
    // the ride was. Nothing else drawn as a sprite changes. Off by default:
    // the console's look.
    // Mailbox byte 0x80C00016, seeded from here and edited by the GRAPHICS
    // page's Photo Detail row; rt64_render_context.cpp copies it into
    // RT64's userConfig (snapPhotoDetail) on every config push.
    bool  photo_detail      = false;
    // Jynx's face and hands are black on the cartridge -- not a texture but
    // the primitive color of untextured triangles. Every release Nintendo
    // has sold since the 2007 Virtual Console shows them purple. Off, the
    // port draws the cartridge. On, the renderer swaps that primitive color
    // for a purple matched to a capture of the Virtual Console on each draw; the
    // shading is the game's own lighting and no pixels of anyone's are
    // shipped. Off by default: the console's look.
    // Mailbox byte 0x80C00017, seeded from here and edited by the GRAPHICS
    // page's Jynx Recolor row (the J is one of the port's own glyphs, drawn
    // in the menu face's style); rt64_render_context.cpp copies it into RT64's userConfig
    // (snapJynxVC) on every config push, so a page edit applies at the next
    // display list.
    bool  jynx_vc           = false;
    // In a wide picture the film counter sits against the real right edge
    // and the R and Z icons slide out to it (src/rect_tags.cpp, 1.1.2); the
    // cartridge keeps both at the 4:3 picture's edge, which in a wide
    // picture is in mid-air. Off leaves them where the cartridge has them,
    // and off is the default, as every enhancement is.
    // Mailbox byte 0x80C0004D, the GRAPHICS page's Wide HUD row (field 16,
    // past the full bank at +0x08).
    bool  wide_hud          = false;
    // Every Pokemon in a course has two models of each part, a near one and
    // a far one with fewer triangles and textures, and the cartridge's
    // display lists pick between them by depth (two G_BRANCH_Z in a row on
    // one vertex, near first). At the console's 320x240 the far model covers
    // few pixels; at a high resolution the step from far to near shows. On,
    // the renderer draws the near model wherever the far one would be
    // (lib/rt64 RSP::branchZ, userConfig.snapNearDetail). The far limit still
    // decides whether a part is drawn, so a Pokemon appears and vanishes at
    // the cartridge's distance. Off by default: the cartridge's models.
    // Mailbox byte 0x80C0004F, the GRAPHICS page's Pokemon Detail row (field 17);
    // rt64_render_context.cpp copies it into RT64's userConfig on every
    // config push, so a page edit applies at the next display list.
    bool  pokemon_detail    = false;
    // The ride's HUD, the GRAPHICS page's HUD row (field 18, mailbox byte
    // 0x80C00041): 0 Original, every piece as the cartridge draws it; 1 Film
    // Only, the film counter stays and every button and item icon goes; 2
    // Off, the counter goes as well. In a course, with the camera down and
    // raised alike (src/rect_tags.cpp). The viewfinder's frame, its reticle,
    // a Pokemon's name, messages, the pause and every menu always stay, and
    // the items work as ever: only their pictures are left out.
    int   hud               = 0;
    // The Pokemon Snap Station on controller port 4 (snap_station.h): the
    // Blockbuster kiosk's sticker printer, which the retail cartridge knows
    // how to drive. On, the Gallery shows its Print button, and printing
    // runs the game's own photo display after a reset (a relaunch of this
    // program) and writes the sheet as PNG files under stickers/. Off by
    // default: the console had no station. On, port 4 carries it from the
    // moment the title menu is up, every start (snap_station.h,
    // station_title_reached: the game tests port 4 for the printer once at
    // boot and must not find it then); the title screen's Snap Station item
    // attaches it for one run without this.
    bool  snap_station      = false;
    // Which save file the game plays: 1 is saves/pokemonsnap.bin, the one
    // the port always had; 2, 3 and 4 are saves/pokemonsnap-2.bin and on,
    // each starting empty, so a family can share the program. Read at the
    // next start only: the game reads its save as it boots, and the file is
    // swapped through the runtime just before that (src/save_file.cpp).
    // The GAME page's Save File row sets it.
    int   save_file         = 1;
    // The cartridge saves only when asked: the lab's Save, the save before
    // the credits and the Gallery's print tray. On, each time the lab opens
    // with a save record that differs from the last save, the port runs the
    // game's own save routine there, silently (src/autosave.cpp). Off by
    // default: nothing the game can see changes. The GAME page's Autosave
    // row (mailbox byte +0x606) and the file both set it.
    bool  autosave          = false;
    // The mouse (src/input.cpp). While a course runs and the window has
    // focus the cursor is captured and its motion turns the view, added to
    // the game's own yaw and pitch in memory; the mouse's buttons and wheel
    // follow the binding table in the settings file ("keys") whenever the
    // window has focus. Off, the mouse is never captured and its motion is
    // never read. The table itself lives in input.cpp, not here: it is
    // strings, and this struct's lock-free readers need word-sized fields
    // (below).
    bool  mouse_aim         = true;   // load_settings turns it off on a Steam Deck
    // The pointer on the menus is the port's own, an arrow carrying a camera
    // lens whose shutter closes on a click (src/pointer.cpp); false keeps
    // the system's.
    bool  custom_pointer    = true;
    // When the pointer shows on a screen that takes the mouse: false (Auto)
    // hides it after a pad or key press or an idle spell, true (Always)
    // keeps it up there whatever was pressed last (input.cpp). Rides and
    // cutscenes hide it either way. The Controls page's Pointer Shows row
    // (mailbox byte +0x688) and the file both set it.
    bool  pointer_always    = false;
    // False makes the port ignore every controller: none is opened, the
    // keyboard and mouse carry on. For a pad whose driver misbehaves (issue
    // #7) without unplugging it. There is no rumble setting: the cartridge
    // never runs the Rumble Pak's motor in play (its only motor calls are in
    // the reset handler), so there is nothing to set.
    bool  pad_enabled       = true;
    // How the pad's shoulders and triggers are read: 0 Auto, decided by the
    // pad's ids and then its name, 1 Standard, the Xbox-style layout the
    // defaults describe, 2 N64, a pad shaped like the N64's (the Switch
    // Online N64 controller), whose L and R arrive as SDL's shoulders and
    // whose Z arrives as the left trigger. The Controls page's Pad Preset
    // row (mailbox byte 0x80C0006F) and the file both set it; the pad
    // thread applies a change at once (input.cpp, decide_pad_layout). It
    // is the preset of every pad pad_presets has no entry for, and the row
    // sets it while no pad is attached.
    int   pad_layout        = 0;
    // Each pad's own Pad Preset, by its ids ("057E:2019"; "057E:2019 Steam"
    // for Steam's virtual pad standing for it, whose buttons Steam has laid
    // out already): 0 Auto, 1 Standard, 2 N64. The row sets the entry of
    // the pad in use, so a preset given to one pad leaves the others as
    // they were. Not word-sized: read under settings_mutex() (input.cpp,
    // pad_presets_refresh; menu_assets.cpp).
    std::map<std::string, int> pad_presets;
    // The pad's two sticks as the game reads them. False: the left stick is
    // the Control Stick and the right one works the C buttons, the mapping
    // every pad has had here. True swaps the two, for a player who aims
    // with the right thumb. The Controls page's Pad Sticks row (mailbox
    // byte 0x80C0006A) and the file both set it; input_get reads it on
    // every pad reading, and the Button Setup page names the sticks by it.
    bool  pad_sticks_swapped = false;
    // The pad's stick dead zone, in percent of full travel (0 to 40, 15 as
    // shipped): a stick at rest on a worn pad drifts a little, and this
    // game turns any deflection into a rate, so the rest must read as
    // nothing. Radial, and rescaled past it so the first movement is the
    // smallest (input_get). The Controls page's Dead Zone row (mailbox
    // byte 0x80C0006B, in steps of five) and the file both set it.
    int   pad_deadzone      = 15;
    // Fast forward: how much faster the game runs while the fast-forward key
    // is held (the keys table's fast_forward entry; Tab or the pad's right
    // shoulder as shipped), as a multiple of the console's speed: 1 is Off
    // (the key does nothing), 2, 3 or 4. Every clock the game reads runs
    // that many times faster (src/fast_forward.cpp), so the game itself is
    // unchanged; the screen shows its latest frame at the display's rate and
    // the sound plays quicker and higher, as a tape does. The Controls page's
    // Fast Forward row (mailbox byte 0x80C0006C: 0 Off, then 2x, 3x, 4x as
    // 1..3) and the file both set it. Off as shipped (it was 3x until Nov 29
    // 2026: a right shoulder held by accident ran the game three times as
    // fast), so a player turns it on by choosing a speed.
    int   fast_forward_speed = 1;
    // Set once a file has had the one change of the old default: a stored
    // fast_forward_speed of 3, which the file cannot tell from 3x chosen on
    // purpose, became Off. With the mark, every stored speed is kept as it
    // is; every file is written with it, so the change happens once.
    bool  fast_forward_reset = true;
    // Slow motion: how much slower the game runs while the slow-motion key
    // is held (the keys table's slow_motion entry; Space or the left stick
    // pressed in as shipped): 1 is Off, 2 half speed, 4 a quarter. The same
    // clocks run that much slower (src/fast_forward.cpp); the renderer keeps
    // interpolating, each game frame stretched over the longer time it
    // stands for, and the sound plays slower and lower. Off as shipped: a
    // shot lined up at half speed is an easier shot than the cartridge
    // offered. The Controls page's Slow Motion row (mailbox byte 0x80C0006D:
    // 0 Off, 1 half, 2 quarter) and the file both set it.
    int   slow_motion_speed = 1;
    // Multiplies the angle per pixel: 1 is a full turn in about 2500
    // pixels, 2 twice as quick, 0.5 half. Bounded to 0.1 .. 10 where read.
    float mouse_sensitivity = 1.0f;
    // Mouse forward tilts the view down instead of up.
    bool  mouse_invert_y    = false;
    // The mouse's speed while zoomed in, as a share of mouse_sensitivity:
    // the view is narrower, so the same motion should turn less. 0.25 to 1.
    float mouse_zoom_speed  = 0.5f;
    // The controller's gyroscope (src/input.cpp), on pads that have one
    // (DualSense, DualShock 4, Switch Pro and Joy-Cons; the Steam Deck's
    // own outside Steam's controller layer): its turning is added to the
    // view like the mouse's, at natural scale, a ten-degree turn of the pad
    // turning the view ten degrees at 1. 0 off, 1 always in a course, 2
    // only while zoomed in. The tilt sense follows mouse_invert_y.
    int   gyro_aim          = 0;
    // Multiplies the natural scale. Bounded to 0.25 .. 4 where read.
    float gyro_sensitivity  = 1.0f;
    // Android's touch controls (src/touch_controls.cpp), on the CONTROLS
    // page there: 0 automatic (shown until a pad or a keyboard is used, and
    // again at the next touch), 1 always shown, 2 never. Their size and how
    // opaque they are, in percent (50 .. 150 and 20 .. 100 where read; the
    // page steps by ten). Left-Handed swaps the two columns; Idle Fade dims
    // them after a few seconds without a press. touch_layout is where Move
    // Buttons put each one: "<button>:<dx>,<dy>" entries joined by ';', the
    // offsets from its own place in thousandths of the screen's height
    // (Snap64TouchOverlay.java), empty when none was moved.
    int   touch_controls    = 0;
    int   touch_size        = 100;
    int   touch_opacity     = 60;
    bool  touch_mirror      = false;
    bool  touch_fade        = false;
    std::string touch_layout;
    // Interpolate the view and projection as well as object transforms.
    //
    // On, and it has to be: this game's camera lives in the projection stack,
    // not the modelview. renPrepareCameraMatrix loads the perspective matrix
    // with G_MTX_PROJECTION and then multiplies the lookat into the same
    // stack, and every camera the game creates is a non-MVIEW kind that takes
    // that path -- MTX_TYPE_LOOKAT_REFLECT_ROLL for the camera you look
    // through on a course. RT64 sees an affine matrix multiplied into the
    // projection and routes it to the view, which is correct, so the view
    // matrix is the camera and nothing else carries its motion. Turning this
    // off pins the camera: an object that does not move on its own has an
    // identical transform in both frames, so interpolating it is a no-op and
    // the world can only change at the native rate, while a Pokemon still
    // looks smooth because its own animation is in the modelview. That is
    // exactly the 280Hz-Pokemon-in-a-30Hz-world split, and it is why this is
    // no longer off.
    //
    // It was off because turning it off stopped an artifact. It did, but by
    // removing the motion that exposed one: a screen-space rejection gate in
    // matchScene was refusing to pair any transform that moved more than half
    // of NDC between frames, which during a pan is every untagged transform
    // there is. Those parts froze while their tagged siblings interpolated,
    // which is a model coming apart. The gate is gone and both of the game's
    // matrix emitters are tagged now, so there is nothing left for it to
    // hide. F4 toggles it for comparison.
    bool  interpolate_camera = true;
    int   downsample        = 1;

    // Render resolution, in multiples of the game's 320x240. Zero follows the
    // window (RT64's integer window scale, the old behavior). A fixed value
    // decouples rendering cost from window size: measured on this machine the
    // beach replay holds 280 fps at 4x (1280x960) and collapses at the ~6x a
    // 1440p window asks for, so a large window with a capped scale is the
    // difference between smooth and unplayable. The presentation path already
    // scales any render size to the window.
    int   resolution_scale  = 0;      // 0 = follow window, 1..8 = ceiling on the window scale

    // How the finished frame is put on screen: 0 nearest (raw pixels),
    // 1 linear, 2 the anti-aliased pixel scaling RT64 defaults to.
    int   present_filter    = 2;
    // What resolution 2D rectangles render at: 0 original chunky pixels,
    // 1 only content that scales anyway, 2 everything sharp.
    int   upscale_2d        = 1;
    // The console's own post-blend dither noise. A look choice.
    bool  dither_noise      = true;

    // Internal render precision: 0 lets RT64 pick per GPU (its Automatic),
    // 1 forces the console-accurate 8-bit path, 2 forces the high-precision
    // framebuffer that removes banding in gradients. Boot-time only: the
    // shader library and every render target are built around it, and RT64
    // has no rebuild path short of setup itself.
    int   color_depth       = 0;
    // Three swap-chain images instead of two: steadier frame delivery for a
    // little latency. Also boot-time: the swap chain is created once.
    bool  triple_buffering  = false;

    // Diagnostic, not shipped as a feature. RT64 draws every call through a
    // fallback ubershader until the call's specialized pipeline finishes
    // compiling, and Snorlax's sleep symbols are visible during exactly that
    // window and never after -- the two paths disagree about one material.
    // Forcing the fallback for every draw splits the renderer in half live:
    // if the symbols show while this is on and vanish when it is off, the
    // specialized pipeline is convicted. F3 toggles it.
    bool  ubershaders_only  = false;
};

// The Controls page's Mouse Speed steps, as percentages of the shipped
// speed: every five from 5 to 200, then 250, 300 and 400 (steps of 25 from
// 25 until 1.1.7; 25 was still too fast for a high-resolution mouse). The [
// and ] hotkeys, the page's row and its Gyro Speed row step through the same
// list (menu_assets.cpp seeds and applies it, settings.cpp steps it;
// graphics_menu_patch.c shows it, snap_ctl_speed_str).
constexpr int kMouseSpeedStepCount = 43;
constexpr int kMouseSpeedSteps[kMouseSpeedStepCount] = {
      5,  10,  15,  20,  25,  30,  35,  40,  45,  50,  55,  60,  65,  70,  75,  80,  85,  90,  95, 100,
    105, 110, 115, 120, 125, 130, 135, 140, 145, 150, 155, 160, 165, 170, 175, 180, 185, 190, 195, 200,
    250, 300, 400,
};
// The step of 100, the shipped speed.
constexpr int kMouseSpeedStepDefault = 19;
static_assert(kMouseSpeedSteps[kMouseSpeedStepDefault] == 100, "the default step is the shipped speed");

// Threading. Three threads touch the struct. The main thread -- recomp::start's
// loop, which pumps SDL events through update_gfx in src/main.cpp -- runs
// the hotkeys, the window events (the maximized memory), load_settings at boot and every
// disk write. The game thread runs poll_menu_mailbox once per tick. RT64's
// graphics thread reads fields on every display list
// (src/rt64_render_context.cpp).
//
// Every mutation holds settings_mutex(): handle_settings_hotkey,
// poll_menu_mailbox, load_settings and the window events take it, and
// save_settings copies the struct under it, then serializes and writes the
// copy with the lock released. Readers go through settings() without the
// lock. In the language's terms that is a data race; it is tolerated on
// purpose because every field is a bool, an int or a float, which x86-64
// and ARM64 store whole with one instruction, so a reader sees each field either
// before or after its write and never torn. What a reader can see is a mix
// of old and new fields for one frame -- a GraphicsConfig built from this
// edit's msaa and the last edit's widescreen -- and the next read corrects
// it. A std::string, or any field wider than a machine word, would break
// that promise: such a field needs the lock on the read side too.
Settings& settings();
std::mutex& settings_mutex();

// Reads snapsettings.json, or snapsettings.json.bak when the primary cannot
// be opened or the parser rejects it. The session-only fields (fullscreen,
// render_to_ram) are forced to their boot values afterward, whatever either
// file says.
void load_settings();

// Writes the file now, through recomp::write_file_with_backup: a temporary
// file, forced to disk, then two atomic renames, so a crash at any point
// leaves either the old file or the new one complete. The previous file
// survives as snapsettings.json.bak beside it -- a side effect of that
// mechanism, and what load_settings falls back to. Returns false after
// printing "[SNAP-CFG] failed to save ..." when any step fails, and prints
// "[SNAP-CFG] saved ..." only on success. Main thread only.
bool save_settings();

// The disk write is debounced off the game tick. A page edit on the game
// thread (poll_menu_mailbox) or a hotkey marks the settings dirty; the main
// loop calls settings_flush_if_due once per iteration, and it writes when
// the settings are dirty and at least 750 ms have passed since the last
// mark, so a slider dragged through ten notches costs one write, not ten.
// F5 and the exit write without waiting (the exit only when dirty). A write
// that failed is not retried until the next mark, F5 or the exit.
void settings_mark_dirty();
// The same, with the debounce already spent, so the main loop writes on its
// next pass: for a change the next process must find on disk (the Game
// page's Restart Game row, after Save File).
void settings_flush_soon();
bool settings_dirty();
bool settings_flush_if_due(std::chrono::steady_clock::time_point now);

// Pushes the current settings into ultramodern's GraphicsConfig, and tells
// the in-game pages' mailbox what the settings now are (menu_mailbox_sync).
void apply_graphics_settings();

// Writes the current settings into the pages' mailbox bytes (menu_assets.cpp):
// the pages read those bytes as the truth and write every one back on an
// edit, so a change made anywhere else must reach them first.
void menu_mailbox_sync();

// Pokes game-side options into N64 memory. Safe to call repeatedly.
void apply_game_settings(uint8_t* rdram);

// Hotkey handler; returns true if the key was consumed.
bool handle_settings_hotkey(int scancode);

// Whether the settings file said fullscreen when it was read. The window is
// never created fullscreen (load_settings says why); main.cpp restores
// this through the live path a moment after the window opens.
bool settings_boot_fullscreen();
// The restore has set the live field: the file follows the live field from here.
void settings_boot_fullscreen_applied();

// The in-game GRAPHICS page (patches/src/graphics_menu_patch.c). All three
// live in src/menu_assets.cpp. stage_menu_assets seeds the settings mailbox
// (every overlay load); stage_menu_strings harvests the menu font from the
// main menu's VPK0 segment and stages the pages' strips (the dmaReadVPK0
// wrapper, once that segment is resident); poll_menu_mailbox applies what
// the pages published (every game tick).
void stage_menu_assets(uint8_t* rdram);
void stage_menu_strings(uint8_t* rdram);
void poll_menu_mailbox(uint8_t* rdram);
// The pages from anywhere: a press of the menu key (input_request_menu)
// taken on the game thread; in a course it becomes the pause code's word,
// elsewhere an object with one process on it, created through the game's
// own omAddGObj and omCreateProcess with the frame's context. `ctx` is the
// recomp_context of the update the call is made from.
void menu_anywhere_tick(uint8_t* rdram, void* ctx);
// A mod's line over a course for five seconds (snap64_notice, mod_api.cpp):
// composed in the help face over a dark panel, shown by the HUD's update.
void menu_notice_set(const std::string& line);
// The Mouse Speed row's readout, "Mouse Speed < 85 >", in the notice's place
// for a second (the [ and ] keys in a course); from any thread.
void menu_speed_readout(int pct);
// The pages' arena cursor back to its start: every scene load, before the
// scene rebuilds the pools the arena's objects sat in (overlay_hook.cpp).
void menu_arena_reset(uint8_t* rdram);
// True while a port page, or the game's Option screen, is up: the menu key
// is Start then, which closes the pages.
bool menu_pages_open();
// Installing mods (mod_installer.cpp). A file dropped on the window -- a mod
// (.nrm), a texture pack (.rtz), or a zip holding them, as Thunderstore
// packages them -- is checked and installed for the next start;
// mods_drop_summary then gives the box's text once, after the last file of
// a drop. mods_install_at_start swaps in what a drop staged and unpacks any
// zip left in mods/, before the runtime scans the folder.
void mods_drop_file(const char* path);
bool mods_drop_summary(std::string& text, bool& anyInstalled);
// The Mods page's Install row: the page asks (menu_assets.cpp, on the game's
// thread) and the window's thread answers (main.cpp), showing the file
// picker and installing what is chosen as a drop is installed. True when
// files were chosen; mods_drop_summary then has the box's text.
void mods_request_pick();
bool mods_pick_and_install();
bool mods_installed_during_play();
void mods_install_at_start();
// Declares to the runtime the game functions the port wraps or rewrites, so
// a mod's hook on one runs from the port's copy and keeps its work
// (host_hooks.cpp). Before the mods load.
void register_host_hooked_functions();
// For the Mods page: the mods installed during play, which load at the next
// start (its New rows, and the line on a mod whose update waits), and the
// mod files found at start that this release will not load (its Error rows,
// or the line on a mod the runtime lists but will refuse). The generation
// turns whenever the first list grows, so an open page can refresh.
struct InstalledMod {
    std::string id;
    std::string name;       // display name, or the id
    std::string version;    // "1.0.1"
    std::string desc;       // short description
    std::string fullDesc;   // the whole description, for the details page
    std::vector<std::string> authors;
    std::vector<char> thumb;   // thumb.dds or else thumb.png, as the runtime reads it
    int optCount = 0;          // the options its manifest's config_schema declares
};
struct BrokenMod {
    std::string file;       // the file's name in mods/
    std::string id;         // empty when its manifest could not be read
    std::string reason;     // "a mod for another game (mm)"
};
std::vector<InstalledMod> mods_installed_this_session();
std::vector<BrokenMod> mods_broken_at_start();
uint32_t mods_install_generation();
// Before the runtime reads mods.json: when the last session did not end
// normally and mods are on, asks whether to start with them off (a mod that
// stops the game at start could otherwise never be turned off from inside
// it), then marks this session as running. session_mark_clean clears the
// mark at a normal end and before a relaunch.
void mods_safe_start();
void session_mark_clean();
// Whether the last session's mark was found at this start: it was stopped
// from outside or crashed.
bool session_was_unclean();
// The start mark: snap64.starting in the data folder, from the start until
// the renderer has taken its first display lists (graphics_start_reached)
// or the session ends by itself (session_mark_clean). It counts the starts
// in a row that did neither: a crash, or a kill, before the first picture.
// After two of those, with Super Sampling, Anti-Aliasing, Color Depth or
// Buffering raised, graphics_safe_start asks whether to start with them at
// their defaults: a setting that takes the driver down at the start could
// otherwise never be lowered from inside the game (the render-target catch
// sees only a target that came back empty; issue #39's round). Called
// before the renderer exists. A replay or a scripted drop is a test run and
// neither counts nor is asked, unless SNAP_SAFE_GFX_ANSWER=defaults or keep
// answers the question (which a run can then exercise).
void graphics_safe_start();
void graphics_start_reached();
// Says why in the log and in a box, marks the session as ended on
// purpose, and ends the process from any thread (main.cpp): for a fault
// the run cannot go on from, said properly rather than crashed on.
void fatal_now(const char* msg);

// The window's icon from Snap64Recomp-window.png beside the executable
// (Linux; on Windows the executable's own resource serves). False without
// the file. write_desktop_entry writes the launcher beside the executable
// once, with absolute paths (Linux).
bool set_window_icon(void* sdlWindow);
// The port's own mouse pointer as the system's cursor (src/pointer.cpp),
// unless custom_pointer is off, menu_text/pointer.png is absent or the
// cursor cannot be made. Its shutter: a click closes and reopens it
// (pointer_click, from the mouse's button event), its appearance opens it
// (pointer_visible, told once a pump whether the pointer is on screen),
// and pointer_update moves it along, once a pump on the pumping thread.
void install_pointer(void* sdlWindow);
void pointer_click();
void pointer_visible(bool visible);
void pointer_update();
// The Controls page's Pointer row: the port's own (true) or the system's;
// from any thread, applied on the next pump.
void pointer_enable(bool on);
// How long until fullscreen hides the pointer, in ms (0 or
// less once hidden), or INT32_MAX when it will not: the flash plays in the
// last four tenths of a second. Once a pump, before pointer_update.
void pointer_hiding_in(int32_t msLeft);
void write_desktop_entry();
// Direct3D 12 only (src/gpu_check.cpp): names every adapter in the log with
// its driver and its highest Shader Model, and says whether the one the
// renderer will take can build the renderer's shaders, which are compiled
// for Shader Model 6.3. False with the reason for the player in `why`; that
// text then stands in for the runtime's own line in the error box
// (renderer_failure_detail, main.cpp). Always true off Windows.
bool d3d12_adapter_check(std::string& why);
// Android only (src/gpu_check.cpp): names every Vulkan device in the log
// with its Vulkan version and driver, and says whether the one the renderer
// will take offers Vulkan 1.2 and a swap chain. False with the reason for
// the player in `why`, as above (SNAP_VK_TEST=1.1 fakes the answer).
// Always true elsewhere.
bool vulkan_device_check(std::string& why);
// The dedicated video memory of the adapter that check chose, in bytes; 0
// where it is not known (not Windows, or no adapter).
uint64_t d3d12_adapter_memory();
// The super sampling the card's memory can carry at the surface in force
// with this sample count: the wanted multiplier, or a lower one, said in
// the log when lowered (rt64_render_context.cpp; issue #28).
int fit_super_sampling(int wanted, int msaa);
// The anti-aliasing the card can make its render targets with: the wanted
// sample count (8, 4, 2, or 0 for off), or the highest lower one the device
// offers, and below one the mark says failed on this card with Super
// Sampling at 1x; said in the log when lowered (rt64_render_context.cpp;
// issue #39).
int fit_msaa(int wanted);
const std::string& renderer_failure_detail();

// The horizontal widening the renderer is applying to the game's
// projection under Widescreen, in Q8 (256 = none): max(window w/h, 4/3)
// over 4/3, the rule RT64's Expand mode uses, while a course's code is
// resident, and 256 on every other screen, which the renderer keeps at
// 4:3. The renderer thread sets it per display list
// (rt64_render_context.cpp); the game thread writes it to the mailbox word
// at +0x44 every tick (poll_menu_mailbox), where the widescreen culling
// patch (patches/src/widescreen_cull_patch.c) reads it.
void set_view_wide_q8(uint32_t q8);
uint32_t view_wide_q8();

} // namespace snap

#endif

