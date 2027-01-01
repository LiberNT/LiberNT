/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installable client driver backend internals
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "wine/opengl_driver.h"
#include "wine/list.h"
#include "wine/debug.h"
#include "icd.h"
#include "liberntgl.h"

typedef BOOL (WINAPI *PFN_ICD_MAKE_CONTEXT_CURRENT)( HDC, HDC, HGLRC );
typedef HGLRC (WINAPI *PFN_ICD_CREATE_CONTEXT_ATTRIBS)( HDC, HGLRC, const int * );

struct icd_driver
{
    struct opengl_funcs funcs;
    struct list entry;
    WCHAR name[MAX_PATH];
    HMODULE module;
    LUID adapter_luid;

    BOOL (WINAPI *DrvCopyContext)( DHGLRC, DHGLRC, UINT );
    DHGLRC (WINAPI *DrvCreateContext)( HDC );
    DHGLRC (WINAPI *DrvCreateLayerContext)( HDC, int );
    BOOL (WINAPI *DrvDeleteContext)( DHGLRC );
    BOOL (WINAPI *DrvDescribeLayerPlane)( HDC, int, int, UINT, LPLAYERPLANEDESCRIPTOR );
    int (WINAPI *DrvDescribePixelFormat)( HDC, int, UINT, PIXELFORMATDESCRIPTOR * );
    int (WINAPI *DrvGetLayerPaletteEntries)( HDC, int, int, int, COLORREF * );
    PROC (WINAPI *DrvGetProcAddress)( LPCSTR );
    BOOL (WINAPI *DrvReleaseContext)( DHGLRC );
    BOOL (WINAPI *DrvRealizeLayerPalette)( HDC, int, BOOL );
    const GLCLTPROCTABLE *(WINAPI *DrvSetContext)( HDC, DHGLRC, PFN_SETPROCTABLE );
    int (WINAPI *DrvSetLayerPaletteEntries)( HDC, int, int, int, const COLORREF * );
    BOOL (WINAPI *DrvSetPixelFormat)( HDC, int );
    BOOL (WINAPI *DrvShareLists)( DHGLRC, DHGLRC );
    BOOL (WINAPI *DrvSwapBuffers)( HDC );
    BOOL (WINAPI *DrvSwapLayerBuffers)( HDC, UINT );
    BOOL (WINAPI *DrvPresentBuffers)( HDC, PWGL_PRESENTBUFFERS );
    BOOL (WINAPI *DrvPresentBuffers2)( HDC, PWGL_PRESENTBUFFERS2 );

    const GLCLTPROCTABLE *proc_table;
    PFN_ICD_MAKE_CONTEXT_CURRENT make_context_current;
    PFN_ICD_CREATE_CONTEXT_ATTRIBS create_context_attribs;
    volatile LONG prefer_gpu_surface;
};

struct icd_context
{
    struct icd_driver *driver;
    DHGLRC dhglrc;
    struct opengl_drawable drawable;
};

struct icd_dc
{
    struct list entry;
    HANDLE owner;
    BOOL window;
    struct icd_driver *driver;
    int format;
    UINT format_count;
    LUID adapter_luid;
    BOOL adapter_luid_valid;
    HANDLE redirect_surface;
    ULONGLONG redirect_update_id;
    POINT redirect_client_offset;
    BOOL redirect_presented;
};

struct icd_dc *icd_get_dc( HDC hdc );
struct icd_driver *icd_dc_driver( const struct icd_dc *dc );
BOOL icd_is_software( const struct opengl_funcs *funcs );
struct icd_driver *icd_get_driver( HDC hdc, LUID *adapter_luid, BOOL *adapter_luid_valid );
BOOL icd_query_wddm_icd( HDC hdc, WCHAR dll_name[MAX_PATH], ULONG *version, ULONG *flags, LUID *adapter_luid );
NTSTATUS icd_open_adapter_from_window_monitor( HDC hdc, D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *open );
void icd_close_adapter( D3DKMT_HANDLE adapter );

void APIENTRY icd_get_adapter_luid( HDC hdc, LUID *adapter_luid );
BOOL APIENTRY icd_present_buffers( HDC hdc, WGL_PRESENTBUFFERS_CB *data );
BOOL APIENTRY icd_check_fullscreen_support( HDC hdc, PWGL_CHECKFULLSCREENSUPPORT_CB data );
BOOL APIENTRY icd_present_to_redirection_surface( HDC hdc, PWGL_PRESENTTOREDIRECTIONSURFACE_CB data );
BOOL APIENTRY icd_submit_present_to_redirection_surface( HDC hdc, PWGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB data );
