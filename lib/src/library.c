/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* hvs.library 3.0 - AmigaOS glue around the portable core (h3core.c).
 * One SignalSemaphore serialises every call; waits (HVS_WaitFrame,
 * HVS_WaitGeneration) release it while they sleep. The card (VideoCore.card
 * with HVS3, vector -42 version 3) is looked up when a session is opened.
 * Pure 68k code: talks only to the card and reads two hardware registers
 * (HVS DISPSTAT1 frame counter, system timer) like the card itself does. */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/resident.h>
#include <exec/semaphores.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <proto/dos.h>
#include <stdint.h>
#include "h3core.h"
#include "../../core/hvs3_iface.h"

#define LIB_VERSION   3
#define LIB_REVISION  17
#define CARD_NAME     "VideoCore.card"

#define DISPSTAT1 (*(volatile ULONG *)0xf2400058)
#define SYS_CLO   (*(volatile ULONG *)0xf2003004)

struct HVSBase {
    struct Library library;
    struct ExecBase *exec;
    BPTR segment;
    struct SignalSemaphore lock;
    struct Library *card;
    const HVS3CardIface *iface;
    H3Lib core;
};

int __attribute__((no_reorder)) _start(void) { return -1; }
extern const char hvs_end;
static const char name[] = "hvs.library";
static const char ident[] = "$VER: hvs.library 3.17 (28.11.2026) HVS3 zoom bus I420 TPZ bands rowload rowcycles staged limit8064 cycles85 maxclock csc709 optional";

static ULONG le32(ULONG v) { return __builtin_bswap32(v); }

/* ------------------------------------------------------------ platform --- */
static void *pf_alloc(void *x, uint32_t n)
{ struct HVSBase *b = x; struct ExecBase *SysBase = b->exec; return AllocVec(n, MEMF_PUBLIC | MEMF_CLEAR); }
static void pf_free(void *x, void *p)
{ struct HVSBase *b = x; struct ExecBase *SysBase = b->exec; FreeVec(p); }

/* Fast RAM (the HVS can't reach Chip RAM), 64-byte aligned, bus address from
 * CachePreDMA; the raw pointer is kept just before the aligned block. */
static void *pf_pix_alloc(void *x, uint32_t bytes, uint32_t *bus)
{
    struct HVSBase *b = x; struct ExecBase *SysBase = b->exec;
    ULONG align = (bytes & H3_PIX_PAGE) ? 4096u : 64u;   /* 3.15: HVSA_PageAligned */
    UBYTE *raw, *p;
    ULONG length;
    APTR phys;
    bytes &= ~H3_PIX_PAGE;
    length = bytes;
    if (!(raw = AllocVec(bytes + align + 4u, MEMF_FAST | MEMF_PUBLIC | MEMF_CLEAR))) return 0;
    p = (UBYTE *)(((ULONG)raw + 4u + align - 1u) & ~(align - 1u));
    ((UBYTE **)p)[-1] = raw;
    phys = CachePreDMA(p, &length, DMA_ReadFromRAM);
    if (!phys || length < bytes || ((ULONG)phys & 63u) || (ULONG)phys >= 0x3e000000u ||
        bytes > 0x3e000000u - (ULONG)phys) {
        length = bytes; CachePostDMA(p, &length, DMA_ReadFromRAM);
        FreeVec(raw);
        return 0;
    }
    *bus = (uint32_t)(ULONG)phys;
    return p;
}
static void pf_pix_free(void *x, void *pixels, uint32_t bytes)
{
    struct HVSBase *b = x; struct ExecBase *SysBase = b->exec;
    ULONG length = bytes & ~H3_PIX_PAGE;
    CachePostDMA(pixels, &length, DMA_ReadFromRAM);
    FreeVec(((UBYTE **)pixels)[-1]);
}
static void pf_flush(void *x, void *p, uint32_t n)
{ struct HVSBase *b = x; struct ExecBase *SysBase = b->exec; CacheClearE(p, n, CACRF_ClearD); }

static uint32_t pf_set_channel(void *x, uint32_t ch, const uint32_t *r, uint32_t n)
{ struct HVSBase *b = x; return b->iface->set_channel(b->iface->card, ch, r, n); }
static void pf_status(void *x, uint32_t *s, uint32_t *r, uint32_t *f, uint32_t *w, uint32_t *h)
{ struct HVSBase *b = x; b->iface->status(b->iface->card, s, r, f, w, h); }
static uint32_t pf_dispstat(void *x) { (void)x; return le32(DISPSTAT1); }
static uint32_t pf_usec(void *x) { (void)x; return le32(SYS_CLO); }

/* Sleep with timer.device, the library lock released meanwhile. */
static void pf_sleep(void *x, uint32_t us)
{
    struct HVSBase *b = x; struct ExecBase *SysBase = b->exec;
    struct MsgPort *port;
    struct timerequest *tr;
    ReleaseSemaphore(&b->lock);
    if ((port = CreateMsgPort()) != NULL) {
        if ((tr = (struct timerequest *)CreateIORequest(port, sizeof(*tr))) != NULL) {
            if (!OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)tr, 0)) {
                tr->tr_node.io_Command = TR_ADDREQUEST;
                tr->tr_time.tv_secs = us / 1000000u; tr->tr_time.tv_micro = us % 1000000u;
                DoIO((struct IORequest *)tr);
                CloseDevice((struct IORequest *)tr);
            }
            DeleteIORequest((struct IORequest *)tr);
        }
        DeleteMsgPort(port);
    }
    ObtainSemaphore(&b->lock);
}

/* Vector -42 of VideoCore.card HVS3: HVS3_GetInterface(version d0), base a6. */
static const HVS3CardIface *card_iface(struct Library *card)
{
    register ULONG d0 __asm__("d0") = HVS3_IFACE_VERSION;
    register struct Library *a6 __asm__("a6") = card;
    __asm__ volatile ("jsr -42(%%a6)" : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
    return (const HVS3CardIface *)d0;
}

/* refresh period: average of 4 frames between frame counter changes (once, ~5 frames) */
static void measure_period(struct HVSBase *b)
{
    ULONG f = (le32(DISPSTAT1) >> 12) & 63u, t0 = le32(SYS_CLO), t1 = 0, n, g;
    for (n = 0; n < 5u; ++n) {
        ULONG ts = le32(SYS_CLO);
        while ((g = (le32(DISPSTAT1) >> 12) & 63u) == f) if (le32(SYS_CLO) - ts > 60000u) return;
        f = g;
        if (n == 0) t0 = le32(SYS_CLO); else t1 = le32(SYS_CLO);
    }
    t1 = (t1 - t0) / 4u;
    if (t1 > 5000u && t1 < 50000u) b->core.period_us = t1;
}

/* 3.14: the VideoCore is an optional accelerator: ENV:HVS_OFF set = behave as if there
 * were no HVS card (the apps take their P96 path; for tests on the Pi). Read only from a process (GetVar is a DOS
 * call) and only while not attached: once attached the library stays attached. */
static int hvs_off(struct ExecBase *SysBase)
{
    struct Library *DOSBase;
    struct Task *me = FindTask(NULL);
    char v[4];
    int off;
    if (me->tc_Node.ln_Type != NT_PROCESS) return 0;
    if (!(DOSBase = OpenLibrary((CONST_STRPTR)"dos.library", 36))) return 0;
    off = GetVar((CONST_STRPTR)"HVS_OFF", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) >= 0;
    CloseLibrary(DOSBase);
    return off;
}

/* 3.15 (28.11): HVS core clock from the firmware, clock 4 = CORE, read only. 0 = unknown (no mailbox.resource, no
 * answer): then the scaler work is measured, not checked.
 * 3.17: the MAXIMUM rate (tag 0x00030004), no longer the measured one (0x00030047): at idle the firmware may keep the CORE
 * at its minimum (250 MHz on the Pi 3), and a limit taken from that refused a measured complex scene (black picture,
 * 28.11 evening); under HVS load the CORE runs at its maximum (400 MHz measured during play). */
/* mailbox.resource MB_RawCommand (LVO -6, a0 = command), without the SDK header */
static void mb_raw(APTR base, ULONG *cmd)
{
    register APTR a6 __asm__("a6") = base;
    register ULONG *a0 __asm__("a0") = cmd;
    __asm__ volatile("jsr -6(%%a6)" : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static ULONG core_clock(struct ExecBase *SysBase)
{
    APTR MailboxBase = OpenResource((CONST_STRPTR)"mailbox.resource");
    ULONG raw[12], *q = (ULONG *)(((ULONG)raw + 15u) & ~15u);
    if (!MailboxBase || ((struct Library *)MailboxBase)->lib_Version < 1) return 0;
    q[0] = 8 * 4; q[1] = 0; q[2] = 0x00030004u; q[3] = 8; q[4] = 0; q[5] = 4; q[6] = 0; q[7] = 0;
    mb_raw(MailboxBase, q);
    if (q[0] == 0xffffffffu || q[1] != 0x80000000u || !(q[4] & 0x80000000u) || q[5] != 4) return 0;
    return q[6] >= 100000000u && q[6] <= 1000000000u ? q[6] : 0;   /* plausible: 100 MHz .. 1 GHz */
}
/* 3.15/3.16: a number from ENV (process only), or dflt when absent or outside lo..hi */
static ULONG env_num(struct ExecBase *SysBase, CONST_STRPTR var, ULONG dflt, ULONG lo, ULONG hi)
{
    struct Library *DOSBase;
    struct Task *me = FindTask(NULL);
    char v[12];
    ULONG n = 0;
    LONG len, k;
    if (me->tc_Node.ln_Type != NT_PROCESS) return dflt;
    if (!(DOSBase = OpenLibrary((CONST_STRPTR)"dos.library", 36))) return dflt;
    len = GetVar(var, (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY);
    CloseLibrary(DOSBase);
    for (k = 0; k < len && v[k] >= '0' && v[k] <= '9'; ++k) n = n * 10u + (ULONG)(v[k] - '0');
    return (len > 0 && k > 0 && n >= lo && n <= hi) ? n : dflt;
}

/* 3.17: read the two limits from ENV again (process only; from a task the values stay as they are) */
static void env_limits(struct HVSBase *b)
{
    struct ExecBase *SysBase = b->exec;
    if (FindTask(NULL)->tc_Node.ln_Type != NT_PROCESS) return;
    /* 3.15: ENV:HVS_CYCLE_PCT = % of the scaler time a row may use; 3.16: ENV:HVS_ROW_LIMIT = read limit */
    b->core.cyc_pct = env_num(SysBase, (CONST_STRPTR)"HVS_CYCLE_PCT", H3_CYCLE_PCT, 50u, 150u);
    b->core.row_limit = env_num(SysBase, (CONST_STRPTR)"HVS_ROW_LIMIT", H3_ROW_LIMIT, 4000u, 9300u);
}

/* lock held */
static void attach(struct HVSBase *b)
{
    struct ExecBase *SysBase = b->exec;
    const HVS3CardIface *i;
    if (b->iface) return;
    if (hvs_off(SysBase)) return;
    if (!b->card && !(b->card = OpenLibrary((CONST_STRPTR)CARD_NAME, 0))) return;
    if (b->card->lib_NegSize < 42) return;
    if (!(i = card_iface(b->card)) || i->version != HVS3_IFACE_VERSION || i->size < 20u) return;
    b->iface = i;
    b->core.pf.set_channel = pf_set_channel;
    b->core.pf.status = pf_status;
    b->core.pf.dispstat = pf_dispstat;
    b->core.scaled = i->size >= 28u && (i->caps & HVS3_CAP_SCALED);   /* card B7: zoom */
    b->core.yuv = b->core.scaled && (i->caps & HVS3_CAP_YUV);           /* card B10: I420 */
    b->core.tpz = b->core.yuv && (i->caps & HVS3_CAP_TPZ);              /* card B13: I420 down to 1/16 */
    measure_period(b);
    b->core.core_hz = core_clock(SysBase);                              /* 3.15; 3.17 maximum rate */
}

/* --------------------------------------------------------- library base --- */
static struct HVSBase *lib_init(struct HVSBase *b __asm__("d0"), BPTR seg __asm__("a0"),
                                struct ExecBase *SysBase __asm__("a6"))
{
    H3Platform pf;
    b->exec = SysBase; b->segment = seg;
    b->library.lib_Node.ln_Type = NT_LIBRARY;
    b->library.lib_Node.ln_Name = (char *)name;
    b->library.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    b->library.lib_Version = LIB_VERSION; b->library.lib_Revision = LIB_REVISION;
    b->library.lib_IdString = (APTR)ident;
    InitSemaphore(&b->lock);
    pf.ctx = b; pf.alloc = pf_alloc; pf.free = pf_free;
    pf.pix_alloc = pf_pix_alloc; pf.pix_free = pf_pix_free; pf.flush = pf_flush;
    pf.set_channel = 0; pf.status = 0; pf.dispstat = 0;      /* until the card is found */
    pf.usec = pf_usec; pf.sleep_us = pf_sleep;
    h3_init(&b->core, &pf);
    return b;
}

static struct HVSBase *lib_open(struct HVSBase *b __asm__("a6"))
{
    ++b->library.lib_OpenCnt;
    b->library.lib_Flags &= ~LIBF_DELEXP;
    return b;
}

static BPTR lib_expunge(struct HVSBase *b __asm__("a6"))
{
    struct ExecBase *SysBase = b->exec;
    BPTR seg; ULONG size; APTR mem;
    /* buffers of the last sessions wait in the graveyard until the HVS stops reading them: nobody else
     * frees them once every opener has gone, so the expunge does (3.5; before, the library stayed in memory) */
    if (!b->library.lib_OpenCnt && !b->lock.ss_Owner) h3_reap(&b->core);
    if (b->library.lib_OpenCnt || b->lock.ss_Owner || !h3_idle(&b->core)) {
        b->library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }
    if (b->card) CloseLibrary(b->card);
    seg = b->segment;
    size = b->library.lib_NegSize + b->library.lib_PosSize;
    mem = (UBYTE *)b - b->library.lib_NegSize;
    Remove(&b->library.lib_Node);
    FreeMem(mem, size);
    return seg;
}

static BPTR lib_close(struct HVSBase *b __asm__("a6"))
{
    if (b->library.lib_OpenCnt) --b->library.lib_OpenCnt;
    if (!b->library.lib_OpenCnt && (b->library.lib_Flags & LIBF_DELEXP)) return lib_expunge(b);
    return 0;
}

static ULONG lib_reserved(void) { return 0; }

/* --------------------------------------------------------------- calls --- */
#define LOCK   struct ExecBase *SysBase = b->exec; ObtainSemaphore(&b->lock); h3_reap(&b->core)
#define UNLOCK ReleaseSemaphore(&b->lock)
#define R(T, ret) do { T r__ = (ret); UNLOCK; return r__; } while (0)

static HVSSession *f_OpenSession(struct TagItem *tags __asm__("a0"), struct HVSBase *b __asm__("a6"))
{
    uint32_t e;
    struct ExecBase *SysBase = b->exec;
    ObtainSemaphore(&b->lock);
    attach(b);
    if (b->iface) env_limits(b);                                        /* 3.17: at every session, not only once */
    h3_reap(&b->core);
    R(HVSSession *, h3_open_session(&b->core, tags, &e));
}
static void f_CloseSession(HVSSession *s __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (s && h3_is_session(&b->core, s)) h3_close_session(s); UNLOCK; }

static ULONG f_GetAttr(APTR o __asm__("a0"), ULONG attr __asm__("d0"), ULONG *v __asm__("a1"),
                       struct HVSBase *b __asm__("a6"))
{
    uint32_t val = v ? (uint32_t)*v : 0, e;
    LOCK;
    attach(b);
    /* 3.14 (regola 10): without the HVS card the library still answers what it can do: nothing (caps 0, ok), so an
     * app can test "HVS_GetAttr(NULL, HVSA_Capabilities) == 0 && caps" and take its P96 path; other global attributes
     * still answer HVS_ERR_NO_DISPLAY */
    if (!o && !b->iface && attr == HVSA_Capabilities) { if (v) *v = 0; R(ULONG, 0); }
    e = (o || b->iface) ? h3_get_attr(&b->core, o, attr, &val) : HVS_ERR_NO_DISPLAY;
    if (v && !e) *v = val;
    R(ULONG, e);
}
static ULONG f_SetAttrs(APTR o __asm__("a0"), struct TagItem *t __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(ULONG, h3_set_attrs(&b->core, o, t)); }

static HVSBuffer *f_CreateBuffer(HVSSession *s __asm__("a0"), ULONG w __asm__("d0"), ULONG h __asm__("d1"),
                                 struct TagItem *t __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(HVSBuffer *, h3_is_session(&b->core, s) ? h3_create_buffer(s, w, h, t) : 0); }
static void f_DeleteBuffer(HVSBuffer *x __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (x && h3_is_buffer(&b->core, x)) h3_delete_buffer(x); UNLOCK; }
static ULONG f_LockBuffer(HVSBuffer *x __asm__("a0"), struct HVSBufferInfo *i __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(ULONG, h3_is_buffer(&b->core, x) ? h3_lock_buffer(x, i) : HVS_ERR_OBJECT); }
static void f_UnlockBuffer(HVSBuffer *x __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (x && h3_is_buffer(&b->core, x)) h3_unlock_buffer(x); UNLOCK; }

static HVSGroup *f_CreateGroup(HVSSession *s __asm__("a0"), struct TagItem *t __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(HVSGroup *, h3_is_session(&b->core, s) ? h3_create_group(s, t) : 0); }
static void f_DeleteGroup(HVSGroup *g __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (g && h3_is_group(&b->core, g)) h3_delete_group(g); UNLOCK; }

#define GROUP_CALL(call) LOCK; R(ULONG, h3_is_group(&b->core, g) ? (call) : HVS_ERR_OBJECT)
static ULONG f_GroupMove(HVSGroup *g __asm__("a0"), LONG x __asm__("d0"), LONG y __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ GROUP_CALL(h3_group_move(g, x, y)); }
static ULONG f_GroupOrder(HVSGroup *g __asm__("a0"), ULONG how __asm__("d0"), HVSGroup *rel __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ GROUP_CALL(h3_group_order(g, how, rel)); }
static ULONG f_GroupScale(HVSGroup *g __asm__("a0"), ULONG sx __asm__("d0"), ULONG sy __asm__("d1"), LONG cx __asm__("d2"),
                          LONG cy __asm__("d3"), struct HVSBase *b __asm__("a6"))
{ GROUP_CALL(h3_group_scale(g, sx, sy, cx, cy)); }
static ULONG f_GroupShow(HVSGroup *g __asm__("a0"), ULONG v __asm__("d0"), struct HVSBase *b __asm__("a6"))
{ GROUP_CALL(h3_group_show(g, v & 0xffffu)); }
static ULONG f_GroupAlpha(HVSGroup *g __asm__("a0"), ULONG a __asm__("d0"), struct HVSBase *b __asm__("a6"))
{ GROUP_CALL(h3_group_alpha(g, a)); }

static HVSPlane *f_CreatePlane(HVSGroup *g __asm__("a0"), HVSBuffer *x __asm__("a1"), struct TagItem *t __asm__("a2"),
                               struct HVSBase *b __asm__("a6"))
{ LOCK; R(HVSPlane *, h3_is_group(&b->core, g) && (!x || h3_is_buffer(&b->core, x)) ? h3_create_plane(g, x, t) : 0); }
static void f_DeletePlane(HVSPlane *p __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (p && h3_is_plane(&b->core, p)) h3_delete_plane(p); UNLOCK; }

#define PLANE_CALL(call) LOCK; R(ULONG, h3_is_plane(&b->core, p) ? (call) : HVS_ERR_OBJECT)
static ULONG f_PlaneMove(HVSPlane *p __asm__("a0"), LONG x __asm__("d0"), LONG y __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_move(p, x, y)); }
static ULONG f_PlaneScroll(HVSPlane *p __asm__("a0"), LONG x __asm__("d0"), LONG y __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_scroll(p, x, y)); }
static ULONG f_PlaneSize(HVSPlane *p __asm__("a0"), ULONG w __asm__("d0"), ULONG h __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_size(p, w, h)); }
static ULONG f_PlaneScale(HVSPlane *p __asm__("a0"), ULONG w __asm__("d0"), ULONG h __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_scale(p, w, h)); }
static ULONG f_PlaneBuffer(HVSPlane *p __asm__("a0"), HVSBuffer *x __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL((!x || h3_is_buffer(&b->core, x)) ? h3_plane_buffer(p, x) : HVS_ERR_OBJECT); }
static ULONG f_PlaneOrder(HVSPlane *p __asm__("a0"), ULONG how __asm__("d0"), HVSPlane *rel __asm__("a1"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL((!rel || h3_is_plane(&b->core, rel)) ? h3_plane_order(p, how, rel) : HVS_ERR_OBJECT); }
static ULONG f_PlaneShow(HVSPlane *p __asm__("a0"), ULONG v __asm__("d0"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_show(p, v & 0xffffu)); }
static ULONG f_PlaneAlpha(HVSPlane *p __asm__("a0"), ULONG a __asm__("d0"), struct HVSBase *b __asm__("a6"))
{ PLANE_CALL(h3_plane_alpha(p, a)); }

static ULONG f_Begin(HVSSession *s __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(ULONG, h3_is_session(&b->core, s) ? h3_begin(s) : HVS_ERR_OBJECT); }
static ULONG f_Commit(HVSSession *s __asm__("a0"), ULONG *gen __asm__("a1"), struct HVSBase *b __asm__("a6"))
{
    uint32_t g = 0, e;
    LOCK;
    e = h3_is_session(&b->core, s) ? h3_commit(s, &g) : HVS_ERR_OBJECT;
    if (gen && !e) *gen = g;
    R(ULONG, e);
}
static void f_Cancel(HVSSession *s __asm__("a0"), struct HVSBase *b __asm__("a6"))
{ LOCK; if (s && h3_is_session(&b->core, s)) h3_cancel(s); UNLOCK; }
static ULONG f_WaitGeneration(HVSSession *s __asm__("a0"), ULONG gen __asm__("d0"), ULONG ev __asm__("d1"),
                              ULONG timeout __asm__("d2"), struct HVSBase *b __asm__("a6"))
{ LOCK; R(ULONG, h3_is_session(&b->core, s) ? h3_wait_generation(s, gen, ev, timeout) : HVS_ERR_OBJECT); }

static ULONG f_GetFrame(struct HVSBase *b __asm__("a6"))
{ LOCK; attach(b); R(ULONG, b->iface ? h3_frame(&b->core) : 0); }
static ULONG f_WaitFrame(ULONG frame __asm__("d0"), struct HVSBase *b __asm__("a6"))
{ LOCK; attach(b); R(ULONG, b->iface ? h3_wait_frame(&b->core, frame) : 0); }
static ULONG f_SetNotify(HVSSession *s __asm__("a0"), struct Task *t __asm__("a1"), ULONG sig __asm__("d0"),
                         ULONG ev __asm__("d1"), struct HVSBase *b __asm__("a6"))
{ (void)s; (void)t; (void)sig; (void)ev; (void)b; return HVS_ERR_UNSUPPORTED; }     /* 3.2 */

static const APTR vectors[] = {
    (APTR)lib_open, (APTR)lib_close, (APTR)lib_expunge, (APTR)lib_reserved,
    (APTR)f_OpenSession, (APTR)f_CloseSession, (APTR)f_GetAttr, (APTR)f_SetAttrs,
    (APTR)f_CreateBuffer, (APTR)f_DeleteBuffer, (APTR)f_LockBuffer, (APTR)f_UnlockBuffer,
    (APTR)f_CreateGroup, (APTR)f_DeleteGroup, (APTR)f_GroupMove, (APTR)f_GroupOrder,
    (APTR)f_GroupScale, (APTR)f_GroupShow, (APTR)f_GroupAlpha,
    (APTR)f_CreatePlane, (APTR)f_DeletePlane, (APTR)f_PlaneMove, (APTR)f_PlaneScroll,
    (APTR)f_PlaneSize, (APTR)f_PlaneScale, (APTR)f_PlaneBuffer, (APTR)f_PlaneOrder,
    (APTR)f_PlaneShow, (APTR)f_PlaneAlpha,
    (APTR)f_Begin, (APTR)f_Commit, (APTR)f_Cancel, (APTR)f_WaitGeneration,
    (APTR)f_GetFrame, (APTR)f_WaitFrame, (APTR)f_SetNotify,
    (APTR)lib_reserved, (APTR)lib_reserved, (APTR)lib_reserved, (APTR)lib_reserved,
    (APTR)lib_reserved, (APTR)lib_reserved, (APTR)lib_reserved, (APTR)lib_reserved,
    (APTR)-1
};
static const ULONG init_table[] = {
    sizeof(struct HVSBase), (ULONG)vectors, 0, (ULONG)lib_init
};
const struct Resident hvs_resident __attribute__((used)) = {
    RTC_MATCHWORD, (struct Resident *)&hvs_resident, (APTR)&hvs_end, RTF_AUTOINIT,
    LIB_VERSION, NT_LIBRARY, 0, (char *)name, (char *)ident, (APTR)init_table
};
