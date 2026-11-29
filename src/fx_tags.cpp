/**
 * @file fx_tags.cpp
 * @brief Names each particle the effect system draws, so 2D effects interpolate.
 *
 * Koffing's smoke, the gust that sweeps Meowth, Jigglypuff's notes, Doduo's
 * sand, the leaves out of the tall grass -- all of it is one system, fx_draw,
 * and none of it carried a name. Measured on a real ride it produces up to nine
 * hundred and fifty rectangles in a reporting interval, and during those moments
 * over three thousand unnamed rectangles MOVED per interval, against a menu
 * screen where 98.5% of unnamed content stands perfectly still. That difference
 * is the whole complaint: unnamed content that moves is content stepping at the
 * rate the game draws at while the world around it runs at the display's.
 *
 * Why this cannot be done from outside the function. fx_draw builds its
 * rectangles inline, inside three nested loops, and calls nothing between the
 * loop head and the end -- there is no per-effect function for a wrapper to sit
 * on. And tagging the whole pass with one name is worse than useless: the
 * effect system is a single camera object, so every particle in the game would
 * share one id whose rectangle count changes every frame as particles are born
 * and die, and the renderer refuses a pair whenever an element's count moves.
 * It would report every rectangle named and pair none of them.
 *
 * So the tag is emitted from INSIDE the loop, at a guest address every drawn
 * particle passes through exactly once. tools/hook_funcs.py grew the ability
 * to insert a call at a named guest address for this.
 *
 * The insertion point is 0x800A5158 -- where fx_draw's three palette paths
 * converge and the texture-load decision is made -- and the reason it is THERE
 * and not later was found the hard way. The first insertion point, 0x800A5970
 * (the cursor fetch just ahead of each particle's SetPrimColor), is skipped by
 * the branch at 0x800A5158 whenever the particle's sprite frame equals the one
 * drawn just before it: beql jumps past it with the cursor fetch in its own
 * delay slot. Tumbling leaves share a handful of animation frames, so during a
 * gust half the particles on screen drew UNNAMED on any given frame, the set
 * changing as they tumbled. Each miss broke that particle's pairing for two
 * ticks -- unnamed, then named again with no history -- so at 280Hz some
 * leaves glided while others stood frozen for a tick and jumped. That mix is
 * the ghosting that survived every identity fix, and it was this.
 *
 * At 0x800A5158 the particle is still in $s7 and the pass index at sp+0x1F8;
 * both downstream cursor fetches read gMainGfxPos from memory AFTER the tag
 * advanced it, and the load/DP commands that may sit between the tag and the
 * rectangle leave the pending name untouched -- only a rectangle consumes it.
 *
 * Each particle emits exactly one rectangle, so the group is always a group of
 * one and the count can never change between frames. That is the one thing the
 * pairing rule cannot forgive, and this shape sidesteps it entirely.
 */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "recomp.h"
#include "hle/rt64_snap_diag.h"
#include "settings.h"

extern "C" {
#include "funcs.h"
}

// The presented-frame capture window (lib/rt64 present queue). The effects the
// smear investigation chases spawn on the game's own dice -- two replays of the
// same recording put leaves in different places -- so a capture armed at a fixed
// moment photographs whatever happens to be there, which twice now has been
// nothing. Armed HERE, on the particles themselves, every gust in the ride is
// photographed no matter where the dice put it.
extern "C" std::atomic<int32_t> snap_frame_dump_pending;

namespace snap {
namespace {

constexpr uint32_t GMainGfxPos = 0x8004A890;

// Same packet the sprite tagger writes; see src/rect_tags.cpp for the layout.
constexpr uint32_t Param(uint32_t value, uint32_t width, uint32_t shift) {
    return (value & ((1u << width) - 1u)) << shift;
}

constexpr uint32_t HookOpcode = 0xE0;
constexpr uint32_t HookMagicNumber = 0x525464;
constexpr uint32_t HookOpEnable = 0x1;
constexpr uint32_t ExtendedOpcode = 0x64;
// The self-closing form: one rectangle takes the name, then the group ends by
// itself. A particle whose own tag could not be written -- no display-list
// headroom, which happens precisely during the bursts -- previously fell into
// the PREVIOUS particle's still-open group as its second rectangle, and paired
// across frames with whichever particle happened to follow. That inheritance
// was the garbling that survived every identity fix, and the replay's pair
// dump caught it as effect ids carrying ordinal one.
constexpr uint32_t RectGroupV1 = 0x000036;

constexpr uint32_t EnableWord0 = Param(HookOpcode, 8, 24) | Param(HookMagicNumber, 24, 0);
constexpr uint32_t EnableWord1 = Param(HookOpEnable, 4, 28) | Param(ExtendedOpcode, 8, 0);
constexpr uint32_t RectGroupWord0 = Param(ExtendedOpcode, 8, 24) | Param(RectGroupV1, 24, 0);

constexpr uint32_t TagBytes = 16;

// Widescreen for the effects. fx_draw rejects a particle whose projected x
// lies outside the console's picture and draws the rest as scissored
// rectangles clamped at the picture's left edge (tools/hook_funcs.py,
// INSTRUCTION_PATCHES, rewrites both). While the picture is widened the
// viewport's x translate is moved right by this much, in the rectangle's
// quarter-pixel units, and a rectangle alignment written around the pass
// moves every rectangle back by the same amount: the clamp then lands 128
// pixels past the picture's edge, outside any width the port draws (the
// 21:9 margin is 80), and a particle in the left margin keeps its place.
// The game's rectangle coordinates carry 12 bits, so the shift leaves room
// to 1023 pixels on the right.
constexpr int32_t FxShiftQ2 = 512;
constexpr uint32_t RectAlignV1 = 0x000006;
constexpr uint32_t OriginNone = 0x800;
constexpr uint32_t RectAlignWord0 = Param(ExtendedOpcode, 8, 24) | Param(RectAlignV1, 24, 0);
constexpr uint32_t RectAlignWord1 = Param(OriginNone, 12, 0) | Param(OriginNone, 12, 12);
constexpr uint32_t AlignBytes = 24;

// KSEG0 only: the MEM_ macros subtract 0x80000000 without masking, so a KSEG1
// pointer that passes a masked range test is read far outside what is mapped.
bool valid_ram_address(uint32_t address) {
    return ((address >> 29) == 4u) && ((address & 0x1FFFFFFFu) < 0x00800000u);
}

// A particle's address is not enough to name it by itself.
//
// fx_ejectStruct pushes a freed block onto the head of a free list and
// fx_createParticle pops it straight back, so the address of a particle that
// died can name a different particle on the very next frame. Paired on address
// alone, a new puff of sand would be drawn traveling from wherever the dead
// one was. The port already solved this exact problem for object matrices by
// stamping a serial in omGetMtx; the same idea applies here, except that
// nothing is known about which words of this struct are spare, so the serial is
// kept on this side rather than written into the game's memory.
//
// Reached only from the game's own thread, from creation and from drawing.
std::unordered_map<uint32_t, uint32_t> g_particle_serials;
uint32_t g_next_serial = 0;

uint32_t serial_for(uint32_t particle) {
    const auto it = g_particle_serials.find(particle);
    return (it != g_particle_serials.end()) ? it->second : 0u;
}

// How many times this particle has been drawn so far in this pass over the
// effects, cleared at the start of each one.
//
// A particle is drawn once per render pass and the number of passes it appears
// in is not the same every frame. Named by particle alone it is therefore an
// element whose rectangle count moves -- one frame two rectangles, the next
// frame one -- and a pair is refused whenever a count moves, because the
// ordinal is only emission order and a changed count shifts everything after
// it. Measured during effect bursts that refused twelve to twenty-four percent
// of elements outright, and only about half of the named effect rectangles were
// pairing at all against ninety-nine percent in the menus.
//
// Folding the occurrence into the name makes each drawing of a particle its own
// element with exactly one rectangle, so its count is one and can never change.
// The failure mode the gate exists to catch cannot arise here at all.
std::unordered_map<uint32_t, uint32_t> g_particle_occurrence;

// Mixes the address with the serial so a reissued address is a different name.
// Avoids both values the extended commands reserve, so an id can never be read
// as "ignore this" or "work it out yourself".
uint32_t particle_id(uint32_t particle, uint32_t serial, uint32_t pass) {
    uint32_t id = particle ^ (serial * 2654435761u) ^ (pass * 0x9E3779B9u);
    id ^= (id >> 13);
    if ((id == 0u) || (id == 0xFFFFFFFFu)) {
        id = 1u;
    }

    return id;
}

} // namespace
} // namespace snap

// Whether the main display list has room for one tag, plus the margin the game
// still needs for its own commands. The game sized these buffers for what it
// draws and does not check during the frame; past the end it writes into the
// neighboring buffer and then the matrix heap.
static bool snap_fx_tag_fits(uint8_t* rdram, uint32_t cursor, uint32_t spare = 0u) {
    constexpr uint32_t GtlDLBuffers = 0x8004A850;
    constexpr uint32_t GtlContextId = 0x8004A910;
    constexpr uint32_t DLBufferSize = 8;
    constexpr uint32_t BufferKinds = 4;

    const uint32_t context = MEM_W(0, (gpr)(int32_t)GtlContextId);
    if (context >= 2u) {
        return false;
    }

    const uint32_t entry = GtlDLBuffers + ((context * BufferKinds) * DLBufferSize);
    const uint32_t start = MEM_W(0, (gpr)(int32_t)entry);
    const uint32_t capacity = MEM_W(0x4, (gpr)(int32_t)entry);
    if ((start == 0u) || (capacity == 0u) || (cursor < start)) {
        return false;
    }

    const uint32_t used = cursor - start;
    if (used > capacity) {
        return false;
    }

    return (capacity - used) > (snap::TagBytes + 64u + spare);
}

// The renderer's widening of the picture, as the bound fx_draw's on-screen
// test uses in place of the console's 1.0: the picture's half-width in the
// projection's own units. 256 in the mailbox word is none, so every 4:3
// screen keeps the cartridge's test.
extern "C" float snap_fx_x_bound(void) {
    const uint32_t q8 = snap::view_wide_q8();
    if (q8 <= 256u) {
        return 1.0f;
    }
    return float(q8 > 1024u ? 1024u : q8) / 256.0f;
}

// Cutscene Fix, for the effects. fx_draw drops a particle whole when its
// projected CENTER leaves the picture (effect.c:1036-1038), so a large puff --
// a sleeping Vileplume's smoke, Koffing's -- vanished at any edge while much of
// it still showed, on a 4:3 console screen as well. With Cutscene Fix on, the
// scene's pass (fx_draw's camera slot 0) keeps a particle until all of it has
// left the picture by its own size again: each bound grows by twice the
// particle's projected half-size, so a puff whose last sliver crosses the edge
// between two of the game's frames is still in the next frame's list, and the
// renderer slides it off instead of dropping it a frame early. A puff past the
// left or top edge is drawn as a scissored rectangle with its texture start
// moved by the cut (gSPScisTextureRectangle), so what shows is its own texels.
// Off, and on every other pass (the Pokemon detector's), the bounds are
// today's. Each axis goes by its own room (fx_room_bound): the growth is cut
// only where a kept particle's far corner would pass the game's 12-bit
// coordinate field. The photo's own pick of the particles it keeps
// (func_80364494_5048A4, a separate test) is not touched: a photo records what
// the cartridge would.
namespace snap {
namespace {

// The registers at fx_draw's on-screen test (the recompiled code, 0x800A4C8C to
// 0x800A4CC4): f2 holds 1/w, f12 and f14 the center's x and y in the
// projection's units, f22 the particle's size (loaded at 0x800A4B88), f0 the
// projection's y scale; the x scale is at sp+0x220, the camera slot at sp+0x1F8.
constexpr uint32_t FxEdgeMailbox = 0x80C00000;     // + 0x15: Cutscene Fix (settings.h intro_fix)

// The scene pass's shift while the port draws frames between the game's (see
// fx_pass_align below): every particle rectangle is written this much lower and
// further right than the game puts it, and moved back. 352 px across and 392 px
// down keep every puff of the River's sleeping Vileplume seen (half-sizes up to
// 0.69 across and 0.91 down, Nov 28 2026) clear of the game's top and left
// clamps while any of it shows, at 4:3, 16:9 and 21:9, and leave the 12-bit
// field room for its far corner at the right and bottom.
constexpr int32_t FxRoomYQ2 = 1568;         // 392 px
constexpr int32_t FxRoomXQ2 = 1408;         // 352 px, 4:3
constexpr int32_t FxRoomXQ2Wide = 896;      // 224 px on top of FxShiftQ2 (128), widened: 352 in all
constexpr float FxFieldQ2 = 4095.0f;        // the 12-bit field's last value, in quarter pixels

bool fx_scene_pass(uint8_t* rdram, recomp_context* ctx) {
    return (static_cast<uint32_t>(MEM_W(0x1F8, ctx->r29)) & 3u) == 0;
}

bool fx_edge_fix_on(uint8_t* rdram) {
    return MEM_BU(0x15, (gpr)(int32_t)FxEdgeMailbox) != 0;
}

float fx_half_x(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t bits = static_cast<uint32_t>(MEM_W(0x220, ctx->r29));
    float scale;
    std::memcpy(&scale, &bits, sizeof(scale));
    return std::fabs(ctx->f2.fl * ctx->f22.fl * scale);
}

float fx_half_y(recomp_context* ctx) {
    return std::fabs(ctx->f2.fl * ctx->f22.fl * ctx->f0.fl);
}

float fx_stack_float(uint8_t* rdram, recomp_context* ctx, int32_t at) {
    const uint32_t bits = static_cast<uint32_t>(MEM_W(at, ctx->r29));
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// Whether this pass's rectangles carry the shift (fx_pass_align writes it at
// the pass's first particle, after these tests).
bool fx_shift_on(uint8_t* rdram, recomp_context* ctx) {
    return fx_scene_pass(rdram, ctx) && (settings().fps_mode != 0);
}

// How a grown bound came out, worst first in the burst lines.
enum FxRoomHow { FxKept = 0, FxMarginCut = 1, FxCornerHeld = 2, FxConsole = 3 };

// One axis's bound with Cutscene Fix on: the console's bound grown by twice the
// particle's half-size h (kept until all of it is out, and one half-size more
// for the frame it crosses in). `rest` is the farthest center, in the
// projection's units, at which the far corner still fits the 12-bit field with
// no half-size; the growth is cut to fit it, never below bound + h (all of it
// out). Past even that: with the shift, the far corner is held at the field's
// end out of sight (snap_fx_rect_x, snap_fx_rect_y) and the particle is kept;
// at the original frame rate it keeps the console's bound.
float fx_room_bound(float bound, float h, float rest, bool shifted, int* how) {
    const float full = bound + 2.0f * h;
    const float fits = rest - h;
    if (full <= fits) {
        *how = FxKept;
        return full;
    }
    if (bound + h <= fits) {
        *how = FxMarginCut;
        return fits;
    }
    if (shifted) {
        *how = FxCornerHeld;
        return bound + h;
    }
    *how = FxConsole;
    return bound;
}

// The x room: the right edge is vtrans + (x + h) x vscale (sp+0x214, already
// carrying FxShiftQ2 when widened, and sp+0x218), plus the scene's shift.
float fx_x_room_bound(uint8_t* rdram, recomp_context* ctx, int* how) {
    const bool wide = (view_wide_q8() > 256u);
    const bool shifted = fx_shift_on(rdram, ctx);
    const float extra = shifted ? float(wide ? FxRoomXQ2Wide : FxRoomXQ2) : 0.0f;
    const float vs = std::fabs(fx_stack_float(rdram, ctx, 0x218));
    const float vt = fx_stack_float(rdram, ctx, 0x214);
    const float rest = (vs > 0.0f) ? (FxFieldQ2 - extra - vt) / vs : 1.0e9f;
    return fx_room_bound(snap_fx_x_bound(), fx_half_x(rdram, ctx), rest, shifted, how);
}

// The y room: the bottom edge is vtrans + (-y + h) x vscale (sp+0x20C, and
// sp+0x210, which holds -vscale), plus the scene's shift.
float fx_y_room_bound(uint8_t* rdram, recomp_context* ctx, int* how) {
    const bool shifted = fx_shift_on(rdram, ctx);
    const float extra = shifted ? float(FxRoomYQ2) : 0.0f;
    const float vs = std::fabs(fx_stack_float(rdram, ctx, 0x210));
    const float vt = fx_stack_float(rdram, ctx, 0x20C);
    const float rest = (vs > 0.0f) ? (FxFieldQ2 - extra - vt) / vs : 1.0e9f;
    return fx_room_bound(1.0f, fx_half_y(ctx), rest, shifted, how);
}

// How many particles the cartridge's center test dropped while part of them was
// still in the picture (the scene's pass; kept by the fix when it is on), how
// many of those were too large for the fix and still went as on the console,
// the effects they belonged to, and when that was last said in the log.
uint32_t g_fx_edge_count = 0;
uint32_t g_fx_edge_large = 0;
std::unordered_map<uint32_t, uint32_t> g_fx_edge_effects;      // effect id -> count
std::unordered_map<uint32_t, uint32_t> g_fx_edge_large_effects;
std::chrono::steady_clock::time_point g_fx_edge_said;

std::string fx_top_effects(const std::unordered_map<uint32_t, uint32_t>& counts) {
    std::vector<std::pair<uint32_t, uint32_t>> v(counts.begin(), counts.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string out;
    char buf[32];
    for (size_t i = 0; i < v.size() && i < 4; i++) {
        snprintf(buf, sizeof(buf), "%s0x%04X x%u", i ? ", " : "", v[i].first, v[i].second);
        out += buf;
    }
    return out.empty() ? std::string("none") : out;
}

void fx_edge_count(bool fix_on, bool too_large, uint32_t effect_id) {
    // A diagnostic: counted and said only under SNAP_STATS, so normal play
    // prints nothing new.
    if (!snapdiag::statsEnabled()) {
        return;
    }
    g_fx_edge_count++;
    g_fx_edge_effects[effect_id]++;
    if (too_large) {
        g_fx_edge_large++;
        g_fx_edge_large_effects[effect_id]++;
    }
    const auto now = std::chrono::steady_clock::now();
    if (g_fx_edge_said.time_since_epoch().count() == 0) {
        g_fx_edge_said = now;       // the first window begins with the first count
    }
    const double since = std::chrono::duration<double>(now - g_fx_edge_said).count();
    if (since >= 10.0) {
        printf("[SNAP-FX] the cartridge's center test: %u particles dropped while part of them was still in the "
               "picture, in the last %.0f s (Cutscene Fix %s); by effect: %s; too large for the fix, so still "
               "dropped: %u (by effect: %s)\n", g_fx_edge_count, since,
               fix_on ? "on: kept to the edge" : "off: dropped, as on the console",
               fx_top_effects(g_fx_edge_effects).c_str(), g_fx_edge_large, fx_top_effects(g_fx_edge_large_effects).c_str());
        fflush(stdout);
        g_fx_edge_count = 0;
        g_fx_edge_large = 0;
        g_fx_edge_effects.clear();
        g_fx_edge_large_effects.clear();
        g_fx_edge_said = now;
    }
}

}
}

// The bounds fx_draw's x and y tests use: today's, or with Cutscene Fix on the
// scene's pass grown by the particle's own size (see above).
extern "C" float snap_fx_x_edge(uint8_t* rdram, recomp_context* ctx) {
    const float bound = snap_fx_x_bound();
    if (!snap::fx_scene_pass(rdram, ctx) || !snap::fx_edge_fix_on(rdram)) {
        return bound;
    }
    int how = 0;
    return snap::fx_x_room_bound(rdram, ctx, &how);
}

extern "C" float snap_fx_y_edge(uint8_t* rdram, recomp_context* ctx) {
    if (!snap::fx_scene_pass(rdram, ctx) || !snap::fx_edge_fix_on(rdram)) {
        return 1.0f;
    }
    int how = 0;
    return snap::fx_y_room_bound(rdram, ctx, &how);
}

// The first of the tests, reached once by every particle on its way: the count
// for the log (a particle in front of the eye whose center is out of the
// picture while its rectangle is not; whether it is too large for the fix; its
// effect, from the particle in $s7), then the bound.
extern "C" float snap_fx_x_edge_first(uint8_t* rdram, recomp_context* ctx) {
    if (snap::fx_scene_pass(rdram, ctx) && ctx->f2.fl > 0.0f) {
        const float bx = snap_fx_x_bound(), x = std::fabs(ctx->f12.fl), y = std::fabs(ctx->f14.fl);
        const float hx = snap::fx_half_x(rdram, ctx), hy = snap::fx_half_y(ctx);
        if ((x > bx || y > 1.0f) && x - hx <= bx && y - hy <= 1.0f) {
            int how_x = 0, how_y = 0;
            snap::fx_x_room_bound(rdram, ctx, &how_x);
            snap::fx_y_room_bound(rdram, ctx, &how_y);
            const int how = (how_x > how_y) ? how_x : how_y;
            const bool too_large = (how == snap::FxConsole);
            const uint32_t effect_id = static_cast<uint32_t>(MEM_HU(0x04, ctx->r23));      // Particle.effectID
            const bool fix_on = snap::fx_edge_fix_on(rdram);
            snap::fx_edge_count(fix_on, too_large, effect_id);
            // While a capture burst is open: which effect each edge case is and
            // how large (half-sizes in the projection's units; the picture's
            // half-height is 1), so a reading can say what the size limit drops.
            if (snap_frame_dump_pending.load(std::memory_order_relaxed) > 0) {
                printf("[SNAP-FX] edge test: particle %08X effect 0x%04X center (%.3f, %.3f) half-size (%.3f, %.3f), "
                       "bound x %.3f: %s\n", static_cast<uint32_t>(ctx->r23), effect_id, ctx->f12.fl, ctx->f14.fl, hx, hy, bx,
                       !fix_on ? "dropped, as on the console" :
                       how == snap::FxKept ? "kept to the edge" :
                       how == snap::FxMarginCut ? "kept to the edge, its margin cut to fit the coordinate field" :
                       how == snap::FxCornerHeld ? "kept to the edge, its far corner held at the field's end" :
                       "too large at the original frame rate: the console's bound");
            }
        }
    }
    return snap_fx_x_edge(rdram, ctx);
}

// The viewport's x translate fx_draw stores once per camera pass, shifted
// right while the picture is widened (see FxShiftQ2).
extern "C" uint32_t snap_fx_x_translate(uint32_t bits) {
    if (snap::view_wide_q8() <= 256u) {
        return bits;
    }
    float translate;
    std::memcpy(&translate, &bits, sizeof(translate));
    translate += float(snap::FxShiftQ2);
    std::memcpy(&bits, &translate, sizeof(bits));
    return bits;
}

namespace snap {
namespace {

// Writes the extension's rectangle alignment into the display list: every
// rectangle that follows is moved by the offsets, in quarter pixels (x on its
// left and right edges, y on its top and bottom). The enable words precede it
// as they do the tags; nothing else about the rectangles changes. Says whether
// it was written: a display list without room for it and `spare` bytes more is
// left alone. With y 0 and no spare it writes what it always wrote.
bool write_rect_align2(uint8_t* rdram, int32_t xQ2, int32_t yQ2, uint32_t spare) {
    const uint32_t cursor = static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)GMainGfxPos));
    if (!valid_ram_address(cursor) || !snap_fx_tag_fits(rdram, cursor, spare)) {
        return false;
    }
    const uint32_t x = static_cast<uint32_t>(xQ2) & 0xFFFFu;
    const uint32_t y = static_cast<uint32_t>(yQ2) & 0xFFFFu;
    MEM_W(0x0, (gpr)(int32_t)cursor) = EnableWord0;
    MEM_W(0x4, (gpr)(int32_t)cursor) = EnableWord1;
    MEM_W(0x8, (gpr)(int32_t)cursor) = RectAlignWord0;
    MEM_W(0xC, (gpr)(int32_t)cursor) = RectAlignWord1;
    MEM_W(0x10, (gpr)(int32_t)cursor) = Param(x, 16, 16) | Param(y, 16, 0);
    MEM_W(0x14, (gpr)(int32_t)cursor) = Param(x, 16, 16) | Param(y, 16, 0);
    MEM_W(0, (gpr)(int32_t)GMainGfxPos) = static_cast<int32_t>(cursor + AlignBytes);
    return true;
}

void write_rect_align(uint8_t* rdram, int32_t offsetQ2) {
    write_rect_align2(rdram, offsetQ2, 0, 0u);
}

// A puff the picture's top or left edge cuts, between the game's frames.
//
// fx_draw writes each particle as gSPScisTextureRectangle (effect.c:1232),
// which clamps a rectangle's top and left at zero and moves its texture start
// by the part cut off (ultralib gbi.h). At the game's own frames that is right.
// Between them the renderer blends the rectangle but keeps the texture start
// this frame wrote, so a puff leaving by the top had its picture step once per
// game frame while its outline glided; and with its top pinned and its rate
// unchanged it could be taken for a panel uncovering and drawn at the game's
// place (the smoke run of Nov 28 2026: jumps about once per game frame, Cutscene
// Fix on and off alike).
//
// While the port draws frames between the game's (fps_mode not 0), the scene's
// pass therefore writes every particle rectangle 392 px lower and 352 px
// further right than the game puts it (FxRoomYQ2, FxRoomXQ2 above) -- an
// integer added where the rectangle is written (snap_fx_rect_x and
// snap_fx_rect_y, tools/hook_funcs.py), so the game's own clamp sees it -- and
// an alignment moves each one back by exactly that much. The clamps then land
// outside the picture, past the farthest the largest puffs seen reach while any
// of them shows, and a far corner that would pass the 12-bit field is held at
// its end, out of sight. Widened, x already carries FxShiftQ2 on the float
// translate in every pass, so the scene's pass adds 224 px on top of it.
//
// The detector's passes are drawn as before, and at fps_mode 0 nothing new is
// written at all. What differs at the game's frames: a puff an edge cuts maps
// its texture from where it truly starts rather than from the clamp's rounded
// start (at most 1/32 texel apart), and at 4:3 the renderer no longer snaps a
// right or bottom edge that ends within a pixel of the scissor to it, as it
// does not for any rectangle an alignment has moved (fixRectLR).
constexpr uint32_t FxAlignSpare = 2048;     // room a shifted alignment leaves for the close after the pass

// What the display list's alignment carries beyond the pass's own (the
// widened FxShiftQ2, or none), in quarter pixels: the scene's shift, or none.
// The rectangles get exactly this added, so they always come back.
int32_t g_fx_extra_x = 0;
int32_t g_fx_extra_y = 0;

// Before each particle: the scene's pass at fps_mode not 0 wants the shift,
// any other pass wants none. A change is written into the display list; if it
// does not fit, the alignment and the shift stay as they were, together.
void fx_pass_align(uint8_t* rdram, recomp_context* ctx) {
    if (settings().fps_mode == 0) {
        return;
    }
    const bool wide = (view_wide_q8() > 256u);
    const bool scene = (static_cast<uint32_t>(MEM_W(0x1F8, ctx->r29)) & 3u) == 0u;
    const int32_t want_x = scene ? (wide ? FxRoomXQ2Wide : FxRoomXQ2) : 0;
    const int32_t want_y = scene ? FxRoomYQ2 : 0;
    if ((want_x == g_fx_extra_x) && (want_y == g_fx_extra_y)) {
        return;
    }
    const int32_t base_x = wide ? -FxShiftQ2 : 0;
    const bool shifting = (want_x != 0) || (want_y != 0);
    if (write_rect_align2(rdram, base_x - want_x, -want_y, shifting ? FxAlignSpare : 0u)) {
        g_fx_extra_x = want_x;
        g_fx_extra_y = want_y;
    }
}

}
}

// The four corners of a particle's rectangle as fx_draw moves them to integer
// registers for gSPScisTextureRectangle (0x800A5B3C, 0x800A5B68, 0x800A5B70,
// 0x800A5BC4), with the scene's shift added (see fx_pass_align). With the
// shift, a corner that would pass the 12-bit field is held at its end: only a
// far corner, out of sight, can get there (fx_room_bound). Without it, the
// statement is the recompiler's own.
extern "C" int32_t snap_fx_rect_x(int32_t q2) {
    if (snap::g_fx_extra_x == 0) {
        return q2;
    }
    const int32_t v = q2 + snap::g_fx_extra_x;
    return (v > 4095) ? 4095 : v;
}

extern "C" int32_t snap_fx_rect_y(int32_t q2) {
    if (snap::g_fx_extra_y == 0) {
        return q2;
    }
    const int32_t v = q2 + snap::g_fx_extra_y;
    return (v > 4095) ? 4095 : v;
}

// Called from inside fx_draw, at the address where one particle's display-list
// cursor is fetched. Names the particle so the rectangle that follows belongs
// to it and to nothing else.
extern "C" void snap_fx_particle(uint8_t* rdram, recomp_context* ctx) {
    // First, before the name and before the game writes the rectangle: the
    // pass's alignment (the scene's shift at fps_mode not 0; nothing at 0).
    snap::fx_pass_align(rdram, ctx);

    const uint32_t particle = static_cast<uint32_t>(ctx->r23);
    if (!snap::valid_ram_address(particle)) {
        return;
    }

    // Counted whether or not the name is written.
    //
    // The previous build gated this whole function on the feature switch, so
    // turning the naming off to stop the smearing also silenced the one number
    // that says WHY it smears. A measurement that stops when the thing it
    // measures is disabled cannot be used to decide whether to enable it.
    snap::g_particle_occurrence[particle]++;
    if (snapdiag::statsEnabled()) {
        snapdiag::fxTagsWrittenCounter().fetch_add(1, std::memory_order_relaxed);
    }

    // Which render pass this drawing belongs to, read from fx_draw's own loop
    // counter -- the prologue stores it at sp+0x1F8 and the drawing loops run
    // inside it.
    //
    // The pass matters because this game renders twice: the scene, and the
    // Pokemon detector's offscreen pass. fx_draw walks up to four cameras, so
    // one particle can be drawn once per pass in a single frame. Distinguished
    // only by drawing order, the on-screen drawing of one frame can carry the
    // same name as the OFFSCREEN drawing of the next, and pairing them blends a
    // rectangle toward a position in a buffer nobody sees -- which garbles.
    // The 3D path salts its ids by pass for precisely this reason
    // (renEXPassSalt, patches/src/render_patch.c); this is the same idea. The
    // pass slot is stable -- slot zero is the scene camera -- where drawing
    // order between passes is not.
    const uint32_t pass = static_cast<uint32_t>(MEM_W(0x1F8, ctx->r29)) & 3u;

    // Diagnostic: SNAP_FX_TAGS=0 in the environment leaves the stream untagged.
    static const bool snapTagsOff = []() {
        const char* e = std::getenv("SNAP_FX_TAGS");
        return (e != nullptr) && (e[0] == '0');
    }();
    if (snapTagsOff || !snapdiag::fxTaggingEnabled().load(std::memory_order_relaxed)) {
        return;
    }

    const uint32_t cursor = static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)snap::GMainGfxPos));
    if (!snap::valid_ram_address(cursor) || !snap_fx_tag_fits(rdram, cursor)) {
        return;
    }

    const uint32_t id = snap::particle_id(particle, snap::serial_for(particle), pass);
    MEM_W(0x0, (gpr)(int32_t)cursor) = snap::EnableWord0;
    MEM_W(0x4, (gpr)(int32_t)cursor) = snap::EnableWord1;
    MEM_W(0x8, (gpr)(int32_t)cursor) = snap::RectGroupWord0;
    MEM_W(0xC, (gpr)(int32_t)cursor) = static_cast<int32_t>(id);
    MEM_W(0, (gpr)(int32_t)snap::GMainGfxPos) = static_cast<int32_t>(cursor + snap::TagBytes);

    if (snapdiag::statsEnabled()) {
        snapdiag::rectsTaggedEffectsCounter().fetch_add(1, std::memory_order_relaxed);
    }

    // While a capture burst is open, say which particle each name belongs to.
    // The matcher's dump speaks in ids and the pictures speak in sprites; this
    // line is the join between them.
    if (snap_frame_dump_pending.load(std::memory_order_relaxed) > 0) {
        printf("[SNAP-FX] particle %08X serial %u pass %u id %08X effect 0x%04X\n",
            particle, snap::serial_for(particle), pass, id, uint32_t(MEM_HU(0x04, (gpr)(int32_t)particle)));
    }
}

// The whole effect pass. Counted, and -- the part that matters -- CLOSED.
//
// Each particle opens a group naming itself, and a group stays current until
// something replaces it. Without a close the last particle of the pass keeps
// naming everything drawn afterward, which then pairs against whatever
// happened to follow the last particle on the previous frame. Those are
// unrelated rectangles being blended toward each other, which is what ghosting
// is. src/rect_tags.cpp closes its groups for exactly this reason; this did not,
// and that was an omission rather than a decision.
extern "C" void fx_draw(uint8_t* rdram, recomp_context* ctx) {
    // How many different things the previous pass actually named. Compared
    // against the number of tags it wrote, this says whether the register the
    // tag reads is one particle or something shared between them.
    if (snapdiag::statsEnabled()) {
        snapdiag::fxDistinctParticlesCounter().fetch_add(
            uint32_t(snap::g_particle_occurrence.size()), std::memory_order_relaxed);
    }

    // SNAP_PCAP_FX=N arms a presented-frame capture burst whenever the frame
    // just drawn carried at least N distinct particles. The effects under
    // investigation spawn on the game's own dice, so a camera armed at a fixed
    // reading photographs whatever happens to be there -- twice now, nothing.
    // Armed on the particles themselves it cannot miss them. The occurrence
    // map at this point holds the frame that JUST finished drawing, and the
    // burst it arms is photographed a few presents later, so the pictures
    // cover the same gust that pulled the trigger. A cooldown spreads the
    // bursts across the ride instead of spending the file budget on the first
    // gust; the file cap in the present queue still has the last word.
    {
        static const uint32_t fxTrigger = []() {
            const char* env = std::getenv("SNAP_PCAP_FX");
            return (env != nullptr) ? uint32_t(strtoul(env, nullptr, 10)) : 0u;
        }();
        static const uint32_t fxBurst = []() {
            const char* env = std::getenv("SNAP_PCAP_BURST");
            return (env != nullptr) ? uint32_t(strtoul(env, nullptr, 10)) : 36u;
        }();
        static uint32_t fxDrawCalls = 0;
        static uint32_t lastArmedAt = 0;
        fxDrawCalls++;
        if ((fxTrigger > 0) && (snap::g_particle_occurrence.size() >= fxTrigger) &&
            (snap_frame_dump_pending.load(std::memory_order_relaxed) <= 0) &&
            ((fxDrawCalls - lastArmedAt) > 90u)) {
            lastArmedAt = fxDrawCalls;
            snap_frame_dump_pending.store(int32_t(fxBurst));
            printf("[SNAP-PCAP] armed %u presents on %u particles at fx frame %u\n",
                fxBurst, uint32_t(snap::g_particle_occurrence.size()), fxDrawCalls);
            fflush(stdout);
        }
    }

    // Each pass counts its own drawings, so an id names one rectangle.
    snap::g_particle_occurrence.clear();

    // While the picture is widened, the pass's rectangles are moved back by
    // the shift fx_draw's translate carries (FxShiftQ2), and the alignment is
    // cleared again after the pass so nothing drawn later inherits it.
    const bool wide = (snap::view_wide_q8() > 256u);
    if (wide) {
        snap::write_rect_align(rdram, -snap::FxShiftQ2);
    }
    // No scene shift is carried into the pass (see fx_pass_align).
    snap::g_fx_extra_x = 0;
    snap::g_fx_extra_y = 0;

    const bool counting = snapdiag::statsEnabled();
    const uint32_t before = counting
        ? static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)snap::GMainGfxPos))
        : 0u;

    __real_fx_draw(rdram, ctx);

    if (wide) {
        snap::write_rect_align(rdram, 0);
    } else if ((snap::g_fx_extra_x != 0) || (snap::g_fx_extra_y != 0)) {
        // 4:3 with the scene's shift written (fps_mode not 0 only): closed
        // here as the widened alignment is above.
        snap::write_rect_align2(rdram, 0, 0, 0u);
    }
    snap::g_fx_extra_x = 0;
    snap::g_fx_extra_y = 0;

    const uint32_t cursor = static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)snap::GMainGfxPos));
    if (counting && snap::valid_ram_address(before) && snap::valid_ram_address(cursor) &&
        (cursor > before) && ((cursor - before) < 0x8000u)) {
        uint32_t count = 0;
        for (uint32_t at = before; (at + 8u) <= cursor; at += 8u) {
            const uint32_t opcode = static_cast<uint32_t>(MEM_W(0, (gpr)(int32_t)at)) >> 24;
            if ((opcode == 0xE4u) || (opcode == 0xE5u) || (opcode == 0xF6u)) {
                count++;
            }
        }

        snapdiag::rectsFromEffectsCounter().fetch_add(count, std::memory_order_relaxed);
    }

    if (snap::valid_ram_address(cursor) && snap_fx_tag_fits(rdram, cursor)) {
        MEM_W(0x0, (gpr)(int32_t)cursor) = snap::EnableWord0;
        MEM_W(0x4, (gpr)(int32_t)cursor) = snap::EnableWord1;
        MEM_W(0x8, (gpr)(int32_t)cursor) = snap::RectGroupWord0;
        MEM_W(0xC, (gpr)(int32_t)cursor) = 0;
        MEM_W(0, (gpr)(int32_t)snap::GMainGfxPos) =
            static_cast<int32_t>(cursor + snap::TagBytes);
    }
}

// Every particle handed out gets a number, so a recycled address is a different
// name from the particle that used to live there.
extern "C" void fx_createParticle(uint8_t* rdram, recomp_context* ctx) {
    __real_fx_createParticle(rdram, ctx);

    const uint32_t particle = static_cast<uint32_t>(ctx->r2);
    if (!snap::valid_ram_address(particle)) {
        return;
    }

    // Bounded: the free list is finite, so the number of distinct addresses
    // this can ever hold is the size of the particle pool.
    snap::g_particle_serials[particle] = ++snap::g_next_serial;
}
