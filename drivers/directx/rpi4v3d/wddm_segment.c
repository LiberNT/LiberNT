/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Allocate and describe the Pi 4 render adapter's first VidMm segment
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <ntddk.h>
#include <dispmprt.h>
#include "wddm_segment.h"
#include "segment_fill.h"

VOID
V3d42DestroySegment(V3D42_SEGMENT *S)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    NT_ASSERT(!S->Cpu || S->Bytes);
    if (S->Cpu) MmFreeContiguousMemorySpecifyCache(S->Cpu, S->Bytes, MmNonCached);
    RtlZeroMemory(S, sizeof(*S));
}

NTSTATUS
V3d42CreateSegment(V3D42_SEGMENT *S, PDEVICE_OBJECT Pdo, ULONG Bytes)
{
    PHYSICAL_ADDRESS Low = {0}, High, Boundary = {0};
    ULONG Offset;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    UNREFERENCED_PARAMETER(Pdo);
    if (S->Cpu) return STATUS_INVALID_DEVICE_STATE;
    if (!Bytes || (Bytes & (PAGE_SIZE - 1))) return STATUS_INVALID_PARAMETER;
    High.QuadPart = (1LL << 32) - 1;
    S->Cpu = MmAllocateContiguousMemorySpecifyCache(Bytes, Low, High, Boundary, MmNonCached);
    if (!S->Cpu) return STATUS_INSUFFICIENT_RESOURCES;
    S->Bytes = Bytes;
    S->Bus = MmGetPhysicalAddress(S->Cpu);
    NT_ASSERT(!((ULONG_PTR)S->Cpu & (PAGE_SIZE - 1)) && !(S->Bus.QuadPart & (PAGE_SIZE - 1)));
    NT_ASSERT((ULONGLONG)S->Bus.QuadPart <= (1ULL << 32) - Bytes);
    for (Offset = PAGE_SIZE; Offset < Bytes; Offset += PAGE_SIZE)
        NT_ASSERT(MmGetPhysicalAddress((PUCHAR)S->Cpu + Offset).QuadPart == S->Bus.QuadPart + Offset);
    RtlZeroMemory(S->Cpu, Bytes);
    KeMemoryBarrier();
    return STATUS_SUCCESS;
}

NTSTATUS
V3d42QuerySegment(const V3D42_SEGMENT *S, CONST DXGKARG_QUERYADAPTERINFO *Query)
{
    PDXGK_QUERYSEGMENTOUT4 Out = Query->pOutputData;
    PDXGK_SEGMENTDESCRIPTOR4 Desc;
    if (!S->Cpu) return STATUS_DEVICE_NOT_READY;
    if (!Out || Query->OutputDataSize < sizeof(*Out)) return STATUS_BUFFER_TOO_SMALL;
    if (!Out->NbSegment)
    {
        Out->NbSegment = 1;
        return STATUS_SUCCESS;
    }
    if (!Out->pSegmentDescriptor || Out->SegmentDescriptorStride < sizeof(*Desc))
        return STATUS_BUFFER_TOO_SMALL;
    Desc = (PDXGK_SEGMENTDESCRIPTOR4)Out->pSegmentDescriptor;
    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->Flags.CpuVisible = 1;
    Desc->Flags.LocalBudgetGroup = 1;
    Desc->BaseAddress.QuadPart = 0;
    Desc->CpuTranslatedAddress = S->Bus;
    Desc->Size = Desc->CommitLimit = S->Bytes;
    Out->NbSegment = 1;
    Out->PagingBufferSegmentId = 1;
    Out->PagingBufferSize = PAGE_SIZE;
    Out->PagingBufferPrivateDataSize = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
V3d42BuildPaging(const V3D42_SEGMENT *S, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    if (!S->Cpu) return STATUS_DEVICE_NOT_READY;
    if (Args->Operation != DXGK_OPERATION_FILL) return STATUS_NOT_SUPPORTED;
    if (Args->Fill.Destination.SegmentId != 1 ||
        !V3d42FillRange(S->Cpu, S->Bytes, Args->Fill.Destination.SegmentAddress.QuadPart,
                        Args->Fill.FillSize, Args->Fill.FillPattern))
        return STATUS_INVALID_PARAMETER;
    KeMemoryBarrier();
    return STATUS_SUCCESS;
}
