/*
 * Screen effects of the boss defeat sequences (Dreamcast only): what the DS shows with the display
 * registers while the arena is dying.
 *
 *   BG2 cut-in   Boss_DrawExcBackground(6 / 7): concentrated_line_01 / 02.bbg (the same two files in every
 *                zone's act archive) is put on BG2 above the 3D layer and below the HUD sprites: the radial
 *                white lines of the defeat.  bossdata.py converts the first to boss_cl.dct (DCTX,
 *                VQ ARGB4444, 256 x 192 in a 256 x 256 texture, the palette index 0 transparent); the
 *                second is its mirror image.  Loaded with the boss, before its models.
 *   Master bright gDisplayMain.unk48 (16 = white .. 0, MASTER_BRIGHT up): the screen flashes white at every
 *                camera cut of the defeat and fades back (g_boss_game.bright, boss_brightness()).
 */
#include <stdio.h>
#include "boss_internal.h"
#include "boss.h"
#include "../engine/render.h"

static Texture s_tex;
static int s_loaded;

void boss_screen_fx_load(void) {
    char path[160];
    if (s_loaded)
        return;
    snprintf(path, sizeof(path), "%s/boss_cl.dct", boss_model_dir());
    s_loaded = tex_load(&s_tex, path) == 0;
    if (!s_loaded)
        printf("boss: %s not loaded\n", path);
}

void boss_screen_fx_release(void) {
    if (s_loaded)
        tex_free(&s_tex);
    s_loaded = 0;
}

void boss_draw_screen_fx(void) {
    s32 id = boss_exc_background();
    s32 b = boss_brightness();
    if ((id == 6 || id == 7) && s_loaded)   /* BG2 covers the whole 256 x 192 screen: the whole 640 x 480 view */
        draw_rect_screen(&s_tex, PVR_LIST_TR_POLY, 0, 0, 640, 480, id == 6 ? 0 : 256, 0, id == 6 ? 256 : 0, 192, 9.6f,
                         0xffffffff);
    if (b > 0)
        draw_rect_screen(NULL, PVR_LIST_TR_POLY, 0, 0, 640, 480, 0, 0, 0, 0, 95.0f,
                         ((uint32_t)(b >= 16 ? 255 : b * 255 / 16) << 24) | 0xffffff);
}
