/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The controller methods the vendored HD Audio codec code calls, answered by the LiberNT bus glue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hdafbsd.h>

struct mtx *HDAC_GET_MTX(device_t dev, device_t child);
uint32_t HDAC_CODEC_COMMAND(device_t dev, device_t child, uint32_t verb);
int HDAC_STREAM_ALLOC(device_t dev, device_t child, int dir, int format, int stripe, uint32_t **dmapos);
void HDAC_STREAM_FREE(device_t dev, device_t child, int dir, int stream);
int HDAC_STREAM_START(device_t dev, device_t child, int dir, int stream, uint64_t buf, int blksz, int blkcnt);
void HDAC_STREAM_STOP(device_t dev, device_t child, int dir, int stream);
void HDAC_STREAM_RESET(device_t dev, device_t child, int dir, int stream);
uint32_t HDAC_STREAM_GETPTR(device_t dev, device_t child, int dir, int stream);
int HDAC_UNSOL_ALLOC(device_t dev, device_t child, int wanted);
void HDAC_UNSOL_FREE(device_t dev, device_t child, int tag);
