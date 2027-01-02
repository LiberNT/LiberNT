/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The built-in software driver behind the generic pixel formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "icd.h"

#define GENERIC_FORMAT_COUNT 36

BOOL WINAPI generic_copy_context( DHGLRC source, DHGLRC target, UINT mask );
DHGLRC WINAPI generic_create_context( HDC hdc );
DHGLRC WINAPI generic_create_layer_context( HDC hdc, int plane );
BOOL WINAPI generic_delete_context( DHGLRC handle );
BOOL WINAPI generic_describe_layer_plane( HDC hdc, int format, int plane, UINT size, LPLAYERPLANEDESCRIPTOR descr );
int WINAPI generic_describe_pixel_format( HDC hdc, int format, UINT size, PIXELFORMATDESCRIPTOR *descr );
int WINAPI generic_get_layer_palette_entries( HDC hdc, int plane, int start, int count, COLORREF *colors );
PROC WINAPI generic_get_proc_address( LPCSTR name );
BOOL WINAPI generic_release_context( DHGLRC handle );
BOOL WINAPI generic_realize_layer_palette( HDC hdc, int plane, BOOL realize );
const GLCLTPROCTABLE *WINAPI generic_set_context( HDC hdc, DHGLRC handle, PFN_SETPROCTABLE set_table );
int WINAPI generic_set_layer_palette_entries( HDC hdc, int plane, int start, int count, const COLORREF *colors );
BOOL WINAPI generic_set_pixel_format( HDC hdc, int format );
BOOL WINAPI generic_share_lists( DHGLRC source, DHGLRC target );
BOOL WINAPI generic_swap_buffers( HDC hdc );
BOOL WINAPI generic_swap_layer_buffers( HDC hdc, UINT planes );
