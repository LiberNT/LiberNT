/*
 * PROJECT:     LiberNT HD Audio bus driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identify Loongson HDA and HDMI controllers and access their stream control registers
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#pragma once

static inline bool HDAIsLs7a(PFDO_CONTEXT Controller)
{
    return Controller->venId == 0x0014 && (Controller->devId == 0x7a07 || Controller->devId == 0x7a37);
}

static inline UINT8 HDAReadStreamControl(PHDAC_STREAM Stream)
{
    if (HDAIsLs7a(Stream->FdoContext))
        return (UINT8)stream_read32(Stream, SD_CTL);
    return stream_read8(Stream, SD_CTL);
}

static inline void HDAUpdateStreamControl(PHDAC_STREAM Stream, UINT8 Offset, UINT8 Clear, UINT8 Set)
{
    if (HDAIsLs7a(Stream->FdoContext)) {
        UINT32 Shift = Offset * 8;
        UINT32 Control = stream_read32(Stream, SD_CTL) & 0x00ffffff;
        stream_write32(Stream, SD_CTL, (Control & ~((UINT32)Clear << Shift)) | ((UINT32)Set << Shift));
    } else if (Offset == HDA_REG_SD_CTL_3B) {
        stream_update8(Stream, SD_CTL_3B, Clear, Set);
    } else {
        stream_update8(Stream, SD_CTL, Clear, Set);
    }
}
