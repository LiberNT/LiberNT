/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native composition channel entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

LONG NTAPI NtDCompositionCreateConnection(BOOL ConnectionFlag, HANDLE Event, HANDLE *Connection);
LONG NTAPI NtDCompositionDestroyConnection(HANDLE Connection);
LONG NTAPI NtDCompositionCreateChannel(UINT *Channel, UINT *SectionSize, PVOID *SectionBase);
LONG NTAPI NtDCompositionDestroyChannel(UINT Channel);
LONG NTAPI NtDCompositionProcessChannelBatchBuffer(UINT Channel, UINT ByteCount, UINT *CommandCount, BOOLEAN *State);
LONG NTAPI NtDCompositionCommitChannel(UINT Channel, UINT *CommitId, BOOLEAN *State, ULONG Flags, HANDLE Synchronization, const VOID *Commands, const UINT *Resources, UINT ResourceCount);
struct _OBJECT_ATTRIBUTES;
LONG NTAPI NtCreateCompositionSurfaceHandle(struct _OBJECT_ATTRIBUTES *ObjectAttributes, ACCESS_MASK DesiredAccess, HANDLE *Handle);

/* The compositor clock services take the dcomptypes.h frame and target structures as they are */
#define NTDCOMP_FRAME_ID_CREATED 0
#define NTDCOMP_FRAME_ID_CONFIRMED 1
#define NTDCOMP_FRAME_ID_COMPLETED 2
#define NTDCOMP_MAX_CLOCK_WAIT_OBJECTS 32

typedef struct _NTDCOMP_FRAME_STATS
{
    UINT64 StartTime;
    UINT64 TargetTime;
    UINT64 FramePeriod;
} NTDCOMP_FRAME_STATS;

typedef struct _NTDCOMP_STATS
{
    UINT PresentCount;
    UINT RefreshCount;
    UINT VirtualRefreshCount;
    UINT64 Time;
} NTDCOMP_STATS;

typedef struct _NTDCOMP_TARGET_ID
{
    LUID DisplayAdapterLuid;
    LUID RenderAdapterLuid;
    UINT VidPnSourceId;
    UINT VidPnTargetId;
    UINT UniqueId;
} NTDCOMP_TARGET_ID;

typedef struct _NTDCOMP_TARGET_STATS
{
    UINT OutstandingPresents;
    UINT64 PresentTime;
    UINT64 VblankDuration;
    NTDCOMP_STATS PresentedStats;
    NTDCOMP_STATS CompletedStats;
} NTDCOMP_TARGET_STATS;

LONG NTAPI NtDCompositionGetFrameId(ULONG Type, UINT64 *FrameId);
LONG NTAPI NtDCompositionGetStatistics(ULONG_PTR FrameId, NTDCOMP_FRAME_STATS *FrameStats, UINT TargetCount, NTDCOMP_TARGET_ID *Targets, UINT *ActualTargetCount);
LONG NTAPI NtDCompositionGetTargetStatistics(ULONG_PTR FrameId, const NTDCOMP_TARGET_ID *Target, NTDCOMP_TARGET_STATS *TargetStats);
LONG NTAPI NtDCompositionBoostCompositorClock(BOOL Enable);
LONG NTAPI NtDCompositionEnableMMCSS(BOOL Enable);
LONG NTAPI NtDCompositionWaitForCompositorClock(UINT Count, const HANDLE *Handles, DWORD TimeoutMs);

/* Producer protocol values observed on Windows 11 build 26100. The external
 * buffer address occupies 64 bits in the command stream. */
typedef enum _DCOMP_COMMAND
{
    DCompCommandExternalBuffer = 0,
    DCompCommandCreateResource = 2,
    DCompCommandReleaseResource = 4,
    DCompCommandSetIntegerProperty = 11,
    DCompCommandSetFloatProperty = 12,
    DCompCommandAddVisualChild = 20,
    DCompCommandRemoveVisualChild = 23,
    DCompCommandSetReferenceProperty = 0x1001,
    DCompCommandSetTargetWindow = 0x1002,
    DCompCommandSetSurfaceToken = 0x1003,
    DCompCommandSetFloatArray = 0x1004,
    DCompCommandSetAnimation = 0x1005,
    DCompCommandSetSharedHandle = 0x1006,
    DCompCommandSetInputSink = 0x1007
} DCOMP_COMMAND;

#define DCOMP_RESOURCE_VISUAL         181u
#define DCOMP_RESOURCE_HWND_TARGET    0x1001u
#define DCOMP_RESOURCE_SURFACE        0x1002u
#define DCOMP_RESOURCE_RECTANGLE_CLIP 0x1003u
#define DCOMP_RESOURCE_TRANSFORM_2D   0x1004u
#define DCOMP_RESOURCE_TRANSFORM_3D   0x1005u
#define DCOMP_RESOURCE_EFFECT_GROUP   0x1006u
#define DCOMP_RESOURCE_ANIMATION      0x1007u
#define DCOMP_RESOURCE_SHARED_TARGET  0x1008u

#define DCOMP_REF_VISUAL_CONTENT      1u
#define DCOMP_REF_VISUAL_CLIP         2u
#define DCOMP_REF_VISUAL_TRANSFORM    3u
#define DCOMP_REF_VISUAL_EFFECT       4u
#define DCOMP_REF_TARGET_ROOT         10u
#define DCOMP_REF_EFFECT_TRANSFORM3D  20u

#define DCOMP_FARR_CLIP_RECT          1u
#define DCOMP_FARR_CLIP_RADII         2u
#define DCOMP_FARR_TRANSFORM_2D       3u
#define DCOMP_FARR_TRANSFORM_3D       4u
#define DCOMP_FARR_EFFECT_PARAMS      5u
#define DCOMP_FARR_VISUAL_CLIP_RECT   6u
#define DCOMP_FARR_VISUAL_TRANSFORM   7u
#define DCOMP_FARR_TRANSFORM_2D_PARAMS 8u
#define DCOMP_FARR_TRANSFORM_GROUP    9u

#define DCOMP_TR2D_KIND_NONE          0u
#define DCOMP_TR2D_KIND_TRANSLATE     1u
#define DCOMP_TR2D_KIND_SCALE         2u
#define DCOMP_TR2D_KIND_ROTATE        3u
#define DCOMP_TR2D_KIND_SKEW          4u

#define DCOMP_EFFECT_MODE_NONE        0u
#define DCOMP_EFFECT_MODE_BLUR        1u
#define DCOMP_EFFECT_MODE_BACKDROP    2u

#define DCOMP_ANIM_MAX_SEGMENTS       16u
#define DCOMP_ANIM_SEG_CUBIC          0u
#define DCOMP_ANIM_SEG_SINUSOIDAL     1u
#define DCOMP_ANIM_SEG_REPEAT         2u

#define DCOMP_ANIM_PROP_OFFSET_X      1u
#define DCOMP_ANIM_PROP_OFFSET_Y      2u
#define DCOMP_ANIM_PROP_OFFSET_Z      3u
#define DCOMP_ANIM_PROP_OPACITY       26u
#define DCOMP_ANIM_PROP_CLIP_LEFT     100u
#define DCOMP_ANIM_PROP_CLIP_TOP      101u
#define DCOMP_ANIM_PROP_CLIP_RIGHT    102u
#define DCOMP_ANIM_PROP_CLIP_BOTTOM   103u
#define DCOMP_ANIM_PROP_CLIP_RADIUS_BASE 104u
#define DCOMP_ANIM_PROP_MATRIX_BASE   120u
#define DCOMP_ANIM_PROP_TR2D_PARAM_BASE 140u
#define DCOMP_ANIM_PROP_MAT2D_BASE    144u
#define DCOMP_ANIM_PROP_EFFECT_OPACITY 160u

typedef struct _DCOMP_ANIM_SEGMENT
{
    UINT Type;
    float BeginOffset;
    float Param0;
    float Param1;
    float Param2;
    float Param3;
} DCOMP_ANIM_SEGMENT;

/* Compositor commands have a byte length, an opcode and a resource identifier.
 * These values belong to the consumer protocol, not the producer commands. */
typedef enum _DCOMP_MIL_COMMAND
{
    DCompMilCreateResource = 37,
    DCompMilReleaseResource = 38,
    DCompMilChannelDescription = 42,
    DCompMilResourceNotificationId = 297,
    DCompMilVisualForceLowColor = 377,
    DCompMilVisualInsertChild = 378,
    DCompMilVisualProtection = 379,
    DCompMilVisualRemoveAllChildren = 380,
    DCompMilVisualResampleMode = 382,
    DCompMilVisualContextOverrides = 388,
    DCompMilVisualHeatMap = 392,
    DCompMilVisualOffset = 394,
    DCompMilVisualOpacity = 395,
    DCompMilVisualOptions = 396,
    DCompMilVisualRedrawRegion = 398,
    DCompMilVisualRelativeOffset = 399,
    DCompMilVisualRelativeSize = 400,
    DCompMilVisualRenderOptions = 401,
    DCompMilVisualSize = 403,
    DCompMilVisualVisible = 407,
    DCompMilSetReference = 0x1001,
    DCompMilSetTargetWindow = 0x1002,
    DCompMilSetSurfaceToken = 0x1003,
    DCompMilSetFloatArray = 0x1004,
    DCompMilSetAnimation = 0x1005,
    DCompMilSetSharedToken = 0x1006,
    DCompMilSetInputSink = 0x1007
} DCOMP_MIL_COMMAND;

typedef struct _DCOMP_EXTERNAL_BUFFER
{
    UINT Command;
    UINT Reserved;
    ULONGLONG Address;
    UINT ByteCount;
    UINT Padding;
} DCOMP_EXTERNAL_BUFFER;

#ifdef __cplusplus
}
#endif
