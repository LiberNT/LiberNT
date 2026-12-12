/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Back the WDDM local segment with device-addressable memory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define V3D42_SEGMENT_BYTES (64u * 1024u * 1024u)
#define V3D42_SEGMENT_MIN_BYTES (4u * 1024u * 1024u)

typedef struct
{
    PVOID Cpu;
    PHYSICAL_ADDRESS Bus;
    ULONG Bytes;
} V3D42_SEGMENT;

NTSTATUS V3d42CreateSegment(V3D42_SEGMENT *Segment, PDEVICE_OBJECT Pdo, ULONG Bytes);
VOID V3d42DestroySegment(V3D42_SEGMENT *Segment);
NTSTATUS V3d42QuerySegment(const V3D42_SEGMENT *Segment, CONST DXGKARG_QUERYADAPTERINFO *Query);
NTSTATUS V3d42BuildPaging(const V3D42_SEGMENT *Segment, DXGKARG_BUILDPAGINGBUFFER *Args);
