/*
 * Pause menu, translated from src/game/Menus/Pause:
 *   PauseMenu_Create, PauseMenu_Main, PauseMenu_Draw, PauseMenu_HighlightSelection,
 *   PauseMenu_Main_Quit, PauseMenu_QuitToMap, PauseMenu_QuitToTryAgain, _Destructor.
 *
 * DS services replaced:
 *   - System_Freeze / NNS_SndPlayerPauseByPlayerNo -> ui_is_paused() (main.c skips
 *     the world update) and g_ui_hooks.music_pause.
 *   - PauseMenu_HighlightSelection rewrote the OBJ palette of the unselected entry
 *     through the data_0207ba24 nibble LUT -> texture variant UI_VAR_DIM (same LUT,
 *     applied to the converted pixels in ui_draw.c).
 *   - gPad.rep (key repeat) -> this frame's presses.
 *   - Special-stage pause (alt = TRUE: palette 0xf, other sound ids) and the extra
 *     boss quit path are kept as code paths but not reachable from this module.
 */
#include "ui_internal.h"

typedef struct PauseWork {
    s16 sel;          /* 0x000 */
    s16 max;          /* 0x002 */
    u16 flags;        /* 0x004: 1 close, 2 entries shown, 4 frame off, 8 title off,
                         0x10 entries off, 0x20 special stage */
    u16 state;        /* 0x008 */
    s16 val;          /* 0x00A frame opening */
    UiSpr spr[4];     /* 0x020 frame, title, entry 0, entry 1 */
    struct { s32 x, y; } pos[4]; /* 0x140 */
    s16 mark[3];      /* 0x160 / 0x162 selection bump (one per shown entry) */
    s32 unk164, unk168, unk16C, unk170; /* sound archive / ids */
    u16 trig;         /* 0x176 */
    int quitting;     /* gTaskCurrent->fn == PauseMenu_Main_Quit */
    int active;
    /* native: the entries shown, in order (PE_*); the DS has CONTINUE and GO BACK (only once the
     * stage is not new). RESTART is added here (no sprite of its own in ac_fix_pause) */
    u8 ent[3];
    int n_ent;
    int vs;           /* Battle Play: no fades, the result is returned to main.c */
    int result;       /* ui_vs_pause_frame: 0 open, 1 resume, 2 restart, 3 exit */
    int fade_kind;    /* the fade the quit / restart waits for */
} PauseWork;
enum { PE_RESUME, PE_RESTART, PE_EXIT };

/* kept for main.c: the RESTART button is now composed from the pause sprites' own glyphs (below) */
void ui_pause_set_restart_label(const unsigned char *mask, int w, int h) { (void)mask; (void)w; (void)h; }

static PauseWork s_pause;
static int s_extra_pause;   /* ui_extra_pause_*: 1 open over the Extra boss, 2 quit chosen */

int PauseMenu_IsActive(void) { return s_pause.active; }

static void sfx(s32 arc, s32 id) {
    if (g_ui_hooks.sfx)
        g_ui_hooks.sfx(g_ui_hooks.ctx, arc, id);
}

/* PauseMenu_Destructor */
void PauseMenu_Destroy(void) {
    if (!s_pause.active)
        return;
    s_pause.active = 0;
    if (g_ui_hooks.music_pause)
        g_ui_hooks.music_pause(g_ui_hooks.ctx, 0);
}

static void PauseMenu_HighlightSelection(PauseWork *w) {
    /* the selected entry keeps its palette, the other one is darkened */
    (void)w;
}

static void pause_create(int alt, int vs) {
    PauseWork *w = &s_pause;
    u16 i, a, b, c;
    s32 lang;
    if (!vs) {
        if (g_ui_bright_main != 0)             /* gDisplayMain.unk48 */
            return;
        if (W.flags & 0x20)                    /* VS: the DS has no pause here (native: ui_vs_pause_open) */
            return;
        if (g_ui_bright_sub != 0)
            return;
        if (g_obj_stage.check_time == W.frame) /* data_022c4590.unk18 == gGameState.unk20 */
            return;
    }
    if (w->active)
        return;
    memset(w, 0, sizeof(*w));
    w->active = 1;
    w->vs = vs;
    if (g_ui_hooks.music_pause)                /* System_Freeze + pause players 3..9 */
        g_ui_hooks.music_pause(g_ui_hooks.ctx, 1);
    /* StoryProgress_IsStageNew(): the menus module via g_ui_hooks.stage_new */
    if (g_ui_hooks.stage_new)
        G.stage_new = (u8)(g_ui_hooks.stage_new(g_ui_hooks.ctx) != 0);
    if (vs)
        G.stage_new = 0;
    /* native entries: CONTINUE, RESTART (not in a special stage), GO BACK */
    w->ent[w->n_ent++] = PE_RESUME;
    if (!alt)
        w->ent[w->n_ent++] = PE_RESTART;
    /* port deviation (issue #10): GO BACK is offered on new stages too (the DS hides it while
     * StoryProgress_IsStageNew); the quit path is the same PauseMenu_QuitToMap */
    w->ent[w->n_ent++] = PE_EXIT;
    if (w->n_ent > 1)
        w->flags |= 2;
    if (alt) {
        w->flags &= ~2;
        w->flags |= 0x20;
        w->unk164 = 0x10;
        w->unk168 = 0x12;
        w->unk16C = 0x13;
        w->unk170 = 0x14;
    } else {
        w->unk164 = 0;
        w->unk168 = 0x37;
        w->unk16C = 0x38;
        w->unk170 = 0x39;
    }
    /* ObjAction_Load2dBAC: frame = ac_fix_pause_frame, the rest ac_fix_pause */
    UiSpr_Init(&w->spr[0], UI_RES_PAUSE_FRAME, 0, 0);
    UiSpr_Init(&w->spr[1], UI_RES_PAUSE, 0, 0);
    UiSpr_Init(&w->spr[2], UI_RES_PAUSE, 0, 0);
    UiSpr_Init(&w->spr[3], UI_RES_PAUSE, 0, 0);
    b = 2;
    a = 3;
    if (W.mode == 2 || W.mode == 4 || vs)
        a++;
    lang = ui_lang();
    b += (u16)(lang * 3);
    a += (u16)(lang * 3);
    UiSpr_SetAnimation(&w->spr[2], b);
    UiSpr_SetAnimation(&w->spr[3], a);
    c = 0;
    if (lang > 3)
        c++;
    UiSpr_SetAnimation(&w->spr[1], c);
    for (i = 0; i < 4; i++)
        UiSpr_ProcessAnimation(&w->spr[i]);
    w->pos[0].x = 0x6000;
    w->pos[0].y = 0x6000;
    if (w->flags & 2) {
        w->pos[1].x = 0x6000;
        w->pos[1].y = 0x4000;
        w->max = (s16)(w->n_ent - 1);
        PauseMenu_HighlightSelection(w);
    } else {
        w->pos[1].x = 0x6000;
        w->pos[1].y = 0x5800;
        w->max = 0;
    }
    w->flags |= 0x18;
    sfx(w->unk164, w->unk168);
}
void PauseMenu_Create(int alt) { pause_create(alt, 0); }

/* three entries: the panel is taller by 7 px and the buttons are 13 px apart */
static int pause_extra(const PauseWork *w) { return w->n_ent > 2 ? 0x700 : 0; }

/* RESTART: ac_fix_pause has no sprite for it. The button is the RETOUR button (62 x 11, DS slot of the
 * other entries) with its label box rebuilt from the pause sprites' own glyphs (R E T from RETOUR,
 * A S from ATRAS, 5 px high, 1 px apart): '.' clear, '#' black, 'W' white, 'b' blue, 'g' grey.
 * Dimmed (not selected) like the sprites: every colour through ui_variant_pixel(UI_VAR_DIM). */
static const char k_restart[11][63] = {
    ".....####################################################.....",
    "....#WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWg#....",
    "...#Wbbbbbbbb###################################bbbbbbbbbg#...",
    "..#Wbbbbbbbbb##WWW##WWW##WWW#WWW##WW##WWW##WWW##bbbbbbbbbbg#..",
    ".#Wbbbbbbbbbb##W##W#W###W#####W##W##W#W##W##W###bbbbbbbbbbbg#.",
    "#Wbbbbbbbbbbb##WWW##WWW##WW###W##WWWW#WWW###W###bbbbbbbbbbbbg#",
    ".#Wbbbbbbbbbb##W#W##W######W##W##W##W#W#W###W###bbbbbbbbbbbg#.",
    "..#Wbbbbbbbbb##W##W#WWW#WWW###W##W##W#W##W##W###bbbbbbbbbbg#..",
    "...#Wbbbbbbbb###################################bbbbbbbbbg#...",
    "....#WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWg#....",
    ".....####################################################....."
};
static u32 restart_col(char c, int dim) {
    static const u8 rgb[4][3] = {{0, 0, 0}, {255, 255, 255}, {0, 90, 255}, {173, 173, 173}};
    int i = c == '#' ? 0 : c == 'W' ? 1 : c == 'b' ? 2 : 3;
    u16 p = (u16)(0x8000 | (rgb[i][0] >> 3) << 10 | (rgb[i][1] >> 3) << 5 | (rgb[i][2] >> 3));
    if (dim)
        p = ui_variant_pixel(p, UI_VAR_DIM);
    return 0xff000000u | (u32)(((p >> 10 & 31) << 3 | (p >> 12 & 7)) << 16) | (u32)(((p >> 5 & 31) << 3 | (p >> 7 & 7)) << 8) |
           (u32)((p & 31) << 3 | (p >> 2 & 7));
}
static void draw_restart(int y, int selected) {
    int r, c;
    for (r = 0; r < 11; r++)
        for (c = 0; c < 62; c++) {
            char ch = k_restart[r][c];
            int e = c;
            if (ch == '.')
                continue;
            while (e + 1 < 62 && k_restart[r][e + 1] == ch)
                e++;
            ui_emit_flat(UI_SP_SCREEN, (float)(101 + c), (float)(y + r), (float)(e - c + 1), 1, restart_col(ch, !selected));
            c = e;
        }
}

static void PauseMenu_Draw(PauseWork *w) {
    u16 i;
    if (w->trig != 0 && (w->flags & 2))
        w->flags &= ~0x18;
    switch (w->state) {
    case 0:
        w->state = 1;
        return;
    case 1:
        w->val = (s16)ObjShift_SetFromRef(w->val, 0xc00 + pause_extra(w), 0, 1, 0x800 + pause_extra(w), 0x200);
        if (w->val == 0xc00 + pause_extra(w)) {
            w->state = 2;
            w->flags &= ~0x18;
        }
        break;
    case 2:
        w->val = (s16)ObjShift_Set(w->val, 0x800 + pause_extra(w), 1, 0x400, 0x200);
        break;
    case 3:
        break;
    }
    for (i = 0; i < 4; i++) {
        w->spr[i].x = (s16)(w->pos[i].x >> 8);
        w->spr[i].y = (s16)(w->pos[i].y >> 8);
    }
    if (!(w->flags & 4)) {
        w->spr[0].y -= w->val >> 8;
        ui_emit_spr(&w->spr[0], UI_SP_SCREEN);
        w->spr[0].y += (w->val >> 8) * 2;
        ui_emit(&w->spr[0], UI_SP_SCREEN, 0x1000, 0x1000, UI_FLIP_V, 0xffffffff, 0); /* flags ^= 0x100 */
    }
    if (!(w->flags & 8)) {
        if (w->flags & 2)
            w->spr[1].y -= (w->val - 0x800) >> 8;

        ui_emit_spr(&w->spr[1], UI_SP_SCREEN);
    }
    if (w->flags & 0x10)
        return;
    if (!(w->flags & 2))
        return;
    {   /* the entries top to bottom: slot y of the DS buttons (CONTINUE 84, GO BACK 97; three: 77 / 90 / 103) */
        int k, three = w->n_ent > 2;
        for (k = 0; k < w->n_ent; k++) {
            int sel = w->sel == k, dy = k == 0 ? -w->mark[k] : w->mark[k];
            if (w->ent[k] == PE_RESTART) {
                draw_restart(three ? 90 + dy : 97 + dy, sel);
                continue;
            }
            {
                UiSpr *sp = &w->spr[w->ent[k] == PE_RESUME ? 2 : 3];
                sp->y = (s16)(sp->y + dy + (three ? (k == 0 ? -7 : 6) : 0));
                ui_emit(sp, UI_SP_SCREEN, 0x1000, 0x1000, 0, 0xffffffff, sel ? 0 : UI_VAR_DIM);
            }
        }
        if (w->mark[0] > 0)
            w->mark[0]--;
        if (w->mark[1] > 0)
            w->mark[1]--;
        if (w->mark[2] > 0)
            w->mark[2]--;
    }
}

/* PauseMenu_QuitToMap: SaveData_StoreLives + SceneChange_ToZoneMap / ZoneActSelect */
static void PauseMenu_QuitToMap(void) {
    G.save_lives[G.character == 1 ? 1 : 0] = (u8)W.lives;
    ui_request_exit(UI_EXIT_QUIT);
}

static void PauseMenu_Main_Quit(PauseWork *w) {
    if (BrightnessFade_IsDone()) {
        int restart = w->result == 2;
        PauseMenu_Destroy();
        if (restart && s_extra_pause) {
            s_extra_pause = 3;
            return;
        }
        if (restart) {
            /* native: the act again from its start (main.c loads the stage again; lives are kept) */
            ui_request_exit(UI_EXIT_RESTART);
            return;
        }
        if (s_extra_pause) {
            /* zone 8 act 2: ExtraBoss_Shutdown, Task_DestroyByTag(1..4),
             * SceneChange_ToPlayerSelectMenuMode0 (main.c / menus) */
            s_extra_pause = 2;
            return;
        }
        if (W.mode == 2) {
            ui_request_exit(UI_EXIT_TRY_AGAIN); /* StageExit_Create(PauseMenu_QuitToTryAgain, 3) */
            return;
        }
        /* zone 8 act 2 (extra boss) -> player select; special stage -> SpecialStage_RequestExit */
        PauseMenu_QuitToMap();
        return;
    }
    PauseMenu_Draw(w);
}

/* The pause menu over the Extra boss (ExtraBoss_State_Battle: START -> PauseMenu_Create(0)).
 * The boss runs outside a stage, so main.c drives the menu itself: ui_extra_pause_open() the
 * frame after boss_extra_paused() became 1, then ui_extra_pause_frame() every frame with
 * ui_draw_tr() in the TR list, until it returns 1 (CONTINUE / START / B: boss_extra_resume), 3 (RESTART,
 * native: the fight from its start) or 2 (GO BACK, after the fade: the original shuts the boss down and goes to the player select).
 * The entries show only when the extra story was cleared before (StoryProgress_IsStageNew, as
 * on the DS: the first attempt has no GO BACK). */
void ui_extra_pause_open(void) {
    W.zone = 8;
    W.act = 2;
    W.flags &= ~0x20u;
    if (g_obj_stage.check_time == W.frame)
        W.frame++;   /* the marker-time guard of PauseMenu_Create is about stages */
    g_ui_bright_main = g_ui_bright_sub = 0;
    BrightnessFade_Destroy();
    s_extra_pause = 1;
    PauseMenu_Create(0);
    if (!s_pause.active)
        s_extra_pause = 0;
}
int ui_extra_pause_frame(const InputState *in) {
    ui_cmd_reset();
    g_ui_layer = UI_LAYER_PAUSE;
    if (s_pause.active)
        PauseMenu_Main(in);
    BrightnessFade_Main();
    if (s_extra_pause == 2 || s_extra_pause == 3) {
        int r = s_extra_pause;
        s_extra_pause = 0;
        return r;
    }
    if (!s_pause.active) {
        s_extra_pause = 0;
        return 1;
    }
    return 0;
}

void PauseMenu_Main(const InputState *in) {
    PauseWork *w = &s_pause;
    u16 trig = ui_pad_bits(in->pressed);
    int moved;
    if (!w->active)
        return;
    w->trig = trig;
    if (w->quitting) {
        PauseMenu_Main_Quit(w);
        return;
    }
    if ((w->flags & 2) && (trig & 0xc0)) {
        moved = 0;
        if (trig & 0x40) {
            if (w->sel != 0)
                moved = 1;
            w->sel--;
            if (w->sel < 0)
                w->sel = 0;
        }
        if (trig & 0x80) {
            if (w->sel == 0)
                moved = 1;
            w->sel++;
            if (w->sel >= w->max)
                w->sel = w->max;
        }
        sfx(w->unk164, w->unk16C);
        w->mark[w->sel] = 2;
        if (moved)
            PauseMenu_HighlightSelection(w);
    }
    PauseMenu_Draw(w);
    if (trig & 1) {
        switch (w->ent[w->sel]) {
        case PE_RESUME:
            w->flags |= 1;
            break;
        case PE_RESTART:
            w->result = 2;
            if (w->vs)
                return;
            BrightnessFade_Create(4, 0x100);
            w->quitting = 1;
            return;
        case PE_EXIT:
            w->result = 3;
            if (w->vs)
                return;
            if (W.mode == 2)
                BrightnessFade_Create(4, 0x100);
            else
                BrightnessFade_Create(5, 0x100);
            w->quitting = 1;
            return;
        }
    }
    if (!(w->flags & 1) && !(trig & 0xa))
        return;
    sfx(w->unk164, w->unk168);
    PauseMenu_Destroy();
}

/* Battle Play (native: the DS has no pause in a Vs race). main.c opens the menu when a player
 * presses START, then calls ui_vs_pause_frame every frame with that player's pad (the pausing
 * player controls the menu); main.c draws the quads with ui_draw_tr in the TR list after the viewports. 0 open, 1 resume, 2 restart the
 * race, 3 exit. START / B resume as on the stage pause. No fades: the race loop acts at once. */
void ui_vs_pause_open(void) {
    g_ui_bright_main = g_ui_bright_sub = 0;
    pause_create(0, 1);
    s_pause.result = 0;
}
int ui_vs_pause_frame(const InputState *in) {
    int res;
    if (!s_pause.active)
        return 1;
    ui_cmd_reset();
    g_ui_layer = UI_LAYER_PAUSE;
    s_pause.result = 0;
    PauseMenu_Main(in);
    res = s_pause.result;
    if (res == 0 && !s_pause.active)
        res = 1;
    if (res) {
        PauseMenu_Destroy();
        ui_cmd_reset();
        return res;
    }
    return 0;   /* main.c draws the quads (ui_draw_tr) in the TR list */
}
void ui_vs_pause_draw(void) {
    if (!s_pause.active)
        return;
    ui_draw_tr();
    ui_cmd_reset();
}
