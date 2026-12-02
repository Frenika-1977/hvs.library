/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* hvs.library 3 - public interface (17.11.2026, current: 3.17 of 28.11.2026; see Autodocs/hvs.doc).
 *
 * Planes of the VideoCore HVS for AmigaOS applications, on top of the
 * VideoCore.card HVS3 (the card is the only writer of the display list).
 * Principles:
 *  - complete and open: every object is created dynamically, there are no
 *    fixed tables of sessions, buffers, groups or planes; the only limits are
 *    those of the hardware (display list words, line buffer memory, scanout
 *    bandwidth, memory), they can be queried and a commit that exceeds them
 *    is refused as a whole, the screen stays as it was;
 *  - extensible: attributes are tag lists (utility.library TagItem), new
 *    features add tags and capability bits, never break old programs;
 *  - atomic: every command is a change of the scene; inside HVS_Begin /
 *    HVS_Commit any number of commands on any groups and planes of the
 *    session become visible in the same frame;
 *  - free coordinates: signed 32-bit, anywhere, also off screen (the library
 *    clips; fully hidden planes cost nothing);
 *  - no polling: frame counter, waits that sleep, signals on events;
 *  - memory safe: buffers are owned by the library and freed only when the
 *    HVS no longer reads them, whatever the application does.
 * What a version does not implement yet answers HVS_ERR_UNSUPPORTED and has
 * its HVS_CAPF_* bit clear (HVS_GetAttr(NULL, HVSA_Capabilities)). */
#ifndef HVS_HVS3_H
#define HVS_HVS3_H

#include <exec/types.h>
#include <exec/tasks.h>
#include <utility/tagitem.h>

#define HVSNAME          "hvs.library"
#define HVS_VERSION      3

/* ---- opaque objects ---------------------------------------------------- */
typedef struct HVSSession HVSSession;   /* one per application (or per use) */
typedef struct HVSBuffer  HVSBuffer;    /* pixel memory the HVS can scan */
typedef struct HVSGroup   HVSGroup;     /* set of planes moved/ordered/zoomed together */
typedef struct HVSPlane   HVSPlane;     /* one rectangle of a buffer on screen */

/* ---- channels ----------------------------------------------------------- */
#define HVS_CHANNEL_OVERLAY  0   /* planes above the Workbench, below the pointer */
#define HVS_CHANNEL_PIP      1   /* above OVERLAY: video, picture in picture */

/* ---- pixel formats (byte order in memory, independent of the CPU) ------ */
#define HVS_FMT_ARGB8888     1   /* A,R,G,B (as P96 RGBFB_A8R8G8B8) */
#define HVS_FMT_RGBA8888     2   /* R,G,B,A */
#define HVS_FMT_XRGB8888     3   /* X,R,G,B, opaque */
#define HVS_FMT_RGB888       4   /* R,G,B, 24 bit */
#define HVS_FMT_RGB565       5   /* 16 bit big endian (P96 RGBFB_R5G6B5) */
#define HVS_FMT_RGB555       6   /* 16 bit big endian, bit 15 unused */
#define HVS_FMT_YUYV         7   /* YUV 4:2:2 packed */
#define HVS_FMT_I420         8   /* YUV 4:2:0, 3 planes Y,U,V */
#define HVS_FMT_NV12         9   /* YUV 4:2:0, Y + interleaved UV */
#define HVS_FMT_CLUT8       10   /* 8 bit with palette (HVSA_Palette) */

/* ---- results ------------------------------------------------------------ */
#define HVS_OK                0
#define HVS_ERR_ARGUMENT      1   /* bad value or tag */
#define HVS_ERR_OBJECT        2   /* object not valid or not of this session */
#define HVS_ERR_MEMORY        3
#define HVS_ERR_BUDGET        4   /* hardware limit (list, LBM, bandwidth): nothing changed */
#define HVS_ERR_STATE         5   /* e.g. buffer locked by the CPU, no transaction open */
#define HVS_ERR_UNSUPPORTED   6   /* not in this version / not on this hardware */
#define HVS_ERR_NO_DISPLAY    7   /* card without HVS3 (VC6, old card) or no output */
#define HVS_ERR_TIMEOUT       8
#define HVS_ERR_FORMAT        9   /* pixel format not supported here */

/* ---- capabilities (HVSA_Capabilities) ----------------------------------- */
#define HVS_CAPF_GROUPS       (1UL << 0)
#define HVS_CAPF_ORDER        (1UL << 1)   /* Z of groups and planes */
#define HVS_CAPF_CLIP         (1UL << 2)   /* free coordinates, clipping */
#define HVS_CAPF_TRANSACTIONS (1UL << 3)
#define HVS_CAPF_FRAME        (1UL << 4)   /* frame counter, HVS_WaitFrame */
#define HVS_CAPF_NOTIFY       (1UL << 5)   /* signals on events */
#define HVS_CAPF_SCALE        (1UL << 6)   /* plane and group scaling */
#define HVS_CAPF_ALPHA_MODES  (1UL << 7)   /* per pixel / fixed / premultiplied */
#define HVS_CAPF_FLIP         (1UL << 8)
#define HVS_CAPF_YUV          (1UL << 9)   /* YUYV, I420, NV12 */
#define HVS_CAPF_COLOR        (1UL << 10)  /* colour matrix, brightness, contrast, saturation */
#define HVS_CAPF_IMPORT       (1UL << 11)  /* buffers on application / ARM memory */
#define HVS_CAPF_PIP          (1UL << 12)
#define HVS_CAPF_RGB16        (1UL << 13)
#define HVS_CAPF_CLUT         (1UL << 14)
#define HVS_CAPF_DOWNSCALE    (1UL << 15)  /* 3.7: I420 planes down to 1/16 (otherwise 2/3) */
#define HVS_CAPF_BANDS        (1UL << 16)  /* 3.8: Z bands for a window manager (HVSA_Band) */
#define HVS_CAPF_ROWLOAD      (1UL << 17)  /* 3.9: scanout load per screen row checked at commit (HVSA_RowLoad) */
#define HVS_CAPF_ROWCYCLES    (1UL << 18)  /* 3.15: scaler work per screen row (HVSA_RowCycles), checked if the clock is known */

/* ---- Z bands (3.8, HVSA_Band), bottom to top, across both channels --------
 * The Z of a group is (band, channel, order): inside HVS_BAND_WINDOWS everything
 * is as in 3.7 (OVERLAY below PIP, FRONT/BACK/ABOVE/BELOW among the groups of
 * the channel); the other bands are below or above BOTH channels and only the
 * system session (HVSA_SystemSession, the window manager) may use them. */
#define HVS_BAND_BACKDROP  0   /* desktop background, just above the Workbench */
#define HVS_BAND_WINDOWS   1   /* applications (default) */
#define HVS_BAND_BAR       2   /* screen bar, dock */
#define HVS_BAND_MENUS     3   /* open menus */

/* ---- order (HVS_GroupOrder, HVS_PlaneOrder) ---------------------------- */
#define HVS_ORDER_FRONT   1   /* above all others */
#define HVS_ORDER_BACK    2   /* below all others */
#define HVS_ORDER_ABOVE   3   /* just above "relative" */
#define HVS_ORDER_BELOW   4   /* just below "relative" */

/* ---- alpha modes (HVSA_AlphaMode) -------------------------------------- */
#define HVS_ALPHA_PIXEL         0   /* per-pixel alpha x plane alpha (default) */
#define HVS_ALPHA_FIXED         1   /* ignore pixel alpha, plane alpha only */
#define HVS_ALPHA_PREMULTIPLIED 2   /* pixels already multiplied by alpha */

/* ---- scaling filters (HVSA_Filter) -------------------------------------- */
#define HVS_FILTER_AUTO     0
#define HVS_FILTER_NEAREST  1   /* pixel art, integer zoom */
#define HVS_FILTER_SMOOTH   2   /* polyphase (PPF) */
#define HVS_FILTER_TRAPEZOID 3  /* strong downscale (TPZ) */

/* ---- events (HVS_SetNotify) -------------------------------------------- */
#define HVS_EVF_FRAME     (1UL << 0)  /* every frame (vertical blank of the HVS) */
#define HVS_EVF_SHOWN     (1UL << 1)  /* a generation of the session is on screen */
#define HVS_EVF_RETIRED   (1UL << 2)  /* old generations no longer read: buffers reusable */
#define HVS_EVF_MODE      (1UL << 3)  /* output size changed (screen mode) */
#define HVS_EVF_HIDDEN    (1UL << 4)  /* planes not shown (no room, Unicam on screen) */

/* ---- attributes (TagItem) ----------------------------------------------- *
 * G = HVS_GetAttr, S = HVS_SetAttrs, C = at creation. Coordinates and sizes are
 * LONG pixels; scale factors are 16.16 fixed point (0x10000 = 1.0); alpha
 * 0..255. */
#define HVSA_Dummy            (TAG_USER + 0x48560000)
/* library / display (object NULL) */
#define HVSA_Capabilities     (HVSA_Dummy + 1)    /* G  ULONG HVS_CAPF_* */
#define HVSA_DisplayWidth     (HVSA_Dummy + 2)    /* G */
#define HVSA_DisplayHeight    (HVSA_Dummy + 3)    /* G */
#define HVSA_RefreshMilliHz   (HVSA_Dummy + 4)    /* G  e.g. 60000 */
#define HVSA_Frame            (HVSA_Dummy + 5)    /* G  32-bit frame counter */
#define HVSA_FormatSupported  (HVSA_Dummy + 6)    /* G  ti_Data in: format, out: TRUE/FALSE */
#define HVSA_MaxScaleUp       (HVSA_Dummy + 7)    /* G  16.16 */
#define HVSA_MaxScaleDown     (HVSA_Dummy + 8)    /* G  16.16 */
#define HVSA_BudgetWords      (HVSA_Dummy + 9)    /* G  display list words per channel */
#define HVSA_BudgetUsed       (HVSA_Dummy + 10)   /* G  words used now (session: own share) */
#define HVSA_BudgetLBM        (HVSA_Dummy + 11)   /* G  line buffer memory */
#define HVSA_RowLoad          (HVSA_Dummy + 13)   /* G  3.9: load of the busiest screen row of the scene on screen:
                                                    *    Workbench (display width) + for each plane on that row
                                                    *    source width x max(1, source rows / screen rows) */
/*   3.11: on a SESSION, HVSA_RowLoad = the load of the scene with this session's staged changes (open
 *   transaction included), i.e. what its next commit is checked against; measured again only after a change. */
#define HVSA_RowLoadLimit     (HVSA_Dummy + 14)   /* G  3.9: a commit above this is refused with HVS_ERR_BUDGET
                                                    *    (hardware: above ~9300 the HDMI goes black, test L9 19.11;
                                                    *    3.11: 8064, tested OK; 3.9/3.10: 7680) */
#define HVSA_RowCycles        (HVSA_Dummy + 15)   /* G  3.15: scaler work of the busiest screen row, QUARTER HVS cycles, as Linux
                                                    *    vc4 counts it: unity plane = screen width, scaled = 2 x screen width,
                                                    *    I420 = 3 x; + Workbench (2 x display width) + pointer (128) */
#define HVSA_RowCycleLimit    (HVSA_Dummy + 16)   /* G  3.15: quarter cycles of one row = 4 x core clock x frame / vtotal x
                                                    *    ENV:HVS_CYCLE_PCT (default 100) / 100; 0 = clock unknown, no check */
#define HVSA_CardName         (HVSA_Dummy + 12)   /* G  STRPTR */
/* session */
#define HVSA_Channel          (HVSA_Dummy + 20)   /* C G  HVS_CHANNEL_* */
#define HVSA_Name             (HVSA_Dummy + 21)   /* C G  STRPTR, for tools (copied) */
#define HVSA_Shown            (HVSA_Dummy + 22)   /* G  last generation on screen */
#define HVSA_Retired          (HVSA_Dummy + 23)   /* G  generations <= this are no longer read */
#define HVSA_Flags            (HVSA_Dummy + 24)   /* G  HVS_EVF_HIDDEN ... */
#define HVSA_LastError        (HVSA_Dummy + 25)   /* G  error of the last failed call */
#define HVSA_SceneError       (HVSA_Dummy + 27)   /* G  3.11, session: error the commit of this session would
                                                    *    get from the library now (0, HVS_ERR_BUDGET for records
                                                    *    or row load, ...); the card can still refuse (LBM) */
#define HVSA_SystemSession    (HVSA_Dummy + 26)   /* C G  BOOL (3.8): the window manager; one at a time,
                                                   * a second one gets HVS_ERR_STATE */
/* geometry (groups and planes) */
#define HVSA_X                (HVSA_Dummy + 40)   /* C G S  group: origin; plane: relative to group */
#define HVSA_Y                (HVSA_Dummy + 41)
#define HVSA_Width            (HVSA_Dummy + 42)   /* C G S  plane: visible window on the buffer */
#define HVSA_Height           (HVSA_Dummy + 43)
#define HVSA_SrcX             (HVSA_Dummy + 44)   /* C G S  plane: window origin in the buffer (scroll) */
#define HVSA_SrcY             (HVSA_Dummy + 45)
#define HVSA_DestWidth        (HVSA_Dummy + 46)   /* C G S  plane: size on screen (scaled), 0 = Width */
#define HVSA_DestHeight       (HVSA_Dummy + 47)
#define HVSA_ScaleX           (HVSA_Dummy + 48)   /* C G S  group: zoom 16.16 */
#define HVSA_ScaleY           (HVSA_Dummy + 49)
#define HVSA_CenterX          (HVSA_Dummy + 50)   /* C G S  group: zoom centre, relative to origin */
#define HVSA_CenterY          (HVSA_Dummy + 51)
#define HVSA_Visible          (HVSA_Dummy + 52)   /* C G S  BOOL */
#define HVSA_Alpha            (HVSA_Dummy + 53)   /* C G S  0..255; group alpha multiplies */
#define HVSA_AlphaMode        (HVSA_Dummy + 54)   /* C G S  HVS_ALPHA_* */
#define HVSA_Filter           (HVSA_Dummy + 55)   /* C G S  HVS_FILTER_* */
#define HVSA_HFlip            (HVSA_Dummy + 56)   /* C G S  BOOL */
#define HVSA_VFlip            (HVSA_Dummy + 57)
#define HVSA_Order            (HVSA_Dummy + 58)   /* C    HVS_ORDER_* at creation (default FRONT) */
#define HVSA_Relative         (HVSA_Dummy + 59)   /* C    group/plane for ABOVE/BELOW */
#define HVSA_Buffer           (HVSA_Dummy + 60)   /* G S  plane: HVSBuffer * */
#define HVSA_Group            (HVSA_Dummy + 61)   /* G    plane: HVSGroup * */
#define HVSA_UserData         (HVSA_Dummy + 62)   /* C G S  any object: application value */
#define HVSA_Band             (HVSA_Dummy + 63)   /* C G S  group: HVS_BAND_* (3.8, default WINDOWS); a new
                                                   * band puts the group in FRONT of it; bands other than
                                                   * WINDOWS only for the system session (else ARGUMENT) */
/* colour (YUV planes, HVS_CAPF_COLOR) */
#define HVSA_ColorSpace       (HVSA_Dummy + 70)   /* C G S  0 BT.601 limited, 1 BT.709, 2 full range */
#define HVSA_Brightness       (HVSA_Dummy + 71)   /* C G S  -255..255 */
#define HVSA_Contrast         (HVSA_Dummy + 72)   /* C G S  16.16 */
#define HVSA_Saturation       (HVSA_Dummy + 73)   /* C G S  16.16 */
/* buffers */
#define HVSA_Format           (HVSA_Dummy + 80)   /* C G  HVS_FMT_* (default ARGB8888) */
#define HVSA_BytesPerRow      (HVSA_Dummy + 81)   /* C G  pitch; 0 = chosen by the library */
#define HVSA_Memory           (HVSA_Dummy + 82)   /* C    import: application memory (HVS_CAPF_IMPORT) */
#define HVSA_MemorySize       (HVSA_Dummy + 83)   /* C */
#define HVSA_Palette          (HVSA_Dummy + 84)   /* C S  CLUT8: 256 ULONG 0x00RRGGBB */
#define HVSA_Clear            (HVSA_Dummy + 85)   /* C    BOOL, zero the pixels (default TRUE) */
#define HVSA_PageAligned      (HVSA_Dummy + 87)   /* C    BOOL (3.15): pixels start on a 4096-byte boundary and own whole
                                                    *    4 KB pages (size rounded up), so they can be attached to an ARM
                                                    *    module (arm.library) without exposing other memory. Default FALSE */
#define HVSA_BusAddress       (HVSA_Dummy + 86)   /* G    VideoCore bus address of the pixels (3.4):
                                                   * for GPU producers (VPU/QPU) writing into the
                                                   * buffer; same rules as LockBuffer for timing */

/* Buffer access while locked (HVS_LockBuffer).
 * COST (19.11.2026, measured video workload): HVS_UnlockBuffer pushes the data cache of the WHOLE buffer (CacheClearE): for a
 * 1 MB I420 buffer that is a large cost per call. To find the plane addresses of a buffer written by a GPU producer
 * (decoder, QPU, V3D) lock it ONCE after HVS_CreateBuffer, keep bi_Pixels / bi_BytesPerRow and HVSA_BusAddress,
 * and do not lock / unlock it in the frame loop: the 68k does not touch those pixels, so nothing must be pushed. */
struct HVSBufferInfo {
    ULONG  bi_Size;            /* sizeof(struct HVSBufferInfo), set by the caller */
    ULONG  bi_Format;
    ULONG  bi_Width, bi_Height;
    ULONG  bi_Planes;          /* 1, or 2/3 for NV12/I420 */
    APTR   bi_Pixels[3];       /* CPU addresses, never bus addresses */
    ULONG  bi_BytesPerRow[3];
};

/* ---- functions: prototypes in <clib/hvs_protos.h>, calls in <proto/hvs.h>
 * (generated from hvs3.sfd); description in API-HVS3.md. */

#endif
