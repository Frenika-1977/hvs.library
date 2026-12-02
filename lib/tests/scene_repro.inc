/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* 3.17 regression scene: repeated complex frames using the public API. */
static void pw(HVSPlane *p, HVSBuffer *b, int32_t sx, int32_t sy, uint32_t w, uint32_t h, uint32_t dw, uint32_t dh, uint32_t *bad)
{
    uint32_t e = 0;
    e |= h3_plane_scale(p, 0, 0); e |= h3_plane_scroll(p, 0, 0); e |= h3_plane_size(p, 1, 1);
    if (b) e |= h3_plane_buffer(p, b);
    e |= h3_plane_size(p, w, h); e |= h3_plane_scroll(p, sx, sy);
    e |= h3_plane_scale(p, dw == w && dh == h ? 0 : dw, dw == w && dh == h ? 0 : dh);
    if (e) ++*bad;
}
static void test_complex_scene(void)
{
    uint32_t e, gen = 0, hz0 = L.core_hz, pct0 = L.cyc_pct, per0 = L.period_us, i, f, bad;
    HVSSession *s = h3_open_session(&L, TAGS({ HVSA_Channel, HVS_CHANNEL_OVERLAY }), &e);
    HVSBuffer *bfar = h3_create_buffer(s, 2172, 306, 0), *bmid = h3_create_buffer(s, 2172, 306, 0), *bnear = h3_create_buffer(s, 2957, 306, 0);
    HVSBuffer *bspr = h3_create_buffer(s, 1024, 512, 0), *bov[2], *bund = h3_create_buffer(s, 1280, 720, 0), *bfade = h3_create_buffer(s, 128, 72, 0);
    HVSGroup *g = h3_create_group(s, 0);
    HVSPlane *pf, *pm, *pn, *ps[6], *po, *ph[2], *pd;
    bov[0] = h3_create_buffer(s, 1920, 1080, 0); bov[1] = h3_create_buffer(s, 1920, 1080, 0);
    L.core_hz = 400000000u; L.period_us = 16662u; L.cyc_pct = 85u;
    CHECK(h3_begin(s) == HVS_OK);
    pf = h3_create_plane(g, bfar, TAGS({ HVSA_AlphaMode, HVS_ALPHA_FIXED }, { HVSA_Visible, 0 }));
    pm = h3_create_plane(g, bmid, TAGS({ HVSA_Visible, 0 }));
    for (i = 0; i < 6; ++i) ps[i] = h3_create_plane(g, bmid, TAGS({ HVSA_Visible, 0 }));
    pn = h3_create_plane(g, bnear, TAGS({ HVSA_Visible, 0 }));
    po = h3_create_plane(g, bov[0], TAGS({ HVSA_Visible, 0 }));
    ph[0] = h3_create_plane(g, bund, TAGS({ HVSA_Visible, 0 })); ph[1] = h3_create_plane(g, bund, TAGS({ HVSA_Visible, 0 }));
    pd = h3_create_plane(g, bfade, TAGS({ HVSA_Visible, 0 }));
    e = h3_commit(s, &gen);
    printf("complex: create commit %u gen %u planes %p %p\n", (unsigned)e, (unsigned)gen, (void *)pf, (void *)pd);
    for (f = 0; f < 24; ++f) {
        uint32_t fade = f < 16 ? 255u - f * 16u : 0u, g2 = 0;
        bad = 0;
        CHECK(h3_begin(s) == HVS_OK);
        if (f == 0) { h3_plane_show(pf, 1); h3_plane_show(pm, 1); h3_plane_show(pn, 1); h3_plane_show(po, 1); }
        pw(pf, 0, 436 + f, 41, 427, 240, 1920, 1080, &bad);
        pw(pm, 0, f * 3, 41, 427, 240, 1920, 1080, &bad);
        pw(pn, 0, f * 5, 41, 427, 240, 1920, 1080, &bad);
        for (i = 0; i < 5; ++i) {
            pw(ps[i], bspr, 0, 0, 130, 128, 300, 296, &bad);
            bad += h3_plane_move(ps[i], 178 + 300 * (int32_t)i, 472) != 0;
            bad += h3_plane_alpha(ps[i], 255) != 0; bad += h3_plane_show(ps[i], 1) != 0;
        }
        bad += h3_plane_buffer(po, bov[f & 1]) != 0;
        for (i = 0; i < 2; ++i) {
            pw(ph[i], bund, i ? 952 : 22, 18, 304, 247, 456, 370, &bad);
            bad += h3_plane_move(ph[i], i ? 1428 : 33, 27) != 0; bad += h3_plane_show(ph[i], 1) != 0;
        }
        if (fade) { h3_plane_alpha(pd, fade); h3_plane_show(pd, 1); pw(pd, 0, 0, 0, 128, 72, 1920, 1080, &bad); }
        else h3_plane_show(pd, 0);
        e = h3_commit(s, &g2);
        if (e) h3_cancel(s);
        printf("complex: frame %2u fade %3u bad %u commit %u gen %u dirty-free %u cyc %u lim %u load %u\n", (unsigned)f, (unsigned)fade, (unsigned)bad,
               (unsigned)e, (unsigned)g2, (unsigned)!s->dirty, (unsigned)L.row_cycles_q, (unsigned)L.cyc_limit_q, (unsigned)L.row_load);
        advance_frames(1);
    }
    h3_close_session(s);
    advance_frames(4);
    L.core_hz = hz0; L.cyc_pct = pct0; L.period_us = per0;
}
