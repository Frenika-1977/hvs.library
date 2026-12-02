/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* Automatically generated header (sfdc 1.11e)! Do not edit! */

#ifndef _INLINE_HVS_H
#define _INLINE_HVS_H

#ifndef _SFDC_VARARG_DEFINED
#define _SFDC_VARARG_DEFINED
#ifdef __HAVE_IPTR_ATTR__
typedef APTR _sfdc_vararg __attribute__((iptr));
#else
typedef ULONG _sfdc_vararg;
#endif /* __HAVE_IPTR_ATTR__ */
#endif /* _SFDC_VARARG_DEFINED */

#ifndef __INLINE_MACROS_H
#include <inline/macros.h>
#endif /* !__INLINE_MACROS_H */

#ifndef HVS_BASE_NAME
#define HVS_BASE_NAME HVSBase
#endif /* !HVS_BASE_NAME */

#define HVS_OpenSession(___tags) \
      LP1(0x1e, HVSSession *, HVS_OpenSession , struct TagItem *, ___tags, a0,\
      , HVS_BASE_NAME)

#ifndef NO_INLINE_STDARG
#define HVS_OpenSessionTags(___tag, ...) \
    ({_sfdc_vararg _tags[] = { ___tag, __VA_ARGS__ }; HVS_OpenSession((struct TagItem *) _tags); })
#endif /* !NO_INLINE_STDARG */

#define HVS_CloseSession(___s) \
      LP1NR(0x24, HVS_CloseSession , HVSSession *, ___s, a0,\
      , HVS_BASE_NAME)

#define HVS_GetAttr(___object, ___attr, ___value) \
      LP3(0x2a, ULONG, HVS_GetAttr , APTR, ___object, a0, ULONG, ___attr, d0, ULONG *, ___value, a1,\
      , HVS_BASE_NAME)

#define HVS_SetAttrs(___object, ___tags) \
      LP2(0x30, ULONG, HVS_SetAttrs , APTR, ___object, a0, struct TagItem *, ___tags, a1,\
      , HVS_BASE_NAME)

#ifndef NO_INLINE_STDARG
#define HVS_SetAttrsTags(___object, ___tag, ...) \
    ({_sfdc_vararg _tags[] = { ___tag, __VA_ARGS__ }; HVS_SetAttrs((___object), (struct TagItem *) _tags); })
#endif /* !NO_INLINE_STDARG */

#define HVS_CreateBuffer(___s, ___width, ___height, ___tags) \
      LP4(0x36, HVSBuffer *, HVS_CreateBuffer , HVSSession *, ___s, a0, ULONG, ___width, d0, ULONG, ___height, d1, struct TagItem *, ___tags, a1,\
      , HVS_BASE_NAME)

#ifndef NO_INLINE_STDARG
#define HVS_CreateBufferTags(___s, ___width, ___height, ___tag, ...) \
    ({_sfdc_vararg _tags[] = { ___tag, __VA_ARGS__ }; HVS_CreateBuffer((___s), (___width), (___height), (struct TagItem *) _tags); })
#endif /* !NO_INLINE_STDARG */

#define HVS_DeleteBuffer(___b) \
      LP1NR(0x3c, HVS_DeleteBuffer , HVSBuffer *, ___b, a0,\
      , HVS_BASE_NAME)

#define HVS_LockBuffer(___b, ___info) \
      LP2(0x42, ULONG, HVS_LockBuffer , HVSBuffer *, ___b, a0, struct HVSBufferInfo *, ___info, a1,\
      , HVS_BASE_NAME)

#define HVS_UnlockBuffer(___b) \
      LP1NR(0x48, HVS_UnlockBuffer , HVSBuffer *, ___b, a0,\
      , HVS_BASE_NAME)

#define HVS_CreateGroup(___s, ___tags) \
      LP2(0x4e, HVSGroup *, HVS_CreateGroup , HVSSession *, ___s, a0, struct TagItem *, ___tags, a1,\
      , HVS_BASE_NAME)

#ifndef NO_INLINE_STDARG
#define HVS_CreateGroupTags(___s, ___tag, ...) \
    ({_sfdc_vararg _tags[] = { ___tag, __VA_ARGS__ }; HVS_CreateGroup((___s), (struct TagItem *) _tags); })
#endif /* !NO_INLINE_STDARG */

#define HVS_DeleteGroup(___g) \
      LP1NR(0x54, HVS_DeleteGroup , HVSGroup *, ___g, a0,\
      , HVS_BASE_NAME)

#define HVS_GroupMove(___g, ___x, ___y) \
      LP3(0x5a, ULONG, HVS_GroupMove , HVSGroup *, ___g, a0, LONG, ___x, d0, LONG, ___y, d1,\
      , HVS_BASE_NAME)

#define HVS_GroupOrder(___g, ___how, ___relative) \
      LP3(0x60, ULONG, HVS_GroupOrder , HVSGroup *, ___g, a0, ULONG, ___how, d0, HVSGroup *, ___relative, a1,\
      , HVS_BASE_NAME)

#define HVS_GroupScale(___g, ___sx, ___sy, ___cx, ___cy) \
      LP5(0x66, ULONG, HVS_GroupScale , HVSGroup *, ___g, a0, ULONG, ___sx, d0, ULONG, ___sy, d1, LONG, ___cx, d2, LONG, ___cy, d3,\
      , HVS_BASE_NAME)

#define HVS_GroupShow(___g, ___visible) \
      LP2(0x6c, ULONG, HVS_GroupShow , HVSGroup *, ___g, a0, BOOL, ___visible, d0,\
      , HVS_BASE_NAME)

#define HVS_GroupAlpha(___g, ___alpha) \
      LP2(0x72, ULONG, HVS_GroupAlpha , HVSGroup *, ___g, a0, ULONG, ___alpha, d0,\
      , HVS_BASE_NAME)

#define HVS_CreatePlane(___g, ___b, ___tags) \
      LP3(0x78, HVSPlane *, HVS_CreatePlane , HVSGroup *, ___g, a0, HVSBuffer *, ___b, a1, struct TagItem *, ___tags, a2,\
      , HVS_BASE_NAME)

#ifndef NO_INLINE_STDARG
#define HVS_CreatePlaneTags(___g, ___b, ___tag, ...) \
    ({_sfdc_vararg _tags[] = { ___tag, __VA_ARGS__ }; HVS_CreatePlane((___g), (___b), (struct TagItem *) _tags); })
#endif /* !NO_INLINE_STDARG */

#define HVS_DeletePlane(___p) \
      LP1NR(0x7e, HVS_DeletePlane , HVSPlane *, ___p, a0,\
      , HVS_BASE_NAME)

#define HVS_PlaneMove(___p, ___x, ___y) \
      LP3(0x84, ULONG, HVS_PlaneMove , HVSPlane *, ___p, a0, LONG, ___x, d0, LONG, ___y, d1,\
      , HVS_BASE_NAME)

#define HVS_PlaneScroll(___p, ___src_x, ___src_y) \
      LP3(0x8a, ULONG, HVS_PlaneScroll , HVSPlane *, ___p, a0, LONG, ___src_x, d0, LONG, ___src_y, d1,\
      , HVS_BASE_NAME)

#define HVS_PlaneSize(___p, ___width, ___height) \
      LP3(0x90, ULONG, HVS_PlaneSize , HVSPlane *, ___p, a0, ULONG, ___width, d0, ULONG, ___height, d1,\
      , HVS_BASE_NAME)

#define HVS_PlaneScale(___p, ___dest_width, ___dest_height) \
      LP3(0x96, ULONG, HVS_PlaneScale , HVSPlane *, ___p, a0, ULONG, ___dest_width, d0, ULONG, ___dest_height, d1,\
      , HVS_BASE_NAME)

#define HVS_PlaneBuffer(___p, ___b) \
      LP2(0x9c, ULONG, HVS_PlaneBuffer , HVSPlane *, ___p, a0, HVSBuffer *, ___b, a1,\
      , HVS_BASE_NAME)

#define HVS_PlaneOrder(___p, ___how, ___relative) \
      LP3(0xa2, ULONG, HVS_PlaneOrder , HVSPlane *, ___p, a0, ULONG, ___how, d0, HVSPlane *, ___relative, a1,\
      , HVS_BASE_NAME)

#define HVS_PlaneShow(___p, ___visible) \
      LP2(0xa8, ULONG, HVS_PlaneShow , HVSPlane *, ___p, a0, BOOL, ___visible, d0,\
      , HVS_BASE_NAME)

#define HVS_PlaneAlpha(___p, ___alpha) \
      LP2(0xae, ULONG, HVS_PlaneAlpha , HVSPlane *, ___p, a0, ULONG, ___alpha, d0,\
      , HVS_BASE_NAME)

#define HVS_Begin(___s) \
      LP1(0xb4, ULONG, HVS_Begin , HVSSession *, ___s, a0,\
      , HVS_BASE_NAME)

#define HVS_Commit(___s, ___generation) \
      LP2(0xba, ULONG, HVS_Commit , HVSSession *, ___s, a0, ULONG *, ___generation, a1,\
      , HVS_BASE_NAME)

#define HVS_Cancel(___s) \
      LP1NR(0xc0, HVS_Cancel , HVSSession *, ___s, a0,\
      , HVS_BASE_NAME)

#define HVS_WaitGeneration(___s, ___generation, ___event, ___timeout_us) \
      LP4(0xc6, ULONG, HVS_WaitGeneration , HVSSession *, ___s, a0, ULONG, ___generation, d0, ULONG, ___event, d1, ULONG, ___timeout_us, d2,\
      , HVS_BASE_NAME)

#define HVS_GetFrame() \
      LP0(0xcc, ULONG, HVS_GetFrame ,\
      , HVS_BASE_NAME)

#define HVS_WaitFrame(___frame) \
      LP1(0xd2, ULONG, HVS_WaitFrame , ULONG, ___frame, d0,\
      , HVS_BASE_NAME)

#define HVS_SetNotify(___s, ___task, ___signal_mask, ___events) \
      LP4(0xd8, ULONG, HVS_SetNotify , HVSSession *, ___s, a0, struct Task *, ___task, a1, ULONG, ___signal_mask, d0, ULONG, ___events, d1,\
      , HVS_BASE_NAME)

#endif /* !_INLINE_HVS_H */
