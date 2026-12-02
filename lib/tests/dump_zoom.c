/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* Prints the records hvs.library builds for the HVS3Test ZOOM scene. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "h3core.h"
#include "../../core/hvs3_core.h"

static uint32_t now_us = 1000000u, last[2][448], lastn[2], bus = 0x02000000u;
static void *s_alloc(void *c, uint32_t n) { (void)c; return calloc(1, n); }
static void s_free(void *c, void *p) { (void)c; free(p); }
static void *s_pix(void *c, uint32_t n, uint32_t *b) { (void)c; *b = bus; bus += (n + 4095u) & ~4095u; return calloc(1, n); }
static void s_pfree(void *c, void *p, uint32_t n) { (void)c; (void)n; free(p); }
static void s_flush(void *c, void *p, uint32_t n) { (void)c; (void)p; (void)n; }
static uint32_t s_set(void *c, uint32_t ch, const uint32_t *r, uint32_t n)
{ uint32_t i; (void)c; for (i = 0; i < n; ++i) last[ch][i] = r[i]; lastn[ch] = n; return 1; }
static void s_status(void *c, uint32_t *a, uint32_t *b, uint32_t *f, uint32_t *w, uint32_t *h)
{ (void)c; *a = 1; *b = 0; *f = 0; *w = 1920; *h = 1080; }
static uint32_t s_ds(void *c) { (void)c; return 0; }
static uint32_t s_us(void *c) { (void)c; return now_us += 3; }

#define TAGS(...) ((const struct TagItem []){ __VA_ARGS__, { TAG_DONE, 0 } })
int main(void)
{
    static H3Lib L; H3Platform pf; uint32_t e, n;      /* 3.8: ~9 KB more, not on a 68k stack */
    memset(&pf, 0, sizeof pf);
    pf.alloc = s_alloc; pf.free = s_free; pf.pix_alloc = s_pix; pf.pix_free = s_pfree; pf.flush = s_flush;
    pf.set_channel = s_set; pf.status = s_status; pf.dispstat = s_ds; pf.usec = s_us;
    h3_init(&L, &pf); L.scaled = 1;
    L.core_hz = 400000000u;                                   /* 3.15: exercise the scaler-cycle check (64-bit limit) */
    {
        HVSSession *s = h3_open_session(&L, 0, &e);
        HVSBuffer *bg = h3_create_buffer(s, 320, 200, 0), *chk = h3_create_buffer(s, 64, 64, 0);
        HVSGroup *gf = h3_create_group(s, TAGS({ HVSA_X, 200 }, { HVSA_Y, 700 })), *gz;
        { HVSPlane *p1 = h3_create_plane(gf, chk, TAGS({ HVSA_DestWidth, 256 }, { HVSA_DestHeight, 256 }, { HVSA_Filter, HVS_FILTER_NEAREST }));
          printf("gf %p plane1 %p err %u words %u scaled %u\n", (void *)gf, (void *)p1, (unsigned)s->last_error, (unsigned)lastn[0], (unsigned)L.scaled);
          if (p1) printf("  p1 nxt w %u h %u dw %u dh %u alive %u vis %u alpha %u buf %p key %08x%08x\n", (unsigned)p1->nxt.w, (unsigned)p1->nxt.h,
                         (unsigned)p1->nxt.dw, (unsigned)p1->nxt.dh, (unsigned)p1->nxt.alive, (unsigned)p1->nxt.visible, (unsigned)p1->nxt.alpha,
                         (void *)p1->nxt.buffer, (unsigned)(p1->nxt.key >> 32), (unsigned)p1->nxt.key);
          printf("  gf cur alive %u vis %u alpha %u sx %x key %08x%08x\n", (unsigned)gf->cur.alive, (unsigned)gf->cur.visible,
                 (unsigned)gf->cur.alpha, (unsigned)gf->cur.sx, (unsigned)(gf->cur.key >> 32), (unsigned)gf->cur.key); }
        h3_create_plane(gf, chk, TAGS({ HVSA_X, 300 }, { HVSA_DestWidth, 256 }, { HVSA_DestHeight, 256 }, { HVSA_Filter, HVS_FILTER_SMOOTH }));
        gz = h3_create_group(s, TAGS({ HVSA_X, 800 }, { HVSA_Y, 250 }));
        h3_create_plane(gz, bg, 0);
        printf("bg bus %08x chk bus %08x\n", bg->bus, chk->bus);
        for (n = 0; n < 400; n += 50) {
            uint32_t t = (n * 2u) % 240u, sc = 0xb333u + (t < 120u ? t : 240u - t) * 0x1ffffu / 120u, i;
            h3_begin(s);
            h3_group_move(gz, -500 + (int32_t)((n * 4u) % (1920u + 1000u)), 250);
            h3_group_scale(gz, sc, sc, 160, 100);
            e = h3_commit(s, 0);
            printf("frame %u scale %05x commit %u words %u load %u cyc %u lim %u\n", n, sc, e, lastn[0], (unsigned)L.row_load, (unsigned)L.row_cycles_q, (unsigned)L.cyc_limit_q);
            for (i = 0; i < lastn[0]; i += (last[0][i] >> 24) & 0x3fu) {
                uint32_t *r = &last[0][i], k, nw = (r[0] >> 24) & 0x3fu;
                printf("  [%2u]", nw);
                for (k = 0; k < nw; ++k) printf(" %08x", r[k]);
                printf("\n");
            }
        }
        h3_close_session(s);
    }
    {   /* 3.8 bands: WM backdrop, bar, menus around an OVERLAY window and a PIP window */
        HVSSession *wm = h3_open_session(&L, TAGS({ HVSA_SystemSession, 1 }), &e);
        HVSSession *a = h3_open_session(&L, 0, &e), *v = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_PIP }), &e);
        HVSBuffer *bb = h3_create_buffer(wm, 1920, 1080, 0), *bbar = h3_create_buffer(wm, 1920, 31, 0), *bm = h3_create_buffer(wm, 260, 400, 0);
        HVSBuffer *ba = h3_create_buffer(a, 400, 300, 0), *bv = h3_create_buffer(v, 320, 180, 0);
        HVSGroup *gm = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_MENUS }, { HVSA_X, 118 }, { HVSA_Y, 31 }));
        HVSGroup *gbar = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_BAR }));
        HVSGroup *gv = h3_create_group(v, TAGS({ HVSA_X, 600 }, { HVSA_Y, 10 }));
        HVSGroup *ga = h3_create_group(a, TAGS({ HVSA_X, 50 }, { HVSA_Y, 20 }));
        HVSGroup *gb = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_BACKDROP }));
        uint32_t step, ch, i;
        h3_create_plane(gm, bm, 0); h3_create_plane(gbar, bbar, 0);
        h3_create_plane(gv, bv, TAGS({ HVSA_DestWidth, 640 }, { HVSA_DestHeight, 360 }));
        h3_create_plane(ga, ba, 0); h3_create_plane(gb, bb, 0);
        printf("bands: bb %08x bbar %08x bm %08x ba %08x bv %08x\n", bb->bus, bbar->bus, bm->bus, ba->bus, bv->bus);
        for (step = 0; step < 6; ++step) {
            switch (step) {
            case 1: h3_group_order(gv, HVS_ORDER_FRONT, 0); h3_group_order(ga, HVS_ORDER_FRONT, 0); break;
            case 2: h3_set_attrs(&L, gbar, TAGS({ HVSA_Band, HVS_BAND_MENUS })); break;
            case 3: h3_set_attrs(&L, gbar, TAGS({ HVSA_Band, HVS_BAND_BAR })); h3_group_show(gm, 0); break;
            case 4: h3_begin(wm); h3_group_show(gb, 0); h3_group_show(gm, 1); h3_commit(wm, 0); break;
            case 5: h3_group_move(ga, -100, 1050); break;
            }
            printf("step %u split %u words %u/%u load %u cyc %u\n", step, (unsigned)L.split, (unsigned)lastn[0], (unsigned)lastn[1], (unsigned)L.row_load, (unsigned)L.row_cycles_q);
            for (ch = 0; ch < 2; ++ch)
                for (i = 0; i < lastn[ch]; i += (last[ch][i] >> 24) & 0x3fu) {
                    uint32_t *r = &last[ch][i], k, nw = (r[0] >> 24) & 0x3fu;
                    if (!nw) break;
                    printf("  ch%u [%2u]", ch, nw);
                    for (k = 0; k < nw; ++k) printf(" %08x", r[k]);
                    printf("\n");
                }
        }
        h3_close_session(wm); h3_close_session(a); h3_close_session(v);
    }
    return 0;
}
