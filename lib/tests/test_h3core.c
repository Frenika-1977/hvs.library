/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* Host tests of the hvs.library 3 core against a simulated card that uses the
 * real card validation (hvs3_core.c) and a simulated HVS clock. */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "h3core.h"
#include "../../core/hvs3_core.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

/* ---------------------------------------------------------- simulation --- */
#define PERIOD 16683u
static uint32_t now_us = 5000000u;
static uint32_t frame_of(uint32_t t) { return t / PERIOD; }

/* card: current records per channel, publications for retirement */
static HVS3Core vcard;
static uint32_t card_gen, card_calls, card_rejects;
static uint32_t pub_gen[4096], pub_frame[4096], npub;
static uint32_t cur_rec[2][64 * 7], cur_words[2];

/* pixel memory: bus address = index in a table, to detect use after free */
#define NBUF 65536
static struct { void *p; uint32_t bus, bytes, live; } pix[NBUF];
static uint32_t npix, next_bus = 0x02000000u, pix_live;

static void w_stub(void *c, uint32_t w, uint32_t v) { (void)c; (void)w; (void)v; }
static uint32_t k_stub(void *c, uint32_t f) { (void)c; return f ? 0x2a0u : 0x2c0u; }
static void f_stub(void *c, uint32_t h) { (void)c; (void)h; }

static void *s_alloc(void *c, uint32_t n) { (void)c; return calloc(1, n); }
static void s_free(void *c, void *p) { (void)c; free(p); }
static void *s_pix_alloc(void *c, uint32_t n, uint32_t *bus)
{
    void *p; (void)c;
    n &= ~H3_PIX_PAGE;                                         /* 3.15: page aligned (the host does not align) */
    p = calloc(1, n);
    if (!p || npix == NBUF) return 0;
    for (;;) {                                                  /* reuse addresses after ~1 GB, never a live block */
        uint32_t j, clash = 0;
        if (next_bus + n > 0x3c000000u) next_bus = 0x02000000u;
        for (j = 0; j < npix && !clash; ++j)
            if (pix[j].live && next_bus < pix[j].bus + pix[j].bytes && pix[j].bus < next_bus + n) clash = pix[j].bus + pix[j].bytes;
        if (!clash) break;
        next_bus = (clash + 4095u) & ~4095u;
    }
    pix[npix].p = p; pix[npix].bus = next_bus; pix[npix].bytes = n; pix[npix].live = 1;
    *bus = next_bus; next_bus += (n + 4095u) & ~4095u; ++npix; ++pix_live;
    return p;
}
static int last_op = -1;
static void s_pix_free(void *c, void *p, uint32_t n)
{
    uint32_t i; (void)c; (void)n; (void)last_op;
    for (i = npix; i-- > 0;) if (pix[i].p == p && pix[i].live) { pix[i].live = 0; --pix_live; free(p); return; }
    printf("FAIL pix_free of unknown block\n"); ++fails;
}
static void s_flush(void *c, void *p, uint32_t n) { (void)c; (void)p; (void)n; }

static uint32_t retired_floor;
static uint32_t retired_now(void)
{
    /* list g is no longer read when g+1 was published 2 frames ago (ring of the last publications) */
    uint32_t i, f = frame_of(now_us);
    for (i = npub > 64u ? npub - 64u : 0u; i < npub; ++i)
        if (f >= pub_frame[i % 4096u] + 2u && pub_gen[i % 4096u] - 1u > retired_floor) retired_floor = pub_gen[i % 4096u] - 1u;
    return retired_floor;
}

static void ring_add(void);
static int force_reject_ch = -1;                 /* 3.8 test: the card refuses the next call on this channel */
static uint32_t forced_rejects;
static uint32_t s_set_channel(void *c, uint32_t ch, const uint32_t *r, uint32_t n)
{
    uint32_t e, i; (void)c;
    if ((int)ch == force_reject_ch) { force_reject_ch = -1; ++forced_rejects; return 0x80000000u | 5u; }
    ++card_calls;
    vcard.out_w = 1920; vcard.out_h = 1080;
    e = hvs3_set_records(&vcard, ch, r, n);
    if (e) { ++card_rejects; return e; }
    /* like card B5: 3 list slots, a slot is reused only when its list is retired (drain) */
    { uint32_t guard = 0; while (retired_now() + 2u < card_gen && ++guard < 100000u) now_us += 100u;
      if (guard >= 100000u) { printf("FAIL card drain stuck\n"); ++fails; } }
    for (i = 0; i < n; ++i) cur_rec[ch][i] = r[i];
    cur_words[ch] = n;
    ++card_gen;
    pub_gen[npub % 4096u] = card_gen; pub_frame[npub % 4096u] = frame_of(now_us); ++npub;
    ring_add();
    return card_gen;
}
static void s_status(void *c, uint32_t *sh, uint32_t *re, uint32_t *fl, uint32_t *w, uint32_t *h)
{ (void)c; *sh = card_gen; *re = retired_now(); *fl = 0; *w = 1920; *h = 1080; }
static uint32_t s_dispstat(void *c)
{
    uint32_t f = frame_of(now_us), ph = now_us % PERIOD, line = ph * 1125u / PERIOD; (void)c;
    if (line > 1080u) line = 1080u;
    return ((f & 63u) << 12) | line;
}
static uint32_t s_usec(void *c) { (void)c; now_us += 3u; return now_us; }
static int dbg_sleep;
static void s_sleep(void *c, uint32_t us) { (void)c; (void)dbg_sleep; now_us += us; }

/* no list the HVS may still read (generation > retired) points into freed memory:
 * every published list is kept with its records */
#define RING 2048u
static uint32_t ring_rec[RING][2][64 * 7], ring_words[RING][2], ring_gen[RING];
static void ring_add(void)
{
    uint32_t i = card_gen % RING, ch, k;
    for (ch = 0; ch < 2; ++ch) { ring_words[i][ch] = cur_words[ch]; for (k = 0; k < cur_words[ch]; ++k) ring_rec[i][ch][k] = cur_rec[ch][k]; }
    ring_gen[i] = card_gen;
}
static H3Lib L;
static void check_no_use_after_free(void)
{
    uint32_t r = retired_now(), g, ch, k, j;
    if (card_gen - r >= RING) { printf("FAIL ring too small\n"); ++fails; return; }
    for (g = r + 1u; g <= card_gen; ++g) {
        uint32_t i = g % RING;
        if (ring_gen[i] != g) continue;
        for (ch = 0; ch < 2; ++ch)
            for (k = 0; k < ring_words[i][ch]; k += (ring_rec[i][ch][k] >> 24) & 0x3fu) {
                uint32_t n = (ring_rec[i][ch][k] >> 24) & 0x3fu;
                uint32_t a = ring_rec[i][ch][k + (n == 16u ? 5u : 4u)] & 0x3fffffffu;
                for (j = npix; j-- > 0;)                 /* newest block at this address */
                    if (a >= pix[j].bus && a < pix[j].bus + pix[j].bytes) {
                        if (pix[j].live) break;
                        { uint32_t q, lv = 0; for (q = 0; q < npix; ++q) if (pix[q].live && a >= pix[q].bus && a < pix[q].bus + pix[q].bytes) lv = q + 1;
                          printf("FAIL list gen %u (retired %u, shown %u) uses freed buffer at %08x (newest #%u %08x+%u, live holder %u of %u) ch %u rec %u: %08x %08x %08x %08x\n", g, r, card_gen, a, j, pix[j].bus, pix[j].bytes, lv, npix, ch, k / 7u, ring_rec[i][ch][k], ring_rec[i][ch][k+1], ring_rec[i][ch][k+2], ring_rec[i][ch][k+6]);
                          { struct HVSSession *S; struct HVSGroup *G; struct HVSPlane *P;
                            for (S = L.sessions; S; S = S->next) for (G = S->groups; G; G = G->next) for (P = G->planes; P; P = P->next) {
                              if (P->cur.buffer && (P->cur.buffer->bus == 0x02000000u || P->cur.buffer->deleted)) printf("  plane %p cur.buffer %p bus %08x del %u alive %u/%u\n", (void*)P, (void*)P->cur.buffer, P->cur.buffer->bus, P->cur.buffer->deleted, P->cur.alive, P->nxt.alive); } } }
                        ++fails; return;
                    }
            }
    }
}
static void lib_init(void)
{
    H3Platform pf;
    HVS3CoreIO io;
    memset(&pf, 0, sizeof pf);
    pf.alloc = s_alloc; pf.free = s_free; pf.pix_alloc = s_pix_alloc; pf.pix_free = s_pix_free; pf.flush = s_flush;
    pf.set_channel = s_set_channel; pf.status = s_status; pf.dispstat = s_dispstat; pf.usec = s_usec; pf.sleep_us = s_sleep;
    io.ctx = 0; io.write = w_stub; io.buddy_free = f_stub; io.kernel = k_stub;
    hvs3_init(&vcard, &io, 1920, 1080);
    h3_init(&L, &pf);
    L.scaled = 1;                                   /* card B7 */
}
static void advance_frames(uint32_t n) { now_us += n * PERIOD; h3_reap(&L); }

#define TAGS(...) ((const struct TagItem []){ __VA_ARGS__, { TAG_DONE, 0 } })

/* --------------------------------------------------------------- tests --- */
static void test_basic(void)
{
    uint32_t e, gen = 0, g0;
    HVSSession *s = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    HVSBuffer *b; HVSGroup *g; HVSPlane *p;
    CHECK(s && !e);
    b = h3_create_buffer(s, 320, 200, 0);
    CHECK(b && b->pitch == 1280u);
    { uint32_t v = 0; CHECK(h3_get_attr(&L, b, HVSA_BusAddress, &v) == HVS_OK && v == (0xc0000000u | b->bus)); }
    g = h3_create_group(s, TAGS({ HVSA_X, 100 }, { HVSA_Y, 50 }));
    CHECK(g != 0);
    p = h3_create_plane(g, b, TAGS({ HVSA_X, 10 }, { HVSA_Y, 20 }));
    CHECK(p != 0);
    CHECK(cur_words[0] == 7u);
    CHECK((cur_rec[0][1] & 0xfffu) == 110u && ((cur_rec[0][1] >> 12) & 0xfffu) == 70u);
    CHECK((cur_rec[0][2] & 0xffffu) == 320u && ((cur_rec[0][2] >> 16) & 0xfffu) == 200u);
    CHECK((cur_rec[0][4] & 0x3fffffffu) == b->bus && cur_rec[0][6] == 1280u);
    /* left edge: clipped, source offset */
    CHECK(h3_group_move(g, -60, 50) == HVS_OK);
    CHECK((cur_rec[0][1] & 0xfffu) == 0u && (cur_rec[0][2] & 0xffffu) == 270u);
    CHECK((cur_rec[0][4] & 0x3fffffffu) == b->bus + 50u * 4u);
    /* bottom right edge */
    CHECK(h3_group_move(g, 1800, 1000) == HVS_OK);
    CHECK((cur_rec[0][2] & 0xffffu) == 110u && ((cur_rec[0][2] >> 16) & 0xfffu) == 60u);
    /* fully off screen: no record, buffer dropped from the list */
    CHECK(h3_group_move(g, -5000, 99999) == HVS_OK);
    CHECK(cur_words[0] == 0u && b->in_list == 0u && b->drop_gen == card_gen);
    /* transaction: one card call for several commands */
    g0 = card_calls;
    CHECK(h3_begin(s) == HVS_OK);
    CHECK(h3_group_move(g, 0, 0) == HVS_OK);
    CHECK(h3_plane_scroll(p, 8, 4) == HVS_ERR_ARGUMENT);          /* 8 + 320 > 320: refused, rest kept */
    CHECK(h3_plane_size(p, 100, 100) == HVS_OK);
    CHECK(h3_plane_scroll(p, 8, 4) == HVS_OK);
    CHECK(card_calls == g0);
    CHECK(h3_commit(s, &gen) == HVS_OK && gen == card_gen && card_calls == g0 + 1u);
    CHECK((cur_rec[0][4] & 0x3fffffffu) == b->bus + 4u * 1280u + 8u * 4u && (cur_rec[0][2] & 0xffffu) == 100u);
    /* refused command: scene unchanged, other staged change kept */
    CHECK(h3_begin(s) == HVS_OK);
    CHECK(h3_group_move(g, 5, 5) == HVS_OK);
    CHECK(h3_plane_size(p, 400, 10) == HVS_ERR_ARGUMENT);        /* wider than the buffer */
    CHECK(p->nxt.w == 100u && g->nxt.x == 5);
    CHECK(h3_commit(s, 0) == HVS_OK && (cur_rec[0][1] & 0xfffu) == 15u && (cur_rec[0][2] & 0xffffu) == 100u);
    /* cancel */
    CHECK(h3_begin(s) == HVS_OK);
    CHECK(h3_group_move(g, 700, 700) == HVS_OK);
    h3_cancel(s);
    CHECK(g->nxt.x == 5 && (cur_rec[0][1] & 0xfffu) == 15u);
    /* 3.0 limits */
    CHECK(h3_group_scale(g, 0x20000, 0x20000, 0, 0) == HVS_OK);       /* 3.2: zoom (card B7) */
    CHECK(h3_group_scale(g, 0x10000, 0x10000, 0, 0) == HVS_OK);
    CHECK(h3_create_buffer(s, 10, 10, TAGS({ HVSA_Format, HVS_FMT_I420 })) == 0 && s->last_error == HVS_ERR_FORMAT);
    /* alpha, alpha modes, XRGB */
    CHECK(h3_group_alpha(g, 128) == HVS_OK && h3_plane_alpha(p, 128) == HVS_OK);
    CHECK((cur_rec[0][1] >> 24) == 128u * 128u / 255u);
    CHECK(h3_set_attrs(&L, p, TAGS({ HVSA_AlphaMode, HVS_ALPHA_FIXED })) == HVS_OK && (cur_rec[0][2] >> 30) == 1u);
    /* delete a shown buffer: freed only after retirement */
    {
        uint32_t live = pix_live;
        h3_delete_buffer(b);
        CHECK(cur_words[0] == 0u && pix_live == live);
        advance_frames(3);
        CHECK(pix_live == live - 1u);
    }
    h3_close_session(s);
    advance_frames(3);
    CHECK(h3_idle(&L));
    check_no_use_after_free();
    printf("basic: done\n");
}

static void test_z_and_budget(void)
{
    uint32_t e, i;
    HVSSession *a = h3_open_session(&L, TAGS({ HVSA_Name, (uintptr_t)"A" }), &e);
    HVSSession *c = h3_open_session(&L, 0, &e);
    HVSBuffer *ba = h3_create_buffer(a, 64, 64, 0), *bc = h3_create_buffer(c, 64, 64, 0);
    HVSGroup *ga = h3_create_group(a, 0), *gc = h3_create_group(c, 0), *ga2;
    HVSPlane *pa = h3_create_plane(ga, ba, 0), *pc = h3_create_plane(gc, bc, 0), *many[70];
    CHECK(pa && pc);
    /* gc created last: in front (last record) */
    CHECK(cur_words[0] == 14u && (cur_rec[0][7 + 4] & 0x3fffffffu) == bc->bus);
    CHECK(h3_group_order(ga, HVS_ORDER_FRONT, 0) == HVS_OK && (cur_rec[0][7 + 4] & 0x3fffffffu) == ba->bus);
    CHECK(h3_group_order(ga, HVS_ORDER_BELOW, gc) == HVS_OK && (cur_rec[0][4] & 0x3fffffffu) == ba->bus);
    ga2 = h3_create_group(a, TAGS({ HVSA_Order, HVS_ORDER_ABOVE }, { HVSA_Relative, (uintptr_t)ga }));
    CHECK(ga2 && h3_create_plane(ga2, ba, TAGS({ HVSA_X, 500 })) != 0);
    CHECK(cur_words[0] == 21u && (cur_rec[0][7 + 1] & 0xfffu) == 500u);   /* between ga and gc */
    /* many ABOVE insertions at the same place: relabel keeps the order */
    for (i = 0; i < 40u; ++i) CHECK(h3_group_order(ga2, HVS_ORDER_ABOVE, ga) == HVS_OK);
    CHECK((cur_rec[0][7 + 1] & 0xfffu) == 500u);
    /* budget: 64 visible records per channel */
    CHECK(h3_begin(a) == HVS_OK);
    for (i = 0; i < 62u; ++i) many[i] = h3_create_plane(ga, ba, TAGS({ HVSA_X, (uintptr_t)(i * 10u) }));
    CHECK(h3_commit(a, 0) == HVS_ERR_BUDGET);                    /* 3 + 62 = 65 */
    CHECK(cur_words[0] == 21u && a->depth == 1u);                 /* screen unchanged, still open */
    h3_delete_plane(many[61]);
    CHECK(h3_commit(a, 0) == HVS_OK && cur_words[0] == 64u * 7u);
    /* off screen planes cost nothing */
    CHECK(h3_create_plane(ga, ba, TAGS({ HVSA_X, (uintptr_t)-1000 })) != 0);
    CHECK(cur_words[0] == 64u * 7u);
    h3_close_session(a);
    CHECK(cur_words[0] == 7u);
    h3_close_session(c);
    advance_frames(3);
    CHECK(h3_idle(&L) && pix_live == 0u);
    check_no_use_after_free();
    printf("z and budget: done\n");
}

static void test_frames(void)
{
    uint32_t f0 = h3_frame(&L), f1, t0;
    advance_frames(5);
    f1 = h3_frame(&L);
    CHECK(f1 - f0 == 5u);
    advance_frames(200);                                          /* counter wrapped 3 times unseen */
    CHECK(h3_frame(&L) - f1 == 200u);
    f1 = h3_frame(&L); t0 = now_us;
    CHECK(h3_wait_frame(&L, f1 + 3u) == f1 + 3u); dbg_sleep = 0;
    if (now_us - t0 > 3u * PERIOD + 3000u) printf("dbg wait took %u us\n", now_us - t0);
    CHECK(now_us - t0 <= 3u * PERIOD + 3000u);
    printf("frames: done\n");
}

static uint32_t rnd(uint32_t *s) { *s = *s * 1103515245u + 12345u; return (*s >> 16) & 0x7fffu; }

/* random model: no list ever uses a freed buffer, card never refuses */
static void test_random(void)
{
    uint32_t e, step, seed = 12345u;
    HVSSession *s[3]; HVSBuffer *b[3][6]; HVSGroup *g[3][4]; HVSPlane *p[3][4][4];
    uint32_t i, j, k;
#define RND() rnd(&seed)
    memset(b, 0, sizeof b); memset(g, 0, sizeof g); memset(p, 0, sizeof p);
    for (i = 0; i < 3; ++i) {
        s[i] = h3_open_session(&L, TAGS({ HVSA_Channel, i == 2 ? 1u : 0u }), &e);
        for (j = 0; j < 6; ++j) b[i][j] = h3_create_buffer(s[i], 32 + RND() % 400, 32 + RND() % 300, 0);
        for (j = 0; j < 4; ++j) {
            g[i][j] = h3_create_group(s[i], 0);
            for (k = 0; k < 4; ++k) p[i][j][k] = h3_create_plane(g[i][j], b[i][RND() % 6], 0);
        }
    }
    for (step = 0; step < 200000u; ++step) {
        uint32_t si = RND() % 3, gi = RND() % 4, pi = RND() % 4, op = RND() % 12;
        HVSSession *S = s[si];
        /* objects can vanish (cancelled transaction): validate like the Amiga glue does */
        if (g[si][gi] && !h3_is_group(&L, g[si][gi])) { g[si][gi] = 0; for (k = 0; k < 4; ++k) p[si][gi][k] = 0; }
        if (p[si][gi][pi] && !h3_is_plane(&L, p[si][gi][pi])) p[si][gi][pi] = 0;
        for (k = 0; k < 6; ++k) if (b[si][k] && !h3_is_buffer(&L, b[si][k])) b[si][k] = 0;
        if (!g[si][gi]) { g[si][gi] = h3_create_group(S, 0); continue; }
        if (!p[si][gi][pi]) {
            uint32_t bi = RND() % 6;
            if (!b[si][bi]) b[si][bi] = h3_create_buffer(S, 32 + RND() % 400, 32 + RND() % 300, 0);
            p[si][gi][pi] = h3_create_plane(g[si][gi], b[si][bi], 0);
            continue;
        }
        last_op = (int)op;
        switch (op) {
        case 0: h3_group_move(g[si][gi], (int32_t)(RND() % 2600) - 400, (int32_t)(RND() % 1600) - 300); break;
        case 1: h3_plane_move(p[si][gi][pi], (int32_t)(RND() % 400) - 200, (int32_t)(RND() % 400) - 200); break;
        case 2: h3_group_order(g[si][gi], 1 + RND() % 2, 0); break;
        case 3: { uint32_t bi = RND() % 6; if (b[si][bi]) h3_plane_buffer(p[si][gi][pi], b[si][bi]); } break;
        case 4: { uint32_t bi = RND() % 6;           /* delete a buffer, maybe shown */
                  if (b[si][bi]) { h3_delete_buffer(b[si][bi]); b[si][bi] = 0; } } break;
        case 5: h3_plane_scroll(p[si][gi][pi], RND() % 50, RND() % 50); break;
        case 6: h3_group_show(g[si][gi], RND() % 4 != 0); break;
        case 7: h3_delete_plane(p[si][gi][pi]); p[si][gi][pi] = 0; break;
        case 8: if (RND() % 8 == 0) { h3_delete_group(g[si][gi]); g[si][gi] = 0; for (k = 0; k < 4; ++k) p[si][gi][k] = 0; } break;
        case 9: h3_begin(S); h3_group_move(g[si][gi], RND() % 1900, RND() % 1000); h3_plane_size(p[si][gi][pi], 1 + RND() % 64, 1 + RND() % 64);
                if (RND() % 3) h3_commit(S, 0); else h3_cancel(S); break;
        case 10: now_us += RND() % (PERIOD * 2u); h3_reap(&L); break;
        case 11: if (RND() % 2) h3_plane_alpha(p[si][gi][pi], RND() % 256);
                 else if (RND() % 2) h3_group_scale(g[si][gi], 0xc000u + RND() % 0x20000u, 0xc000u + RND() % 0x20000u,
                                                    (int32_t)(RND() % 200), (int32_t)(RND() % 200));
                 else h3_plane_scale(p[si][gi][pi], 0, 0);
                 break;
        }
        if (step % 7u == 0u) check_no_use_after_free();
        if (fails > 20) break;
    }
    for (i = 0; i < 3; ++i) h3_close_session(s[i]);
    advance_frames(4);
    CHECK(h3_idle(&L) && pix_live == 0u);
    CHECK(card_rejects == 0u);
    printf("random: %u steps, card calls %u, rejects %u, commits %u, refused by the library %u\n",
           step, card_calls, card_rejects, L.commits, L.rejected);
}

/* 3.2 zoom: plane size on screen, group zoom around its centre, clipping, limits */
static void test_zoom(void)
{
    uint32_t e, *r = cur_rec[0];
    HVSSession *s = h3_open_session(&L, 0, &e);
    HVSBuffer *b = h3_create_buffer(s, 128, 64, 0);
    HVSGroup *g = h3_create_group(s, TAGS({ HVSA_X, 100 }, { HVSA_Y, 100 }));
    HVSPlane *p = h3_create_plane(g, b, TAGS({ HVSA_DestWidth, 256 }, { HVSA_DestHeight, 128 }));
    CHECK(p != 0);
    CHECK(cur_words[0] == 16u && ((r[0] >> 24) & 0x3fu) == 16u && !(r[0] & (1u << 4)));
    CHECK((r[1] & 0xfffu) == 100u && (r[2] & 0xffffu) == 256u && (r[2] >> 16) == 128u);
    CHECK((r[3] & 0xffffu) == 128u && ((r[3] >> 16) & 0xfffu) == 64u);
    CHECK((r[5] & 0x3fffffffu) == b->bus && r[7] == b->pitch && r[12] == 0u);
    /* nearest filter */
    CHECK(h3_set_attrs(&L, p, TAGS({ HVSA_Filter, HVS_FILTER_NEAREST })) == HVS_OK && r[12] == 1u);
    /* back to 1:1 = unity record */
    CHECK(h3_plane_scale(p, 128, 64) == HVS_OK && cur_words[0] == 7u && (r[0] & (1u << 4)));
    /* group zoom 2x around (64,32): plane at 0,0 128x64 -> -64,-32 256x128 relative to the origin */
    CHECK(h3_group_scale(g, 0x20000, 0x20000, 64, 32) == HVS_OK);
    CHECK(cur_words[0] == 16u && (r[1] & 0xfffu) == 36u && ((r[1] >> 12) & 0xfffu) == 68u);
    CHECK((r[2] & 0xffffu) == 256u && (r[2] >> 16) == 128u);
    /* zoomed and clipped at the left edge: half of it out -> 64 source px for 128 screen px */
    CHECK(h3_group_move(g, -64, 100) == HVS_OK);                      /* X0 = -64 + 64 + (0 - 64) * 2 = -128 */
    CHECK((r[1] & 0xfffu) == 0u && (r[2] & 0xffffu) == 128u && (r[3] & 0xffffu) == 64u);
    CHECK((r[5] & 0x3fffffffu) == b->bus + 64u * 4u);
    /* out of range: 2x group on a 0.5 plane is fine (1.0), 0.5 alone is refused, scene unchanged */
    CHECK(h3_group_move(g, 100, 100) == HVS_OK);
    CHECK(h3_plane_scale(p, 64, 32) == HVS_OK && cur_words[0] == 7u);  /* 0.5 x 2 = 1: unity */
    CHECK(h3_group_scale(g, 0x10000, 0x10000, 0, 0) == HVS_ERR_UNSUPPORTED);   /* plane alone 0.5 */
    CHECK(cur_words[0] == 7u && g->cur.sx == 0x20000u);
    CHECK(h3_plane_scale(p, 60, 30) == HVS_OK);                          /* 0.47 x 2 = 0.94 */
    CHECK(h3_plane_scale(p, 40, 20) == HVS_ERR_UNSUPPORTED || h3_plane_scale(p, 40, 20) == HVS_OK);
    /* LBM: 4 planes 1600 px wide source (12800 words each) do not fit 32768 */
    {
        HVSBuffer *wide = h3_create_buffer(s, 1600, 4, 0);
        HVSGroup *g2 = h3_create_group(s, TAGS({ HVSA_ScaleX, 0x10000 }));
        uint32_t i, ok = 0;
        h3_group_scale(g, 0x10000, 0x10000, 0, 0);
        h3_plane_scale(p, 128, 64);
        for (i = 0; i < 4; ++i)
            if (h3_create_plane(g2, wide, TAGS({ HVSA_Y, (uintptr_t)(i * 10u) }, { HVSA_DestWidth, 1200 }))) ++ok;
        CHECK(ok == 2u && s->last_error == HVS_ERR_BUDGET);              /* 2 x 12800 = 25600 fit, 3 do not */
    }
    /* no card B7: zoom refused, 1:1 still works */
    L.scaled = 0;
    CHECK(h3_plane_scale(p, 256, 128) == HVS_ERR_UNSUPPORTED);
    L.scaled = 1;
    h3_close_session(s);
    advance_frames(3);
    CHECK(h3_idle(&L));
    check_no_use_after_free();
    printf("zoom: done\n");
}

static void test_i420(void)
{
    uint32_t e, *r = cur_rec[0];
    struct HVSBufferInfo bi;
    HVSSession *s = h3_open_session(&L, 0, &e);
    HVSBuffer *b;
    HVSGroup *g;
    HVSPlane *p;
    L.yuv = 0;
    CHECK(h3_create_buffer(s, 320, 240, TAGS({ HVSA_Format, HVS_FMT_I420 })) == 0 && s->last_error == HVS_ERR_FORMAT);
    L.yuv = 1;
    b = h3_create_buffer(s, 320, 240, TAGS({ HVSA_Format, HVS_FMT_I420 }));
    CHECK(b != 0 && b->pitch == 320u && b->cpitch == 192u && b->uoff == 320u * 240u && b->voff == b->uoff + 192u * 120u);
    bi.bi_Size = sizeof bi;
    CHECK(h3_lock_buffer(b, &bi) == HVS_OK && bi.bi_Planes == 3u && bi.bi_BytesPerRow[1] == 192u);
    h3_unlock_buffer(b);
    g = h3_create_group(s, TAGS({ HVSA_X, 100 }, { HVSA_Y, 100 }));
    p = h3_create_plane(g, b, TAGS({ HVSA_DestWidth, 640 }, { HVSA_DestHeight, 480 }));
    CHECK(p != 0 && card_rejects == 0);
    CHECK(cur_words[0] == 28u && ((r[0] >> 24) & 0x3fu) == 28u && (r[0] & 15u) == 8u);
    CHECK((r[2] & 0xffffu) == 640u && (r[3] & 0xffffu) == 320u && ((r[3] >> 16) & 0xfffu) == 240u);
    CHECK((r[5] & 0x3fffffffu) == b->bus && (r[6] & 0x3fffffffu) == b->bus + b->uoff && (r[7] & 0x3fffffffu) == b->bus + b->voff);
    CHECK(r[11] == 320u && r[12] == 192u && r[14] == HVS3_CSC0_601 && r[15] == HVS3_CSC1_601);
    /* 1:1 stays a 28-word record */
    CHECK(h3_plane_scale(p, 320, 240) == HVS_OK && cur_words[0] == 28u);
    /* clipped at the left: pointers 4-aligned */
    CHECK(h3_group_move(g, -13, 100) == HVS_OK && cur_words[0] == 28u && card_rejects == 0);
    CHECK(((r[5] & 3u) == 0) && ((r[6] & 3u) == 0) && ((r[7] & 3u) == 0));
    /* more than 8x refused, less than 2/3 refused */
    CHECK(h3_plane_scale(p, 320 * 9, 240) == HVS_ERR_UNSUPPORTED);
    CHECK(h3_plane_scale(p, 200, 240) == HVS_ERR_UNSUPPORTED);
    CHECK(h3_group_move(g, 1700, 900) == HVS_OK && card_rejects == 0);   /* clipped right and bottom */
    h3_close_session(s);
    advance_frames(3);
    CHECK(h3_idle(&L));
    check_no_use_after_free();
    printf("i420: done\n");
}

/* 3.8 Z bands: system session (window manager), order across both channels, split, undo */
static uint32_t bus_at(uint32_t ch, uint32_t i) { return cur_rec[ch][i * 7u + 4u] & 0x3fffffffu; }   /* 1:1 records */
static void test_bands(void)
{
    uint32_t e, v = 0, c0, gen = 0;
    HVSSession *wm = h3_open_session(&L, TAGS({ HVSA_SystemSession, 1 }, { HVSA_Name, (uintptr_t)"WM" }), &e);
    HVSSession *a = h3_open_session(&L, 0, &e);
    HVSSession *vid = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_PIP }), &e);
    HVSBuffer *bB, *bA, *bV, *bBar, *bM;
    HVSGroup *gB, *gA, *gV, *gBar, *gM;
    CHECK(wm && a && vid);
    CHECK(h3_open_session(&L, TAGS({ HVSA_SystemSession, 1 }), &e) == 0 && e == HVS_ERR_STATE);   /* one WM */
    CHECK(h3_get_attr(&L, wm, HVSA_SystemSession, &v) == HVS_OK && v == 1u);
    CHECK(h3_get_attr(&L, 0, HVSA_Capabilities, &v) == HVS_OK && (v & HVS_CAPF_BANDS));
    bB = h3_create_buffer(wm, 64, 64, 0); bBar = h3_create_buffer(wm, 64, 64, 0); bM = h3_create_buffer(wm, 64, 64, 0);
    bA = h3_create_buffer(a, 64, 64, 0); bV = h3_create_buffer(vid, 64, 64, 0);
    /* an application cannot use the WM bands */
    CHECK(h3_create_group(a, TAGS({ HVSA_Band, HVS_BAND_BAR })) == 0 && a->last_error == HVS_ERR_ARGUMENT);
    CHECK(h3_create_group(wm, TAGS({ HVSA_Band, 9 })) == 0);
    /* created top first, on purpose: the bands decide, not the creation order */
    gM = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_MENUS }));
    gBar = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_BAR }));
    gV = h3_create_group(vid, 0);
    gA = h3_create_group(a, 0);
    gB = h3_create_group(wm, TAGS({ HVSA_Band, HVS_BAND_BACKDROP }));
    CHECK(gM && gBar && gV && gA && gB);
    CHECK(h3_create_plane(gM, bM, 0) && h3_create_plane(gBar, bBar, 0) && h3_create_plane(gV, bV, 0) &&
          h3_create_plane(gA, bA, 0) && h3_create_plane(gB, bB, 0));
    CHECK(h3_get_attr(&L, gBar, HVSA_Band, &v) == HVS_OK && v == HVS_BAND_BAR);
    CHECK(h3_set_attrs(&L, gA, TAGS({ HVSA_Band, HVS_BAND_MENUS })) == HVS_ERR_ARGUMENT);
    /* OVERLAY: backdrop, app window; PIP: video window, bar, menus */
    CHECK(cur_words[0] == 14u && bus_at(0, 0) == bB->bus && bus_at(0, 1) == bA->bus);
    CHECK(cur_words[1] == 21u && bus_at(1, 0) == bV->bus && bus_at(1, 1) == bBar->bus && bus_at(1, 2) == bM->bus);
    /* FRONT of an application stays inside the windows band */
    CHECK(h3_group_order(gV, HVS_ORDER_FRONT, 0) == HVS_OK && h3_group_order(gA, HVS_ORDER_FRONT, 0) == HVS_OK);
    CHECK(bus_at(1, 0) == bV->bus && bus_at(1, 1) == bBar->bus && bus_at(1, 2) == bM->bus && bus_at(0, 1) == bA->bus);
    CHECK(h3_group_order(gB, HVS_ORDER_FRONT, 0) == HVS_OK && bus_at(0, 0) == bB->bus);   /* backdrop stays below */
    /* ABOVE/BELOW only inside the band */
    CHECK(h3_group_order(gBar, HVS_ORDER_ABOVE, gM) == HVS_ERR_ARGUMENT);
    /* new band = FRONT of it */
    CHECK(h3_set_attrs(&L, gBar, TAGS({ HVSA_Band, HVS_BAND_MENUS })) == HVS_OK);
    CHECK(bus_at(1, 1) == bM->bus && bus_at(1, 2) == bBar->bus);
    CHECK(h3_set_attrs(&L, gBar, TAGS({ HVSA_Band, HVS_BAND_BAR })) == HVS_OK);
    CHECK(bus_at(1, 1) == bBar->bus && bus_at(1, 2) == bM->bus);
    /* only the channel that changes is handed to the card */
    c0 = card_calls;
    CHECK(h3_group_show(gB, 0) == HVS_OK && card_calls == c0 + 1u && cur_words[0] == 7u && bus_at(0, 0) == bA->bus);
    c0 = card_calls;
    CHECK(h3_group_show(gM, 0) == HVS_OK && card_calls == c0 + 1u && cur_words[1] == 14u);
    /* both channels in one commit: two calls, the generation is the last one */
    c0 = card_calls;
    CHECK(h3_begin(wm) == HVS_OK && h3_group_show(gB, 1) == HVS_OK && h3_group_show(gM, 1) == HVS_OK);
    CHECK(h3_commit(wm, &gen) == HVS_OK && card_calls == c0 + 2u && gen == card_gen);
    CHECK(cur_words[0] == 14u && cur_words[1] == 21u);
    /* second call refused: the first channel is put back, scene unchanged */
    CHECK(h3_begin(wm) == HVS_OK && h3_group_show(gB, 0) == HVS_OK && h3_group_show(gM, 0) == HVS_OK);
    force_reject_ch = 1;
    CHECK(h3_commit(wm, 0) == HVS_ERR_BUDGET && forced_rejects == 1u);
    h3_cancel(wm);
    CHECK(cur_words[0] == 14u && bus_at(0, 0) == bB->bus && cur_words[1] == 21u && gB->cur.visible && gM->cur.visible);
    CHECK(L.pub_words[0] == 14u && L.pub_words[1] == 21u);
    /* a commit that changes nothing still gives a generation (own channel) */
    c0 = card_calls;
    CHECK(h3_group_move(gA, 0, 0) == HVS_OK && card_calls == c0 + 1u);
    /* the WM goes away: its bands go, a new WM may open */
    h3_close_session(wm);
    CHECK(cur_words[0] == 7u && bus_at(0, 0) == bA->bus && cur_words[1] == 7u && bus_at(1, 0) == bV->bus);
    wm = h3_open_session(&L, TAGS({ HVSA_SystemSession, 1 }), &e);
    CHECK(wm != 0);
    h3_close_session(wm); h3_close_session(a); h3_close_session(vid);
    advance_frames(3);
    CHECK(h3_idle(&L) && pix_live == 0u);
    check_no_use_after_free();
    printf("bands: done\n");
}

/* 3.8: random scene with a window manager moving its groups between bands */
static void test_random_bands(void)
{
    uint32_t e, step, seed = 777u, i, j, k, band_refused = 0;
    HVSSession *s[3]; HVSBuffer *b[3][4]; HVSGroup *g[3][4]; HVSPlane *p[3][4][2];
    memset(b, 0, sizeof b); memset(g, 0, sizeof g); memset(p, 0, sizeof p);
    for (i = 0; i < 3; ++i) {
        s[i] = h3_open_session(&L, i == 0 ? TAGS({ HVSA_SystemSession, 1 }) : TAGS({ HVSA_Channel, i == 2 ? 1u : 0u }), &e);
        for (j = 0; j < 4; ++j) b[i][j] = h3_create_buffer(s[i], 32 + rnd(&seed) % 300, 32 + rnd(&seed) % 200, 0);
        for (j = 0; j < 4; ++j) {
            g[i][j] = h3_create_group(s[i], 0);
            for (k = 0; k < 2; ++k) p[i][j][k] = h3_create_plane(g[i][j], b[i][rnd(&seed) % 4], 0);
        }
    }
    for (step = 0; step < 100000u; ++step) {
        uint32_t si = rnd(&seed) % 3, gi = rnd(&seed) % 4, pi = rnd(&seed) % 2, op = rnd(&seed) % 9;
        if (g[si][gi] && !h3_is_group(&L, g[si][gi])) { g[si][gi] = 0; for (k = 0; k < 2; ++k) p[si][gi][k] = 0; }
        if (p[si][gi][pi] && !h3_is_plane(&L, p[si][gi][pi])) p[si][gi][pi] = 0;
        for (k = 0; k < 4; ++k) if (b[si][k] && !h3_is_buffer(&L, b[si][k])) b[si][k] = 0;
        if (!g[si][gi]) { g[si][gi] = h3_create_group(s[si], 0); continue; }
        if (!p[si][gi][pi]) {
            uint32_t bi = rnd(&seed) % 4;
            if (!b[si][bi]) b[si][bi] = h3_create_buffer(s[si], 32 + rnd(&seed) % 300, 32 + rnd(&seed) % 200, 0);
            p[si][gi][pi] = h3_create_plane(g[si][gi], b[si][bi], 0);
            continue;
        }
        switch (op) {
        case 0: h3_group_move(g[si][gi], (int32_t)(rnd(&seed) % 2400) - 300, (int32_t)(rnd(&seed) % 1400) - 200); break;
        case 1: h3_group_order(g[si][gi], 1 + rnd(&seed) % 2, 0); break;
        case 2: { uint32_t bd = rnd(&seed) % 4;                      /* bands: only the WM succeeds */
                  uint32_t r = h3_set_attrs(&L, g[si][gi], TAGS({ HVSA_Band, bd }));
                  if (si == 0 || bd == HVS_BAND_WINDOWS) CHECK(r == HVS_OK || r == HVS_ERR_BUDGET);   /* BUDGET: refusal of case 8 */
                  else CHECK(r == HVS_ERR_ARGUMENT);
                  if (r != HVS_OK && r != HVS_ERR_ARGUMENT) ++band_refused; } break;
        case 3: h3_group_show(g[si][gi], rnd(&seed) % 4 != 0); break;
        case 4: { uint32_t bi = rnd(&seed) % 4; if (b[si][bi]) { h3_delete_buffer(b[si][bi]); b[si][bi] = 0; } } break;
        case 5: h3_begin(s[si]); h3_group_show(g[si][gi], rnd(&seed) % 2);
                h3_set_attrs(&L, g[si][gi], TAGS({ HVSA_Band, si == 0 ? rnd(&seed) % 4 : 1u }));
                h3_group_move(g[si][gi], rnd(&seed) % 1900, rnd(&seed) % 1000);
                if (rnd(&seed) % 3) h3_commit(s[si], 0); else h3_cancel(s[si]); break;
        case 6: now_us += rnd(&seed) % (PERIOD * 2u); h3_reap(&L); break;
        case 7: h3_delete_plane(p[si][gi][pi]); p[si][gi][pi] = 0; break;
        case 8: if (rnd(&seed) % 16 == 0) force_reject_ch = (int)(rnd(&seed) % 2); break;   /* card refusal now and then */
        }
        /* the card always has what the library believes it has */
        CHECK(L.pub_words[0] == cur_words[0] && L.pub_words[1] == cur_words[1]);
        if (step % 7u == 0u) check_no_use_after_free();
        if (fails > 20) break;
    }
    force_reject_ch = -1;
    for (i = 0; i < 3; ++i) h3_close_session(s[i]);
    advance_frames(4);
    CHECK(h3_idle(&L) && pix_live == 0u);
    printf("random bands: %u steps, forced refusals %u (band changes refused by them %u), card calls %u\n",
           step, forced_rejects, band_refused, card_calls);
}

/* 3.9: load per screen row (prove dei limiti 19.11): the scenes measured on hardware */
static void test_rowload(void)
{
    uint32_t e, v = 0, y0 = L.yuv, t0 = L.tpz;
    HVSSession *o, *p;
    L.yuv = 1; L.tpz = 1;                                                      /* card B13 */
    o = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    p = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_PIP }), &e);
    {
    HVSBuffer *a[4], *vid = h3_create_buffer(p, 1280, 720, TAGS({ HVSA_Format, HVS_FMT_I420 }));
    HVSGroup *go = h3_create_group(o, 0), *gp = h3_create_group(p, 0);
    HVSPlane *pv, *pa[4];
    int i;
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoadLimit, &v) == HVS_OK && v == H3_ROW_LIMIT);
    CHECK(h3_get_attr(&L, 0, HVSA_Capabilities, &v) == HVS_OK && (v & HVS_CAPF_ROWLOAD));
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 1920u);          /* Workbench only */
    for (i = 0; i < 4; ++i) a[i] = h3_create_buffer(o, 960, 540, 0);
    /* L5 K=4: 1920 + 4 x 960 = 5760, accepted */
    CHECK(h3_begin(o) == HVS_OK);
    for (i = 0; i < 4; ++i) pa[i] = h3_create_plane(go, a[i], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));
    CHECK(h3_commit(o, 0) == HVS_OK);
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 5760u);
    for (i = 0; i < 4; ++i) CHECK(h3_plane_show(pa[i], 0) == HVS_OK);
    /* L6 H=180: 1920 + 1280 x 4 = 7040, accepted; 3.11: H=150 (8064, OK on hardware) = the limit, accepted;
     * H=140 (1920 + 6583 = 8503) above it */
    pv = h3_create_plane(gp, vid, TAGS({ HVSA_X, 320 }, { HVSA_Y, 450 }, { HVSA_DestWidth, 1280 }, { HVSA_DestHeight, 180 }));
    CHECK(pv != 0);
    if (!pv) { printf("rowload: video plane refused %u (load %u)\n", p->last_error, L.row_load); return; }
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);
    e = h3_plane_scale(pv, 1280, 150);                                          /* 8064: accepted only with the 3.11 limit */
    CHECK(e == (8064u <= H3_ROW_LIMIT ? HVS_OK : HVS_ERR_BUDGET));
    if (!e) { CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 8064u); CHECK(h3_plane_scale(pv, 1280, 180) == HVS_OK); }
    CHECK(h3_plane_scale(pv, 1280, 140) == HVS_ERR_BUDGET);
    CHECK(p->last_error == HVS_ERR_BUDGET);
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);       /* scene unchanged */
    /* 3.11: the session measure sees the staged scene inside a transaction, before the commit */
    CHECK(h3_get_attr(&L, p, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);
    CHECK(h3_get_attr(&L, p, HVSA_SceneError, &v) == HVS_OK && v == 0u);
    CHECK(h3_begin(p) == HVS_OK);
    CHECK(h3_plane_scale(pv, 1280, 140) == HVS_OK);                             /* staged: 1920 + 6583 = 8503 */
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);       /* on screen: unchanged */
    CHECK(h3_get_attr(&L, p, HVSA_RowLoad, &v) == HVS_OK && v == 8503u);       /* staged */
    CHECK(h3_get_attr(&L, p, HVSA_SceneError, &v) == HVS_OK && v == HVS_ERR_BUDGET);
    { uint32_t m = L.mods, v2 = 0;                                              /* cached: no change, no new compose */
      CHECK(h3_get_attr(&L, p, HVSA_RowLoad, &v2) == HVS_OK && v2 == 8503u && L.mods == m && L.ms_valid); }
    CHECK(h3_plane_scale(pv, 1280, 180) == HVS_OK);                             /* lighter again: the measure follows */
    CHECK(h3_get_attr(&L, p, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);
    CHECK(h3_get_attr(&L, p, HVSA_SceneError, &v) == HVS_OK && v == 0u);
    CHECK(h3_commit(p, 0) == HVS_OK);
    CHECK(h3_get_attr(&L, o, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);       /* the other session: same scene */
    /* full screen planes on the same rows: 7040 + 960 = 8000 accepted (3.11), + 960 = 8960 > limit, refused;
     * with the video on rows of its own: ok */
    e = h3_plane_show(pa[0], 1);                                                /* 8000: only under the 3.11 limit */
    CHECK(e == (8000u <= H3_ROW_LIMIT ? HVS_OK : HVS_ERR_BUDGET));
    if (!e) {
        CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 8000u);
        CHECK(h3_plane_show(pa[1], 1) == HVS_ERR_BUDGET && pa[1]->cur.visible == 0);
        CHECK(h3_plane_show(pa[0], 0) == HVS_OK);
    } else CHECK(pa[0]->cur.visible == 0);
    CHECK(h3_plane_move(pv, 320, 800) == HVS_OK);                                                 /* rows 800..979 */
    CHECK(h3_set_attrs(&L, pa[0], TAGS({ HVSA_Visible, 1 }, { HVSA_DestHeight, 600 })) == HVS_OK);   /* rows 0..599 */
    CHECK(h3_set_attrs(&L, pa[1], TAGS({ HVSA_Visible, 1 }, { HVSA_DestHeight, 600 })) == HVS_OK);   /* rows 0..599 */
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 7040u);
    CHECK(h3_plane_move(pv, 320, 500) == HVS_ERR_BUDGET);                         /* would share rows: 8960 */
    CHECK(h3_set_attrs(&L, pa[0], TAGS({ HVSA_Visible, 0 }, { HVSA_DestHeight, 1080 })) == HVS_OK);
    CHECK(h3_set_attrs(&L, pa[1], TAGS({ HVSA_Visible, 0 }, { HVSA_DestHeight, 1080 })) == HVS_OK);
    /* L9 K=2 (9344, black on hardware) must be refused */
    CHECK(h3_plane_move(pv, 320, 450) == HVS_OK);
    {
        HVSBuffer *s1 = h3_create_buffer(o, 640, 360, 0), *s2 = h3_create_buffer(o, 640, 360, 0);
        HVSGroup *g2 = h3_create_group(o, 0);
        CHECK(h3_plane_scale(pv, 1280, 140) == HVS_ERR_BUDGET);                 /* 8503 alone: refused too */
        CHECK(h3_create_plane(g2, s1, TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 })) != 0);   /* 7040 + 640 = 7680 */
        CHECK(h3_create_plane(g2, s2, TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 })) == 0);   /* 8320 */
        CHECK(o->last_error == HVS_ERR_BUDGET);
        h3_delete_group(g2);
    }
    }
    h3_close_session(p); h3_close_session(o);
    advance_frames(4);
    L.yuv = y0; L.tpz = t0;
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 1920u);
    puts("rowload: done");
}

/* 3.15: scaler work per row as Linux vc4 counts it (quarter cycles), measured complex scene */
static void test_rowcycles(void)
{
    uint32_t e, v = 0, hz0 = L.core_hz, pct0 = L.cyc_pct, per0 = L.period_us;
    HVSSession *o = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    HVSBuffer *lay[5], *ov = h3_create_buffer(o, 1920, 1080, 0);
    HVSGroup *g = h3_create_group(o, 0);
    HVSPlane *pl[5], *po;
    int i;
    CHECK(h3_get_attr(&L, 0, HVSA_Capabilities, &v) == HVS_OK && (v & HVS_CAPF_ROWCYCLES));
    L.core_hz = 0;
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycleLimit, &v) == HVS_OK && v == 0u);             /* clock unknown: no check */
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycles, &v) == HVS_OK && v == 2u * 1920u + 128u);  /* Workbench + pointer */
    for (i = 0; i < 5; ++i) lay[i] = h3_create_buffer(o, 427, 240, 0);
    CHECK(h3_begin(o) == HVS_OK);
    for (i = 0; i < 3; ++i) pl[i] = h3_create_plane(g, lay[i], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));
    po = h3_create_plane(g, ov, 0);                                                      /* overlay 1:1 */
    CHECK(h3_commit(o, 0) == HVS_OK);
    /* 3840 + 128 + 3 x 3840 + 1920 = 17408 quarter cycles = 4352 cycles */
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycles, &v) == HVS_OK && v == 17408u);
    /* HVS at 400 MHz, 60 Hz, 1125 lines: 4 x 400e6 x 16683e-6 / 1125 = 23726 */
    L.core_hz = 400000000u; L.period_us = 16683u; L.cyc_pct = 100u;
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycleLimit, &v) == HVS_OK && v == 23726u); printf("rowcycles: limit %u period %u\n", (unsigned)v, (unsigned)L.period_us);
    pl[3] = h3_create_plane(g, lay[3], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));   /* 21248: ok */
    CHECK(pl[3] != 0);
    pl[4] = h3_create_plane(g, lay[4], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));   /* 25088: refused */
    CHECK(pl[4] == 0 && o->last_error == HVS_ERR_BUDGET);
    CHECK(h3_get_attr(&L, 0, HVSA_RowLoad, &v) == HVS_OK && v == 1920u + 4u * 427u + 1920u);   /* the old count: 5548, fine */
    CHECK(h3_plane_show(pl[3], 0) == HVS_OK);
    /* the same scene at 250 MHz (Pi in undervoltage): limit 14829 < 17408, every change refused until lighter */
    L.core_hz = 250000000u;
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycleLimit, &v) == HVS_OK && v == 14829u);
    CHECK(h3_plane_move(po, 0, 1) == HVS_ERR_BUDGET);
    CHECK(h3_plane_show(pl[2], 0) == HVS_OK);                                            /* 13568: ok again */
    /* ENV:HVS_CYCLE_PCT 70 at 400 MHz: 16608 */
    L.core_hz = 400000000u; L.cyc_pct = 70u;
    CHECK(h3_get_attr(&L, 0, HVSA_RowCycleLimit, &v) == HVS_OK && v == 16608u);
    CHECK(h3_plane_show(pl[2], 1) == HVS_ERR_BUDGET);                                    /* 17408 > 16608 */
    h3_close_session(o);
    advance_frames(4);
    L.core_hz = hz0; L.cyc_pct = pct0; L.period_us = per0;
    puts("rowcycles: done");
}

/* 3.15: HVSA_PageAligned asks pix_alloc for whole pages */
static void test_pagealigned(void)
{
    uint32_t e;
    HVSSession *o = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    HVSBuffer *a = h3_create_buffer(o, 427, 240, TAGS({ HVSA_PageAligned, 1 })), *n = h3_create_buffer(o, 427, 240, 0);
    CHECK(a && n);
    if (a && n) {
        CHECK((a->alloc & H3_PIX_PAGE) && ((a->alloc & ~H3_PIX_PAGE) & 4095u) == 0 && (a->alloc & ~H3_PIX_PAGE) >= a->bytes + 64u);
        CHECK(n->alloc == n->bytes + 64u);
    }
    h3_close_session(o);
    advance_frames(4);
    puts("pagealigned: done");
}

/* 3.17: after a refused commit the next frame (Begin ... Commit) must publish or be refused with an error, never "OK"
 * with the old generation (measured regression: generation stuck for 1160 commits) */
static void test_refused_frame(void)
{
    uint32_t e, g0 = 0, g1 = 0, g2 = 0, hz0 = L.core_hz, pct0 = L.cyc_pct, per0 = L.period_us;
    HVSSession *o = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    HVSBuffer *bf[6];
    HVSGroup *g = h3_create_group(o, 0);
    HVSPlane *pl[6];
    int i;
    L.core_hz = 400000000u; L.period_us = 16683u; L.cyc_pct = 85u;                /* limit 20167 */
    for (i = 0; i < 6; ++i) bf[i] = h3_create_buffer(o, 427, 240, 0);
    CHECK(h3_begin(o) == HVS_OK);
    for (i = 0; i < 3; ++i) pl[i] = h3_create_plane(g, bf[i], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));
    CHECK(h3_commit(o, &g0) == HVS_OK);                                          /* 3968 + 3 x 3840 = 15488 */
    /* frame 2: two more full screen planes = 23168 > 20167: refused */
    CHECK(h3_begin(o) == HVS_OK);
    pl[3] = h3_create_plane(g, bf[3], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));
    pl[4] = h3_create_plane(g, bf[4], TAGS({ HVSA_DestWidth, 1920 }, { HVSA_DestHeight, 1080 }));
    e = h3_commit(o, &g1);
    CHECK(e == HVS_ERR_BUDGET && o->depth == 1u);
    /* frame 3, still too heavy: the game moves a plane; must be refused again, not "OK" */
    CHECK(h3_begin(o) == HVS_OK && o->depth == 1u);
    CHECK(h3_plane_move(pl[0], 4, 0) == HVS_OK);
    e = h3_commit(o, &g2);
    CHECK(e == HVS_ERR_BUDGET);
    /* frame 4: lighter again (one plane hidden): published, new generation */
    CHECK(h3_begin(o) == HVS_OK);
    CHECK(h3_plane_show(pl[4], 0) == HVS_OK);
    e = h3_commit(o, &g2);
    CHECK(e == HVS_OK && g2 > g0 && o->depth == 0u);
    CHECK(pl[3]->cur.visible && pl[0]->cur.x == 4);                               /* everything staged meanwhile is in */
    /* an application retrying HVS_Commit without a new Begin: as before */
    CHECK(h3_begin(o) == HVS_OK);
    CHECK(h3_plane_show(pl[4], 1) == HVS_OK);
    CHECK(h3_commit(o, 0) == HVS_ERR_BUDGET);
    CHECK(h3_plane_show(pl[3], 0) == HVS_OK);
    CHECK(h3_commit(o, 0) == HVS_OK && o->depth == 0u && !o->failed);
    /* real nesting still works */
    CHECK(h3_begin(o) == HVS_OK && h3_begin(o) == HVS_OK && o->depth == 2u);
    CHECK(h3_commit(o, 0) == HVS_OK && o->depth == 1u && h3_commit(o, 0) == HVS_OK && o->depth == 0u);
    h3_close_session(o);
    advance_frames(4);
    L.core_hz = hz0; L.cyc_pct = pct0; L.period_us = per0;
    puts("refused frame: done");
}

#include "scene_repro.inc"
int main(void)
{
    lib_init();
    test_basic();
    test_z_and_budget();
    test_frames();
    test_zoom();
    test_i420();
    test_random();
    test_bands();
    test_random_bands();
    test_rowload();
    test_rowcycles();
    test_pagealigned();
    test_refused_frame();
    test_complex_scene();
    printf(fails ? "FAIL (%d)\n" : "PASS (%d failures)\n", fails);
    return fails != 0;
}
