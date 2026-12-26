/*
 * Object rendering on the Dreamcast (KOS only): every object sprite is one
 * textured quad cut from the converted BAC atlas (tools/dreamcast/sprites/bac2dc.py):
 * PAL4 twiddled pages, the image's palette as a PVR palette row (a PaletteAnim
 * selects another row), ARGB1555 pages for images with more than 15 colours.  The animation state was
 * advanced in objects_update (StageObj_Draw2DEx animation part); this file
 * only places the current frame, like AnimatorSprite_Draw:
 *   unflipped  image top-left = position - origin
 *   H-flipped  mirrored about the origin (x = position - (w - origin_x))
 * Layering (Stage_InitDisplay priorities: BG2 layer A 0, BG0 3D 1, BG3 layer B 2, BG1 zone
 * BG 3; an OBJ is in front of a BG of the same priority): OAM priority (sprite flags bits
 * 17-18) picks a depth band between the layers main.c draws (1/w style, bigger = nearer):
 *   zone BG 0.0005 < OBJ prio 3 < layer B 0.001 < OBJ prio 2 < 3D layer (player, models,
 *   3D BACs, trails: ~0.0035..0.03) < OBJ prio 1 < layer A 10 < OBJ prio 0 < HUD (100+)
 * then OAM order inside the band (lower order in front).  Object models (objects_model_get)
 * are drawn here too (objects_draw_models), in the 3D layer.
 */
#include <kos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/render.h"
#include "../engine/pak.h"
#include "../engine/loading.h"
#include "../model/model.h"
#include "../player/dcp_model.h"
#include "../boss/boss.h"
#include "obj_internal.h"

/* the pages of a resource: PAL4 twiddled with one PVR palette row per palette
 * (atlas<N>.pt4 + palettes.bin), ARGB1555 for direct pages or when the palette
 * RAM is full (engine/render.c spr_atlas_load) */
int obj_draw_upload(ObjRes *r, const char *dir) {
    SprAtlas *a = (SprAtlas *)calloc(1, sizeof(SprAtlas));
    int ok;
    if (!a)
        return 0;
    ok = spr_atlas_load(a, dir, r->dspr, 0);
    r->atlas = a;
    return ok;
}

void obj_draw_release(ObjRes *r) {
    if (r->atlas) {
        spr_atlas_free((SprAtlas *)r->atlas);
        free(r->atlas);
        r->atlas = NULL;
    }
}

/* VRAM / palette rows held by the object sprites (budget probe) */
u32 objects_vram_used(void) {
    u32 n = 0;
    int s;
    for (s = 0; s < OBJ_BAC_COUNT; s++)
        if (g_obj.res[s].atlas)
            n += ((SprAtlas *)g_obj.res[s].atlas)->vram;
    return n;
}

/* depth band per OAM priority: base + (0x40 - order) * step (see the header) */
static const float k_zbase[4] = { 11.0f, 2.0f, 0.0011f, 0.00055f };
static const float k_zstep[4] = { 0.01f, 0.01f, 0.00003f, 0.000007f };
/* 3D BACs (Sprite3D, drawn in BG0 on the DS): about the player model's centre depth */
#define OBJ_Z_BAC3D 0.0058f
#define OBJ_ZSTEP_BAC3D 0.000003f
static int s_bac3d;   /* the object being drawn is a 3D BAC stand-in */
/* boss arenas (RLVL_FLAG_BOSS): the whole arena is the 3D layer (sky, floor models), the
 * sprites stay in front of it (bands 4.5 / 3.5 / 2.5 / 1.5 by priority) */
static const float k_zbase_boss[4] = { 4.5f, 3.5f, 2.5f, 1.5f };
static int s_boss;
/* semi-transparent OBJ: the stage's BLDALPHA blend (EVA ~ EVB) as vertex alpha */
#define OBJ_SEMITRANS_ARGB 0xa0ffffffu

/* a textured quad with free corners (rot-scale OAM), screen coordinates */
static void quad4(const Texture *t, int bank, pvr_list_t list, const float *xs, const float *ys, float u0, float v0,
                  float u1, float v1, float z, uint32_t argb) {
    pvr_poly_cxt_t cxt;
    pvr_poly_hdr_t hdr;
    pvr_vertex_t v __attribute__((aligned(32)));   /* pvr_prim: 8-byte aligned or dropped */
    pvr_poly_cxt_txr(&cxt, list, tex_txr_format(t, bank), t->w, t->h, t->ptr, PVR_FILTER_NONE);
    pvr_poly_compile(&hdr, &cxt);
    render_hdr_clip(&hdr);
    pvr_prim(&hdr, sizeof(hdr));
    u0 /= t->w; u1 /= t->w; v0 /= t->h; v1 /= t->h;
    v.flags = PVR_CMD_VERTEX; v.argb = argb; v.oargb = 0; v.z = z;
    v.x = xs[3]; v.y = ys[3]; v.u = u0; v.v = v1; pvr_prim(&v, sizeof(v)); /* bottom left  */
    v.x = xs[0]; v.y = ys[0]; v.u = u0; v.v = v0; pvr_prim(&v, sizeof(v)); /* top left     */
    v.x = xs[2]; v.y = ys[2]; v.u = u1; v.v = v1; pvr_prim(&v, sizeof(v)); /* bottom right */
    v.flags = PVR_CMD_VERTEX_EOL;
    v.x = xs[1]; v.y = ys[1]; v.u = u1; v.v = v0; pvr_prim(&v, sizeof(v)); /* top right    */
}

/* Water Palace (ZoneFx_Zone2_*TintedPalettes): below the water line the OBJ palette rows
 * 2..15 are tinted (r - 10, g - 1); rows 0 / 1 (rings, HUD) and the 3D layer (models, 3D
 * BACs, the boost ribbon) are not. Here: the vertex colour of the sprite part below the
 * line (objects_set_water_tint, set by the zone effects every frame). */
static float s_tint_y = 1e9f;
static uint32_t s_tint_argb = 0xffffffffu;
static int s_tint_on;
void objects_set_water_tint(float y, uint32_t argb) {
    s_tint_y = y;
    s_tint_argb = argb;
}
static uint32_t tint_mul(uint32_t a, uint32_t t) {
    uint32_t r = ((a >> 16) & 0xff) * ((t >> 16) & 0xff) / 255, g = ((a >> 8) & 0xff) * ((t >> 8) & 0xff) / 255;
    uint32_t b = (a & 0xff) * (t & 0xff) / 255;
    return (a & 0xff000000u) | r << 16 | g << 8 | b;
}
/* draw_sprite_world_pal with the part below the water line tinted (vflip: the quad's top
 * row is texture row v1) */
static void spr_quad(const Texture *t, int bank, pvr_list_t list, float x0, float y0, float w, float h, float u0,
                     float v0, float u1, float v1, int flip, float z, uint32_t argb) {
    float cut;
    if (!s_tint_on || y0 + h <= s_tint_y) {
        draw_sprite_world_pal(t, bank, list, x0, y0, w, h, u0, v0, u1, v1, flip, z, argb);
        return;
    }
    if (y0 >= s_tint_y) {
        draw_sprite_world_pal(t, bank, list, x0, y0, w, h, u0, v0, u1, v1, flip, z, tint_mul(argb, s_tint_argb));
        return;
    }
    cut = s_tint_y - y0;
    if (flip & 2) {
        draw_sprite_world_pal(t, bank, list, x0, y0, w, cut, u0, v1 - cut, u1, v1, flip, z, argb);
        draw_sprite_world_pal(t, bank, list, x0, y0 + cut, w, h - cut, u0, v0, u1, v1 - cut, flip, z,
                              tint_mul(argb, s_tint_argb));
    } else {
        draw_sprite_world_pal(t, bank, list, x0, y0, w, cut, u0, v0, u1, v0 + cut, flip, z, argb);
        draw_sprite_world_pal(t, bank, list, x0, y0 + cut, w, h - cut, u0, v0 + cut, u1, v1, flip, z,
                              tint_mul(argb, s_tint_argb));
    }
}

/* 3D BAC sprites (Model_InitSprite3D / Model_DrawSprite3D, section at the end of the file):
 * while s_3d.on, draw_spr_at places the frame as a quad in the 3D layer */
static struct {
    int on;
    int boss;           /* boss arena: world coordinates under the boss camera, else the stage camera */
    int arena;          /* boss arena rings: BossArena_ArcToCirclePos circle (1..3), 0 = plane z */
    int flip_invert;    /* StageObj_Draw3DEx: a 3D sprite is H-flipped when the object is not (flags ^= 1) */
    int persp;          /* disp_flags 0x200: off-axis frustum centred on the sprite */
    s32 z;              /* depth (24.8 px) */
    float scale;        /* base scale (RingEffect3D 0.5) */
    int rot;            /* disp_flags 0x100: StageObj_Draw3DEx builds R from the object's angles */
    int billboard;      /* the arena rings: RingManager_Create sets matrix op 0x14 (SetCameraRotBillboard) */
    u16 rx, ry, rz;     /* DS angles: RotX(rx) * RotY(ry) * RotZ(rz) (rz = -(angle + grav_rot) << 8) */
    float scx, scy;     /* R's x / y scale (obj @0x44 / @0x46) */
} s_3d;
static const ObjSprite *spr3d_twin(const ObjSprite *s, ObjSprite *tmp);
static void spr3d_obj(const Obj *o); /* s_3d for an object (StageObj_Draw3DEx) */
static ObjRes *res3d_find(const char *id);
static void spr3d_emit(const Texture *t, int bank, pvr_list_t list, const DsprImage *img, s32 px, s32 py, int hf,
                       int vf, uint32_t argb);
static void draw_spr_at(const ObjSprite *s, pvr_list_t list, s32 px, s32 py, int vflip_extra) {
    const DsprImage *img = spr_image(s);
    const Texture *t;
    SprAtlas *a;
    int hf, vf, prio, order, bank, pal = -1, im;
    float x, y, x0, y0, z, u0, v0, u1, v1, tmp;
    /* AnimatorSprite flag 0x400 = OAM semi-transparent (attr0 mode 1): those sprites go to the
     * translucent list (obj_draw(PVR_LIST_TR_POLY)), all others to the punch-through list */
    int semi = (s->flags & 0x400) != 0;
    uint32_t argb = semi ? OBJ_SEMITRANS_ARGB : 0xffffffff;
    if (img == NULL || s->hidden || semi != (list == PVR_LIST_TR_POLY))
        return;
    a = (SprAtlas *)s->res->atlas;
    if (a == NULL || img->page >= a->n_pages)
        return;
    im = (int)(img - s->res->images);
    if (s->palanim && a->pal.blob && a->pal.image_row[im] == 0) {
        /* PaletteAnim: the row holds the palette of animation obj_palanim_anim() */
        int an = obj_palanim_anim(s->palanim);
        if (an >= 0 && an < a->pal.n_anims && a->pal.anim_pal[an] != SPRPAL_NONE)
            pal = a->pal.anim_pal[an];
    }
    bank = spr_atlas_bank(a, im, pal);
    t = &a->tex[img->page];
    if (t->ptr == NULL)
        return;
    hf = (s->flags & SPR_HFLIP) != 0;
    vf = ((s->flags & SPR_VFLIP) != 0) ^ vflip_extra;
    if (s_3d.on) { /* Model_DrawSprite3D: the frame as a quad in the 3D layer */
        spr3d_emit(t, bank, list, img, px, py, hf ^ s_3d.flip_invert, vf, argb);
        return;
    }
    x = (float)px;
    y = (float)py;
    if (s->screen) {
        x += g_cam_x;
        y += g_cam_y;
        if (s->res == &g_obj.res[OBJ_BAC_DEC_CLOUD_W])
            y += VIEW_H - 192.0f;   /* the clouds stand on the DS screen's bottom edge: on the window's here */
    }
    x0 = hf ? x - (img->w - img->origin_x) : x - img->origin_x;
    y0 = vf ? y - (img->h - img->origin_y) : y - img->origin_y;
    prio = (int)((s->flags >> 17) & 3);
    order = s->order > 0x3f ? 0x3f : s->order;
    if (s_boss)
        z = k_zbase_boss[prio] + (0x40 - order) * 0.01f;
    else if (s_bac3d)
        z = OBJ_Z_BAC3D + (0x40 - order) * OBJ_ZSTEP_BAC3D;
    else
        z = k_zbase[prio] + (0x40 - order) * k_zstep[prio];
    if (s->rotscale) {
        /* AnimatorSprite_DrawRotScale: rotate / scale about the sprite position */
        float a = (float)s->rot * (6.2831853f / 256.0f), c = fcos(a), sn = fsin(a);
        float sx = (float)s->sx / 4096.0f, sy = (float)s->sy / 4096.0f, xs[4], ys[4], cx[4], cy[4];
        int i;
        cx[0] = x0 - x; cy[0] = y0 - y;
        cx[1] = x0 + img->w - x; cy[1] = y0 - y;
        cx[2] = x0 + img->w - x; cy[2] = y0 + img->h - y;
        cx[3] = x0 - x; cy[3] = y0 + img->h - y;
        for (i = 0; i < 4; i++) {
            float rx = cx[i] * sx, ry = cy[i] * sy;
            xs[i] = VIEW_OX + (x + rx * c - ry * sn - g_cam_x) * VIEW_SCALE;
            ys[i] = VIEW_OY + (y + rx * sn + ry * c - g_cam_y) * VIEW_SCALE;
        }
        u0 = (float)img->x; v0 = (float)img->y; u1 = (float)(img->x + img->w); v1 = (float)(img->y + img->h);
        if (hf) { tmp = u0; u0 = u1; u1 = tmp; }
        if (vf) { tmp = v0; v0 = v1; v1 = tmp; }
        if (s_tint_on && y > s_tint_y)   /* rot-scale: the sprite position decides */
            argb = tint_mul(argb, s_tint_argb);
        quad4(t, bank, list, xs, ys, u0, v0, u1, v1, z, argb);
        return;
    }
    if (s->ppos != NULL) { /* StageObj_DrawSpriteAlt: piece 0 offset (one-piece frames) */
        x0 += (float)(s->ppos[0][0] >> 8);
        y0 += (float)(s->ppos[0][1] >> 8);
    }
    spr_quad(t, bank, list, x0, y0, (float)img->w, (float)img->h, (float)img->x, (float)img->y,
             (float)(img->x + img->w), (float)(img->y + img->h), hf | (vf << 1), z, argb);
}
static void draw_spr(const ObjSprite *s, pvr_list_t list, s32 px, s32 py, int vflip_extra) {
    int i;
    if (s->multi != NULL && s->n_multi > 1) { /* Rope_Draw: the same frame at every rope point */
        for (i = 0; i < s->n_multi; i++)
            draw_spr_at(s, list, s->multi[i][0], s->multi[i][1], vflip_extra);
        return;
    }
    draw_spr_at(s, list, px, py, vflip_extra);
}

int g_obj_model_sprites = 1; /* objects_set_model_sprites */
static int is_model(const Obj *o) { return o->model != NULL || (o->kind == OBJK_GIMMICK && o->prm && o->prm->type == 0x7a); }
static int model_ready(const Obj *o);
/* the main sprite: the stand-in of a model is drawn while g_obj_model_sprites or when its
 * model is not loaded; a 3D BAC (no Sprite3D renderer) is always drawn as its 2D BAC, in
 * the 3D layer; otherwise AnimatorSprite flag 0x80000 hides it */
static int obj_spr_drawn(const Obj *o) {
    if (is_model(o))
        return g_obj_model_sprites || !model_ready(o);
    if (o->bac3d)
        return 1;
    return !(o->spr.flags & 0x80000);
}
void objects_set_model_sprites(int on) { g_obj_model_sprites = on; }
static int s_draw_view = -1;   /* Battle Play: the player slot (0 / 1) of the viewport drawn, -1 single view */
void objects_set_draw_view(int i) { s_draw_view = i; }

static void draw_trails(void);
static ObjSprite s_ring3d;
static int s_ring3d_ok;
static void spr3d_tick(int list);
static int spr3d_arena(void);
static void spr3d_draw_fx(int list);
void obj_draw(int list) {
    Obj *o;
    int i, vf;
    s32 x, y;
    const ObjSprite *s;
    if (!g_obj.hdr)
        return;
    s_boss = (g_obj.hdr->flags & RLVL_FLAG_BOSS) != 0;
    spr3d_tick(list); /* once per game frame: the 3D sprites' own animations, statistics */
    for (o = g_obj.head; o; o = o->next) {
        if (!o->used || (o->h.obj_flags & 4))
            continue;
        /* the ring sparkles (ring BAC: OBJ rows 0 / 1) and 3D stand-ins stay untinted */
        s_tint_on = s_tint_y < 1e8f && !o->bac3d && !is_model(o) && !(o->has_spr && o->spr.res == &g_obj.res[OBJ_BAC_RING]);
        s_bac3d = 0;
        if (o->has_sprA)
            draw_spr(&o->sprA, (pvr_list_t)list, o->sprA.x, o->sprA.y, 0);
        s_bac3d = o->bac3d != 0;
        if (s_bac3d) /* StageObj_Load3dBAC + StageObj_Draw3DEx: the frame in the 3D layer */
            spr3d_obj(o);
        /* StageObj_Draw2DEx: with a model (@0x124/@0x128, "busy") the main sprite is
         * not drawn; the model view stands for it (objects_model_get) */
        if (o->has_spr && obj_spr_drawn(o)) {
            ObjSprite tw;
            /* bac3d 2: the DS draws the 3D BAC loaded next to the 2D one (spr0 hidden) */
            const ObjSprite *ds = o->bac3d == 2 ? spr3d_twin(&o->spr, &tw) : &o->spr;
            if (o->has_vs_alt && s_draw_view >= 0 && !(o->vs_touched & (1 << s_draw_view)))
                ds = &o->vs_alt;   /* Battle Play: this viewport's player has not taken the marker */
            draw_spr(ds, (pvr_list_t)list, o->spr.x, o->spr.y, 0);
        }
        s_3d.on = 0;
        s_3d.rot = 0;
        for (i = 0; i < o->n_xspr; i++) { /* extra sprite pairs (Mine, Cargo): every recorded point */
            const ObjSprite *xs = o->xspr[i];
            int k;
            if (xs == NULL || xs->res == NULL)
                continue;
            if (xs->multi != NULL) {
                for (k = 0; k < xs->n_multi; k++)
                    draw_spr_at(xs, (pvr_list_t)list, xs->multi[k][0], xs->multi[k][1], 0);
            } else {
                draw_spr_at(xs, (pvr_list_t)list, xs->x, xs->y, 0);
            }
        }
    }
    s_bac3d = 0;
    s_tint_on = 0;   /* rings, ring sparkles, the ribbon: not tinted */
    if (list == PVR_LIST_TR_POLY)
        draw_trails();
    s = ring_draw_sprite();
    if (s_boss) {
        /* RingManager_DrawRing3D / DrawRingArena1..3: boss-arena rings are 3D sprites
         * (ac_itm_ring3d animation 0) at (x, -y, 0) or on the arena circle; the sparkles
         * (RingManager_SpawnEffect3D / Arena: RingEffect3D) likewise */
        s_3d.on = 1;
        s_3d.boss = 1;
        s_3d.arena = spr3d_arena();
        s_3d.flip_invert = 0;
        s_3d.persp = 0;
        s_3d.z = 0;
        s_3d.scale = 0.5f;   /* RingManager_Create: unkBC = unkC0 = unkC4 = 0x800; RingEffect3D_Create: 0x800 */
        s_3d.rot = 0;
        if (s_ring3d_ok)
            s = &s_ring3d;
    }
    s_3d.billboard = s_boss;
    for (i = 0; i < ring_draw_count(); i++)
        if (ring_draw_get(i, &x, &y, &vf))
            draw_spr(s, (pvr_list_t)list, x >> 8, y >> 8, vf);
    s_3d.billboard = 0;
    for (i = 0; i < ring_fx_max(); i++)
        if (ring_fx_get(i, &s))
            draw_spr(s, (pvr_list_t)list, s->x, s->y, 0);
    s_3d.on = 0;
    spr3d_draw_fx(list);
}

/* EffTrail_Draw: flat-shaded quads at the 3D layer's depth (just behind the player model, ~0.006),
 * polygon alpha a / 31 (objects_trail_quads) */
static void draw_trails(void) {
    ObjTrailQuad q[24];
    pvr_poly_cxt_t cxt;
    pvr_poly_hdr_t hdr;
    pvr_vertex_t v __attribute__((aligned(32)));   /* pvr_prim: 8-byte aligned or dropped */
    int n = objects_trail_quads(q, 24), i, k;
    static const int order[4] = { 0, 1, 2, 3 };
    if (n <= 0)
        return;
    pvr_poly_cxt_col(&cxt, PVR_LIST_TR_POLY);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&hdr, &cxt);
    render_hdr_clip(&hdr);
    pvr_prim(&hdr, sizeof(hdr));
    for (i = 0; i < n; i++) {
        u16 c = q[i].bgr555;
        uint32_t r = (c & 0x1f) * 255 / 31, g = ((c >> 5) & 0x1f) * 255 / 31, b = ((c >> 10) & 0x1f) * 255 / 31;
        v.argb = ((uint32_t)q[i].alpha * 255 / 31) << 24 | r << 16 | g << 8 | b;
        v.oargb = 0;
        v.z = 0.0055f;
        v.u = v.v = 0.0f;
        for (k = 0; k < 4; k++) {
            v.flags = k == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            v.x = VIEW_OX + ((float)q[i].x[order[k]] / 256.0f - g_cam_x) * VIEW_SCALE;
            v.y = VIEW_OY + ((float)q[i].y[order[k]] / 256.0f - g_cam_y) * VIEW_SCALE;
            pvr_prim(&v, sizeof(v));
        }
    }
}

void objects_draw(void) { obj_draw(PVR_LIST_PT_POLY); }
/* the semi-transparent sprites (player effects): call inside the translucent list */
void objects_draw_tr(void) { obj_draw(PVR_LIST_TR_POLY); }

/* ================================================================ object models
 * StageObj_Draw3DEx + Model_Draw for the objects_model_get views (StageObj_LoadModelSimple
 * blocks: NNS_G3dDraw1Mat1Shp, one material + one shape each, no node matrices):
 *   trans = (screen x, -screen y, z) of the object (Camera_WorldToScreen), rot = the
 *   object's 3x3 matrix, base scale = its scale: v' = v * S * R + T, under the stage camera
 *   (BossCamera fixed perspective); disp_flags 0x200 = the off-axis frustum centred on the
 *   object (dcm_camera_stage_offaxis, as for the player).  Lights: the stage vectors
 *   (Draw3DEx without flag 0x800) and the stage light colours.
 * The models are read from /cd/models/<id>.dcm by objects_models_prepare (outside the PVR
 * lists: the texture upload) and kept until the object data changes (next stage). */
#define OM_MAX 10
#define OM_MAX_MATS 32
typedef struct {
    const char *id;       /* ObjModelView.model (static strings) */
    int state;            /* 0 empty, 1 loaded, -1 missing */
    void *data;
    dcm_model_t m;
    dcm_mtx_t *pal;       /* bind pose palette (identity joints) */
} ObjModelSlot;
static ObjModelSlot s_om[OM_MAX];
static const void *s_om_hdr;
static u32 s_om_tris, s_om_views;   /* statistics (objects_models_stats) */

static void om_free_all(void) {
    int i;
    for (i = 0; i < OM_MAX; i++) {
        if (s_om[i].state == 1) {
            dcm_model_free(&s_om[i].m);
            free(s_om[i].data);
            free(s_om[i].pal);
        }
        memset(&s_om[i], 0, sizeof(s_om[i]));
    }
}
static void res3d_free_all(void);
void objects_models_free(void) {
    om_free_all();
    s_om_hdr = NULL;
    res3d_free_all(); /* and the 3D BACs (3D sprite section) */
}

static ObjModelSlot *om_find(const char *id) {
    int i;
    for (i = 0; i < OM_MAX; i++)
        if (s_om[i].state != 0 && (s_om[i].id == id || strcmp(s_om[i].id, id) == 0))
            return &s_om[i];
    return NULL;
}

static void *om_read(const char *path, uint32_t *size) {
    void *pb;
    file_t f;
    uint8_t *b;
    switch (pak_load(path, &pb, size)) {
    case PAK_FOUND: return pb;
    case PAK_MISSING: return NULL;
    default: break;
    }
    f = fs_open(path, O_RDONLY);
    if (f == FILEHND_INVALID)
        return NULL;
    *size = fs_total(f);
    b = memalign(32, *size ? *size : 4);
    if (b && loading_read(f, b, *size) != (ssize_t)*size) {
        free(b);
        b = NULL;
    }
    fs_close(f);
    return b;
}

static ObjModelSlot *om_load(const char *id) {
    char path[128];
    uint32_t size = 0;
    ObjModelSlot *s = NULL;
    int i;
    for (i = 0; i < OM_MAX && s == NULL; i++)
        if (s_om[i].state == 0)
            s = &s_om[i];
    if (s == NULL)
        return NULL;
    s->id = id;
    s->state = -1;
    snprintf(path, sizeof(path), "/cd/models/%s.dcm", id);
    s->data = om_read(path, &size);
    if (s->data == NULL || dcm_model_load(&s->m, s->data, size, 1) != 0) {
        printf("objects: model %s missing\n", id);
        free(s->data);
        s->data = NULL;
        return s;
    }
    s->pal = (dcm_mtx_t *)malloc(sizeof(dcm_mtx_t) * (s->m.hdr->num_palette ? s->m.hdr->num_palette : 1));
    if (s->pal == NULL || s->m.hdr->num_materials > OM_MAX_MATS || s->m.hdr->num_joints > DCM_MAX_JOINTS) {
        dcm_model_free(&s->m);
        free(s->data);
        free(s->pal);
        s->data = NULL;
        s->pal = NULL;
        return s;
    }
    /* NNS_G3dDraw1Mat1Shp draws the shape's vertices as stored, with no node matrix: an identity palette
     * (the bind pose would add the joint transforms; eff_barrier's shells are modelled 5 units below
     * their joints, which lifted the shield by 16 px) */
    for (i = 0; i < (s->m.hdr->num_palette ? s->m.hdr->num_palette : 1); i++)
        dcm_mtx_identity(&s->pal[i]);
    s->state = 1;
    printf("objects: model %s loaded (%u bytes, vram free %lu)\n", id, (unsigned)size, (unsigned long)render_vram_free());
    return s;
}

/* call once per frame outside the PVR lists, before objects_draw_models (also on boss
 * arenas: it loads their 3D BAC sprites) */
static void spr3d_prepare(void);
void objects_models_prepare(void) {
    ObjModelView v;
    int i, n;
    spr3d_prepare();
    if (g_obj.hdr != s_om_hdr) { /* a new stage: the previous stage's models go */
        om_free_all();
        s_om_hdr = g_obj.hdr;
        if (g_obj.hdr && g_obj.lv_obj) {
            /* every model the stage's objects can show, now (the first call is in the stage
             * load, under the loading ring), not when the object first appears: a load in a
             * game frame took 13-22 ms (z23, z32 in Flycast).  gMapObjectCreateTable types of
             * the StageObj_LoadModelSimple objects (obj_manager.c obj_create_fn) */
            u32 k;
            for (k = 0; k < g_obj.hdr->num_objects; k++) {
                const char *a = NULL, *b = NULL;
                switch (g_obj.lv_obj[k].type) {
                case 0x7a: a = "mod__gmk_rope_c__gmk_rope_c01"; b = "mod__gmk_rope_c__gmk_rope_c02"; break;   /* RopeC */
                case 0x82: a = "mod__gmk_wheel__gmk_wheel"; break;   /* Wheel2D */
                case 0x8a: a = "mod__gmk_hand__gmk_hand"; break;     /* Hand2d */
                case 0x8b: a = "mod__gmk_table__gmk_table"; break;   /* GmkTable */
                case 0xae: a = "mod__gmk_slide__gmk_slide"; break;   /* CraneSlide */
                case 0xb5: a = "mod__gmk_glider__gmk_glider"; break; /* Glider */
                case 0xa8: case 0xed: case 0xee: a = "mod__gmk_crane__gmk_crane"; break;   /* Crane, CranePartED / EE */
                default: break;
                }
                if (a && om_find(a) == NULL)
                    om_load(a);
                if (b && om_find(b) == NULL)
                    om_load(b);
            }
        }
    }
    if (!g_obj.hdr)
        return;
    n = objects_model_count();
    for (i = 0; i < n; i++)
        if (objects_model_get(i, &v) && v.model && om_find(v.model) == NULL)
            om_load(v.model);
}

static int model_ready(const Obj *o) {
    const char *id = o->model;
    ObjModelSlot *s;
    if (id == NULL) /* RopeC */
        id = o->k.mdl.shape ? "mod__gmk_rope_c__gmk_rope_c02" : "mod__gmk_rope_c__gmk_rope_c01";
    s = om_find(id);
    return s != NULL && s->state == 1;
}

/* NNS_G3dDraw1Mat1Shp for the blocks in `shapes`: joint visibility + material alpha 0 pick
 * the converted draws (dcm_draw_t: material, shape, gating joint) of those shapes.
 * Returns 0 if a draw outside the set cannot be left out that way (drawn anyway). */
static int om_shape_filter(const dcm_model_t *m, u32 shapes, dcm_matstate_t *st, uint8_t *vis) {
    int d, nm = m->hdr->num_materials, nj = m->hdr->num_joints, ok = 1;
    uint8_t mat_on[OM_MAX_MATS];
    memset(mat_on, 0, sizeof(mat_on));
    memset(vis, 0, (size_t)nj);
    dcm_matstate_init(m, st);
    for (d = 0; d < m->hdr->num_draws; d++) {
        const dcm_draw_t *dr = &m->draws[d];
        if (dr->shape >= 32 || !(shapes >> dr->shape & 1))
            continue;
        mat_on[dr->material] = 1;
        if (dr->vis_node != 0xFFFF && dr->vis_node < nj)
            vis[dr->vis_node] = 1;
    }
    for (d = 0; d < nm; d++)
        if (!mat_on[d])
            st[d].alpha = 0;
    for (d = 0; d < m->hdr->num_draws; d++) {
        const dcm_draw_t *dr = &m->draws[d];
        int in = dr->shape < 32 && (shapes >> dr->shape & 1);
        int drawn = mat_on[dr->material] && st[dr->material].alpha != 0 && (dr->vis_node == 0xFFFF || dr->vis_node >= nj || vis[dr->vis_node]);
        if (!in && drawn)
            ok = 0;
    }
    return ok;
}

/* the model matrix and camera of one view (rep k), DS screen units; 0 = off screen */
static int om_place(const ObjModelView *v, const dcm_model_t *m, int k, dcm_mtx_t *mdl, dcm_camera_t *cam) {
    float sc[3], tx, ty, tz, r = 0.0f;
    int i, j;
    for (i = 0; i < 3; i++) {
        float a = m->hdr->bbox_min[i] < 0 ? -m->hdr->bbox_min[i] : m->hdr->bbox_min[i];
        float b = m->hdr->bbox_max[i] < 0 ? -m->hdr->bbox_max[i] : m->hdr->bbox_max[i];
        sc[i] = v->scale ? (float)v->scale[i] / 4096.0f : 1.0f;
        a = (a > b ? a : b) * (sc[i] < 0 ? -sc[i] : sc[i]);
        if (a > r)
            r = a;
    }
    r *= 1.7320508f; /* the bounding box's corner */
    tx = (float)v->x / 256.0f - g_cam_x;
    ty = (float)(v->y + k * v->rep_dy) / 256.0f - g_cam_y;
    tz = (float)v->z / 256.0f;
    if (W.objmgr & 0x100) {   /* StageObj_Draw3DEx: on the GmkTable z is a place on the deck */
        tz = (float)v->z / 1024.0f;
        ty += (float)((v->z * 0x80) >> 16);
    }
    if (tx + r < -32.0f || tx - r > VIEW_W + 32.0f || ty + r < -32.0f || ty - r > VIEW_H + 32.0f)
        return 0;
    ty = -ty;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            mdl->m[i][j] = sc[i] * (v->mtx ? (float)v->mtx[i * 3 + j] / 4096.0f : (i == j ? 1.0f : 0.0f));
    dcm_camera_stage(cam);
    if (v->persp)
        dcm_camera_stage_offaxis(cam, &tx, &ty);
    mdl->m[3][0] = tx;
    mdl->m[3][1] = ty;
    mdl->m[3][2] = tz;
    return 1;
}

/* every model view in this PVR list (call in OP, PT and TR, with the player model) */
void objects_draw_models(int list) {
    static dcm_matstate_t st[OM_MAX_MATS];
    static uint8_t vis[DCM_MAX_JOINTS];
    static int warned;
    const u16 *lc = dcp_model_stage_lights(g_dcp_world.zone, g_dcp_world.act);
    dcm_lights_t lights;
    dcm_draw_opts_t opts;
    ObjModelView v;
    int i, k, n;
    if (!g_obj.hdr || g_obj.hdr != s_om_hdr)
        return;
    dcm_lights_stage(&lights, 0);
    for (i = 0; i < lights.count && i < 3; i++) {
        lights.col[i][0] = (float)(lc[i] & 31) / 31.0f;
        lights.col[i][1] = (float)((lc[i] >> 5) & 31) / 31.0f;
        lights.col[i][2] = (float)((lc[i] >> 10) & 31) / 31.0f;
    }
    opts.list = list;
    opts.pt_list = PVR_LIST_PT_POLY;
    opts.alpha_scale = 255;
    if (list == PVR_LIST_OP_POLY)
        s_om_views = 0;
    n = objects_model_count();
    for (i = 0; i < n; i++) {
        ObjModelSlot *s;
        if (!objects_model_get(i, &v) || !v.visible || v.model == NULL)
            continue;
        s = om_find(v.model);
        if (s == NULL || s->state != 1)
            continue;
        if (!om_shape_filter(&s->m, v.shapes, st, vis) && !warned) {
            warned = 1;
            printf("objects: model %s: shapes %08lx not separable\n", v.model, (unsigned long)v.shapes);
        }
        if (v.mat >= 0 && v.mat < (int)s->m.hdr->num_materials && st[v.mat].alpha != 0)
            st[v.mat].alpha = (uint8_t)v.mat_alpha;
        for (k = 0; k < (v.reps > 0 ? v.reps : 1); k++) {
            dcm_mtx_t mdl;
            dcm_camera_t cam;
            if (!om_place(&v, &s->m, k, &mdl, &cam))
                continue;
            if (list == PVR_LIST_OP_POLY)
                s_om_views++;
            s_om_tris += (u32)dcm_draw_ex(&s->m, s->pal, &mdl, &cam, vis, &lights, &opts, st);
        }
    }
}

/* statistics: model views drawn in the last frame, PVR triangles since boot */
void objects_models_stats(u32 *views, u32 *tris) {
    if (views)
        *views = s_om_views;
    if (tris)
        *tris = s_om_tris;
}

/* ================================================================ 3D BAC sprites
 * Model_InitSprite3D / Model_DrawSprite3D: a BAC frame drawn by the 3D engine. Each OAM piece
 * is a textured quad in model space (1 unit = 1 px, y up): x from piece x - cell x, y from
 * cell y - piece y, so the composed frame (bac2dc.py: origin = -(piece - cell)) is one quad
 * from (-origin_x, origin_y) to (w - origin_x, origin_y - h); flag 0x80 mirrors x, 0x100 y.
 * Model_Draw places it: v' = v * S(base scale) * R + T, under
 *   - stages (StageObj_Draw3DEx): T = (screen x, -screen y, z), the stage camera, off-axis
 *     for disp_flags 0x200; the sprite is H-flipped when the object is not (flags ^= 1);
 *   - boss arenas: T = world (x, -y, z) under the boss camera (BossCamera); the rings
 *     (RingManager_DrawRing3D / DrawRingArena1..3) on the arena circle of zones 2..4.
 * Depth is the 3D layer's 1/w, so these sort with the player and the models. R is the
 * identity here (no object passes a sprite rotation to the draw side yet). */
/* BossArena_ArcToCirclePos (boss_core.c, boss_internal.h renames it) */
void boss_BossArena_ArcToCirclePos(s32 len, s32 b, s32 a, s32 *outX, s32 *outY, u16 *outAng);
static u32 s_3d_quads, s_3d_quads_last, s_3d_frame;

static void spr3d_emit(const Texture *t, int bank, pvr_list_t list, const DsprImage *img, s32 px, s32 py, int hf,
                       int vf, uint32_t argb) {
    static const s32 k_arena[4][2] = { { 0, 0 }, { 0x1152f0, 0x6cd988 }, { 0xf42f8, 0x5fe435 }, { 0x128fb8, 0x749fed } };
    dcm_camera_t cam;
    pvr_poly_cxt_t cxt;
    pvr_poly_hdr_t hdr;
    pvr_vertex_t v __attribute__((aligned(32)));   /* pvr_prim: 8-byte aligned or dropped */
    float tx, ty, tz, sc = s_3d.scale, qx[4], qy[4], qu[4], qv[4], ox[4], oy[4], oz[4], dx[4], dy[4], dz[4];
    int i;
    if (s_3d.boss) {
        if (s_3d.arena > 0 && s_3d.arena < 4) {
            s32 ax = 0, az = 0;
            boss_BossArena_ArcToCirclePos(k_arena[s_3d.arena][0], k_arena[s_3d.arena][1], (px << 8) << 4, &ax, &az, NULL);
            tx = (float)ax / 4096.0f;
            tz = (float)az / 4096.0f;
        } else {
            tx = (float)px;
            tz = (float)s_3d.z / 256.0f;
        }
        ty = -(float)py;
        boss_camera(&cam);
    } else {
        tx = (float)px - g_cam_x;
        ty = -((float)py - g_cam_y);
        tz = (float)s_3d.z / 256.0f;
        if (W.objmgr & 0x100) {   /* as om_place */
            tz = (float)s_3d.z / 1024.0f;
            ty -= (float)((s_3d.z * 0x80) >> 16);
        }
        dcm_camera_stage(&cam);
        if (s_3d.persp)
            dcm_camera_stage_offaxis(&cam, &tx, &ty);
    }
    /* corners TL, TR, BL, BR (image order) */
    qx[0] = qx[2] = (float)-img->origin_x;
    qx[1] = qx[3] = (float)(img->w - img->origin_x);
    qy[0] = qy[1] = (float)img->origin_y;
    qy[2] = qy[3] = (float)(img->origin_y - img->h);
    qu[0] = qu[2] = (float)img->x / t->w;
    qu[1] = qu[3] = (float)(img->x + img->w) / t->w;
    qv[0] = qv[1] = (float)img->y / t->h;
    qv[2] = qv[3] = (float)(img->y + img->h) / t->h;
    if (s_3d.rot) { /* v * R: R = RotX * RotY * RotZ * Scale(scx, scy, 1) (MTX_Rot*33_, row vectors) */
        float m[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, r[3][3], t[3][3], a, sn, cs;
        int k, j, l;
        for (k = 0; k < 3; k++) {
            u16 ang = k == 0 ? s_3d.rx : k == 1 ? s_3d.ry : s_3d.rz;
            if (ang == 0)
                continue;
            a = (float)ang * (6.2831853f / 65536.0f);
            sn = fsin(a);
            cs = fcos(a);
            memset(r, 0, sizeof(r));
            if (k == 0) { r[0][0] = 1; r[1][1] = cs; r[1][2] = sn; r[2][1] = -sn; r[2][2] = cs; }
            else if (k == 1) { r[1][1] = 1; r[0][0] = cs; r[0][2] = -sn; r[2][0] = sn; r[2][2] = cs; }
            else { r[2][2] = 1; r[0][0] = cs; r[0][1] = sn; r[1][0] = -sn; r[1][1] = cs; }
            for (j = 0; j < 3; j++)
                for (l = 0; l < 3; l++)
                    t[j][l] = m[j][0] * r[0][l] + m[j][1] * r[1][l] + m[j][2] * r[2][l];
            memcpy(m, t, sizeof(m));
        }
        for (i = 0; i < 4; i++) {
            float vx = (hf ? -qx[i] : qx[i]) * s_3d.scx, vy = (vf ? -qy[i] : qy[i]) * s_3d.scy;
            dx[i] = vx * m[0][0] + vy * m[1][0];
            dy[i] = vx * m[0][1] + vy * m[1][1];
            dz[i] = vx * m[0][2] + vy * m[1][2];
        }
    } else if (s_3d.boss && s_3d.billboard) {
        /* Model_MatrixOp_SetCameraRotBillboard (Model_TransposeRotBillboard): the rotation is the camera's
         * turned back with its y row (0, 1, 0): the quad's x runs along the camera's right axis, y stays
         * up, so a ring on the arena circle faces the camera however the camera has gone round it
         * (before this it kept the plane z = const and was seen edge-on from the side of the arena) */
        float rxw = cam.view.m[0][0], rzw = cam.view.m[2][0], rl = sqrtf(rxw * rxw + rzw * rzw);
        if (rl > 1e-4f) {
            rxw /= rl;
            rzw /= rl;
        } else {
            rxw = 1.0f;
            rzw = 0.0f;
        }
        for (i = 0; i < 4; i++) {
            float vx = hf ? -qx[i] : qx[i];
            dx[i] = vx * rxw;
            dy[i] = vf ? -qy[i] : qy[i];
            dz[i] = vx * rzw;
        }
    } else {
        for (i = 0; i < 4; i++) {
            dx[i] = hf ? -qx[i] : qx[i];
            dy[i] = vf ? -qy[i] : qy[i];
            dz[i] = 0.0f;
        }
    }
    for (i = 0; i < 4; i++) {
        float wx = tx + dx[i] * sc, wy = ty + dy[i] * sc, wz = tz + dz[i] * sc, e[3], c[4];
        int k;
        for (k = 0; k < 3; k++)
            e[k] = wx * cam.view.m[0][k] + wy * cam.view.m[1][k] + wz * cam.view.m[2][k] + cam.view.m[3][k];
        for (k = 0; k < 4; k++)
            c[k] = e[0] * cam.proj[0][k] + e[1] * cam.proj[1][k] + e[2] * cam.proj[2][k] + cam.proj[3][k];
        if (c[3] < cam.near_w)
            return; /* behind the near plane: the DS clips, the sprites here are small */
        ox[i] = cam.vp_x + (c[0] / c[3] + 1.0f) * 0.5f * cam.vp_w;
        oy[i] = cam.vp_y + (1.0f - c[1] / c[3]) * 0.5f * cam.vp_h;
        oz[i] = 1.0f / c[3];
    }
    if ((ox[0] < -64.0f && ox[1] < -64.0f && ox[2] < -64.0f && ox[3] < -64.0f) ||
        (ox[0] > 704.0f && ox[1] > 704.0f && ox[2] > 704.0f && ox[3] > 704.0f) ||
        (oy[0] < -64.0f && oy[1] < -64.0f && oy[2] < -64.0f && oy[3] < -64.0f) ||
        (oy[0] > 544.0f && oy[1] > 544.0f && oy[2] > 544.0f && oy[3] > 544.0f))
        return;
    pvr_poly_cxt_txr(&cxt, list, tex_txr_format(t, bank), t->w, t->h, t->ptr, PVR_FILTER_NONE);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&hdr, &cxt);
    render_hdr_clip(&hdr);
    pvr_prim(&hdr, sizeof(hdr));
    v.argb = argb;
    v.oargb = 0;
    { /* strip BL, TL, BR, TR */
        static const int ord[4] = { 2, 0, 3, 1 };
        for (i = 0; i < 4; i++) {
            int k = ord[i];
            v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            v.x = ox[k];
            v.y = oy[k];
            v.z = oz[k];
            v.u = qu[k];
            v.v = qv[k];
            pvr_prim(&v, sizeof(v));
        }
    }
    s_3d_quads++;
}

/* StageObj_Draw3DEx for a 3D sprite of object o: T from the sprite position (stage: screen,
 * boss arena: world, on the arena circle of zones 2..4 where the object lives on the arc:
 * the *_Spawn3D / FollowParentArena effects), depth @0x18, off-axis for disp 0x200, and
 * with disp 0x100: R = RotY(0) * RotX(-rot2 << 8) * RotY(-rot3 << 8) * RotZ(-rotZ << 8) *
 * Scale(obj @0x44 / @0x46), rotZ = angle (+ grav_rot @5). The sprite's H-flip is the 2D
 * rule (obj_draw2d_ex: disp 1 ^ 1), the same as Draw3DEx's for type 2 (flags ^= 1). */
static void spr3d_obj(const Obj *o) {
    s_3d.on = 1;
    s_3d.boss = s_boss;
    s_3d.arena = s_boss ? spr3d_arena() : 0;
    s_3d.flip_invert = 0;
    s_3d.persp = (o->h.disp_flags & 0x200) != 0;
    s_3d.z = o->h.z;
    s_3d.scale = 1.0f;
    s_3d.rot = (o->h.disp_flags & 0x100) != 0;
    if (s_3d.rot) {
        u8 rz = o->h.angle;
        if (o->h.grav_rot != 0)
            rz = (u8)(rz + o->h.grav_rot);
        s_3d.rx = (u16)-(o->h.rot2 << 8);
        s_3d.ry = (u16)-(o->h.rot3 << 8);
        s_3d.rz = (u16)(-rz << 8);
        s_3d.scx = o->scale_x != 0 ? (float)o->scale_x / 256.0f : 1.0f;
        s_3d.scy = o->scale_y != 0 ? (float)o->scale_y / 256.0f : 1.0f;
    }
}

/* the 3D BAC the DS loads next to an object's 2D BAC (StageObj_Load3dBAC, spr0 flag 0x80000):
 * same animation layout (anim3 < 0) or one 3D animation for one 2D one */
static const struct {
    const char *id2d, *id3d;
    int anim2d, anim3d;
} k_twin[] = {
    { "act__ac_ene_eggpawn", "act__ac_ene_eggpawn3d", -1, -1 },         /* EnemyPawnGroup drop-in */
    { "act__ac_ene_egg_bishop", "act__ac_ene_egg_bishop3d", -1, -1 },   /* (types 0 / 20, 7 / 21) */
    { "act__ac_gmk_rock", "act__ac_gmk_rock_3", -1, -1 },               /* Rock */
    { "act__ac_gmk_bubble", "act__ac_gmk_bubble_3d", -1, -1 },          /* Bubble3D */
    { "act__ac_fix_moji", "act__ac_fix_moji3d", -1, -1 },               /* FixMoji3D (digits 0..9) */
    { "act__ac_eff_kemuri_brake", "act__ac_eff_kemuri_brake3d", -1, -1 },     /* EffBrakeSmoke3D */
    { "act__ac_eff_kemuri_spin01", "act__ac_eff_kemuri_spin01_3d", -1, -1 },  /* EffSpinSmoke1_3D */
    { "act__ac_eff_kemuri_spin02", "act__ac_eff_kemuri_spin02_3d", -1, -1 },  /* EffSpinSmoke2_3D */
    { "act__ac_eff_boost", "act__eff_b_jet_3d", 9, 0 },                 /* EffBoostJet3D */
};
static int twin_index(const ObjSprite *s) {
    int i;
    if (s->res == NULL)
        return -1;
    for (i = 0; i < (int)(sizeof(k_twin) / sizeof(k_twin[0])); i++)
        if (!strcmp(s->res->id, k_twin[i].id2d) && (k_twin[i].anim2d < 0 || k_twin[i].anim2d == s->anim))
            return i;
    return -1;
}
/* the 2D sprite's animation state shown with the 3D BAC's frames (the layouts match), or the
 * 2D sprite itself when the 3D BAC is not loaded */
static const ObjSprite *spr3d_twin(const ObjSprite *s, ObjSprite *tmp) {
    static ObjRes *k_res[sizeof(k_twin) / sizeof(k_twin[0])];
    const ObjRes *r3;
    int i = twin_index(s), a3, f;
    if (i < 0)
        return s;
    if (k_res[i] == NULL || k_res[i]->id[0] == 0 || strcmp(k_res[i]->id, k_twin[i].id3d))
        k_res[i] = res3d_find(k_twin[i].id3d);
    r3 = k_res[i];
    if (r3 == NULL || s->anim >= s->res->n_anims)
        return s;
    a3 = k_twin[i].anim3d >= 0 ? k_twin[i].anim3d : s->anim;
    if (a3 >= r3->n_anims || r3->anims[a3].frame_count == 0)
        return s;
    f = (int)s->cur - (int)s->res->anims[s->anim].first_frame;
    if (f < 0)
        f = 0;
    if (f >= r3->anims[a3].frame_count)
        f = r3->anims[a3].frame_count - 1;
    *tmp = *s;
    tmp->res = r3;
    tmp->anim = (u16)a3;
    tmp->cur = (u16)(r3->anims[a3].first_frame + f);
    tmp->palanim = 0;
    return tmp;
}

/* boss arena ring circle (RingManager_Create: zone 2 Arena1, 3 Arena2, 4 Arena3, else plane) */
static int spr3d_arena(void) {
    int z = g_dcp_world.zone;
    return z >= 1 && z <= 3 ? z : 0;
}

/* ---------------------------------------- 3D effects (task-less pool)
 * The StageObj_Load3dBAC effects that only play an animation at a point and end with it
 * (EffWater3D, the boss-arena player effects ...): objects_fx3d_spawn. */
#define FX3D_MAX 24
#define FX3D_RES_MAX 16
static struct {
    ObjRes res;
    int st; /* 1 loaded, -1 missing */
} s_fxres[FX3D_RES_MAX];
static struct {
    int used;
    ObjSprite spr;
    s32 x, y, z; /* 24.8: world (boss arena) or stage position */
    int boss, persp;
    float scale;
} s_fx3d[FX3D_MAX];
static ObjRes s_res_ring3d;
static int s_res_ring3d_st; /* 0 not tried, 1 loaded, -1 missing */
static const void *s_3d_hdr;
static u32 s_fx3d_spawned;

static int res3d_load(ObjRes *r, int *st, const char *id) {
    if (*st == 0) {
        *st = obj_res_load(r, g_obj.spr_dir, g_obj.obj_dir, id) == 0 && r->atlas ? 1 : -1;
        printf("objects: 3D BAC %s %s\n", id, *st > 0 ? "loaded" : "missing");
    }
    return *st > 0;
}
/* a 3D BAC by id, loaded on first use (outside the PVR lists: spawns come from updates) */
static ObjRes *res3d_get(const char *id) {
    int i;
    for (i = 0; i < FX3D_RES_MAX; i++)
        if (s_fxres[i].st != 0 && !strcmp(s_fxres[i].res.id, id))
            return s_fxres[i].st > 0 ? &s_fxres[i].res : NULL;
    for (i = 0; i < FX3D_RES_MAX && s_fxres[i].st != 0; i++)
        ;
    if (i == FX3D_RES_MAX)
        return NULL;
    res3d_load(&s_fxres[i].res, &s_fxres[i].st, id);
    if (s_fxres[i].st < 0)
        strncpy(s_fxres[i].res.id, id, sizeof(s_fxres[i].res.id) - 1); /* remember the miss */
    return s_fxres[i].st > 0 ? &s_fxres[i].res : NULL;
}
/* a loaded 3D BAC (no load: draw time) */
static ObjRes *res3d_find(const char *id) {
    int i;
    for (i = 0; i < FX3D_RES_MAX; i++)
        if (s_fxres[i].st > 0 && !strcmp(s_fxres[i].res.id, id))
            return &s_fxres[i].res;
    return NULL;
}
static void res3d_free_all(void) {
    int i;
    if (s_res_ring3d_st > 0)
        obj_res_free(&s_res_ring3d);
    s_res_ring3d_st = 0;
    s_ring3d_ok = 0;
    for (i = 0; i < FX3D_RES_MAX; i++)
        if (s_fxres[i].st > 0)
            obj_res_free(&s_fxres[i].res);
    memset(s_fxres, 0, sizeof(s_fxres));
    memset(s_fx3d, 0, sizeof(s_fx3d));
}

/* outside the PVR lists, every stage (objects_models_prepare): the 3D BACs of a boss arena */
static void spr3d_prepare(void) {
    if (g_obj.hdr != s_3d_hdr) {
        res3d_free_all();
        s_3d_hdr = g_obj.hdr;
    }
    if (g_obj.hdr) { /* the 3D BACs of the live bac3d 2 objects (they appear in updates) */
        const Obj *o;
        for (o = g_obj.head; o; o = o->next) {
            int k;
            if (!o->used || o->bac3d != 2 || !o->has_spr || (k = twin_index(&o->spr)) < 0)
                continue;
            if (res3d_find(k_twin[k].id3d) == NULL)
                res3d_get(k_twin[k].id3d);
        }
    }
    if (!g_obj.hdr || !(g_obj.hdr->flags & RLVL_FLAG_BOSS))
        return;
    if (!s_ring3d_ok && res3d_load(&s_res_ring3d, &s_res_ring3d_st, "act__ac_itm_ring3d")) {
        /* Model_InitSprite3D(w->unkA4, res, 0, 0, ..); the ring manager keeps it spinning (loop) */
        spr_init(&s_ring3d, &s_res_ring3d, 0, SPR_LOOP);
        s_ring3d_ok = 1;
    }
    if (g_dcp_world.zone == 1) /* Water Palace boss: EffWater3D, loaded before the fight */
        res3d_get("act__ac_eff_water_3d");
    { /* the 3D twins of the stage's loaded 2D BACs (arena bubbles, drop-in pawns, smoke): read
       * here, in the stage load, not when such an object first appears (9 ms mid-fight, z23) */
        int i, k;
        for (i = 0; i < OBJ_BAC_COUNT; i++) {
            if (!g_obj.res[i].loaded)
                continue;
            for (k = 0; k < (int)(sizeof(k_twin) / sizeof(k_twin[0])); k++)
                if (!strcmp(g_obj.res[i].id, k_twin[k].id2d) && res3d_find(k_twin[k].id3d) == NULL)
                    res3d_get(k_twin[k].id3d);
        }
    }
}

int objects_fx3d_spawn(const char *bac_id, int anim, s32 x, s32 y, s32 z, u32 flags, s32 scale) {
    ObjRes *r = res3d_get(bac_id);
    int i;
    if (r == NULL || anim >= r->n_anims)
        return -1;
    for (i = 0; i < FX3D_MAX && s_fx3d[i].used; i++)
        ;
    if (i == FX3D_MAX)
        return -1;
    memset(&s_fx3d[i], 0, sizeof(s_fx3d[i]));
    s_fx3d[i].used = 1;
    spr_init(&s_fx3d[i].spr, r, (u16)anim, 0);
    if (flags & OBJ_FX3D_FACE_RIGHT)
        s_fx3d[i].spr.flags |= SPR_HFLIP;
    s_fx3d[i].x = x;
    s_fx3d[i].y = y;
    s_fx3d[i].z = z;
    s_fx3d[i].boss = (flags & OBJ_FX3D_WORLD) != 0;
    s_fx3d[i].persp = (flags & OBJ_FX3D_PERSP) != 0;
    s_fx3d[i].scale = scale ? (float)scale / 4096.0f : 1.0f;
    s_fx3d_spawned++;
    return i;
}

/* g_boss_hooks.water_fx: EffWater3D_Create (Boss2Water_Main). x, z = the arena circle position,
 * y = the water spray's y (24.8). Animation 2 of ac_eff_water_3d, destroyed at its end
 * (EffWater3D_State_DestroyOnAnimEnd); the object takes the player's facing (disp 1). */
void objects_fx3d_water(void *ctx, s32 x, s32 y, s32 z) {
    u32 f = OBJ_FX3D_WORLD;
    (void)ctx;
    if (g_obj.n_players > 0 && g_obj.players[0].p && (g_obj.players[0].p->disp_flags & 1))
        f |= OBJ_FX3D_FACE_RIGHT;
    objects_fx3d_spawn("act__ac_eff_water_3d", 2, x, y, z, f, 0);
}

/* once per game frame (the punch-through list call; not while the game is paused) */
static void spr3d_tick(int list) {
    int i;
    if (list != PVR_LIST_PT_POLY || g_dcp_world.frame == s_3d_frame)
        return;
    s_3d_frame = g_dcp_world.frame;
    s_3d_quads_last = s_3d_quads;
    s_3d_quads = 0;
    if (s_ring3d_ok)
        spr_process(&s_ring3d, NULL, NULL);
    for (i = 0; i < FX3D_MAX; i++) {
        if (!s_fx3d[i].used)
            continue;
        spr_process(&s_fx3d[i].spr, NULL, NULL);
        if (s_fx3d[i].spr.flags & SPR_STOPPED)
            s_fx3d[i].used = 0;
    }
}

static void spr3d_draw_fx(int list) {
    int i;
    for (i = 0; i < FX3D_MAX; i++) {
        if (!s_fx3d[i].used)
            continue;
        s_3d.on = 1;
        s_3d.boss = s_fx3d[i].boss;
        s_3d.arena = 0;
        s_3d.flip_invert = 1;
        s_3d.persp = s_fx3d[i].persp;
        s_3d.z = s_fx3d[i].z;
        s_3d.scale = s_fx3d[i].scale;
        s_3d.rot = 0;
        draw_spr_at(&s_fx3d[i].spr, (pvr_list_t)list, s_fx3d[i].x >> 8, s_fx3d[i].y >> 8, 0);
    }
    s_3d.on = 0;
}

/* statistics: 3D sprite quads drawn in the last frame, live 3D effects, effects spawned */
void objects_spr3d_stats(u32 *quads, u32 *fx_live, u32 *fx_spawned) {
    int i, n = 0;
    for (i = 0; i < FX3D_MAX; i++)
        n += s_fx3d[i].used;
    if (quads)
        *quads = s_3d_quads_last;
    if (fx_live)
        *fx_live = (u32)n;
    if (fx_spawned)
        *fx_spawned = s_fx3d_spawned;
}
