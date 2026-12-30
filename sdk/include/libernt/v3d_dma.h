/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     V3D DMA packet shared by the Pi 4 and Pi 5 miniports and vc4kmt
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define RPI5VC4_DMA_PACKET_MAGIC    0x52355644u
#define RPI5VC4_DMA_OP_NOP          0
#define RPI5VC4_DMA_OP_PRESENT      1
#define RPI5VC4_DMA_OP_V3D_JOB      2
#define RPI5VC4_DMA_OP_TFU_JOB      3
#define RPI5VC4_DMA_OP_CSD_JOB      4
#define RPI5VC4_DMA_V3D_FLUSH_CACHE 0x00000001u
#define RPI5VC4_DMA_V3D_BCL_INDEPENDENT 0x00000002u

typedef struct _RPI5VC4_DMA_PACKET
{
    ULONG Magic, Op, Length, Reserved;
    union
    {
        struct
        {
            ULONG BclStart, BclEnd, RclStart, RclEnd;
            ULONG BclAllocIndexPlusOne, RclAllocIndexPlusOne;
            ULONG Qma, Qms, Qts, Flags;
        } V3dJob;
        struct { RECT DstRect; ULONG Color, Flags; } Present;
        struct { UINT Regs[12]; } TfuJob;
        struct { ULONG Cfg[8]; } CsdJob;
    };
} RPI5VC4_DMA_PACKET, *PRPI5VC4_DMA_PACKET;

C_ASSERT(sizeof(RPI5VC4_DMA_PACKET) == 64);
C_ASSERT(FIELD_OFFSET(RPI5VC4_DMA_PACKET, V3dJob.BclStart) == 16);
C_ASSERT(FIELD_OFFSET(RPI5VC4_DMA_PACKET, V3dJob.Qma) == 40);