/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The installable client driver backend seen by the Wine OpenGL layer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct opengl_funcs;
struct wgl_context;
struct wgl_pixel_format;

const struct opengl_funcs *liberntgl_get_dc_funcs( HDC hdc );
NTSTATUS liberntgl_get_pixel_formats( HDC hdc, struct wgl_pixel_format *formats, UINT max_formats,
                                      UINT *num_formats, UINT *num_onscreen_formats );
struct wgl_context *liberntgl_lookup_context( HGLRC handle );
HGLRC liberntgl_context_handle( const struct wgl_context *context );
BOOL liberntgl_is_memdc( HDC hdc );
void liberntgl_process_detach( void );
