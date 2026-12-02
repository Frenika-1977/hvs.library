/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
/* Automatically generated header (sfdc 1.11e)! Do not edit! */

#ifndef CLIB_HVS_PROTOS_H
#define CLIB_HVS_PROTOS_H

/*
**   $VER: hvs_protos.h 3.0 (17.11.2026)
**
**   C prototypes. For use with 32 bit integers only.
**
**   Copyright (c) 2001 Amiga, Inc.
**       All Rights Reserved
*/

#include <exec/types.h>
#include <utility/tagitem.h>
#include <hvs/hvs3.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */


/* hvs.library 3 - VideoCore HVS planes for AmigaOS (draft 1, for review) */
HVSSession * HVS_OpenSession(struct TagItem * tags);
HVSSession * HVS_OpenSessionTags(Tag tag, ...);
VOID HVS_CloseSession(HVSSession * s);
ULONG HVS_GetAttr(APTR object, ULONG attr, ULONG * value);
ULONG HVS_SetAttrs(APTR object, struct TagItem * tags);
ULONG HVS_SetAttrsTags(APTR object, Tag tag, ...);
HVSBuffer * HVS_CreateBuffer(HVSSession * s, ULONG width, ULONG height, struct TagItem * tags);
HVSBuffer * HVS_CreateBufferTags(HVSSession * s, ULONG width, ULONG height, Tag tag, ...);
VOID HVS_DeleteBuffer(HVSBuffer * b);
ULONG HVS_LockBuffer(HVSBuffer * b, struct HVSBufferInfo * info);
VOID HVS_UnlockBuffer(HVSBuffer * b);
HVSGroup * HVS_CreateGroup(HVSSession * s, struct TagItem * tags);
HVSGroup * HVS_CreateGroupTags(HVSSession * s, Tag tag, ...);
VOID HVS_DeleteGroup(HVSGroup * g);
ULONG HVS_GroupMove(HVSGroup * g, LONG x, LONG y);
ULONG HVS_GroupOrder(HVSGroup * g, ULONG how, HVSGroup * relative);
ULONG HVS_GroupScale(HVSGroup * g, ULONG sx, ULONG sy, LONG cx, LONG cy);
ULONG HVS_GroupShow(HVSGroup * g, BOOL visible);
ULONG HVS_GroupAlpha(HVSGroup * g, ULONG alpha);
HVSPlane * HVS_CreatePlane(HVSGroup * g, HVSBuffer * b, struct TagItem * tags);
HVSPlane * HVS_CreatePlaneTags(HVSGroup * g, HVSBuffer * b, Tag tag, ...);
VOID HVS_DeletePlane(HVSPlane * p);
ULONG HVS_PlaneMove(HVSPlane * p, LONG x, LONG y);
ULONG HVS_PlaneScroll(HVSPlane * p, LONG src_x, LONG src_y);
ULONG HVS_PlaneSize(HVSPlane * p, ULONG width, ULONG height);
ULONG HVS_PlaneScale(HVSPlane * p, ULONG dest_width, ULONG dest_height);
ULONG HVS_PlaneBuffer(HVSPlane * p, HVSBuffer * b);
ULONG HVS_PlaneOrder(HVSPlane * p, ULONG how, HVSPlane * relative);
ULONG HVS_PlaneShow(HVSPlane * p, BOOL visible);
ULONG HVS_PlaneAlpha(HVSPlane * p, ULONG alpha);
ULONG HVS_Begin(HVSSession * s);
ULONG HVS_Commit(HVSSession * s, ULONG * generation);
VOID HVS_Cancel(HVSSession * s);
ULONG HVS_WaitGeneration(HVSSession * s, ULONG generation, ULONG event, ULONG timeout_us);
ULONG HVS_GetFrame(void);
ULONG HVS_WaitFrame(ULONG frame);
ULONG HVS_SetNotify(HVSSession * s, struct Task * task, ULONG signal_mask, ULONG events);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CLIB_HVS_PROTOS_H */
