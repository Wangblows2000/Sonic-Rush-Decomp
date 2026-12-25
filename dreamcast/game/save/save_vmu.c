/*
 * VMU backend for the save module (KOS only). The DS backup image
 * (SAVE_IMAGE_SIZE bytes) is the payload of one VMU file, packaged with
 * vmu_pkg (description + the DS banner icon converted by the menus
 * converter). The memory card holding the save file (searched over every card on the maple bus: A1, A2,
 * B1, ...); with no file yet, the first card with enough free blocks takes the new one.
 *
 * Size: 128-byte header + 512-byte icon + 8012-byte image = 8652 bytes, 17 blocks.
 */
#ifdef _arch_dreamcast
#include <kos.h>
#include <dc/maple.h>
#include <dc/vmufs.h>
#include <dc/vmu_pkg.h>
#include <stdlib.h>
#include <string.h>
#include "save.h"

#define SAVE_VMU_FILE "SONICRUSH"

static uint16_t s_icon_pal[16];
static uint8_t s_icon[512];
static int s_have_icon;

void save_set_icon(const uint16_t pal[16], const uint8_t data[512]) {
    memcpy(s_icon_pal, pal, sizeof(s_icon_pal));
    memcpy(s_icon, data, sizeof(s_icon));
    s_have_icon = 1;
}

/* VMU screens: each controller port has its own picture, on every VMU with an LCD in that controller */
#include "vmu_pics.h"
static int s_lcd_want[4] = { -2, -2, -2, -2 };                 /* -2: nothing asked for yet */
static struct { maple_device_t *dev; int frame; } s_lcd_on[4][2];

static maple_device_t *lcd_dev(int port, int slot) {
    maple_device_t *d = maple_enum_dev(port, slot + 1);
    return d && d->valid && (d->info.functions & MAPLE_FUNC_LCD) ? d : NULL;
}

void save_lcd_show(int port, int frame) {
    int p;
    if (frame >= SAVE_LCD_FRAMES)
        return;
    for (p = 0; p < 4; p++)
        if (port < 0 || p == port)
            s_lcd_want[p] = frame;
}

void save_lcd_poll(void) {
    static const uint32_t blank[48];
    static int wait;
    int p, k;
    if (wait > 0) {
        wait--;
        return;
    }
    for (p = 0; p < 4; p++)
        for (k = 0; k < 2; k++) {
            maple_device_t *d = lcd_dev(p, k);
            if (d == NULL) {
                s_lcd_on[p][k].dev = NULL;
                continue;
            }
            if (s_lcd_want[p] == -2 || (s_lcd_on[p][k].dev == d && s_lcd_on[p][k].frame == s_lcd_want[p]))
                continue;
            if (vmu_draw_lcd_rotated(d, s_lcd_want[p] < 0 ? blank : k_lcd[s_lcd_want[p]]) == MAPLE_EOK) {
                s_lcd_on[p][k].dev = d;
                s_lcd_on[p][k].frame = s_lcd_want[p];
                wait = 1;
            } else
                wait = 60;   /* busy or gone: again in a second */
            return;          /* one a frame */
        }
}

int save_lcd_present(int port) { return port >= 0 && port < 4 && (lcd_dev(port, 0) != NULL || lcd_dev(port, 1) != NULL); }

int save_lcd_boss(int hp, int max) {
    if ((max != 6 && max != 8) || hp < 0 || hp > max || !save_lcd_present(0))
        return 0;
    save_lcd_show(0, (max == 6 ? SAVE_LCD_BOSS_EASY : SAVE_LCD_BOSS_NORMAL) + hp);
    return 1;
}

/* space check: the save file is 17 VMU blocks. state 0 = no new file was needed (it exists), 1 = the file
 * was missing and the card has room (created by the first write), 2 = the file is missing and the card
 * has fewer free blocks: nothing is written (the card is left untouched), the game plays unsaved. */
#define SAVE_BLOCKS 17
static int s_space_state, s_space_free, s_file_exists;

int save_space_info(int *needed, int *free_blocks) {
    if (needed)
        *needed = SAVE_BLOCKS;
    if (free_blocks)
        *free_blocks = s_space_free;
    return s_space_state;
}

#define SAVE_MAX_VMU 32
static maple_device_t *s_dev;   /* the card that holds / will hold the save file */

static maple_device_t *vmu_dev(void) {
    return maple_enum_type(0, MAPLE_FUNC_MEMCARD);
}

/* the first card with room for a new file (the one that holds the file is s_dev) */
static maple_device_t *vmu_pick_free(int *best_free) {
    maple_device_t *d, *pick = NULL;
    int i, best = 0;
    for (i = 0; i < SAVE_MAX_VMU && (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)) != NULL; i++) {
        int f = vmufs_free_blocks(d);
        if (f > best)
            best = f;
        if (!pick && f >= SAVE_BLOCKS)
            pick = d;
    }
    if (best_free)
        *best_free = best;
    return pick;
}

static int vmu_present(void) { return vmu_dev() != NULL; }

static int vmu_read(uint8_t *img, int size) {
    maple_device_t *d, *dev = NULL;
    void *buf = NULL;
    int i, n = 0;
    vmu_pkg_t pkg;
    if (!vmu_dev())
        return -1;
    /* the save file may be on any card: load it from the first card that has it */
    for (i = 0; i < SAVE_MAX_VMU && (d = maple_enum_type(i, MAPLE_FUNC_MEMCARD)) != NULL; i++) {
        if (vmufs_read(d, SAVE_VMU_FILE, &buf, &n) >= 0 && buf) {
            dev = d;
            break;
        }
        buf = NULL;
    }
    if (!dev) {
        s_file_exists = 0;
        s_dev = vmu_pick_free(&s_space_free);   /* no file yet: the first card with 17 free blocks */
        s_space_state = s_dev ? 1 : 2;
        return 1;   /* erased backup */
    }
    s_dev = dev;
    s_file_exists = 1;
    memset(&pkg, 0, sizeof(pkg));
    if (vmu_pkg_parse((uint8_t *)buf, (size_t)n, &pkg) < 0 || pkg.data_len != size) {
        free(buf);
        return 1;   /* not ours / damaged: treated as erased, the game reformats */
    }
    memcpy(img, pkg.data, (size_t)size);
    free(buf);
    return 0;
}

static int vmu_write(const uint8_t *img, int size) {
    maple_device_t *dev = s_file_exists ? s_dev : NULL;
    vmu_pkg_t pkg;
    uint8_t *out = NULL;
    int out_size = 0, r;
    if (!vmu_dev())
        return -1;
    if (!dev) {
        /* first save (or the card that held the file was removed): the first card with room */
        dev = vmu_pick_free(&s_space_free);
        if (!dev) {
            s_dev = NULL;
            s_space_state = 2;
            return -1;
        }
        s_dev = dev;
        s_file_exists = 0;
    }
    memset(&pkg, 0, sizeof(pkg));
    strcpy(pkg.desc_short, "SONIC RUSH");
    strcpy(pkg.desc_long, "Sonic Rush DC save data");
    strcpy(pkg.app_id, "SRDC");
    pkg.icon_cnt = s_have_icon ? 1 : 0;
    pkg.icon_anim_speed = 0;
    pkg.eyecatch_type = VMUPKG_EC_NONE;
    pkg.data_len = size;
    memcpy(pkg.icon_pal, s_icon_pal, sizeof(pkg.icon_pal));
    pkg.icon_data = s_icon;
    pkg.data = img;
    if (vmu_pkg_build(&pkg, &out, &out_size) < 0 || !out)
        return -1;
    /* a new file was placed on a card with room (vmu_pick_free): never start a write the card cannot hold
     * (a short write could leave a damaged file) */
    r = vmufs_write(dev, SAVE_VMU_FILE, out, out_size, VMUFS_OVERWRITE);
    free(out);
    if (r >= 0) {
        s_file_exists = 1;
        if (s_space_state == 2)
            s_space_state = 1;
    } else if (!s_file_exists) {
        s_space_state = 2;
    }
    return r < 0 ? -1 : 0;
}

/* call once before save_load() */
void save_vmu_install(void) {
    g_save_backend.present = vmu_present;
    g_save_backend.read = vmu_read;
    g_save_backend.write = vmu_write;
}
#endif
