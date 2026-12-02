/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* HVSClock 3 - the clock widget rewritten on hvs.library 3 (public API only).
 *   HVSClock [SECONDS n]
 * One session, one group, one plane 512x256 showing half of a 512x512 atlas
 * (separator on / off): the blink is a content scroll (HVS_PlaneScroll), no
 * redraw. A new minute is drawn in the other atlas and swapped in
 * (HVS_PlaneBuffer): the shown buffer is never written.
 * Mouse (commodity filter, outside clicks pass to Workbench): left button
 * drags the clock and brings it to the front, right button sends it to the
 * back; Escape after a click on the clock closes it; Ctrl-C too. */
#include <exec/types.h>
#include <dos/dos.h>
#include <intuition/screens.h>
#include <devices/inputevent.h>
#include <libraries/commodities.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/commodities.h>
#include <hvs/hvs3.h>
#include <proto/hvs.h>
#include <stdio.h>
#include <string.h>
#include "clock_render.h"
#include "clock_input.h"

unsigned long __stack = 65536;
/* libnix: __stdiowin is a POINTER to the console spec opened for a Workbench
 * start ("CON:///AUTO/CLOSE/WAIT" by default); NULL = no window. (r2 declared
 * it as an array: libnix read "NIL:" as an address and the start failed.) */
char *__stdiowin = 0;
struct IntuitionBase *IntuitionBase;
struct Library *CxBase, *HVSBase;

static struct Screen *screen;
static ClockInput input;
static unsigned char shadow[512 * 256 * 4], logo[512 * 256 * 4], digits[352 * 48 * 4];

/* ------------------------------------------------------------ input --- */
static void filter(CxMsg *msg, CxObj *obj)
{
    struct InputEvent *ie;
    unsigned code, down, q, fw;
    int x, y;
    (void)obj;
    if (CxMsgType(msg) != CXM_IEVENT || !(ie = (struct InputEvent *)CxMsgData(msg))) return;
    x = screen->MouseX; y = screen->MouseY;
    clock_map(&input, &x, &y);
    if (ie->ie_Class == IECLASS_RAWMOUSE) {
        code = ie->ie_Code & ~IECODE_UP_PREFIX; down = !(ie->ie_Code & IECODE_UP_PREFIX);
        if (code == IECODE_LBUTTON || code == IECODE_RBUTTON || code == IECODE_MBUTTON) {
            if (clock_input_button(&input, code == IECODE_LBUTTON ? 0 : code == IECODE_RBUTTON ? 1 : 2, down, x, y)) {
                DisposeCxMsg(msg); return;
            }
        }
    }
    if (input.held >= 0) clock_input_move(&input, x, y);
    /* mouse button qualifiers only from the edges really forwarded */
    fw = clock_forwarded_buttons(&input);
    q = ie->ie_Qualifier & ~(IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON | IEQUALIFIER_MIDBUTTON);
    if (fw & 1u) q |= IEQUALIFIER_LEFTBUTTON;
    if (fw & 2u) q |= IEQUALIFIER_RBUTTON;
    if (fw & 4u) q |= IEQUALIFIER_MIDBUTTON;
    ie->ie_Qualifier = q;
    if (ie->ie_Class == IECLASS_RAWKEY && clock_input_key(&input, ie->ie_Code, ie->ie_Qualifier & IEQUALIFIER_REPEAT))
        DisposeCxMsg(msg);
}

/* ----------------------------------------------------------- assets --- */
static int load_image(const char *name, unsigned char *p, unsigned w, unsigned h)
{
    unsigned char head[8];
    int ok;
    FILE *f = fopen(name, "rb");
    if (!f) return 0;
    ok = fread(head, 1, 8, f) == 8 && !memcmp(head, "HVI2", 4) && head[4] * 256u + head[5] == w &&
         head[6] * 256u + head[7] == h;
    if (ok) ok = fread(p, 1, w * h * 4, f) == w * h * 4 && fgetc(f) == EOF;
    fclose(f);
    return ok;
}

/* draws minute m into an atlas buffer (never the one on screen) */
static int draw(HVSBuffer *b, unsigned m)
{
    struct HVSBufferInfo bi;
    unsigned y;
    static unsigned char tmp[512 * 512 * 4];
    bi.bi_Size = sizeof(bi);
    if (HVS_LockBuffer(b, &bi)) return 0;
    clock_render(logo, shadow, digits, tmp, m);
    for (y = 0; y < 512u; ++y) memcpy((UBYTE *)bi.bi_Pixels[0] + y * bi.bi_BytesPerRow[0], tmp + y * 2048u, 2048);
    HVS_UnlockBuffer(b);
    return 1;
}

int main(void)
{
    LONG args[1] = { 0 };
    /* from the Workbench icon there is no Shell: no arguments, runs until Esc */
    struct RDArgs *rd = Cli() ? ReadArgs((CONST_STRPTR)"SECONDS/K/N", args, NULL) : NULL;
    struct NewBroker nb;
    CxObj *broker = NULL, *custom;
    HVSSession *s = NULL;
    HVSBuffer *atlas[2] = { NULL, NULL };
    HVSGroup *g = NULL;
    HVSPlane *p = NULL;
    struct DateStamp now;
    ULONG dw = 0, dh = 0, hz = 60000, e = 0, f, f0, limit = 0, drop[2] = { 0, 0 }, retired = 0, g_now = 0;
    ULONG moves = 0, minutes = 0, orders = 0;
    unsigned cur = 0, minute, blink = 2;
    int rc = 20;

    if (Cli() && !rd) { puts("usage: HVSClock [SECONDS n]"); return 20; }
    if (rd && args[0]) limit = (ULONG)*(LONG *)args[0];
    memset(&input, 0, sizeof input); input.held = -1;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 37);
    CxBase = OpenLibrary((CONST_STRPTR)"commodities.library", 37);
    HVSBase = OpenLibrary((CONST_STRPTR)HVSNAME, HVS_VERSION);
    if (!IntuitionBase || !CxBase) { puts("intuition/commodities 37 missing"); goto out; }
    if (!HVSBase) { puts("hvs.library 3 not found"); goto out; }
    if (!load_image("PROGDIR:assets/Shadow.argb", shadow, 512, 256) ||
        !load_image("PROGDIR:assets/TwoGirls.argb", logo, 512, 256) ||
        !load_image("PROGDIR:assets/ClockDigits.argb", digits, 352, 48)) { puts("assets missing (PROGDIR:assets)"); goto out; }
    if (!(screen = LockPubScreen((CONST_STRPTR)"Workbench"))) { puts("no Workbench"); goto out; }

    if (!(s = HVS_OpenSessionTags(HVSA_Name, (ULONG)"HVSClock", TAG_DONE))) { puts("no HVS session (card without HVS3?)"); goto out; }
    HVS_GetAttr(NULL, HVSA_DisplayWidth, &dw); HVS_GetAttr(NULL, HVSA_DisplayHeight, &dh);
    HVS_GetAttr(NULL, HVSA_RefreshMilliHz, &hz);
    /* Workbench may be smaller than the HDMI output (scaled): map the mouse */
    input.sx_num = (int)dw; input.sx_den = screen->Width ? screen->Width : 1;
    input.sy_num = (int)dh; input.sy_den = screen->Height ? screen->Height : 1;
    input.w = 512; input.h = 256;
    input.x = input.vx = (int)dw - 512 - 40; input.y = input.vy = 40;

    atlas[0] = HVS_CreateBufferTags(s, 512, 512, TAG_DONE);
    atlas[1] = HVS_CreateBufferTags(s, 512, 512, TAG_DONE);
    if (!atlas[0] || !atlas[1]) { puts("no Fast RAM for the clock"); goto out; }
    DateStamp(&now);
    minute = (unsigned)now.ds_Minute;
    draw(atlas[0], minute);
    g = HVS_CreateGroupTags(s, HVSA_X, input.x, HVSA_Y, input.y, TAG_DONE);
    if (!g || !(p = HVS_CreatePlaneTags(g, atlas[0], HVSA_Width, 512, HVSA_Height, 256, TAG_DONE))) {
        HVS_GetAttr(s, HVSA_LastError, &e); printf("scene refused: %u\n", e); goto out;
    }

    memset(&nb, 0, sizeof nb);
    nb.nb_Version = NB_VERSION; nb.nb_Name = (STRPTR)"HVSClock"; nb.nb_Title = (STRPTR)"HVSClock 3";
    nb.nb_Descr = (STRPTR)"HVS clock: drag LMB, RMB back, Esc closes"; nb.nb_Unique = NBU_UNIQUE; nb.nb_Pri = 20;
    if (!(broker = CxBroker(&nb, NULL)) || !(custom = CxCustom(filter, 0))) { puts("commodity refused (already running?)"); goto out; }
    AttachCxObj(broker, custom);
    if (CxObjError(broker)) { puts("commodity error"); goto out; }
    input.ready = 1;
    ActivateCxObj(broker, 1);

    if (Cli()) printf("HVSClock 3 on %ux%u: LMB drag/front, RMB back, Esc after a click on it closes\n", dw, dh);
    f0 = f = HVS_GetFrame();
    while (!input.closing && !(SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)) {
        int x, y, swapped_from = -1; unsigned order, dragging, phase;
        if (limit && f - f0 >= limit * ((hz + 500u) / 1000u)) break;
        Forbid();
        x = input.x; y = input.y; order = input.order; input.order = 0;
        dragging = input.held >= 0; input.dirty = 0;
        Permit();
        DateStamp(&now);
        phase = (unsigned)(now.ds_Tick / TICKS_PER_SECOND) & 1u;
        HVS_Begin(s);
        if (x != input.vx || y != input.vy) { HVS_GroupMove(g, x, y); ++moves; }
        if (order) { HVS_GroupOrder(g, order == 1 ? HVS_ORDER_FRONT : HVS_ORDER_BACK, NULL); ++orders; }
        if (phase != blink) { HVS_PlaneScroll(p, 0, phase ? 256 : 0); blink = phase; }
        if ((unsigned)now.ds_Minute != minute) {
            unsigned next = cur ^ 1u;
            HVS_GetAttr(s, HVSA_Retired, &retired);
            /* the other atlas left the screen with commit drop[next]: reusable once retired >= drop - 1 */
            if (retired + 1u >= drop[next]) {
                minute = (unsigned)now.ds_Minute;
                draw(atlas[next], minute);
                HVS_PlaneBuffer(p, atlas[next]);
                swapped_from = (int)cur; cur = next; ++minutes;
            }
        }
        e = HVS_Commit(s, &g_now);
        if (e) { printf("commit error %u\n", e); break; }
        if (swapped_from >= 0) drop[swapped_from] = g_now;
        Forbid(); input.vx = x; input.vy = y; Permit();
        /* 60 Hz while dragging, ~10 Hz otherwise */
        f = HVS_WaitFrame(HVS_GetFrame() + (dragging ? 1u : 6u));
    }
    rc = e ? 10 : 0;
    if (Cli()) printf("HVSClock: %u frames, %u moves, %u order changes, %u minute changes, error %u\n",
                      f - f0, moves, orders, minutes, e);
out:
    if (broker) { ActivateCxObj(broker, 0); DeleteCxObjAll(broker); }
    if (s) HVS_CloseSession(s);           /* the library frees the atlases after retirement */
    if (screen) UnlockPubScreen(NULL, screen);
    if (HVSBase) CloseLibrary(HVSBase);
    if (CxBase) CloseLibrary(CxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    if (rd) FreeArgs(rd);
    return rc;
}
