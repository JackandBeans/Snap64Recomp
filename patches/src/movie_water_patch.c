/**
 * Replaces func_800E4B4C_A0C0DC from src/main_menu/A0BE70.c -- the opening
 * movie's director. It starts the camera's animation and the animations of
 * the movie's five models, then waits a tick at a time until the movie's
 * objects are deleted.
 *
 * One of those models is the scenery, 226 nodes with the river in it. The
 * river's water is node 220, four materials, each with a texture script of
 * 1860 frames. The script holds the water's cycle of 100 frames three times
 * over: the scroll runs from -0.0833 to -0.1667 in the first, and the keys
 * of the second and third repeat -0.1667 without going back to -0.0833. So
 * from frame 100 -- 200 ticks in, the movie playing at half speed -- the
 * water stands still. Its blend pulse goes on to frame 300 and then holds
 * too.
 *
 * The River course has the same water: the same texture sizes, the same two
 * scroll numbers and the same pulse, in a script of one cycle. Its blocks
 * set the script's time from the world timer on every tick, wrapped at 100
 * (func_800E270C_5FEBC, world_func_800E21A8), so there the water never
 * stops. One cycle moves the texture by exactly its own height, 32 texels,
 * and ends on the blend it began with: frame 100 draws as frame 0 does.
 *
 * Mailbox byte 0x80C00015, Cutscene Fix, read once as the movie starts,
 * chooses. 0, the default, is the ROM's function to the letter: the wait
 * does nothing. 1 looks at the four water scripts on every tick of the wait
 * and starts each again when its next step would reach frame 100, carrying
 * the part of a frame past it, so the first cycle plays for the whole movie
 * as the course plays it. Nothing else in the movie is touched.
 *
 * The restart is here, in the director's wait, and not in a process of its
 * own: a patch function that replaces nothing has no address the runtime
 * can dispatch, so it cannot be handed to omCreateProcess. It does not
 * matter whether this wait runs before or after the scenery's own update in
 * a tick. A script set again is only marked; its next update plays it from
 * the time given, in this tick or the next.
 */

#include "common.h"
#include "sys/anim.h"

extern GObj* D_800E82A8_A0F838;
extern GObj* D_800E8300_A0F890;
extern GObj* D_800E8304_A0F894;
extern GObj* D_800E8308_A0F898;
extern GObj* D_800E830C_A0F89C;
extern GObj* D_800E8310_A0F8A0;

extern AnimCmd* D_80359B30_main_menu_vpk0;
extern AnimCmd** D_80359CD0_main_menu_vpk0;
extern AnimCmd* D_80381D60_main_menu_vpk0;
extern AnimCmd** D_80385700_main_menu_vpk0;
extern AnimCmd* D_8038F9C0_main_menu_vpk0;
extern AnimCmd** D_80393AE0_main_menu_vpk0;
extern AnimCmd* D_80393DC0_main_menu_vpk0;
extern AnimCmd* D_803A1BE0_main_menu_vpk0;
extern AnimCmd** D_803A7F90_main_menu_vpk0;
extern AnimCmd D_803A80D0_main_menu_vpk0;

void func_800E48E0_A0BE70(DObj* dobj, s32 arg1, f32 arg2);
/* In sys/anim.c, with no prototype in its header. */
void animSetTextureAnimation(MObj* mobj, AnimCmd* animList, f32 skipFrames);

/* The port's settings mailbox at 0x80C00000; this byte is Cutscene Fix,
 * seeded by the port from its saved settings on every overlay load. */
#define SNAP_CUTSCENE_FIX (*(volatile u8*) 0x80C00015)

/* The river's water in the scenery: its node, counted as
 * animSetModelTreeTextureAnimation counts, its materials, and the length of
 * one cycle in frames. */
#define MOVIE_WATER_NODE      220
#define MOVIE_WATER_MATERIALS 4
#define MOVIE_WATER_CYCLE     100.0f

/* Kept off the director's stack: it runs on a game thread's small one. The
 * movie is one at a time, and these are set again each time it starts. */
static MObj* snapMovieWater[MOVIE_WATER_MATERIALS];
static AnimCmd* snapMovieWaterScript[MOVIE_WATER_MATERIALS];

void func_800E4B4C_A0C0DC(GObj* arg0) {
    GObj* gobj = D_800E82A8_A0F838;
    OMCamera* cam = D_800E82A8_A0F838->data.cam;
    DObj* dobj;
    MObj* mobj;
    AnimCmd*** lists;
    AnimCmd** list;
    f32 next;
    s32 count;
    s32 i;

    D_800E8308_A0F898->fnAnimCallback = func_800E48E0_A0BE70;
    D_800E830C_A0F89C->fnAnimCallback = func_800E48E0_A0BE70;
    cam->animSpeed = 0.5f;
    cam->perspMtx.persp.near = 47.0f;
    animSetCameraAnimation(cam, &D_803A80D0_main_menu_vpk0, 0.0f);
    omCreateProcess(gobj, animUpdateCameraAnimation, 1, 1);

    animSetModelTreeAnimation(D_800E8300_A0F890, &D_80381D60_main_menu_vpk0, 0.0f);
    animSetModelAnimationSpeed(D_800E8300_A0F890, 0.5f);
    animSetModelTreeTextureAnimation(D_800E8300_A0F890, &D_80385700_main_menu_vpk0, 0.0f);
    animSetTextureAnimationSpeed(D_800E8300_A0F890, 0.5f);

    animSetModelTreeAnimation(D_800E8304_A0F894, &D_803A1BE0_main_menu_vpk0, 0.0f);
    animSetModelAnimationSpeed(D_800E8304_A0F894, 0.5f);
    animSetModelTreeTextureAnimation(D_800E8304_A0F894, &D_803A7F90_main_menu_vpk0, 0.0f);
    animSetTextureAnimationSpeed(D_800E8304_A0F894, 0.5f);

    animSetModelTreeAnimation(D_800E8308_A0F898, &D_80359B30_main_menu_vpk0, 0.0f);
    animSetModelAnimationSpeed(D_800E8308_A0F898, 0.5f);
    animSetModelTreeTextureAnimation(D_800E8308_A0F898, &D_80359CD0_main_menu_vpk0, 0.0f);
    animSetTextureAnimationSpeed(D_800E8308_A0F898, 0.5f);

    animSetModelTreeAnimation(D_800E830C_A0F89C, &D_8038F9C0_main_menu_vpk0, 0.0f);
    animSetModelAnimationSpeed(D_800E830C_A0F89C, 0.5f);
    animSetModelTreeTextureAnimation(D_800E830C_A0F89C, &D_80393AE0_main_menu_vpk0, 0.0f);
    animSetTextureAnimationSpeed(D_800E830C_A0F89C, 0.5f);

    animSetModelTreeAnimation(D_800E8310_A0F8A0, &D_80393DC0_main_menu_vpk0, 0.0f);
    animSetModelAnimationSpeed(D_800E8310_A0F8A0, 0.5f);

    /* Read once, here, so a setting changed while the movie plays cannot
     * start or stop the water halfway through it. */
    count = 0;
    if (SNAP_CUTSCENE_FIX != 0) {
        /* The node order animSetModelTreeTextureAnimation walks, and the
         * pairing of materials with scripts it makes. */
        dobj = D_800E8300_A0F890->data.dobj;
        for (i = 0; i < MOVIE_WATER_NODE && dobj != NULL; i++) {
            dobj = animModelTreeNextNode(dobj);
        }
        lists = &D_80385700_main_menu_vpk0;
        list = lists[MOVIE_WATER_NODE];
        if (dobj != NULL && list != NULL) {
            mobj = dobj->mobjList;
            for (i = 0; i < MOVIE_WATER_MATERIALS && mobj != NULL; i++) {
                if (list[i] != NULL) {
                    snapMovieWater[count] = mobj;
                    snapMovieWaterScript[count] = list[i];
                    count++;
                }
                mobj = mobj->next;
            }
        }
    }

    while (true) {
        for (i = 0; i < count; i++) {
            mobj = snapMovieWater[i];
            /* Only a script that is playing: not one never set (disabled),
             * set and not yet played (changed), or ended. */
            if (mobj->timeLeft == ANIMATION_DISABLED || mobj->timeLeft == ANIMATION_CHANGED ||
                mobj->timeLeft == ANIMATION_FINISHED) {
                continue;
            }
            next = mobj->timePassed + mobj->animSpeed;
            if (next >= MOVIE_WATER_CYCLE) {
                animSetTextureAnimation(mobj, snapMovieWaterScript[i], next - MOVIE_WATER_CYCLE);
            }
        }
        ohWait(1);
    }
}
