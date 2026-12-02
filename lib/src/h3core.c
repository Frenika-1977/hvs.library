/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* hvs.library 3 - portable core. See h3core.h, API-HVS3.md.
 * Scene model: every attribute has a published state (cur) and a staged one
 * (nxt). Commands change nxt; a commit composes the channel from the nxt
 * state of the committing session and the cur state of the other sessions,
 * hands the records to the card and, if accepted, makes nxt the new cur. A
 * command outside a transaction is an implicit Begin/Commit; if it fails the
 * staged change is dropped and the scene is unchanged. */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
#include "h3core.h"

#define TAG_DONE_   0u
#define TAG_IGNORE_ 1u
#define TAG_MORE_   2u
#define TAG_SKIP_   3u

#define KEY_STEP    ((int64_t)1 << 32)
#define KEY_BASE    ((int64_t)1 << 61)   /* keys stay positive: 2^29 BACK moves of headroom */

/* card record bits (VC4 HVS unity plane, see hvs3_iface.h) */
#define CTL_VALID      (1u << 30)
#define CTL_WORDS7     (7u << 24)
#define CTL_UNITY      (1u << 4)
#define CTL_RGBA8888   7u
#define CTL_ORDER(n)   (((n) & 3u) << 13)
#define POS2_MIX       (1u << 28)
#define POS2_PREMULT   (1u << 29)
#define POS2_FIXED     (1u << 30)
#define BUS_ALIAS      0xc0000000u
#define ERR(e)         ((uint32_t)(e))

static void zero(void *p, uint32_t n) { uint8_t *b = p; while (n--) *b++ = 0; }
static void acopy(H3Attr *d, const H3Attr *s) { uint8_t *a = (uint8_t *)d; const uint8_t *b = (const uint8_t *)s;
                                                uint32_t n = sizeof(*d); while (n--) *a++ = *b++; }

/* ---------------------------------------------------------------- tags --- */
static const struct TagItem *next_tag(const struct TagItem **p)
{
    const struct TagItem *t;
    while ((t = *p) != 0) {
        switch (t->ti_Tag) {
        case TAG_DONE_:   *p = 0; return 0;
        case TAG_IGNORE_: ++*p; continue;
        case TAG_MORE_:   *p = (const struct TagItem *)t->ti_Data; continue;
        case TAG_SKIP_:   *p += 1 + t->ti_Data; continue;
        default:          ++*p; return t;
        }
    }
    return 0;
}

/* ----------------------------------------------------------- lookups --- */
int h3_is_session(H3Lib *L, const void *p)
{
    struct HVSSession *s;
    for (s = L->sessions; s; s = s->next) if (s == p) return 1;
    return 0;
}
int h3_is_buffer(H3Lib *L, const void *p)
{
    struct HVSSession *s; struct HVSBuffer *b;
    for (s = L->sessions; s; s = s->next)
        for (b = s->buffers; b; b = b->next) if (b == p && !b->deleted) return 1;
    return 0;
}
int h3_is_group(H3Lib *L, const void *p)
{
    struct HVSSession *s; struct HVSGroup *g;
    for (s = L->sessions; s; s = s->next)
        for (g = s->groups; g; g = g->next) if (g == p && g->nxt.alive) return 1;
    return 0;
}
int h3_is_plane(H3Lib *L, const void *p)
{
    struct HVSSession *s; struct HVSGroup *g; struct HVSPlane *q;
    for (s = L->sessions; s; s = s->next)
        for (g = s->groups; g; g = g->next)
            for (q = g->planes; q; q = q->next) if (q == p && q->nxt.alive && g->nxt.alive) return 1;
    return 0;
}

/* ------------------------------------------------------------- setup --- */
void h3_init(H3Lib *L, const H3Platform *pf)
{
    zero(L, sizeof(*L));
    L->pf = *pf;
    L->period_us = 16683u;
    L->row_limit = H3_ROW_LIMIT;
    L->cyc_pct = H3_CYCLE_PCT;                            /* 3.16: 85 % (h3core.h) */
}

int h3_idle(const H3Lib *L) { return !L->sessions && !L->graveyard; }

static void status(H3Lib *L, uint32_t *shown, uint32_t *retired, uint32_t *flags, uint32_t *w, uint32_t *h)
{
    uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;
    if (L->pf.status) L->pf.status(L->pf.ctx, &a, &b, &c, &d, &e);
    if (shown) *shown = a;
    if (retired) *retired = b;
    if (flags) *flags = c;
    if (w) *w = d;
    if (h) *h = e;
}

/* -------------------------------------------------------- buffer life --- */
static int buffer_used(H3Lib *L, const struct HVSBuffer *b)
{
    struct HVSSession *s; struct HVSGroup *g; struct HVSPlane *p;
    for (s = L->sessions; s; s = s->next)
        for (g = s->groups; g; g = g->next)
            for (p = g->planes; p; p = p->next)
                if ((p->cur.alive && p->cur.buffer == b) || (p->nxt.alive && p->nxt.buffer == b)) return 1;
    return 0;
}

static int buffer_free_now(H3Lib *L, struct HVSBuffer *b, uint32_t retired)
{
    if (!b->deleted || b->locked || b->in_list || buffer_used(L, b)) return 0;
    if (b->drop_gen && retired + 1u < b->drop_gen) return 0;
    L->pf.pix_free(L->pf.ctx, b->pixels, b->alloc);
    L->pf.free(L->pf.ctx, b);
    return 1;
}

void h3_reap(H3Lib *L)
{
    struct HVSSession *s;
    struct HVSBuffer **pp, *b;
    uint32_t retired;
    status(L, 0, &retired, 0, 0, 0);
    for (s = L->sessions; s; s = s->next)
        for (pp = &s->buffers; (b = *pp) != 0; ) {
            struct HVSBuffer *n = b->next;
            if (buffer_free_now(L, b, retired)) *pp = n; else pp = &b->next;
        }
    for (pp = &L->graveyard; (b = *pp) != 0; ) {
        struct HVSBuffer *n = b->next;
        if (buffer_free_now(L, b, retired)) *pp = n; else pp = &b->next;
    }
}

/* ------------------------------------------------------------ compose --- */
static const H3Attr *gstate(const struct HVSGroup *g, const struct HVSSession *staged)
{ return g->session == staged ? &g->nxt : &g->cur; }
static const H3Attr *pstate(const struct HVSPlane *p, const struct HVSSession *staged)
{ return p->group->session == staged ? &p->nxt : &p->cur; }

/* (key, address) strictly after (k, o)? Total order, ties broken by address. */
static int after(int64_t key, const void *obj, int64_t k, const void *o)
{ return key > k || (key == k && (uintptr_t)obj > (uintptr_t)o); }

/* 3.8: Z of a group across both channels = (band, channel, key), ties by address */
static uint32_t zrank(const struct HVSGroup *g, const H3Attr *a) { return a->band * H3_CHANNELS + g->session->channel; }
static int gafter(const struct HVSGroup *g, const H3Attr *a, const struct HVSGroup *h, const H3Attr *b)
{
    uint32_t rg = zrank(g, a), rh = zrank(h, b);
    return rg > rh || (rg == rh && after(a->key, g, b->key, h));
}
/* 3.8: records of bands above WINDOWS and of PIP windows go to the PIP channel of the card */
static uint32_t part_of(const struct HVSGroup *g, const H3Attr *a)
{ return a->band > HVS_BAND_WINDOWS || (a->band == HVS_BAND_WINDOWS && g->session->channel == HVS_CHANNEL_PIP); }

/* next visible group of the scene in Z order after prev; first one if prev is NULL */
static const struct HVSGroup *next_group(H3Lib *L, const struct HVSSession *staged, const struct HVSGroup *prev)
{
    const struct HVSSession *s; const struct HVSGroup *g, *best = 0;
    const H3Attr *pa = prev ? gstate(prev, staged) : 0;
    for (s = L->sessions; s; s = s->next)
        for (g = s->groups; g; g = g->next) {
            const H3Attr *a = gstate(g, staged);
            if (!a->alive || !a->visible || !a->alpha) continue;
            if (prev && !gafter(g, a, prev, pa)) continue;
            if (!best || gafter(best, gstate(best, staged), g, a)) best = g;
        }
    return best;
}

static const struct HVSPlane *next_plane(const struct HVSGroup *grp, const struct HVSSession *staged,
                                         int first, int64_t k, const void *o)
{
    const struct HVSPlane *p, *best = 0;
    for (p = grp->planes; p; p = p->next) {
        const H3Attr *a = pstate(p, staged);
        if (!a->alive || !a->visible || !a->alpha || !a->buffer) continue;
        if (!first && !after(a->key, p, k, o)) continue;
        if (!best || after(pstate(best, staged)->key, best, a->key, p)) best = p;
    }
    return best;
}

/* Build the records of a channel, back to front. staged: session whose nxt
 * state is used (the others use cur). No limit but the card's: planes off
 * screen cost nothing; more than H3_MAX_RECORDS visible = HVS_ERR_BUDGET. */
/* 3.9: load of the busiest screen row: base (Workbench) + the records covering it. The maximum is at the
 * first row of some record. Kept out of compose(), which is compiled -O0 on the 68k. */
static uint32_t row_load(const H3Lib *L, uint32_t base)
{
    uint32_t i, j, best = 0;
    for (i = 0; i < L->ld_n; ++i) {
        uint32_t y = L->ld_y0[i], sum = 0;
        for (j = 0; j < L->ld_n; ++j) if (L->ld_y0[j] <= y && y < L->ld_y1[j]) sum += L->ld_c[j];
        if (sum > best) best = sum;
    }
    return base + best;
}
/* 3.15: the same walk for the scaler work (quarter cycles, see h3core.h) */
static uint32_t row_cycles(const H3Lib *L, uint32_t base)
{
    uint32_t i, j, best = 0;
    for (i = 0; i < L->ld_n; ++i) {
        uint32_t y = L->ld_y0[i], sum = 0;
        for (j = 0; j < L->ld_n; ++j) if (L->ld_y0[j] <= y && y < L->ld_y1[j]) sum += L->ld_q[j];
        if (sum > best) best = sum;
    }
    return base + best;
}
/* 3.15: quarter cycles the scaler has for one screen row, x pct/100; 0 = unknown clock (no check).
 * 64-bit arithmetic: bebbo gcc 6.5 -Os has miscompiled 64-bit code before (cn_isqrt of Cadstiglia), so -O0 on the 68k. */
#if defined(__m68k__) || defined(__mc68000__)
__attribute__((noinline, optimize("O0")))
#endif
static uint32_t cycle_limit(const H3Lib *L, uint32_t oh)
{
    uint32_t vt = oh + oh / 24u;
    uint64_t q;
    if (!L->core_hz || !L->period_us || !vt || !L->cyc_pct) return 0;
    q = (uint64_t)L->core_hz * L->period_us / 1000000u * 4u / vt;
    return (uint32_t)(q * L->cyc_pct / 100u);
}
static void load_add(H3Lib *L, int64_t y0, int64_t y1, uint32_t sw, uint32_t sh, uint32_t dh, uint32_t q)
{
    uint32_t n = L->ld_n;
    if (n >= H3_CHANNELS * H3_MAX_RECORDS) return;
    L->ld_y0[n] = (uint32_t)y0; L->ld_y1[n] = (uint32_t)y1;
    L->ld_c[n] = sh > dh && dh ? (uint32_t)(((uint64_t)sw * sh + dh - 1u) / dh) : sw;
    L->ld_q[n] = q;
    L->ld_n = n + 1u;
}

/* scale range of the card (PPF): 2/3 <= on screen / source <= 16 */
static int ratio_ok(uint64_t dst, uint64_t src) { return dst * 3u >= src * 2u && dst <= src * 16u; }

/* m68k gcc 6.5 (bebbo) miscompiles this function at -O1/-O2/-Os: on the 68k
 * every scaled record was dropped (zoom tests, 17.11.2026: 0 records at -O1+,
 * correct at -O0, same source correct on the PC). Keep it unoptimised until
 * the compiler bug is isolated; it runs once per commit. */
#if defined(__m68k__) || defined(__mc68000__)
__attribute__((optimize("O0")))
#endif
static uint32_t compose(H3Lib *L, const struct HVSSession *staged, uint32_t ow, uint32_t oh, uint32_t *err)
{
    const struct HVSGroup *g;
    uint32_t words = 0, lbm = 0, lbm_room = HVS3_LBM_WORDS, part = 0, base = 0, lbm0 = 0;
    *err = HVS_OK;
    L->compose_lbm = 0; L->split = 0; L->ld_n = 0;
    for (g = next_group(L, staged, 0); g; g = next_group(L, staged, g)) {
        const struct HVSPlane *p;
        if (part_of(g, gstate(g, staged)) && !part) { part = 1; base = words; L->split = words; lbm0 = lbm; }
        for (p = next_plane(g, staged, 1, 0, 0); p; p = next_plane(g, staged, 0, pstate(p, staged)->key, p)) {
            const H3Attr *ga = gstate(g, staged), *pa = pstate(p, staged);
            const struct HVSBuffer *b = pa->buffer;
            uint32_t pw = pa->dw ? pa->dw : pa->w, ph = pa->dh ? pa->dh : pa->h;
            /* on screen: group origin + plane position, zoomed around the group centre */
            int64_t X0 = (int64_t)ga->x + ga->cx + ((((int64_t)pa->x - ga->cx) * (int64_t)ga->sx) >> 16);
            int64_t Y0 = (int64_t)ga->y + ga->cy + ((((int64_t)pa->y - ga->cy) * (int64_t)ga->sy) >> 16);
            int64_t W = ((int64_t)pw * ga->sx + 0x8000) >> 16, H = ((int64_t)ph * ga->sy + 0x8000) >> 16;
            int64_t vx0, vy0, vx1, vy1;
            uint32_t alpha = ga->alpha * pa->alpha / 255u, amode = pa->amode, *r, pos2;
            if (W <= 0 || H <= 0) continue;
            vx0 = X0 < 0 ? 0 : X0; vy0 = Y0 < 0 ? 0 : Y0;
            vx1 = X0 + W > (int64_t)ow ? (int64_t)ow : X0 + W;
            vy1 = Y0 + H > (int64_t)oh ? (int64_t)oh : Y0 + H;
            if (vx1 <= vx0 || vy1 <= vy0) continue;                 /* fully off screen: costs nothing */
            if (b->format == HVS_FMT_XRGB8888 || b->format == HVS_FMT_I420) amode = HVS_ALPHA_FIXED;
            pos2 = amode == HVS_ALPHA_FIXED ? POS2_FIXED : amode == HVS_ALPHA_PREMULTIPLIED ? (POS2_PREMULT | POS2_MIX) : POS2_MIX;
            if (b->format == HVS_FMT_I420) {                         /* 3.6: I420, always a 28-word scaled record */
                uint64_t fx, fy;
                uint32_t sxo, syo, sw, sh, dw = (uint32_t)(vx1 - vx0), dh = (uint32_t)(vy1 - vy0), k, ax, ay, cx, cy;
                if (!L->yuv) { *err = HVS_ERR_FORMAT; return 0; }
                if ((L->tpz ? (W * 16 < (int64_t)pa->w || H * 16 < (int64_t)pa->h)             /* 3.7: card B13 TPZ, down to 1/16 */
                            : (W * 3 < (int64_t)pa->w * 2 || H * 3 < (int64_t)pa->h * 2)) || W > (int64_t)pa->w * 8 || H > (int64_t)pa->h * 8) {
                    *err = HVS_ERR_UNSUPPORTED; return 0;
                }
                fx = ((uint64_t)pa->w << 16) / (uint64_t)W;
                fy = ((uint64_t)pa->h << 16) / (uint64_t)H;
                sxo = (uint32_t)(((uint64_t)(vx0 - X0) * fx) >> 16);
                syo = (uint32_t)(((uint64_t)(vy0 - Y0) * fy) >> 16);
                sw = (uint32_t)((((uint64_t)(vx1 - X0) * fx) + 0xffffu) >> 16);
                sh = (uint32_t)((((uint64_t)(vy1 - Y0) * fy) + 0xffffu) >> 16);
                if (sw > pa->w) sw = pa->w;
                if (sh > pa->h) sh = pa->h;
                sw = sw > sxo ? sw - sxo : 1u; sh = sh > syo ? sh - syo : 1u;
                ax = (uint32_t)pa->src_x + sxo; ay = (uint32_t)pa->src_y + syo;
                k = ax & 7u; ax -= k; sw += k;                   /* luma and chroma pointers 4-byte aligned */
                if (ax + sw > b->w) sw = b->w - ax;
                if (ay + sh > b->h) sh = b->h - ay;
                if (L->tpz) {                                    /* 3.7: the card's range 1/16..8 (TPZ below 2/3) */
                    while (sw > 1u && dw * 16u < sw) --sw;
                    while (sh > 1u && dh * 16u < sh) --sh;
                } else {
                    while (sw > 1u && dw * 3u < sw * 2u) --sw;
                    while (sh > 1u && dh * 3u < sh * 2u) --sh;
                }
                if (dw > sw * 8u || dh > sh * 8u) continue;
                if (words - base + HVS3_YUV_WORDS > H3_MAX_RECORDS * 7u) { *err = HVS_ERR_BUDGET; return 0; }
                lbm += HVS3_LBM_OF(dw * 3u < sw * 2u ? dw : sw);   /* 3.7: with H-TPZ the line is the destination's, as the card counts */
                if (lbm > lbm_room) { *err = HVS_ERR_BUDGET; return 0; }
                r = &L->records[words];
                for (k = 0; k < HVS3_YUV_WORDS; ++k) r[k] = 0;
                cx = ax / 2u; cy = ay / 2u;
                r[0] = CTL_VALID | (HVS3_YUV_WORDS << 24) | 8u;
                r[1] = (uint32_t)vx0 | ((uint32_t)vy0 << 12) | (alpha << 24);
                r[2] = dw | (dh << 16);
                r[3] = sw | (sh << 16) | pos2;
                r[5] = BUS_ALIAS | (b->bus + ay * b->pitch + ax);
                r[6] = BUS_ALIAS | (b->bus + b->uoff + cy * b->cpitch + cx);
                r[7] = BUS_ALIAS | (b->bus + b->voff + cy * b->cpitch + cx);
                r[11] = b->pitch; r[12] = b->cpitch; r[13] = b->cpitch;
                r[14] = b->csc ? HVS3_CSC0_709 : HVS3_CSC0_601;
                r[15] = b->csc ? HVS3_CSC1_709 : HVS3_CSC1_601;
                r[16] = b->csc ? HVS3_CSC2_709 : HVS3_CSC2_601;
                r[24] = pa->filter == HVS_FILTER_NEAREST ? 1u : 0u;
                words += HVS3_YUV_WORDS;
                load_add(L, vy0, vy1, sw, sh, dh, 3u * dw);              /* 3.15: luma scaled (2) + chroma (1); Linux counts 6, but 3 full-screen I420 ran fine on the Pi (L8 K=3, 19.11) */
            } else if (W == (int64_t)pa->w && H == (int64_t)pa->h) {        /* 1:1: unity record */
                uint32_t sx = (uint32_t)pa->src_x + (uint32_t)(vx0 - X0), sy = (uint32_t)pa->src_y + (uint32_t)(vy0 - Y0);
                if (words - base + 7u > H3_MAX_RECORDS * 7u) { *err = HVS_ERR_BUDGET; return 0; }
                r = &L->records[words];
                r[0] = CTL_VALID | CTL_WORDS7 | CTL_UNITY | CTL_RGBA8888 | CTL_ORDER(b->format == HVS_FMT_RGBA8888 ? 2u : 0u);
                r[1] = (uint32_t)vx0 | ((uint32_t)vy0 << 12) | (alpha << 24);
                r[2] = (uint32_t)(vx1 - vx0) | ((uint32_t)(vy1 - vy0) << 16) | pos2;
                r[3] = 0;
                r[4] = BUS_ALIAS | (b->bus + sy * b->pitch + sx * 4u);
                r[5] = 0;
                r[6] = b->pitch;
                words += 7u;
                load_add(L, vy0, vy1, (uint32_t)(vx1 - vx0), 1u, 1u, (uint32_t)(vx1 - vx0));   /* 3.15: unity */
            } else {                                                 /* scaled record (card B7) */
                uint64_t fx, fy;
                uint32_t sxo, syo, sw, sh, dw = (uint32_t)(vx1 - vx0), dh = (uint32_t)(vy1 - vy0), k;
                if (!L->scaled) { *err = HVS_ERR_UNSUPPORTED; return 0; }
                if (!ratio_ok((uint64_t)W, pa->w) || !ratio_ok((uint64_t)H, pa->h)) { *err = HVS_ERR_UNSUPPORTED; return 0; }
                fx = ((uint64_t)pa->w << 16) / (uint64_t)W;          /* source pixels per screen pixel, 16.16 */
                fy = ((uint64_t)pa->h << 16) / (uint64_t)H;
                sxo = (uint32_t)(((uint64_t)(vx0 - X0) * fx) >> 16);
                syo = (uint32_t)(((uint64_t)(vy0 - Y0) * fy) >> 16);
                sw = (uint32_t)((((uint64_t)(vx1 - X0) * fx) + 0xffffu) >> 16);
                sh = (uint32_t)((((uint64_t)(vy1 - Y0) * fy) + 0xffffu) >> 16);
                if (sw > pa->w) sw = pa->w;
                if (sh > pa->h) sh = pa->h;
                sw = sw > sxo ? sw - sxo : 1u; sh = sh > syo ? sh - syo : 1u;
                if (sxo + sw > pa->w) sxo = pa->w - sw;
                if (syo + sh > pa->h) syo = pa->h - sh;
                while (sw > 1u && dw * 3u < sw * 2u) --sw;           /* rounding at a clipped edge */
                while (sh > 1u && dh * 3u < sh * 2u) --sh;
                if (dw > sw * 16u || dh > sh * 16u) continue;        /* a sliver at the edge: skip it */
                if (words - base + HVS3_SCALED_WORDS > H3_MAX_RECORDS * 7u) { *err = HVS_ERR_BUDGET; return 0; }
                lbm += HVS3_LBM_OF(sw);
                if (lbm > lbm_room) { *err = HVS_ERR_BUDGET; return 0; }
                r = &L->records[words];
                for (k = 0; k < HVS3_SCALED_WORDS; ++k) r[k] = 0;
                r[0] = CTL_VALID | (HVS3_SCALED_WORDS << 24) | CTL_RGBA8888 | CTL_ORDER(b->format == HVS_FMT_RGBA8888 ? 2u : 0u);
                r[1] = (uint32_t)vx0 | ((uint32_t)vy0 << 12) | (alpha << 24);
                r[2] = dw | (dh << 16);
                r[3] = sw | (sh << 16) | pos2;
                r[5] = BUS_ALIAS | (b->bus + ((uint32_t)pa->src_y + syo) * b->pitch + ((uint32_t)pa->src_x + sxo) * 4u);
                r[7] = b->pitch;
                r[12] = pa->filter == HVS_FILTER_NEAREST ? 1u : 0u;
                words += HVS3_SCALED_WORDS;
                load_add(L, vy0, vy1, sw, sh, dh, 2u * dw);              /* 3.15: scaled */
            }
        }
    }
    if (!part) { L->split = words; lbm0 = lbm; }
    L->row_load = row_load(L, ow);                                /* 3.9: Workbench = output width */
    if (L->row_limit && L->row_load > L->row_limit) { *err = HVS_ERR_BUDGET; return 0; }
    L->row_cycles_q = row_cycles(L, 2u * ow + 2u * 64u);          /* 3.15: Workbench scaled + pointer */
    L->cyc_limit_q = cycle_limit(L, oh);
    if (L->cyc_limit_q && L->row_cycles_q > L->cyc_limit_q) { *err = HVS_ERR_BUDGET; return 0; }
    L->compose_lbm = lbm;
    L->part_lbm[0] = lbm0; L->part_lbm[1] = lbm - lbm0;
    return words;
}

/* After the card accepted generation gen: buffers in/out of the lists of both channels (3.8). */
static void mark_buffers(H3Lib *L, uint32_t gen)
{
    struct HVSSession *s; struct HVSBuffer *b; uint32_t i, ch;
    for (s = L->sessions; s; s = s->next)
        for (b = s->buffers; b; b = b->next) {
            uint32_t used = 0;
            for (ch = 0; ch < H3_CHANNELS && !used; ++ch)
                for (i = 0; i < L->pub_words[ch] && !used; i += (L->pub[ch][i] >> 24) & 0x3fu) {
                    uint32_t n = (L->pub[ch][i] >> 24) & 0x3fu;
                    uint32_t a = L->pub[ch][i + (n == HVS3_RECORD_WORDS ? 4u : 5u)] & ~BUS_ALIAS;
                    if (!n) break;
                    if (a >= b->bus && a < b->bus + b->bytes) used = 1;
                }
            if (b->in_list && !used) b->drop_gen = gen;
            b->in_list = used;
        }
}

static uint32_t card_error(uint32_t gen)
{ return (gen & 0xffu) == 5u ? HVS_ERR_BUDGET : (gen & 0xffu) == 9u ? HVS_ERR_NO_DISPLAY : HVS_ERR_ARGUMENT; }

static int same_records(const H3Lib *L, uint32_t ch, const uint32_t *r, uint32_t n)
{
    uint32_t i;
    if (L->pub_words[ch] != n) return 0;
    for (i = 0; i < n; ++i) if (L->pub[ch][i] != r[i]) return 0;
    return 1;
}

/* 3.8: compose both channels together (bands), hand to the card only the channel(s)
 * that changed (at least the session's own, for a new generation). With two calls the
 * one whose line buffer memory shrinks goes first (the card checks the LBM of the mixed
 * list); if the second is refused the first is put back: the screen stays as it was. */
static uint32_t publish(HVSSession *s)
{
    H3Lib *L = s->lib;
    uint32_t ow, oh, words, e, gen = 0, n[2], k, first, i;
    const uint32_t *r[2];
    int send[2];
    if (!L->pf.set_channel) return HVS_ERR_NO_DISPLAY;
    status(L, 0, 0, 0, &ow, &oh);
    if (!ow || !oh) return HVS_ERR_NO_DISPLAY;
    words = compose(L, s, ow, oh, &e);
    if (e) { ++L->rejected; return e; }
    r[0] = L->records; n[0] = L->split;
    r[1] = L->records + L->split; n[1] = words - L->split;
    send[0] = !same_records(L, 0, r[0], n[0]);
    send[1] = !same_records(L, 1, r[1], n[1]);
    if (!send[0] && !send[1]) send[s->channel] = 1;
    first = (send[0] && send[1] && L->part_lbm[1] < L->lbm[1]) ? 1u : 0u;
    for (k = 0; k < 2u; ++k) {
        uint32_t ch = k ? first ^ 1u : first;
        if (!send[ch]) continue;
        gen = L->pf.set_channel(L->pf.ctx, ch, r[ch], n[ch]);
        if (gen & 0x80000000u) {
            ++L->rejected;
            e = card_error(gen);
            if (k && send[first]) {                               /* put the first channel back */
                uint32_t g2 = L->pf.set_channel(L->pf.ctx, first, L->undo, L->undo_words);
                if (!(g2 & 0x80000000u)) {
                    for (i = 0; i < L->undo_words; ++i) L->pub[first][i] = L->undo[i];
                    L->pub_words[first] = L->undo_words; L->lbm[first] = L->undo_lbm;
                    mark_buffers(L, g2);
                }
            }
            return e;
        }
        if (k == 0 && send[ch ^ 1u]) {                           /* keep what the card had, for the undo */
            for (i = 0; i < L->pub_words[ch]; ++i) L->undo[i] = L->pub[ch][i];
            L->undo_words = L->pub_words[ch]; L->undo_lbm = L->lbm[ch];
        }
        for (i = 0; i < n[ch]; ++i) L->pub[ch][i] = r[ch][i];
        L->pub_words[ch] = n[ch];
        L->lbm[ch] = L->part_lbm[ch];
        if (k == 0 && send[ch ^ 1u]) mark_buffers(L, gen);        /* a buffer used only by the old list keeps it */
    }
    mark_buffers(L, gen);
    s->last_gen = gen;
    ++L->commits;
    return HVS_OK;
}

/* nxt -> cur (accept) or cur -> nxt (drop), then free objects that are dead in both */
static void settle(HVSSession *s, int accept)
{
    H3Lib *L = s->lib;
    struct HVSGroup **gp, *g;
    for (gp = &s->groups; (g = *gp) != 0; ) {
        struct HVSPlane **pp, *p;
        if (accept) acopy(&g->cur, &g->nxt); else acopy(&g->nxt, &g->cur);
        for (pp = &g->planes; (p = *pp) != 0; ) {
            if (accept) acopy(&p->cur, &p->nxt); else acopy(&p->nxt, &p->cur);
            if (!p->cur.alive || !g->cur.alive) { *pp = p->next; L->pf.free(L->pf.ctx, p); }
            else pp = &p->next;
        }
        if (!g->cur.alive) { *gp = g->next; L->pf.free(L->pf.ctx, g); }
        else gp = &g->next;
    }
    s->dirty = 0;
    ++s->lib->mods;                                 /* 3.11 */
}

/* called at the end of every command: commit now if no transaction is open */
static uint32_t done(HVSSession *s, uint32_t e)
{
    if (e) { s->last_error = e; if (!s->depth) settle(s, 0); return e; }
    s->dirty = 1;
    ++s->lib->mods;                                 /* 3.11: the staged scene changed */
    if (s->depth) return HVS_OK;
    e = publish(s);
    settle(s, e == HVS_OK);
    if (e) s->last_error = e;
    h3_reap(s->lib);
    return e;
}

/* ------------------------------------------------------------ z order --- */
/* Order preserving relabel of every key (cur and nxt) of the channel's groups
 * to rank * KEY_STEP; no table, O(n^2), only when 2^32 insertions collided.
 * New labels are negative during the pass so they never mix with old ones. */
static void relabel_groups(H3Lib *L, uint32_t ch)
{
    struct HVSSession *s; struct HVSGroup *g;
    int64_t prev = 0, rank = 0; int first = 1;
    for (;;) {
        int64_t m = 0; int found = 0;
        for (s = L->sessions; s; s = s->next) if (s->channel == ch)
            for (g = s->groups; g; g = g->next) {
                int64_t k2[2]; int t;
                k2[0] = g->cur.key; k2[1] = g->nxt.key;
                for (t = 0; t < 2; ++t)
                    if (k2[t] >= 0 && (first || k2[t] > prev) && (!found || k2[t] < m)) { m = k2[t]; found = 1; }
            }
        if (!found) break;
        ++rank;
        for (s = L->sessions; s; s = s->next) if (s->channel == ch)
            for (g = s->groups; g; g = g->next) {
                if (g->cur.key == m) g->cur.key = -rank;
                if (g->nxt.key == m) g->nxt.key = -rank;
            }
        prev = m; first = 0;
    }
    for (s = L->sessions; s; s = s->next) if (s->channel == ch)
        for (g = s->groups; g; g = g->next) {
            if (g->cur.key < 0) g->cur.key = KEY_BASE + -g->cur.key * KEY_STEP;
            if (g->nxt.key < 0) g->nxt.key = KEY_BASE + -g->nxt.key * KEY_STEP;
        }
}

static int64_t group_key_for(H3Lib *L, uint32_t ch, struct HVSGroup *self, uint32_t how, struct HVSGroup *rel,
                             uint32_t *err)
{
    struct HVSSession *s; struct HVSGroup *g;
    int64_t lo = 0, hi = 0, best; int any = 0, pass;
    uint32_t band = self->nxt.band;              /* 3.8: order inside the band of the group */
    *err = HVS_OK;
    for (s = L->sessions; s; s = s->next) if (s->channel == ch)
        for (g = s->groups; g; g = g->next) {
            if (g == self || !g->nxt.alive || g->nxt.band != band) continue;
            if (!any || g->nxt.key < lo) lo = g->nxt.key;
            if (!any || g->nxt.key > hi) hi = g->nxt.key;
            any = 1;
        }
    if (how == HVS_ORDER_FRONT) return any ? hi + KEY_STEP : KEY_BASE;
    if (how == HVS_ORDER_BACK)  return any ? lo - KEY_STEP : KEY_BASE;
    if ((how != HVS_ORDER_ABOVE && how != HVS_ORDER_BELOW) || !rel || rel == self ||
        rel->session->channel != ch || !rel->nxt.alive || rel->nxt.band != band) { *err = HVS_ERR_ARGUMENT; return 0; }
    for (pass = 0; pass < 2; ++pass) {
        int64_t r = rel->nxt.key, nb = 0; int found = 0;
        for (s = L->sessions; s; s = s->next) if (s->channel == ch)
            for (g = s->groups; g; g = g->next) {
                if (g == self || g == rel || !g->nxt.alive || g->nxt.band != band) continue;
                if (how == HVS_ORDER_ABOVE && g->nxt.key > r && (!found || g->nxt.key < nb)) { nb = g->nxt.key; found = 1; }
                if (how == HVS_ORDER_BELOW && g->nxt.key < r && (!found || g->nxt.key > nb)) { nb = g->nxt.key; found = 1; }
            }
        if (!found) return how == HVS_ORDER_ABOVE ? r + KEY_STEP : r - KEY_STEP;
        best = r + (nb - r) / 2;
        if (best != r && best != nb) return best;
        relabel_groups(L, ch);
    }
    *err = HVS_ERR_MEMORY;
    return 0;
}

static int64_t plane_key_for(struct HVSGroup *grp, struct HVSPlane *self, uint32_t how, struct HVSPlane *rel,
                             uint32_t *err)
{
    struct HVSPlane *p;
    int64_t lo = 0, hi = 0, r, nb = 0; int any = 0, found = 0;
    *err = HVS_OK;
    for (p = grp->planes; p; p = p->next) {
        if (p == self || !p->nxt.alive) continue;
        if (!any || p->nxt.key < lo) lo = p->nxt.key;
        if (!any || p->nxt.key > hi) hi = p->nxt.key;
        any = 1;
    }
    if (how == HVS_ORDER_FRONT) return any ? hi + KEY_STEP : KEY_BASE;
    if (how == HVS_ORDER_BACK)  return any ? lo - KEY_STEP : KEY_BASE;
    if ((how != HVS_ORDER_ABOVE && how != HVS_ORDER_BELOW) || !rel || rel == self ||
        rel->group != grp || !rel->nxt.alive) { *err = HVS_ERR_ARGUMENT; return 0; }
    r = rel->nxt.key;
    for (p = grp->planes; p; p = p->next) {
        if (p == self || p == rel || !p->nxt.alive) continue;
        if (how == HVS_ORDER_ABOVE && p->nxt.key > r && (!found || p->nxt.key < nb)) { nb = p->nxt.key; found = 1; }
        if (how == HVS_ORDER_BELOW && p->nxt.key < r && (!found || p->nxt.key > nb)) { nb = p->nxt.key; found = 1; }
    }
    if (!found) return how == HVS_ORDER_ABOVE ? r + KEY_STEP : r - KEY_STEP;
    if (r + (nb - r) / 2 == r) { *err = HVS_ERR_MEMORY; return 0; }   /* 2^32 insertions between two planes */
    return r + (nb - r) / 2;
}

/* ----------------------------------------------------------- sessions --- */
HVSSession *h3_open_session(H3Lib *L, const struct TagItem *tags, uint32_t *err)
{
    struct HVSSession *s;
    const struct TagItem *t, *it = tags;
    uint32_t ch = HVS_CHANNEL_OVERLAY, sys = 0;
    const char *name = 0;
    while ((t = next_tag(&it)) != 0) {
        if (t->ti_Tag == HVSA_Channel) ch = (uint32_t)t->ti_Data;
        else if (t->ti_Tag == HVSA_Name) name = (const char *)t->ti_Data;
        else if (t->ti_Tag == HVSA_SystemSession) sys = t->ti_Data ? 1u : 0u;
        else if (t->ti_Tag == HVSA_UserData) ;
        else { *err = HVS_ERR_ARGUMENT; return 0; }
    }
    if (ch >= H3_CHANNELS) { *err = HVS_ERR_ARGUMENT; return 0; }
    if (sys) for (s = L->sessions; s; s = s->next) if (s->system) { *err = HVS_ERR_STATE; return 0; }   /* 3.8: one WM */
    if (!L->pf.set_channel) { *err = HVS_ERR_NO_DISPLAY; return 0; }
    if (!(s = L->pf.alloc(L->pf.ctx, sizeof(*s)))) { *err = HVS_ERR_MEMORY; return 0; }
    s->lib = L; s->channel = ch; s->system = sys;
    if (name) { uint32_t i; for (i = 0; i < sizeof(s->name) - 1u && name[i]; ++i) s->name[i] = name[i]; }
    it = tags;
    while ((t = next_tag(&it)) != 0) if (t->ti_Tag == HVSA_UserData) s->user = (uint32_t)t->ti_Data;
    s->next = L->sessions; L->sessions = s;
    *err = HVS_OK;
    return s;
}

void h3_close_session(HVSSession *s)
{
    H3Lib *L = s->lib;
    struct HVSGroup *g; struct HVSBuffer *b;
    struct HVSSession **sp;
    s->depth = 0;
    settle(s, 0);                                   /* drop anything staged */
    for (g = s->groups; g; g = g->next) g->nxt.alive = 0;
    if (s->groups) { if (publish(s) == HVS_OK) settle(s, 1); else settle(s, 0); }
    /* if the card refused (no display) the planes stay listed in the card copy;
     * buffers then keep in_list and are never freed: safe, never early */
    while ((g = s->groups) != 0) {                  /* still here only if publish failed */
        struct HVSPlane *p;
        while ((p = g->planes) != 0) { g->planes = p->next; L->pf.free(L->pf.ctx, p); }
        s->groups = g->next; L->pf.free(L->pf.ctx, g);
    }
    while ((b = s->buffers) != 0) {
        s->buffers = b->next;
        b->deleted = 1; b->locked = 0; b->session = 0;
        b->next = L->graveyard; L->graveyard = b;
    }
    for (sp = &L->sessions; *sp; sp = &(*sp)->next) if (*sp == s) { *sp = s->next; break; }
    L->pf.free(L->pf.ctx, s);
    h3_reap(L);
}

/* ------------------------------------------------------------ buffers --- */
HVSBuffer *h3_create_buffer(HVSSession *s, uint32_t w, uint32_t h, const struct TagItem *tags)
{
    H3Lib *L = s->lib;
    struct HVSBuffer *b;
    const struct TagItem *t, *it = tags;
    uint32_t fmt = HVS_FMT_ARGB8888, pitch = 0, user = 0, bus = 0, csc = 0, cpitch = 0, bytes, alloc, page = 0;
    uint8_t *px;
    while ((t = next_tag(&it)) != 0) {
        switch (t->ti_Tag) {
        case HVSA_Format: fmt = (uint32_t)t->ti_Data; break;
        case HVSA_BytesPerRow: pitch = (uint32_t)t->ti_Data; break;
        case HVSA_Clear: break;                       /* always cleared */
        case HVSA_UserData: user = (uint32_t)t->ti_Data; break;
        case HVSA_ColorSpace: csc = (uint32_t)t->ti_Data == 1u; break;
        case HVSA_PageAligned: page = t->ti_Data != 0; break;           /* 3.15 */
        case HVSA_Memory: case HVSA_MemorySize: s->last_error = HVS_ERR_UNSUPPORTED; return 0;
        case HVSA_Palette: s->last_error = HVS_ERR_FORMAT; return 0;
        default: s->last_error = HVS_ERR_ARGUMENT; return 0;
        }
    }
    if (fmt != HVS_FMT_ARGB8888 && fmt != HVS_FMT_RGBA8888 && fmt != HVS_FMT_XRGB8888 && !(fmt == HVS_FMT_I420 && L->yuv)) {
        s->last_error = (fmt >= 1u && fmt <= 10u) ? HVS_ERR_FORMAT : HVS_ERR_ARGUMENT; return 0;
    }
    if (!w || !h || w > 4096u || h > 65535u) { s->last_error = HVS_ERR_ARGUMENT; return 0; }
    if (fmt == HVS_FMT_I420) {                     /* Y w x h, then U and V (w+1)/2 x (h+1)/2, rows 64-aligned */
        if (!pitch) pitch = (w + 63u) & ~63u;
        if (pitch < w || (pitch & 63u) || pitch > 65535u) { s->last_error = HVS_ERR_ARGUMENT; return 0; }
        cpitch = (((w + 1u) / 2u) + 63u) & ~63u;
        bytes = pitch * h + 2u * cpitch * ((h + 1u) / 2u);
    } else {
        if (!pitch) pitch = (w * 4u + 63u) & ~63u;
        if (pitch < w * 4u || (pitch & 3u) || pitch > 65535u) { s->last_error = HVS_ERR_ARGUMENT; return 0; }
        bytes = pitch * h;
    }
    if (!(b = L->pf.alloc(L->pf.ctx, sizeof(*b)))) { s->last_error = HVS_ERR_MEMORY; return 0; }
    alloc = page ? (((bytes + 64u + 4095u) & ~4095u) | H3_PIX_PAGE) : bytes + 64u;   /* 3.15 */
    if (!(px = L->pf.pix_alloc(L->pf.ctx, alloc, &bus))) {
        L->pf.free(L->pf.ctx, b); s->last_error = HVS_ERR_MEMORY; return 0;
    }
    b->cpitch = cpitch; b->csc = csc;
    b->uoff = pitch * h; b->voff = b->uoff + cpitch * ((h + 1u) / 2u);
    b->session = s; b->format = fmt; b->w = w; b->h = h; b->pitch = pitch; b->bytes = bytes;
    b->pixels = px; b->bus = bus; b->user = user; b->alloc = alloc;
    b->next = s->buffers; s->buffers = b;
    return b;
}

void h3_delete_buffer(HVSBuffer *b)
{
    HVSSession *s = b->session;
    struct HVSGroup *g; struct HVSPlane *p;
    int touched = 0;
    if (!s || b->deleted) return;
    for (g = s->groups; g; g = g->next)
        for (p = g->planes; p; p = p->next)
            if (p->nxt.buffer == b) { p->nxt.buffer = 0; touched = 1; }
    b->deleted = 1; b->locked = 0;
    if (touched) (void)done(s, HVS_OK); else h3_reap(s->lib);
}

uint32_t h3_lock_buffer(HVSBuffer *b, struct HVSBufferInfo *info)
{
    if (b->deleted) return HVS_ERR_OBJECT;
    if (!info || info->bi_Size < sizeof(*info)) return HVS_ERR_ARGUMENT;
    ++b->locked;
    info->bi_Format = b->format; info->bi_Width = b->w; info->bi_Height = b->h; info->bi_Planes = 1;
    info->bi_Pixels[0] = b->pixels; info->bi_Pixels[1] = 0; info->bi_Pixels[2] = 0;
    info->bi_BytesPerRow[0] = b->pitch; info->bi_BytesPerRow[1] = 0; info->bi_BytesPerRow[2] = 0;
    if (b->format == HVS_FMT_I420) {
        info->bi_Planes = 3;
        info->bi_Pixels[1] = b->pixels + b->uoff; info->bi_Pixels[2] = b->pixels + b->voff;
        info->bi_BytesPerRow[1] = info->bi_BytesPerRow[2] = b->cpitch;
    }
    return HVS_OK;
}

void h3_unlock_buffer(HVSBuffer *b)
{
    H3Lib *L = b->session ? b->session->lib : 0;
    if (!b->locked) return;
    --b->locked;
    if (L) L->pf.flush(L->pf.ctx, b->pixels, b->bytes);
}

/* ------------------------------------------------------------- groups --- */
static uint32_t apply_geometry(H3Attr *a, const struct TagItem *t, int plane)
{
    uint32_t d = (uint32_t)t->ti_Data;
    switch (t->ti_Tag) {
    case HVSA_X: a->x = (int32_t)d; return HVS_OK;
    case HVSA_Y: a->y = (int32_t)d; return HVS_OK;
    case HVSA_Visible: a->visible = d ? 1u : 0u; return HVS_OK;
    case HVSA_Alpha: if (d > 255u) return HVS_ERR_ARGUMENT; a->alpha = d; return HVS_OK;
    case HVSA_Filter: if (d > HVS_FILTER_TRAPEZOID) return HVS_ERR_ARGUMENT; a->filter = d; return HVS_OK;
    case HVSA_HFlip: case HVSA_VFlip: return d ? HVS_ERR_UNSUPPORTED : HVS_OK;
    case HVSA_UserData: return HVS_OK;
    }
    if (!plane) {
        switch (t->ti_Tag) {
        /* 3.2: group zoom 16.16; the scale range of each plane is checked when composing */
        case HVSA_ScaleX: if (d < 0x1000u || d > 0x100000u) return HVS_ERR_ARGUMENT; a->sx = d; return HVS_OK;
        case HVSA_ScaleY: if (d < 0x1000u || d > 0x100000u) return HVS_ERR_ARGUMENT; a->sy = d; return HVS_OK;
        case HVSA_CenterX: a->cx = (int32_t)d; return HVS_OK;
        case HVSA_CenterY: a->cy = (int32_t)d; return HVS_OK;
        }
        return HVS_ERR_ARGUMENT;
    }
    switch (t->ti_Tag) {
    case HVSA_SrcX: a->src_x = (int32_t)d; return HVS_OK;
    case HVSA_SrcY: a->src_y = (int32_t)d; return HVS_OK;
    case HVSA_Width: a->w = d; return HVS_OK;
    case HVSA_Height: a->h = d; return HVS_OK;
    case HVSA_DestWidth: a->dw = d; return HVS_OK;
    case HVSA_DestHeight: a->dh = d; return HVS_OK;
    case HVSA_AlphaMode: if (d > HVS_ALPHA_PREMULTIPLIED) return HVS_ERR_ARGUMENT; a->amode = d; return HVS_OK;
    case HVSA_Buffer: a->buffer = (struct HVSBuffer *)t->ti_Data; return HVS_OK;
    }
    return HVS_ERR_ARGUMENT;
}

/* plane window inside its buffer; 3.2: plane size on screen within the
 * card's scale range (with the group zoom: checked when composing) */
static uint32_t check_plane(const struct HVSPlane *p)
{
    const H3Attr *a = &p->nxt;
    const struct HVSBuffer *b = a->buffer;
    /* the plane size alone may be outside the card's range: what counts is
     * plane x group, checked when composing (HVS_ERR_UNSUPPORTED there) */
    if (a->dw && a->dw != a->w && (!p->group->session->lib->scaled || a->dw > a->w * 16u || a->dw * 16u < a->w))
        return HVS_ERR_UNSUPPORTED;
    if (a->dh && a->dh != a->h && (!p->group->session->lib->scaled || a->dh > a->h * 16u || a->dh * 16u < a->h))
        return HVS_ERR_UNSUPPORTED;
    if (!b) return HVS_OK;                           /* no buffer: not drawn */
    if (b->deleted || b->session != p->group->session) return HVS_ERR_OBJECT;
    if (!a->w || !a->h || a->src_x < 0 || a->src_y < 0 ||
        (uint32_t)a->src_x + a->w > b->w || (uint32_t)a->src_y + a->h > b->h) return HVS_ERR_ARGUMENT;
    return HVS_OK;
}

/* 3.8: bands other than WINDOWS only for the system session */
static int band_ok(const HVSSession *s, uint32_t band)
{ return band <= HVS_BAND_MENUS && (band == HVS_BAND_WINDOWS || s->system); }

HVSGroup *h3_create_group(HVSSession *s, const struct TagItem *tags)
{
    H3Lib *L = s->lib;
    struct HVSGroup *g;
    const struct TagItem *t, *it = tags;
    uint32_t e = HVS_OK, how = HVS_ORDER_FRONT;
    struct HVSGroup *rel = 0;
    if (!(g = L->pf.alloc(L->pf.ctx, sizeof(*g)))) { s->last_error = HVS_ERR_MEMORY; return 0; }
    g->session = s;
    g->nxt.alive = 1; g->nxt.visible = 1; g->nxt.alpha = 255u; g->nxt.sx = g->nxt.sy = 0x10000u;
    g->nxt.band = HVS_BAND_WINDOWS;
    while (!e && (t = next_tag(&it)) != 0) {
        if (t->ti_Tag == HVSA_Order) how = (uint32_t)t->ti_Data;
        else if (t->ti_Tag == HVSA_Relative) rel = (struct HVSGroup *)t->ti_Data;
        else if (t->ti_Tag == HVSA_UserData) g->user = (uint32_t)t->ti_Data;
        else if (t->ti_Tag == HVSA_Band) e = band_ok(s, (uint32_t)t->ti_Data) ? (g->nxt.band = (uint32_t)t->ti_Data, HVS_OK) : HVS_ERR_ARGUMENT;
        else e = apply_geometry(&g->nxt, t, 0);
    }
    if (!e && rel && !h3_is_group(L, rel)) e = HVS_ERR_OBJECT;
    if (!e) g->nxt.key = group_key_for(L, s->channel, g, how, rel, &e);
    if (e) { L->pf.free(L->pf.ctx, g); s->last_error = e; return 0; }
    g->next = s->groups; s->groups = g;      /* cur.alive = 0: appears with the commit */
    if (done(s, HVS_OK)) return 0;           /* not published: settle() freed it */
    return g;
}

void h3_delete_group(HVSGroup *g)
{
    g->nxt.alive = 0;
    (void)done(g->session, HVS_OK);
}

uint32_t h3_group_move(HVSGroup *g, int32_t x, int32_t y)
{ g->nxt.x = x; g->nxt.y = y; return done(g->session, HVS_OK); }

uint32_t h3_group_order(HVSGroup *g, uint32_t how, HVSGroup *rel)
{
    uint32_t e;
    int64_t k;
    if (rel && !h3_is_group(g->session->lib, rel)) return done(g->session, HVS_ERR_OBJECT);
    k = group_key_for(g->session->lib, g->session->channel, g, how, rel, &e);
    if (!e) g->nxt.key = k;
    return done(g->session, e);
}

uint32_t h3_group_scale(HVSGroup *g, uint32_t sx, uint32_t sy, int32_t cx, int32_t cy)
{
    if (sx < 0x1000u || sy < 0x1000u || sx > 0x100000u || sy > 0x100000u) return done(g->session, HVS_ERR_ARGUMENT);
    if ((sx != 0x10000u || sy != 0x10000u) && !g->session->lib->scaled) return done(g->session, HVS_ERR_UNSUPPORTED);
    g->nxt.sx = sx; g->nxt.sy = sy; g->nxt.cx = cx; g->nxt.cy = cy;
    return done(g->session, HVS_OK);           /* a plane outside the scale range: refused when composing */
}

uint32_t h3_group_show(HVSGroup *g, uint32_t v) { g->nxt.visible = v ? 1u : 0u; return done(g->session, HVS_OK); }

uint32_t h3_group_alpha(HVSGroup *g, uint32_t a)
{
    if (a > 255u) return done(g->session, HVS_ERR_ARGUMENT);
    g->nxt.alpha = a; return done(g->session, HVS_OK);
}

/* ------------------------------------------------------------- planes --- */
HVSPlane *h3_create_plane(HVSGroup *g, HVSBuffer *b, const struct TagItem *tags)
{
    HVSSession *s = g->session;
    H3Lib *L = s->lib;
    struct HVSPlane *p;
    const struct TagItem *t, *it = tags;
    uint32_t e = HVS_OK, how = HVS_ORDER_FRONT;
    struct HVSPlane *rel = 0;
    if (b && (b->deleted || b->session != s)) { s->last_error = HVS_ERR_OBJECT; return 0; }
    if (!(p = L->pf.alloc(L->pf.ctx, sizeof(*p)))) { s->last_error = HVS_ERR_MEMORY; return 0; }
    p->group = g;
    p->nxt.alive = 1; p->nxt.visible = 1; p->nxt.alpha = 255u; p->nxt.buffer = b;
    if (b) { p->nxt.w = b->w; p->nxt.h = b->h; }
    while (!e && (t = next_tag(&it)) != 0) {
        if (t->ti_Tag == HVSA_Order) how = (uint32_t)t->ti_Data;
        else if (t->ti_Tag == HVSA_Relative) rel = (struct HVSPlane *)t->ti_Data;
        else if (t->ti_Tag == HVSA_UserData) p->user = (uint32_t)t->ti_Data;
        else if (t->ti_Tag == HVSA_Buffer) e = HVS_ERR_ARGUMENT;      /* given as argument */
        else e = apply_geometry(&p->nxt, t, 1);
    }
    if (!e && rel && !h3_is_plane(L, rel)) e = HVS_ERR_OBJECT;
    if (!e) p->nxt.key = plane_key_for(g, p, how, rel, &e);
    p->next = g->planes; g->planes = p;
    if (!e) e = check_plane(p);
    if (e) { g->planes = p->next; L->pf.free(L->pf.ctx, p); s->last_error = e; return 0; }
    if (done(s, HVS_OK)) return 0;
    return p;
}

void h3_delete_plane(HVSPlane *p) { p->nxt.alive = 0; (void)done(p->group->session, HVS_OK); }

/* A plane command: the change is checked; if refused, only this change is
 * undone (the rest of an open transaction stays). */
#define PLANE_CMD(p, change) do { H3Attr old_; uint32_t e_; acopy(&old_, &(p)->nxt); change; \
    e_ = check_plane(p); if (e_) acopy(&(p)->nxt, &old_); return done((p)->group->session, e_); } while (0)

uint32_t h3_plane_move(HVSPlane *p, int32_t x, int32_t y) { PLANE_CMD(p, (p->nxt.x = x, p->nxt.y = y)); }
uint32_t h3_plane_scroll(HVSPlane *p, int32_t sx, int32_t sy) { PLANE_CMD(p, (p->nxt.src_x = sx, p->nxt.src_y = sy)); }
uint32_t h3_plane_size(HVSPlane *p, uint32_t w, uint32_t h) { PLANE_CMD(p, (p->nxt.w = w, p->nxt.h = h)); }
uint32_t h3_plane_scale(HVSPlane *p, uint32_t dw, uint32_t dh) { PLANE_CMD(p, (p->nxt.dw = dw, p->nxt.dh = dh)); }
uint32_t h3_plane_show(HVSPlane *p, uint32_t v) { PLANE_CMD(p, p->nxt.visible = v ? 1u : 0u); }

uint32_t h3_plane_alpha(HVSPlane *p, uint32_t a)
{
    if (a > 255u) return done(p->group->session, HVS_ERR_ARGUMENT);
    PLANE_CMD(p, p->nxt.alpha = a);
}

uint32_t h3_plane_buffer(HVSPlane *p, HVSBuffer *b)
{
    if (b && (b->deleted || b->session != p->group->session)) return done(p->group->session, HVS_ERR_OBJECT);
    PLANE_CMD(p, p->nxt.buffer = b);
}

uint32_t h3_plane_order(HVSPlane *p, uint32_t how, HVSPlane *rel)
{
    uint32_t e;
    int64_t k = plane_key_for(p->group, p, how, rel, &e);
    if (!e) p->nxt.key = k;
    return done(p->group->session, e);
}

/* -------------------------------------------------------- transactions --- */
/* 3.17: a refused commit leaves its transaction open (API rule 4), so before 3.17 the
 * next frame's Begin NESTED inside it and every following Commit only closed that nested level: "OK" with the old
 * generation, nothing published, for ever (no error). Now the first Begin after a refused commit continues the open
 * transaction instead of nesting, so the frame's Commit is an outermost commit again: published, or refused with an
 * error. An application that retries HVS_Commit without a new Begin works as before. */
uint32_t h3_begin(HVSSession *s)
{
    if (s->failed && s->depth == 1u) { s->failed = 0; return HVS_OK; }    /* continue the refused transaction */
    if (s->depth == 0xffffu) return HVS_ERR_STATE;
    ++s->depth;
    return HVS_OK;
}

uint32_t h3_commit(HVSSession *s, uint32_t *generation)
{
    uint32_t e;
    if (!s->depth) { s->last_error = HVS_ERR_STATE; return HVS_ERR_STATE; }
    if (--s->depth) { if (generation) *generation = s->last_gen; return HVS_OK; }   /* nested */
    if (!s->dirty) { if (generation) *generation = s->last_gen; return HVS_OK; }
    e = publish(s);
    if (e) { ++s->depth; s->failed = 1; s->last_error = e; return e; }    /* transaction stays open (API 4) */
    s->failed = 0;
    settle(s, 1);
    if (generation) *generation = s->last_gen;
    h3_reap(s->lib);
    return HVS_OK;
}

void h3_cancel(HVSSession *s) { s->depth = 0; s->failed = 0; settle(s, 0); h3_reap(s->lib); }

/* --------------------------------------------------------------- time --- */
uint32_t h3_frame(H3Lib *L)
{
    uint32_t a = 0, b = 1, n, us, d, est;
    if (!L->pf.dispstat) return 0;
    for (n = 0; n < 8u && a != b; ++n) {
        a = (L->pf.dispstat(L->pf.ctx) >> 12) & 63u;
        b = (L->pf.dispstat(L->pf.ctx) >> 12) & 63u;
    }
    us = L->pf.usec(L->pf.ctx);
    if (!L->f_init) { L->f_init = 1; L->f_raw = a; L->f_us = us; L->f_total = 1000u; return L->f_total; }
    d = (a - L->f_raw) & 63u;
    est = (us - L->f_us) / L->period_us;                   /* frames by the clock */
    if (est > d + 32u) d += ((est - d + 32u) / 64u) * 64u;    /* counter wrapped while nobody looked */
    L->f_total += d; L->f_raw = a; L->f_us = us;
    return L->f_total;
}

/* Sleeps for most of the wait (timer), then reads the counter until it
 * changes: at most ~2.5 ms of reading per call, never a lost frame. Time to
 * the next frame from the line counter (blank ~ 1/24 of the active lines). */
uint32_t h3_wait_frame(H3Lib *L, uint32_t frame)
{
    uint32_t f, t0 = L->pf.usec(L->pf.ctx), oh = 0, n = 0;
    status(L, 0, 0, 0, 0, &oh);
    for (;;) {
        uint32_t line, vt = oh + oh / 24u + 1u, left;
        f = h3_frame(L);
        if ((int32_t)(frame - f) <= 0) break;
        if (L->pf.usec(L->pf.ctx) - t0 > (frame - f + 4u) * L->period_us + 200000u) break;  /* output stopped */
        line = L->pf.dispstat(L->pf.ctx) & 0xfffu;
        if (h3_frame(L) != f) continue;              /* frame changed between the two reads */
        if (line > vt) line = vt;
        left = (frame - f - 1u) * L->period_us + (uint32_t)((uint64_t)(vt - line) * L->period_us / vt);
        if (left > 3000u && L->pf.sleep_us && ++n < 1000u) L->pf.sleep_us(L->pf.ctx, left - 2500u);
    }
    return f;
}

uint32_t h3_wait_generation(HVSSession *s, uint32_t gen, uint32_t event, uint32_t timeout_us)
{
    H3Lib *L = s->lib;
    uint32_t t0 = L->pf.usec(L->pf.ctx);
    if (event != HVS_EVF_SHOWN && event != HVS_EVF_RETIRED) return HVS_ERR_ARGUMENT;
    for (;;) {
        uint32_t shown, retired;
        status(L, &shown, &retired, 0, 0, 0);
        if (event == HVS_EVF_SHOWN ? shown >= gen : retired >= gen) { h3_reap(L); return HVS_OK; }
        if (timeout_us && L->pf.usec(L->pf.ctx) - t0 >= timeout_us) return HVS_ERR_TIMEOUT;
        h3_wait_frame(L, h3_frame(L) + 1u);
    }
}

/* 3.11: load and compose error of the scene as it would be after this session's commit (its staged state,
 * the others published). compose() runs only when something changed since the last measure. */
static void measure(H3Lib *L, HVSSession *s, uint32_t w, uint32_t h)
{
    uint32_t e = 0;
    if (L->ms_valid && L->ms_session == s && L->ms_mods == L->mods && L->ms_w == w && L->ms_h == h) return;
    if (!w || !h) { L->ms_load = 0; L->ms_err = HVS_ERR_NO_DISPLAY; }
    else { (void)compose(L, s, w, h, &e); L->ms_load = L->row_load; L->ms_err = e; }
    L->ms_session = s; L->ms_mods = L->mods; L->ms_w = w; L->ms_h = h; L->ms_valid = 1;
}

/* ---------------------------------------------------------- attributes --- */
uint32_t h3_get_attr(H3Lib *L, void *o, uint32_t attr, uint32_t *v)
{
    uint32_t shown, retired, flags, w, h;
    if (!v) return HVS_ERR_ARGUMENT;
    status(L, &shown, &retired, &flags, &w, &h);
    if (!o) {
        switch (attr) {
        case HVSA_Capabilities: *v = HVS_CAPF_GROUPS | HVS_CAPF_ORDER | HVS_CAPF_CLIP | HVS_CAPF_TRANSACTIONS |
                                     HVS_CAPF_FRAME | HVS_CAPF_ALPHA_MODES | (L->scaled ? HVS_CAPF_SCALE : 0u) |
                                     (L->yuv ? HVS_CAPF_YUV : 0u) | (L->tpz ? HVS_CAPF_DOWNSCALE : 0u) |
                                     HVS_CAPF_BANDS | HVS_CAPF_ROWLOAD | HVS_CAPF_ROWCYCLES |
                                     HVS_CAPF_PIP; return HVS_OK;   /* 3.10: PIP works since 3.0, the bit was never set */
        case HVSA_RowLoad: { uint32_t e; (void)compose(L, 0, w, h, &e); *v = L->row_load; return HVS_OK; }
        case HVSA_RowLoadLimit: *v = L->row_limit; return HVS_OK;
        case HVSA_RowCycles: { uint32_t e; (void)compose(L, 0, w, h, &e); *v = L->row_cycles_q; return HVS_OK; }
        case HVSA_RowCycleLimit: *v = cycle_limit(L, h); return HVS_OK;
        case HVSA_DisplayWidth: *v = w; return HVS_OK;
        case HVSA_DisplayHeight: *v = h; return HVS_OK;
        case HVSA_RefreshMilliHz: *v = L->period_us ? 1000000000u / L->period_us : 0; return HVS_OK;
        case HVSA_Frame: *v = h3_frame(L); return HVS_OK;
        case HVSA_FormatSupported: *v = (*v == HVS_FMT_ARGB8888 || *v == HVS_FMT_RGBA8888 ||
                                         *v == HVS_FMT_XRGB8888 || (*v == HVS_FMT_I420 && L->yuv)); return HVS_OK;
        case HVSA_MaxScaleUp: *v = L->scaled ? 0x100000u : 0x10000u; return HVS_OK;     /* 16x */
        case HVSA_MaxScaleDown: *v = L->scaled ? 0xaaabu : 0x10000u; return HVS_OK;    /* 2/3 */
        case HVSA_BudgetLBM: *v = L->scaled ? HVS3_LBM_WORDS : 0u; return HVS_OK;
        case HVSA_BudgetWords: *v = H3_MAX_RECORDS * 7u; return HVS_OK;
        case HVSA_Shown: *v = shown; return HVS_OK;
        case HVSA_Retired: *v = retired; return HVS_OK;
        }
        return HVS_ERR_ARGUMENT;
    }
    if (h3_is_session(L, o)) {
        HVSSession *s = o;
        switch (attr) {
        case HVSA_Channel: *v = s->channel; return HVS_OK;
        case HVSA_Name: *v = (uint32_t)(uintptr_t)s->name; return HVS_OK;
        case HVSA_Shown: *v = shown; return HVS_OK;
        case HVSA_Retired: *v = retired; return HVS_OK;
        case HVSA_Flags: *v = flags; return HVS_OK;
        case HVSA_LastError: *v = s->last_error; return HVS_OK;
        case HVSA_UserData: *v = s->user; return HVS_OK;
        case HVSA_SystemSession: *v = s->system; return HVS_OK;
        case HVSA_RowLoad: measure(L, s, w, h); *v = L->ms_load; return HVS_OK;      /* 3.11: staged scene */
        case HVSA_SceneError: measure(L, s, w, h); *v = L->ms_err; return HVS_OK;    /* 3.11: 0 = compose accepts it */
        case HVSA_BudgetUsed: {                         /* 3.8: words of the session's channel part */
            uint32_t e, words = compose(L, 0, w, h, &e);
            *v = e ? 0 : (s->channel == HVS_CHANNEL_OVERLAY ? L->split : words - L->split); return HVS_OK; }
        }
        return HVS_ERR_ARGUMENT;
    }
    if (h3_is_buffer(L, o)) {
        HVSBuffer *b = o;
        switch (attr) {
        case HVSA_Format: *v = b->format; return HVS_OK;
        case HVSA_Width: *v = b->w; return HVS_OK;
        case HVSA_Height: *v = b->h; return HVS_OK;
        case HVSA_BytesPerRow: *v = b->pitch; return HVS_OK;
        case HVSA_BusAddress: *v = BUS_ALIAS | b->bus; return HVS_OK;
        case HVSA_UserData: *v = b->user; return HVS_OK;
        }
        return HVS_ERR_ARGUMENT;
    }
    if (h3_is_group(L, o) || h3_is_plane(L, o)) {
        int plane = h3_is_plane(L, o);
        const H3Attr *a = plane ? &((HVSPlane *)o)->nxt : &((HVSGroup *)o)->nxt;
        switch (attr) {
        case HVSA_X: *v = (uint32_t)a->x; return HVS_OK;
        case HVSA_Y: *v = (uint32_t)a->y; return HVS_OK;
        case HVSA_Visible: *v = a->visible; return HVS_OK;
        case HVSA_Alpha: *v = a->alpha; return HVS_OK;
        case HVSA_Filter: *v = a->filter; return HVS_OK;
        case HVSA_HFlip: case HVSA_VFlip: *v = 0; return HVS_OK;
        case HVSA_UserData: *v = plane ? ((HVSPlane *)o)->user : ((HVSGroup *)o)->user; return HVS_OK;
        }
        if (!plane) switch (attr) {
            case HVSA_Band: *v = a->band; return HVS_OK;
            case HVSA_ScaleX: *v = a->sx; return HVS_OK;
            case HVSA_ScaleY: *v = a->sy; return HVS_OK;
            case HVSA_CenterX: *v = (uint32_t)a->cx; return HVS_OK;
            case HVSA_CenterY: *v = (uint32_t)a->cy; return HVS_OK;
        }
        if (plane) switch (attr) {
            case HVSA_SrcX: *v = (uint32_t)a->src_x; return HVS_OK;
            case HVSA_SrcY: *v = (uint32_t)a->src_y; return HVS_OK;
            case HVSA_Width: *v = a->w; return HVS_OK;
            case HVSA_Height: *v = a->h; return HVS_OK;
            case HVSA_DestWidth: *v = a->dw ? a->dw : a->w; return HVS_OK;
            case HVSA_DestHeight: *v = a->dh ? a->dh : a->h; return HVS_OK;
            case HVSA_AlphaMode: *v = a->amode; return HVS_OK;
            case HVSA_Buffer: *v = (uint32_t)(uintptr_t)a->buffer; return HVS_OK;
            case HVSA_Group: *v = (uint32_t)(uintptr_t)((HVSPlane *)o)->group; return HVS_OK;
        }
        return HVS_ERR_ARGUMENT;
    }
    return HVS_ERR_OBJECT;
}

uint32_t h3_set_attrs(H3Lib *L, void *o, const struct TagItem *tags)
{
    const struct TagItem *t, *it = tags;
    uint32_t e = HVS_OK;
    if (h3_is_plane(L, o)) {
        HVSPlane *p = o;
        H3Attr old;
        acopy(&old, &p->nxt);
        while (!e && (t = next_tag(&it)) != 0) {
            if (t->ti_Tag == HVSA_UserData) p->user = (uint32_t)t->ti_Data;
            else if (t->ti_Tag == HVSA_Buffer && t->ti_Data &&
                     (!h3_is_buffer(L, (void *)t->ti_Data) ||
                      ((HVSBuffer *)t->ti_Data)->session != p->group->session)) e = HVS_ERR_OBJECT;
            else e = apply_geometry(&p->nxt, t, 1);
        }
        if (!e) e = check_plane(p);
        if (e) acopy(&p->nxt, &old);
        return done(p->group->session, e);
    }
    if (h3_is_group(L, o)) {
        HVSGroup *g = o;
        H3Attr old;
        acopy(&old, &g->nxt);
        while (!e && (t = next_tag(&it)) != 0) {
            if (t->ti_Tag == HVSA_UserData) g->user = (uint32_t)t->ti_Data;
            else if (t->ti_Tag == HVSA_Band) {               /* 3.8: in FRONT of the new band */
                if (!band_ok(g->session, (uint32_t)t->ti_Data)) e = HVS_ERR_ARGUMENT;
                else if ((uint32_t)t->ti_Data != g->nxt.band) {
                    int64_t k;
                    g->nxt.band = (uint32_t)t->ti_Data;
                    k = group_key_for(L, g->session->channel, g, HVS_ORDER_FRONT, 0, &e);
                    if (!e) g->nxt.key = k;
                }
            }
            else e = apply_geometry(&g->nxt, t, 0);
        }
        if (e) acopy(&g->nxt, &old);
        return done(g->session, e);
    }
    if (h3_is_session(L, o)) {
        HVSSession *s = o;
        while ((t = next_tag(&it)) != 0) {
            if (t->ti_Tag == HVSA_UserData) s->user = (uint32_t)t->ti_Data;
            else return HVS_ERR_ARGUMENT;
        }
        return HVS_OK;
    }
    if (h3_is_buffer(L, o)) {
        HVSBuffer *b = o;
        while ((t = next_tag(&it)) != 0) {
            if (t->ti_Tag == HVSA_UserData) b->user = (uint32_t)t->ti_Data;
            else if (t->ti_Tag == HVSA_Palette) return HVS_ERR_FORMAT;
            else return HVS_ERR_ARGUMENT;
        }
        return HVS_OK;
    }
    return HVS_ERR_OBJECT;
}
