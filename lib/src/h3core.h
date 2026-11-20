/* hvs.library 3 - portable core (no AmigaOS calls). The Amiga glue
 * (library.c) supplies H3Platform and serialises every call with one
 * semaphore; the host tests supply a simulated card. Public API: hvs3.h. */
#ifndef H3CORE_H
#define H3CORE_H
#include <stdint.h>
#include <hvs/hvs3.h>
#include "../../core/hvs3_iface.h"     /* record formats and limits of the card */

typedef struct H3Platform {
    void *ctx;
    /* small objects, zero filled */
    void *(*alloc)(void *ctx, uint32_t bytes);
    void  (*free)(void *ctx, void *p);
    /* pixel memory the HVS can read: aligned, zero filled, bus address out */
    void *(*pix_alloc)(void *ctx, uint32_t bytes, uint32_t *bus);
    void  (*pix_free)(void *ctx, void *p, uint32_t bytes);
    void  (*flush)(void *ctx, void *p, uint32_t bytes);           /* CPU writes -> HVS */
    /* card HVS3 interface; set_channel NULL = no display */
    uint32_t (*set_channel)(void *ctx, uint32_t channel, const uint32_t *records, uint32_t words);
    void     (*status)(void *ctx, uint32_t *shown, uint32_t *retired, uint32_t *flags,
                       uint32_t *out_w, uint32_t *out_h);
    /* time */
    uint32_t (*dispstat)(void *ctx);                  /* raw DISPSTAT1 */
    uint32_t (*usec)(void *ctx);                      /* free running 1 MHz */
    void     (*sleep_us)(void *ctx, uint32_t us);     /* sleep (task), may be longer */
} H3Platform;

#define H3_CHANNELS     2u
#define H3_MAX_RECORDS  64u      /* per channel, card HVS3_MAX_PLANES_CH */
/* 3.9: scanout load per screen row (prove dei limiti 19.11.2026, card B13, Pi 3, HDMI 1920x1080 60 Hz):
 * load = Workbench (output width) + sum over the planes covering the row of source width x max(1, sh/dh).
 * Measured: 8064 OK (I420 1280x720 -> 1280x150), 9344 black for a moment (+ 2 ARGB 640 full screen).
 * Limit kept below the last good value: VPU/QPU/codec share the memory bus. */
#ifndef H3_ROW_LIMIT
#define H3_ROW_LIMIT    7680u   /* 3.12 (19.11.2026): back to 7680 after artefacts / HDMI off with a video player at
                                 * ~8017 under the 3.11 limit 8064 (cause not proven yet). -DH3_ROW_LIMIT=8064u = 3.11 */
#endif

typedef struct H3Attr {          /* staged (nxt) or published (cur) state */
    int32_t  x, y;               /* group origin / plane position in the group */
    int32_t  src_x, src_y;
    uint32_t w, h, dw, dh;       /* plane window, plane size on screen (0 = w,h) */
    uint32_t sx, sy;             /* group scale 16.16 */
    int32_t  cx, cy;
    uint32_t visible, alpha, amode, filter, hflip, vflip;
    int64_t  key;                /* Z: higher is in front */
    uint32_t band;               /* 3.8 groups: HVS_BAND_*, Z = (band, channel, key) */
    struct HVSBuffer *buffer;    /* planes */
    uint32_t alive;
} H3Attr;

struct HVSBuffer {
    struct HVSBuffer *next;
    struct HVSSession *session;  /* NULL once the session is closed (graveyard) */
    uint32_t format, w, h, pitch, bytes, bus;
    uint8_t *pixels;
    uint32_t locked, deleted;
    uint32_t in_list, drop_gen;  /* in the last published list / generation that dropped it */
    uint32_t user;
    uint32_t cpitch, uoff, voff, csc;   /* 3.6 I420: chroma pitch, U/V offsets in pixels, 0 BT.601 1 BT.709 */
};
struct HVSPlane {
    struct HVSPlane *next;
    struct HVSGroup *group;
    H3Attr cur, nxt;
    uint32_t user;
};
struct HVSGroup {
    struct HVSGroup *next;
    struct HVSSession *session;
    struct HVSPlane *planes;
    H3Attr cur, nxt;
    uint32_t user;
};
struct HVSSession {
    struct HVSSession *next;
    struct H3Lib *lib;
    uint32_t channel, depth, dirty, last_error, last_gen, user;
    uint32_t system;             /* 3.8: the window manager (HVSA_SystemSession) */
    char name[32];
    struct HVSBuffer *buffers;
    struct HVSGroup *groups;
};

typedef struct H3Lib {
    H3Platform pf;
    struct HVSSession *sessions;
    struct HVSBuffer *graveyard;          /* buffers of closed sessions awaiting retirement */
    /* 3.8: one composition of both channels in Z order (bands), then split:
     * records[0, split) -> OVERLAY, records[split, words) -> PIP */
    uint32_t records[H3_CHANNELS * H3_MAX_RECORDS * 7u];
    uint32_t split, part_lbm[H3_CHANNELS];
    uint32_t pub[H3_CHANNELS][H3_MAX_RECORDS * 7u], pub_words[H3_CHANNELS];   /* what the card has */
    uint32_t undo[H3_MAX_RECORDS * 7u], undo_words, undo_lbm;                   /* first channel of a two-call publish */
    /* 3.2: scaled planes (card B7, HVS3_CAP_SCALED) */
    uint32_t scaled;                      /* set by the glue when the card has scaled planes */
    uint32_t yuv;                         /* 3.6: card B10, I420 planes (HVS3_CAP_YUV) */
    uint32_t tpz;                         /* 3.7: card B13, I420 down to 1/16 (HVS3_CAP_TPZ) */
    uint32_t lbm[2], compose_lbm;         /* line buffer words of the last published list per channel */
    /* frame counter extension */
    uint32_t f_raw, f_us, f_total, f_init, period_us;
    uint32_t commits, rejected;
    /* 3.9: rows covered by each record of the last composition, with its load */
    uint32_t ld_n, ld_y0[H3_CHANNELS * H3_MAX_RECORDS], ld_y1[H3_CHANNELS * H3_MAX_RECORDS], ld_c[H3_CHANNELS * H3_MAX_RECORDS];
    uint32_t row_load, row_limit;         /* load of the last composition; limit (0 = no check) */
    /* 3.11: scene measure of a session (HVSA_RowLoad / HVSA_SceneError on a session) kept until something changes */
    uint32_t mods;                        /* +1 at every change of any session (staged or published) */
    uint32_t ms_mods, ms_w, ms_h, ms_load, ms_err, ms_valid;
    const void *ms_session;
} H3Lib;

void        h3_init(H3Lib *L, const H3Platform *pf);
int         h3_idle(const H3Lib *L);                 /* nothing left (expunge) */
void        h3_reap(H3Lib *L);                       /* free retired buffers */

HVSSession *h3_open_session(H3Lib *L, const struct TagItem *tags, uint32_t *err);
void        h3_close_session(HVSSession *s);
uint32_t    h3_get_attr(H3Lib *L, void *object, uint32_t attr, uint32_t *value);
uint32_t    h3_set_attrs(H3Lib *L, void *object, const struct TagItem *tags);

HVSBuffer  *h3_create_buffer(HVSSession *s, uint32_t w, uint32_t h, const struct TagItem *tags);
void        h3_delete_buffer(HVSBuffer *b);
uint32_t    h3_lock_buffer(HVSBuffer *b, struct HVSBufferInfo *info);
void        h3_unlock_buffer(HVSBuffer *b);

HVSGroup   *h3_create_group(HVSSession *s, const struct TagItem *tags);
void        h3_delete_group(HVSGroup *g);
uint32_t    h3_group_move(HVSGroup *g, int32_t x, int32_t y);
uint32_t    h3_group_order(HVSGroup *g, uint32_t how, HVSGroup *rel);
uint32_t    h3_group_scale(HVSGroup *g, uint32_t sx, uint32_t sy, int32_t cx, int32_t cy);
uint32_t    h3_group_show(HVSGroup *g, uint32_t visible);
uint32_t    h3_group_alpha(HVSGroup *g, uint32_t alpha);

HVSPlane   *h3_create_plane(HVSGroup *g, HVSBuffer *b, const struct TagItem *tags);
void        h3_delete_plane(HVSPlane *p);
uint32_t    h3_plane_move(HVSPlane *p, int32_t x, int32_t y);
uint32_t    h3_plane_scroll(HVSPlane *p, int32_t sx, int32_t sy);
uint32_t    h3_plane_size(HVSPlane *p, uint32_t w, uint32_t h);
uint32_t    h3_plane_scale(HVSPlane *p, uint32_t dw, uint32_t dh);
uint32_t    h3_plane_buffer(HVSPlane *p, HVSBuffer *b);
uint32_t    h3_plane_order(HVSPlane *p, uint32_t how, HVSPlane *rel);
uint32_t    h3_plane_show(HVSPlane *p, uint32_t visible);
uint32_t    h3_plane_alpha(HVSPlane *p, uint32_t alpha);

uint32_t    h3_begin(HVSSession *s);
uint32_t    h3_commit(HVSSession *s, uint32_t *generation);
void        h3_cancel(HVSSession *s);
uint32_t    h3_wait_generation(HVSSession *s, uint32_t gen, uint32_t event, uint32_t timeout_us);

uint32_t    h3_frame(H3Lib *L);
uint32_t    h3_wait_frame(H3Lib *L, uint32_t frame);

/* validity checks for the glue (pointers handed in by applications) */
int h3_is_session(H3Lib *L, const void *p);
int h3_is_buffer(H3Lib *L, const void *p);
int h3_is_group(H3Lib *L, const void *p);
int h3_is_plane(H3Lib *L, const void *p);
#endif
