/*
 * PROJECT:     LiberNT Media Foundation H.264 encoder
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Private declarations of the H.264 encoder transform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>

#include "h264enc.h"

extern LONG H264ObjectCount;

HRESULT
H264TransformCreate(
    _In_ REFIID Iid,
    _Outptr_ void **Object);
