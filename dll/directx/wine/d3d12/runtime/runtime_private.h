/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the shared Direct3D 12 validation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <d3d12.h>
#include <dxgi.h>

#include <assert.h>
#include <wine/debug.h>

#include "d3d12_runtime.h"

BOOL d3d12_tiled_format(DXGI_FORMAT format);
