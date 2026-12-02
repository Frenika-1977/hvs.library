/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* HVS3Test: hardware test of hvs.library 3 (public API only).
 *   HVS3Test INFO                library, card, capabilities, display
 *   HVS3Test ERRORS              wrong calls must be refused, screen unchanged
 *   HVS3Test DEMO [SECONDS n]    two applications (two sessions) on OVERLAY:
 *       A: group of 3 planes crossing the screen (in/out of the edges), a
 *          plane moving inside the group, a plane scrolling its content;
 *       B: a square group that swaps Z with A every 2 s and fades in/out;
 *       PIP: a checker plane on the PIP channel.
 *       Animation from HVS_GetFrame/HVS_WaitFrame, one transaction per frame.
 *   HVS3Test HOLD [SECONDS n]    same scene, still (change screens meanwhile)
 * Closes its sessions at the end: the library frees the buffers after retirement. */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <hvs/hvs3.h>
#include <proto/hvs.h>
#include <stdio.h>

unsigned long __stack = 65536;
struct Library *HVSBase;

static int same(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) if ((*a | 0x20) != (*b | 0x20)) return 0;
    return *a == *b;
}

static ULONG *pixels(HVSBuffer *b, ULONG *pitch_words)
{
    struct HVSBufferInfo bi;
    bi.bi_Size = sizeof(bi);
    if (HVS_LockBuffer(b, &bi)) return NULL;
    *pitch_words = bi.bi_BytesPerRow[0] / 4u;
    return (ULONG *)bi.bi_Pixels[0];
}

static void fill(HVSBuffer *b, int kind)
{
    ULONG pw, x, y, w = 0, h = 0, *p;
    HVS_GetAttr(b, HVSA_Width, &w); HVS_GetAttr(b, HVSA_Height, &h);
    if (!(p = pixels(b, &pw))) return;
    for (y = 0; y < h; ++y)
        for (x = 0; x < w; ++x) {
            ULONG v;
            switch (kind) {
            case 0: v = 0xff000000u | ((x * 255u / w) << 16) | ((y * 255u / h) << 8) | 0x40u;      /* gradient */
                    if (!x || !y || x == w - 1u || y == h - 1u) v = 0xffffffffu;
                    break;
            case 1: { LONG r = (LONG)w / 2, dx = (LONG)x - r, dy = (LONG)y - r, d = dx * dx + dy * dy;      /* disc */
                      v = d < r * r ? (d < (r - 6) * (r - 6) ? 0xa0ffd000u : 0xffffffffu) : 0; } break;
            case 2: v = ((x / 20u) & 1u) ? 0xff2060ffu : (((x / 20u) % 3u) ? 0xff000000u : 0xffff3030u); break;  /* stripes */
            case 3: v = (((x / 16u) ^ (y / 16u)) & 1u) ? 0xffe0e0e0u : 0xff303030u; break;          /* checker */
            default: v = 0xff00a060u | ((x / 8u) << 8 & 0xff00u);                                     /* B square */
                    if (x < 4u || y < 4u || x >= w - 4u || y >= h - 4u) v = 0xffffffffu;
                    break;
            }
            p[y * pw + x] = v;
        }
    HVS_UnlockBuffer(b);
}

static ULONG err(HVSSession *s) { ULONG e = 0; HVS_GetAttr(s, HVSA_LastError, &e); return e; }

int main(void)
{
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs((CONST_STRPTR)"MODE/A,SECONDS/K/N", args, NULL);
    const char *mode;
    ULONG seconds = 10, caps = 0, dw = 0, dh = 0, hz = 0, ok = 1;
    if (!rd) { puts("usage: HVS3Test INFO|ERRORS|DEMO|HOLD|ZOOM [SECONDS n]"); return 20; }
    mode = (const char *)args[0];
    if (args[1]) seconds = *(LONG *)args[1];
    if (!(HVSBase = OpenLibrary((CONST_STRPTR)HVSNAME, HVS_VERSION))) {
        puts("hvs.library 3 not found"); FreeArgs(rd); return 20;
    }
    printf("library: %s\n", HVSBase->lib_IdString ? (const char *)HVSBase->lib_IdString : "?");
    (void)HVS_GetFrame();      /* hvs.library 3.0: attaches to the card (GetAttr alone does not, fixed in 3.0.1) */
    HVS_GetAttr(NULL, HVSA_Capabilities, &caps);
    HVS_GetAttr(NULL, HVSA_DisplayWidth, &dw); HVS_GetAttr(NULL, HVSA_DisplayHeight, &dh);
    HVS_GetAttr(NULL, HVSA_RefreshMilliHz, &hz);
    printf("display %ux%u, %u.%03u Hz, capabilities %08x, frame %u\n", dw, dh, hz / 1000u, hz % 1000u, caps, HVS_GetFrame());

    if (same(mode, "INFO")) {
        HVSSession *s = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVS3Test", TAG_DONE);
        if (!s) { puts("no session: card without HVS3?"); ok = 0; }
        else { ULONG sh = 0, re = 0; HVS_GetAttr(s, HVSA_Shown, &sh); HVS_GetAttr(s, HVSA_Retired, &re);
               printf("session ok: shown=%u retired=%u\n", sh, re); HVS_CloseSession(s); }
    } else if (same(mode, "ERRORS")) {
        HVSSession *s = HVS_OpenSessionTags(TAG_DONE);
        HVSBuffer *b; HVSGroup *g; HVSPlane *p; ULONG e, sh0 = 0, sh1 = 0;
        if (!s) { puts("no session"); CloseLibrary(HVSBase); FreeArgs(rd); return 20; }
        b = HVS_CreateBufferTags(s, 64, 64, TAG_DONE);
        g = HVS_CreateGroupTags(s, HVSA_X, 100, HVSA_Y, 100, TAG_DONE);
        p = HVS_CreatePlaneTags(g, b, TAG_DONE);
        fill(b, 3);
        HVS_GetAttr(s, HVSA_Shown, &sh0);
        e = HVS_PlaneSize(p, 65, 10);                 printf("window wider than buffer: %u (expected %u)\n", e, HVS_ERR_ARGUMENT); ok &= e == HVS_ERR_ARGUMENT;
        e = HVS_GroupScale(g, 0x8000, 0x8000, 0, 0);  printf("zoom 0.5 (below 2/3): %u (expected %u)\n", e, HVS_ERR_UNSUPPORTED); ok &= e == HVS_ERR_UNSUPPORTED;
        e = HVS_GroupAlpha(g, 300);                  printf("alpha 300: %u (expected %u)\n", e, HVS_ERR_ARGUMENT); ok &= e == HVS_ERR_ARGUMENT;
        e = HVS_Commit(s, NULL);                     printf("commit without begin: %u (expected %u)\n", e, HVS_ERR_STATE); ok &= e == HVS_ERR_STATE;
        e = HVS_GroupMove((HVSGroup *)0x1234, 1, 1);  printf("bad group pointer: %u (expected %u)\n", e, HVS_ERR_OBJECT); ok &= e == HVS_ERR_OBJECT;
        ok &= HVS_CreateBufferTags(s, 8, 8, HVSA_Format, HVS_FMT_I420, TAG_DONE) == NULL && err(s) == HVS_ERR_FORMAT;
        printf("I420 buffer in 3.0: %u (expected %u)\n", err(s), HVS_ERR_FORMAT);
        HVS_GetAttr(s, HVSA_Shown, &sh1);
        printf("generation before %u after %u (expected equal)\n", sh0, sh1); ok &= sh0 == sh1;
        HVS_CloseSession(s);
    } else if (same(mode, "ZOOM")) {
        /* 3.2: group zoom pulsing 0.7x..3x around its centre while crossing the
         * screen; two 64x64 checkers at 4x side by side: NEAREST and SMOOTH */
        HVSSession *s = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVS3Test ZOOM", TAG_DONE);
        HVSBuffer *bg = NULL, *chk = NULL;
        HVSGroup *gz = NULL, *gf = NULL;
        ULONG f0, f, last = 0, frames = 0, skipped = 0, errors = 0, lbm = 0, e;
        if (!(caps & HVS_CAPF_SCALE)) puts("NOTE: library/card without zoom (HVS_CAPF_SCALE clear)");
        if (!s) { puts("no session"); ok = 0; goto zclose; }
        HVS_GetAttr(NULL, HVSA_BudgetLBM, &lbm);
        printf("zoom range %s, LBM budget %u words\n", (caps & HVS_CAPF_SCALE) ? "2/3..16x" : "none", lbm);
        bg = HVS_CreateBufferTags(s, 320, 200, TAG_DONE);
        chk = HVS_CreateBufferTags(s, 64, 64, TAG_DONE);
        if (!bg || !chk) { puts("no Fast RAM"); ok = 0; goto zclose; }
        fill(bg, 0); fill(chk, 3);
        gf = HVS_CreateGroupTags(s, HVSA_X, 200, HVSA_Y, 700, TAG_DONE);
        if (!gf || !HVS_CreatePlaneTags(gf, chk, HVSA_DestWidth, 256, HVSA_DestHeight, 256, HVSA_Filter, HVS_FILTER_NEAREST, TAG_DONE) ||
            !HVS_CreatePlaneTags(gf, chk, HVSA_X, 300, HVSA_DestWidth, 256, HVSA_DestHeight, 256, HVSA_Filter, HVS_FILTER_SMOOTH, TAG_DONE)) {
            printf("filters scene refused: %u\n", err(s)); ok = 0; goto zclose;
        }
        gz = HVS_CreateGroupTags(s, HVSA_X, 800, HVSA_Y, 250, TAG_DONE);
        if (!gz || !HVS_CreatePlaneTags(gz, bg, TAG_DONE)) { printf("zoom scene refused: %u\n", err(s)); ok = 0; goto zclose; }
        f0 = HVS_GetFrame();
        while ((f = HVS_GetFrame()) - f0 < seconds * (hz ? (hz + 500u) / 1000u : 60u) && !(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
            ULONG n = f - f0, t = (n * 2u) % 240u, sc;
            if (frames && f > last + 1u) skipped += f - last - 1u;
            last = f;
            sc = 0xb333u + (t < 120u ? t : 240u - t) * 0x1ffffu / 120u;      /* 0.7 .. ~2.7 and back */
            HVS_Begin(s);
            HVS_GroupMove(gz, -500 + (LONG)((n * 4u) % (dw + 1000u)), 250);
            HVS_GroupScale(gz, sc, sc, 160, 100);
            e = HVS_Commit(s, NULL);
            if (e) { ++errors; printf("commit error %u at frame %u (scale %08x)\n", e, n, sc); break; }
            ++frames;
            HVS_WaitFrame(f + 1u);
        }
        printf("ZOOM: frames %u, updates %u, frames without a new position %u, errors %u\n",
               HVS_GetFrame() - f0, frames, skipped, errors);
        ok &= errors == 0;
    zclose:
        if (s) HVS_CloseSession(s);
        puts("session closed");
    } else if (same(mode, "DEMO") || same(mode, "HOLD")) {
        int hold = same(mode, "HOLD");
        HVSSession *sa = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVS3Test A", TAG_DONE);
        HVSSession *sb = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVS3Test B", TAG_DONE);
        HVSSession *sp = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVS3Test PIP", HVSA_Channel, HVS_CHANNEL_PIP, TAG_DONE);
        HVSBuffer *bg, *disc, *stripe, *sq, *chk;
        HVSGroup *ga, *gb, *gp;
        HVSPlane *pbg, *pdisc, *pstr, *psq;
        ULONG f0, f, last = 0, frames = 0, skipped = 0, errors = 0, tmax = 0, front_b = 0, e;
        if (!sa || !sb || !sp) { puts("no session"); ok = 0; goto close; }
        bg = HVS_CreateBufferTags(sa, 320, 200, TAG_DONE);
        disc = HVS_CreateBufferTags(sa, 160, 160, TAG_DONE);
        stripe = HVS_CreateBufferTags(sa, 640, 100, TAG_DONE);
        sq = HVS_CreateBufferTags(sb, 240, 240, TAG_DONE);
        chk = HVS_CreateBufferTags(sp, 256, 144, TAG_DONE);
        if (!bg || !disc || !stripe || !sq || !chk) { puts("no Fast RAM for buffers"); ok = 0; goto close; }
        fill(bg, 0); fill(disc, 1); fill(stripe, 2); fill(sq, 4); fill(chk, 3);
        HVS_Begin(sa);
        ga = HVS_CreateGroupTags(sa, HVSA_X, 200, HVSA_Y, 300, TAG_DONE);
        pbg = HVS_CreatePlaneTags(ga, bg, TAG_DONE);
        pdisc = HVS_CreatePlaneTags(ga, disc, HVSA_X, 60, HVSA_Y, 20, TAG_DONE);
        pstr = HVS_CreatePlaneTags(ga, stripe, HVSA_Y, 220, HVSA_Width, 160, TAG_DONE);
        e = HVS_Commit(sa, NULL);
        printf("scene A: %u\n", e); if (e) { ok = 0; goto close; }
        gb = HVS_CreateGroupTags(sb, HVSA_X, 380, HVSA_Y, 260, TAG_DONE);
        psq = HVS_CreatePlaneTags(gb, sq, TAG_DONE);
        gp = HVS_CreateGroupTags(sp, HVSA_X, (LONG)dw - 296, HVSA_Y, (LONG)dh - 184, TAG_DONE);
        printf("scene B %s, PIP %s\n", psq ? "ok" : "FAIL", gp && HVS_CreatePlaneTags(gp, chk, TAG_DONE) ? "ok" : "FAIL");
        (void)pbg;
        f0 = HVS_GetFrame();
        while ((f = HVS_GetFrame()) - f0 < seconds * (hz ? (hz + 500u) / 1000u : 60u) &&
               !(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
            ULONG n = f - f0, dt;
            if (frames && f > last + 1u) skipped += f - last - 1u;
            last = f;
            if (!hold) {
                HVS_Begin(sa);
                HVS_GroupMove(ga, -400 + (LONG)((n * 6u) % (dw + 800u)), 300);
                HVS_PlaneMove(pdisc, 40 + (LONG)((n * 3u) % 120u), 20);
                HVS_PlaneScroll(pstr, (n * 4u) % 480u, 0);
                e = HVS_Commit(sa, NULL);
                if (e) { ++errors; printf("commit A error %u at frame %u\n", e, n); break; }
                if ((n % 120u) == 0u) {                       /* every 2 s: B to the front or back */
                    front_b ^= 1u;
                    e = HVS_GroupOrder(gb, front_b ? HVS_ORDER_FRONT : HVS_ORDER_BACK, NULL);
                    if (e) { ++errors; printf("order B error %u\n", e); }
                }
                { ULONG tri = (n * 4u) % 256u; e = HVS_GroupAlpha(gb, tri < 128u ? 128u + tri : 383u - tri); }
                if (e) { ++errors; printf("alpha B error %u\n", e); break; }
            }
            ++frames;
            dt = HVS_GetFrame() - f;
            if (dt > tmax) tmax = dt;
            HVS_WaitFrame(hold ? f + 30u : f + 1u);
        }
        printf("%s: frames %u, updates %u, frames without a new position %u, longest update %u frames, errors %u\n",
               mode, HVS_GetFrame() - f0, frames, hold ? 0u : skipped, tmax, errors);
        ok &= errors == 0;
    close:
        if (sp) HVS_CloseSession(sp);
        if (sb) HVS_CloseSession(sb);
        if (sa) HVS_CloseSession(sa);
        puts("sessions closed (buffers freed by the library after retirement)");
    } else { puts("mode: INFO ERRORS DEMO HOLD ZOOM"); ok = 0; }
    printf("RESULT %s\n", ok ? "PASS" : "FAIL");
    CloseLibrary(HVSBase);
    FreeArgs(rd);
    return ok ? 0 : 10;
}
