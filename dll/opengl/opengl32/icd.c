/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Wine OpenGL driver table over the adapter's installable client driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>

#include "unix_private.h"
#include "winuser.h"
#include "winreg.h"
#include <w32kshared.h>

#include "icdp.h"
#include "generic.h"

WINE_DEFAULT_DEBUG_CHANNEL(opengl);

static CRITICAL_SECTION icd_lock;
static CRITICAL_SECTION_DEBUG icd_lock_debug =
{
    0, 0, &icd_lock,
    { &icd_lock_debug.ProcessLocksList, &icd_lock_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": icd_lock") }
};
static CRITICAL_SECTION icd_lock = { &icd_lock_debug, -1, 0, 0, 0, 0 };
static struct list icd_drivers = LIST_INIT( icd_drivers );
static struct list icd_dcs = LIST_INIT( icd_dcs );
static volatile DWORD icd_loading_thread;

static INIT_ONCE icd_tls_once = INIT_ONCE_STATIC_INIT;
static DWORD icd_init_tls = TLS_OUT_OF_INDEXES;
static DWORD icd_binding_tls = TLS_OUT_OF_INDEXES;

static CRITICAL_SECTION icd_software_env_lock;
static CRITICAL_SECTION_DEBUG icd_software_env_lock_debug =
{
    0, 0, &icd_software_env_lock,
    { &icd_software_env_lock_debug.ProcessLocksList, &icd_software_env_lock_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": icd_software_env_lock") }
};
static CRITICAL_SECTION icd_software_env_lock = { &icd_software_env_lock_debug, -1, 0, 0, 0, 0 };
static WCHAR icd_software_env_saved[16];
static BOOL icd_software_env_was_set;

static const WCHAR icd_software_window_prop[] = L"LiberNT.OpenGL.SoftwareIcd";
static const WCHAR icd_drivers_key[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\OpenGLDrivers";

static const size_t icd_gl_offsets[] =
{
#define USE_ICD_GL_FUNC(name) offsetof(struct opengl_funcs, p_gl##name),
    ALL_ICD_GL_FUNCS
#undef USE_ICD_GL_FUNC
};

C_ASSERT(ARRAY_SIZE(icd_gl_offsets) == OPENGL_VERSION_110_ENTRIES);

static const struct opengl_funcs icd_funcs_template;

static struct icd_driver icd_generic_driver =
{
    .name = L"(generic)",
    .DrvCopyContext = generic_copy_context,
    .DrvCreateContext = generic_create_context,
    .DrvCreateLayerContext = generic_create_layer_context,
    .DrvDeleteContext = generic_delete_context,
    .DrvDescribeLayerPlane = generic_describe_layer_plane,
    .DrvDescribePixelFormat = generic_describe_pixel_format,
    .DrvGetLayerPaletteEntries = generic_get_layer_palette_entries,
    .DrvGetProcAddress = generic_get_proc_address,
    .DrvReleaseContext = generic_release_context,
    .DrvRealizeLayerPalette = generic_realize_layer_palette,
    .DrvSetContext = generic_set_context,
    .DrvSetLayerPaletteEntries = generic_set_layer_palette_entries,
    .DrvSetPixelFormat = generic_set_pixel_format,
    .DrvShareLists = generic_share_lists,
    .DrvSwapBuffers = generic_swap_buffers,
    .DrvSwapLayerBuffers = generic_swap_layer_buffers,
};

static BOOL CALLBACK icd_init_tls_once( INIT_ONCE *once, void *param, void **context )
{
    icd_generic_driver.funcs = icd_funcs_template;
    icd_init_tls = TlsAlloc();
    icd_binding_tls = TlsAlloc();
    return TRUE;
}

static void icd_init_tls_indexes( void )
{
    InitOnceExecuteOnce( &icd_tls_once, icd_init_tls_once, NULL, NULL );
}

static BOOL icd_begin_init( void **previous )
{
    icd_init_tls_indexes();
    if (icd_init_tls == TLS_OUT_OF_INDEXES) return FALSE;
    *previous = TlsGetValue( icd_init_tls );
    return TlsSetValue( icd_init_tls, (void *)1 );
}

static void icd_end_init( void *previous )
{
    TlsSetValue( icd_init_tls, previous );
}

static BOOL icd_is_initializing( void )
{
    DWORD error = GetLastError();
    BOOL ret;

    icd_init_tls_indexes();
    ret = icd_init_tls != TLS_OUT_OF_INDEXES && TlsGetValue( icd_init_tls ) != NULL;
    SetLastError( error );
    return ret;
}

static struct icd_driver *icd_driver_from_funcs( const struct opengl_funcs *funcs )
{
    if (!funcs || funcs == &null_opengl_funcs) return NULL;
    return CONTAINING_RECORD( funcs, struct icd_driver, funcs );
}

static struct icd_driver *icd_current_driver( void )
{
    return icd_driver_from_funcs( NtCurrentTeb()->glTable );
}

static struct icd_context *icd_context_from_handle( HGLRC hglrc )
{
    struct wgl_context *context = liberntgl_lookup_context( hglrc );
    return context ? context->driver_private : NULL;
}

static BOOL icd_is_software_window( HDC hdc )
{
    HWND hwnd = WindowFromDC( hdc );
    return hwnd && GetPropW( hwnd, icd_software_window_prop );
}

/* FIXME: the software ICD keeps one rasterizer per process; one it already created for a display DC is reused */
static void icd_begin_software( void )
{
    DWORD size;

    EnterCriticalSection( &icd_software_env_lock );
    size = GetEnvironmentVariableW( L"LIBGL_ALWAYS_SOFTWARE", icd_software_env_saved, ARRAY_SIZE(icd_software_env_saved) );
    icd_software_env_was_set = size > 0 && size < ARRAY_SIZE(icd_software_env_saved);
    SetEnvironmentVariableW( L"LIBGL_ALWAYS_SOFTWARE", L"1" );
}

static void icd_end_software( void )
{
    SetEnvironmentVariableW( L"LIBGL_ALWAYS_SOFTWARE", icd_software_env_was_set ? icd_software_env_saved : NULL );
    LeaveCriticalSection( &icd_software_env_lock );
}

static BOOL icd_is_process_owned_dc( HDC hdc )
{
    W32K_GDI_HANDLE_ENTRY *table = (W32K_GDI_HANDLE_ENTRY *)NtCurrentTeb()->Peb->GdiSharedHandleTable;
    W32K_GDI_HANDLE_ENTRY *entry;
    ULONG index = W32K_GDI_HANDLE_INDEX( hdc );

    /* FIXME: win32k does not publish the shared handle table yet, so a screen DC is taken as owned */
    if (!table) return TRUE;
    if (index >= W32K_GDI_MAX_HANDLE_COUNT) return FALSE;

    entry = &table[index];
    if (!entry->Type || (entry->Flags & W32K_GDI_SHARED_DELETED) || (HIWORD( hdc ) && HIWORD( hdc ) != entry->Unique)) return FALSE;
    return W32K_GDI_OWNER_PROCESS( entry->Owner ) == LOWORD( GetCurrentProcessId() );
}

static BOOL icd_dc_identity( HDC hdc, HANDLE *owner, BOOL *window )
{
    DWORD type = GetObjectType( hdc );
    HWND hwnd;

    if (type == OBJ_MEMDC)
    {
        /* TODO: GDI generic rendering into memory DCs; they take the adapter's or the registered software ICD */
        *owner = hdc;
        *window = FALSE;
        return TRUE;
    }
    if (type != OBJ_DC) return FALSE;

    if ((hwnd = WindowFromDC( hdc )))
    {
        *owner = hwnd;
        *window = TRUE;
        return TRUE;
    }
    if (!icd_is_process_owned_dc( hdc )) return FALSE;
    *owner = hdc;
    *window = FALSE;
    return TRUE;
}

static struct icd_dc *icd_find_dc_locked( HANDLE owner, BOOL window )
{
    struct icd_dc *dc;

    LIST_FOR_EACH_ENTRY( dc, &icd_dcs, struct icd_dc, entry )
        if (dc->owner == owner && dc->window == window) return dc;
    return NULL;
}

static struct icd_dc *icd_find_dc( HDC hdc )
{
    struct icd_dc *dc;
    HANDLE owner;
    BOOL window;

    if (!icd_dc_identity( hdc, &owner, &window )) return NULL;
    EnterCriticalSection( &icd_lock );
    dc = icd_find_dc_locked( owner, window );
    LeaveCriticalSection( &icd_lock );
    return dc;
}

static void icd_describe_dc( HDC hdc, struct icd_dc *dc )
{
    BOOL software = icd_is_software_window( hdc );

    if (software) icd_begin_software();
    dc->driver = icd_get_driver( hdc, &dc->adapter_luid, &dc->adapter_luid_valid );
    if (dc->driver) dc->format_count = dc->driver->DrvDescribePixelFormat( hdc, 0, 0, NULL );
    if (software) icd_end_software();

    if (!dc->driver || !dc->format_count)
        ERR( "HDC %p: ICD %s offers %u format(s), adapter LUID %08lx-%08lx (%s)\n", hdc,
             dc->driver ? debugstr_w( dc->driver->name ) : "(none)", dc->format_count,
             dc->adapter_luid.HighPart, dc->adapter_luid.LowPart, dc->adapter_luid_valid ? "valid" : "unknown" );
}

struct icd_dc *icd_get_dc( HDC hdc )
{
    struct icd_dc *dc, *existing;
    HANDLE owner;
    BOOL window;
    void *previous;

    if (!icd_dc_identity( hdc, &owner, &window )) return NULL;

    EnterCriticalSection( &icd_lock );
    dc = icd_find_dc_locked( owner, window );
    LeaveCriticalSection( &icd_lock );
    if (dc) return dc;

    if (!(dc = calloc( 1, sizeof(*dc) ))) return NULL;
    dc->owner = owner;
    dc->window = window;

    if (!icd_begin_init( &previous ))
    {
        free( dc );
        return NULL;
    }
    icd_describe_dc( hdc, dc );
    icd_end_init( previous );

    /* FIXME: entries outlive their window or memory DC, so a reused handle sees the old pixel format */
    EnterCriticalSection( &icd_lock );
    if ((existing = icd_find_dc_locked( owner, window )))
    {
        free( dc );
        dc = existing;
    }
    else list_add_head( &icd_dcs, &dc->entry );
    LeaveCriticalSection( &icd_lock );
    return dc;
}

static BOOL icd_query_registered_icd( const WCHAR *name, WCHAR dll_name[MAX_PATH], ULONG *version,
                                      ULONG *driver_version, ULONG *flags )
{
    HKEY drivers, key;
    DWORD type, size, value;
    BOOL ret = FALSE;

    if (RegOpenKeyExW( HKEY_LOCAL_MACHINE, icd_drivers_key, 0, KEY_READ, &drivers )) return FALSE;
    if (!RegOpenKeyExW( drivers, name, 0, KEY_READ, &key ))
    {
        size = MAX_PATH * sizeof(WCHAR);
        if (!RegQueryValueExW( key, L"Dll", NULL, &type, (BYTE *)dll_name, &size ) && type == REG_SZ)
        {
            dll_name[MAX_PATH - 1] = 0;
            *version = *driver_version = *flags = 0;
            size = sizeof(value);
            if (!RegQueryValueExW( key, L"Version", NULL, &type, (BYTE *)&value, &size ) && type == REG_DWORD) *version = value;
            size = sizeof(value);
            if (!RegQueryValueExW( key, L"DriverVersion", NULL, &type, (BYTE *)&value, &size ) && type == REG_DWORD) *driver_version = value;
            size = sizeof(value);
            if (!RegQueryValueExW( key, L"Flags", NULL, &type, (BYTE *)&value, &size ) && type == REG_DWORD) *flags = value;
            ret = TRUE;
        }
        RegCloseKey( key );
    }
    RegCloseKey( drivers );
    return ret;
}

static void APIENTRY icd_set_current_value( void *value )
{
    NtCurrentTeb()->glContext = value;
}

static void *APIENTRY icd_get_current_value( void )
{
    return NtCurrentTeb()->glContext;
}

static DHGLRC APIENTRY icd_get_dhglrc( HGLRC hglrc )
{
    struct icd_context *ctx = icd_context_from_handle( hglrc );

    if (!ctx)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return 0;
    }
    return ctx->dhglrc;
}

static PROC icd_callbacks[] =
{
    (PROC)icd_set_current_value,
    (PROC)icd_get_current_value,
    (PROC)icd_get_dhglrc,
    NULL,
    (PROC)icd_present_buffers,
    (PROC)icd_get_adapter_luid,
    (PROC)icd_check_fullscreen_support,
    (PROC)icd_present_to_redirection_surface,
    (PROC)icd_submit_present_to_redirection_surface,
};

/* The generic formats follow those of the ICD */
static BOOL icd_is_generic_format( const struct icd_dc *dc, int format )
{
    return !dc->driver || (UINT)format > dc->format_count;
}

static struct icd_driver *icd_format_driver( const struct icd_dc *dc, int format, int *driver_format )
{
    BOOL generic = icd_is_generic_format( dc, format );

    *driver_format = generic && dc->driver ? format - dc->format_count : format;
    return generic ? &icd_generic_driver : dc->driver;
}

struct icd_driver *icd_dc_driver( const struct icd_dc *dc )
{
    int format;
    return icd_format_driver( dc, dc->format, &format );
}

BOOL icd_is_software( const struct opengl_funcs *funcs )
{
    return icd_driver_from_funcs( funcs ) == &icd_generic_driver;
}

static BOOL icd_bind_exports( struct icd_driver *driver )
{
#define ICD_EXPORT(func) \
    if (!(driver->func = (void *)GetProcAddress( driver->module, #func ))) \
    { \
        ERR( "%s lacks %s\n", debugstr_w( driver->name ), #func ); \
        return FALSE; \
    }
    ICD_EXPORT(DrvCopyContext)
    ICD_EXPORT(DrvCreateContext)
    ICD_EXPORT(DrvCreateLayerContext)
    ICD_EXPORT(DrvDeleteContext)
    ICD_EXPORT(DrvDescribeLayerPlane)
    ICD_EXPORT(DrvDescribePixelFormat)
    ICD_EXPORT(DrvGetLayerPaletteEntries)
    ICD_EXPORT(DrvGetProcAddress)
    ICD_EXPORT(DrvReleaseContext)
    ICD_EXPORT(DrvRealizeLayerPalette)
    ICD_EXPORT(DrvSetContext)
    ICD_EXPORT(DrvSetLayerPaletteEntries)
    ICD_EXPORT(DrvSetPixelFormat)
    ICD_EXPORT(DrvShareLists)
    ICD_EXPORT(DrvSwapBuffers)
    ICD_EXPORT(DrvSwapLayerBuffers)
#undef ICD_EXPORT
    driver->DrvPresentBuffers = (void *)GetProcAddress( driver->module, "DrvPresentBuffers" );
    driver->DrvPresentBuffers2 = (void *)GetProcAddress( driver->module, "DrvPresentBuffers2" );
    return TRUE;
}

static struct icd_driver *icd_load_locked( const WCHAR *dll_name, ULONG driver_version, const LUID *adapter_luid )
{
    BOOL (WINAPI *validate_version)( DWORD );
    void (WINAPI *set_callback_procs)( int, PROC * );
    struct icd_driver *driver;

    LIST_FOR_EACH_ENTRY( driver, &icd_drivers, struct icd_driver, entry )
        if (!wcsicmp( driver->name, dll_name )) return driver;

    if (!(driver = calloc( 1, sizeof(*driver) ))) return NULL;
    lstrcpynW( driver->name, dll_name, ARRAY_SIZE(driver->name) );
    if (adapter_luid) driver->adapter_luid = *adapter_luid;
    driver->funcs = icd_funcs_template;

    if (!(driver->module = LoadLibraryW( dll_name )))
    {
        ERR( "Could not load the ICD %s, error %lu\n", debugstr_w( dll_name ), GetLastError() );
        free( driver );
        return NULL;
    }

    validate_version = (void *)GetProcAddress( driver->module, "DrvValidateVersion" );
    if (validate_version && !validate_version( driver_version ))
    {
        ERR( "%s rejected driver version %lu\n", debugstr_w( dll_name ), driver_version );
        FreeLibrary( driver->module );
        free( driver );
        return NULL;
    }

    set_callback_procs = (void *)GetProcAddress( driver->module, "DrvSetCallbackProcs" );
    if (set_callback_procs) set_callback_procs( ARRAY_SIZE(icd_callbacks), icd_callbacks );

    if (!icd_bind_exports( driver ))
    {
        FreeLibrary( driver->module );
        free( driver );
        return NULL;
    }

    list_add_head( &icd_drivers, &driver->entry );
    TRACE( "Loaded ICD %s\n", debugstr_w( dll_name ) );
    return driver;
}

static struct icd_driver *icd_load( const WCHAR *dll_name, ULONG driver_version, const LUID *adapter_luid )
{
    struct icd_driver *driver;
    DWORD thread = GetCurrentThreadId();

    EnterCriticalSection( &icd_lock );
    if (icd_loading_thread == thread)
    {
        LeaveCriticalSection( &icd_lock );
        return NULL;
    }
    icd_loading_thread = thread;
    driver = icd_load_locked( dll_name, driver_version, adapter_luid );
    icd_loading_thread = 0;
    LeaveCriticalSection( &icd_lock );
    return driver;
}

struct icd_driver *icd_get_driver( HDC hdc, LUID *adapter_luid, BOOL *adapter_luid_valid )
{
    WCHAR dll_name[MAX_PATH];
    ULONG version = 0, driver_version = 0, flags = 0;

    memset( adapter_luid, 0, sizeof(*adapter_luid) );
    *adapter_luid_valid = FALSE;

    if (!icd_is_software_window( hdc ) && icd_query_wddm_icd( hdc, dll_name, &version, &flags, adapter_luid ))
    {
        *adapter_luid_valid = TRUE;
        TRACE( "WDDM ICD %s, version %lu, flags %#lx\n", debugstr_w( dll_name ), version, flags );
        return icd_load( dll_name, version, adapter_luid );
    }

    if (!icd_query_registered_icd( L"MSOGL", dll_name, &version, &driver_version, &flags )) return NULL;
    TRACE( "Registered software ICD %s, version %lu, driver version %lu, flags %#lx\n",
           debugstr_w( dll_name ), version, driver_version, flags );
    return icd_load( dll_name, driver_version, NULL );
}

static void icd_install_table( struct icd_driver *driver, const GLCLTPROCTABLE *table )
{
    void * const *entries = (void * const *)&table->glDispatchTable;
    int i, count = min( table->cEntries, OPENGL_VERSION_110_ENTRIES );

    EnterCriticalSection( &icd_lock );
    if (driver->proc_table != table)
    {
        /* FIXME: one table serves every context of a driver; a driver that hands each context its own table races here */
        if (driver->proc_table) FIXME( "%s switches the client procedure table\n", debugstr_w( driver->name ) );
        for (i = 0; i < count; i++) *(void **)((char *)&driver->funcs + icd_gl_offsets[i]) = entries[i];
        driver->proc_table = table;
    }
    LeaveCriticalSection( &icd_lock );
}

static void APIENTRY icd_set_proc_table( const GLCLTPROCTABLE *table )
{
    struct icd_driver *driver;

    icd_init_tls_indexes();
    if (!table || icd_binding_tls == TLS_OUT_OF_INDEXES) return;
    if ((driver = TlsGetValue( icd_binding_tls ))) icd_install_table( driver, table );
}

static void icd_resolve_wgl_procs( struct icd_driver *driver )
{
    PFN_ICD_MAKE_CONTEXT_CURRENT make_context_current;
    PFN_ICD_CREATE_CONTEXT_ATTRIBS create_context_attribs;

    if (!driver->make_context_current)
    {
        make_context_current = (void *)driver->DrvGetProcAddress( "wglMakeContextCurrentARB" );
        InterlockedCompareExchangePointer( (void **)&driver->make_context_current, make_context_current, NULL );
    }
    if (!driver->create_context_attribs)
    {
        create_context_attribs = (void *)driver->DrvGetProcAddress( "wglCreateContextAttribsARB" );
        InterlockedCompareExchangePointer( (void **)&driver->create_context_attribs, create_context_attribs, NULL );
    }
}

static BOOL icd_bind( struct icd_context *ctx, HDC hdc )
{
    const GLCLTPROCTABLE *table;
    void *previous = NULL;

    icd_init_tls_indexes();
    if (icd_binding_tls != TLS_OUT_OF_INDEXES)
    {
        previous = TlsGetValue( icd_binding_tls );
        TlsSetValue( icd_binding_tls, ctx->driver );
    }
    table = ctx->driver->DrvSetContext( hdc, ctx->dhglrc, icd_set_proc_table );
    if (icd_binding_tls != TLS_OUT_OF_INDEXES) TlsSetValue( icd_binding_tls, previous );

    if (!table) return FALSE;
    icd_install_table( ctx->driver, table );
    icd_resolve_wgl_procs( ctx->driver );
    return TRUE;
}

static void icd_release_current( void )
{
    TEB *teb = NtCurrentTeb();
    struct icd_context *ctx;

    if (!teb->glCurrentRC) return;
    if ((ctx = icd_context_from_handle( teb->glCurrentRC )) && ctx->dhglrc) ctx->driver->DrvReleaseContext( ctx->dhglrc );
}

static void icd_init_drawable( struct icd_context *ctx, HDC hdc, int format )
{
    PIXELFORMATDESCRIPTOR pfd;
    UINT i;

    ctx->drawable.ref = 1;
    ctx->drawable.format = format;
    for (i = 0; i < ARRAY_SIZE(ctx->drawable.buffer_map); i++) ctx->drawable.buffer_map[i] = GL_FRONT_LEFT + i;
    if (format > 0 && ctx->driver->DrvDescribePixelFormat( hdc, format, sizeof(pfd), &pfd ))
    {
        ctx->drawable.doublebuffer = !!(pfd.dwFlags & PFD_DOUBLEBUFFER);
        ctx->drawable.stereo = !!(pfd.dwFlags & PFD_STEREO);
    }
}

static DHGLRC icd_create_context_attribs( struct icd_driver *driver, HDC hdc, struct wgl_context *share,
                                          const int *attribs )
{
    struct icd_context *inner_ctx;
    HGLRC share_handle = NULL, created;
    DHGLRC dhglrc;

    if (!driver->create_context_attribs)
    {
        SetLastError( ERROR_INVALID_OPERATION );
        return 0;
    }
    if (share && !(share_handle = liberntgl_context_handle( share )))
    {
        SetLastError( ERROR_INVALID_OPERATION );
        return 0;
    }

    if (!(created = driver->create_context_attribs( hdc, share_handle, attribs ))) return 0;
    if (!(inner_ctx = icd_context_from_handle( created )) || inner_ctx->driver != driver)
    {
        ERR( "%s returned context %p that opengl32 did not create\n", debugstr_w( driver->name ), created );
        if (inner_ctx) wglDeleteContext( created );
        return 0;
    }

    dhglrc = inner_ctx->dhglrc;
    inner_ctx->dhglrc = 0;
    wglDeleteContext( created );
    return dhglrc;
}

static BOOL icd_context_reset( struct wgl_context *base, HDC hdc, struct wgl_context *share, const int *attribs )
{
    struct icd_context *ctx = base->driver_private, *share_ctx = share ? share->driver_private : NULL;
    struct icd_dc *dc;
    struct icd_driver *driver;
    DHGLRC dhglrc;
    int format;

    if (!hdc)
    {
        if (ctx)
        {
            if (ctx->dhglrc) ctx->driver->DrvDeleteContext( ctx->dhglrc );
            free( ctx );
        }
        base->driver_private = NULL;
        base->draw = base->read = NULL;
        return TRUE;
    }

    if (ctx)
    {
        if (!share_ctx) return TRUE;
        if (share_ctx->driver != ctx->driver) return FALSE;
        return ctx->driver->DrvShareLists( share_ctx->dhglrc, ctx->dhglrc );
    }

    if (!(dc = icd_get_dc( hdc )) || !dc->format)
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return FALSE;
    }
    driver = icd_format_driver( dc, dc->format, &format );
    if (share_ctx && share_ctx->driver != driver)
    {
        SetLastError( ERROR_INVALID_OPERATION );
        return FALSE;
    }

    if (attribs) dhglrc = icd_create_context_attribs( driver, hdc, share, attribs );
    else if ((dhglrc = driver->DrvCreateContext( hdc )) && share_ctx &&
             !driver->DrvShareLists( share_ctx->dhglrc, dhglrc ))
    {
        driver->DrvDeleteContext( dhglrc );
        dhglrc = 0;
    }
    if (!dhglrc) return FALSE;

    if (!(ctx = calloc( 1, sizeof(*ctx) )))
    {
        driver->DrvDeleteContext( dhglrc );
        return FALSE;
    }
    ctx->driver = driver;
    ctx->dhglrc = dhglrc;
    icd_init_drawable( ctx, hdc, format );

    base->driver_private = ctx;
    base->format = dc->format;
    base->draw = base->read = &ctx->drawable;
    return TRUE;
}

static BOOL icd_context_flush( struct wgl_context *context, void (*flush)(void), UINT flags )
{
    return FALSE;
}

static BOOL icd_make_current( HDC hdc, struct wgl_context *base )
{
    struct icd_context *ctx;

    /* FIXME: a failed switch leaves the previous context released in the ICD while opengl32 still reports it current */
    icd_release_current();
    if (!base) return TRUE;

    if (!(ctx = base->driver_private) || !ctx->dhglrc)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    return icd_bind( ctx, hdc );
}

static BOOL icd_make_context_current( HDC draw_hdc, HDC read_hdc, struct wgl_context *base )
{
    struct icd_context *ctx;
    HGLRC handle;

    if (!base) return icd_make_current( draw_hdc, NULL );
    if (!(ctx = base->driver_private) || !ctx->dhglrc)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    if (draw_hdc == read_hdc || !ctx->driver->make_context_current) return icd_make_current( draw_hdc, base );
    if (!(handle = liberntgl_context_handle( base ))) return FALSE;

    if (!icd_make_current( draw_hdc, base )) return FALSE;
    return ctx->driver->make_context_current( draw_hdc, read_hdc, handle );
}

static BOOL icd_copy_context( struct wgl_context *src, struct wgl_context *dst, UINT mask )
{
    struct icd_context *src_ctx = src->driver_private, *dst_ctx = dst->driver_private;

    if (!src_ctx || !dst_ctx || src_ctx->driver != dst_ctx->driver)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    return src_ctx->driver->DrvCopyContext( src_ctx->dhglrc, dst_ctx->dhglrc, mask );
}

static struct wgl_context *icd_create_context_marker( HDC hdc )
{
    return NULL;
}

static struct wgl_context *icd_create_context_attribs_marker( HDC hdc, struct wgl_context *share, const int *attribs )
{
    return NULL;
}

static int icd_get_pixel_format( HDC hdc )
{
    struct icd_dc *dc = icd_get_dc( hdc );

    if (!dc)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return 0;
    }
    return dc->format;
}

static BOOL icd_set_pixel_format_dc( HDC hdc, int format, BOOL internal )
{
    struct icd_dc *dc = icd_get_dc( hdc );
    struct icd_driver *driver;
    BOOL software, ret;
    int driver_format;

    if (!dc)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    if (format <= 0 || (UINT)format > dc->format_count + GENERIC_FORMAT_COUNT)
    {
        SetLastError( ERROR_INVALID_PIXEL_FORMAT );
        return FALSE;
    }
    if (!internal && dc->format) return dc->format == format;

    software = icd_is_software_window( hdc );
    if (software) icd_begin_software();
    driver = icd_format_driver( dc, format, &driver_format );
    ret = driver->DrvSetPixelFormat( hdc, driver_format );
    if (software) icd_end_software();
    /* TODO: record the window's format in win32k through GdiSetPixelFormat once NtGdiSetPixelFormat is implemented */
    if (ret) dc->format = format;
    return ret;
}

static BOOL icd_set_pixel_format( HDC hdc, int format, const PIXELFORMATDESCRIPTOR *pfd )
{
    return icd_set_pixel_format_dc( hdc, format, FALSE );
}

static BOOL icd_set_pixel_format_wine( HDC hdc, int format )
{
    /* FIXME: an ICD may refuse a second format on a window that already has one */
    return icd_set_pixel_format_dc( hdc, format, TRUE );
}

static BOOL icd_swap_buffers( HDC hdc )
{
    struct icd_dc *dc = icd_get_dc( hdc );

    if (dc && dc->format) return icd_dc_driver( dc )->DrvSwapBuffers( hdc );
    if (GetObjectType( hdc ) == OBJ_MEMDC) return TRUE;
    SetLastError( ERROR_INVALID_HANDLE );
    return FALSE;
}

static PROC icd_get_proc_address( LPCSTR name )
{
    struct icd_driver *driver = icd_current_driver();
    return driver ? driver->DrvGetProcAddress( name ) : NULL;
}

static void *icd_dc_proc( HDC hdc, const char *name )
{
    struct icd_dc *dc = icd_get_dc( hdc );
    return dc && dc->driver ? (void *)dc->driver->DrvGetProcAddress( name ) : NULL;
}

static void *icd_current_proc( const char *name )
{
    struct icd_driver *driver = icd_current_driver();
    return driver ? (void *)driver->DrvGetProcAddress( name ) : NULL;
}

static BOOL icd_choose_pixel_format_arb( HDC hdc, const int *attribs_int, const FLOAT *attribs_float, UINT max_formats,
                                         int *formats, UINT *num_formats )
{
    PFN_wglChoosePixelFormatARB func = icd_dc_proc( hdc, "wglChoosePixelFormatARB" );

    if (!func)
    {
        SetLastError( ERROR_INVALID_FUNCTION );
        return FALSE;
    }
    return func( hdc, attribs_int, attribs_float, max_formats, formats, num_formats );
}

static BOOL icd_get_pixel_format_attrib_iv( HDC hdc, int format, int layer, UINT count, const int *attribs, int *values )
{
    PFN_wglGetPixelFormatAttribivARB func = icd_dc_proc( hdc, "wglGetPixelFormatAttribivARB" );

    if (!func)
    {
        SetLastError( ERROR_INVALID_FUNCTION );
        return FALSE;
    }
    return func( hdc, format, layer, count, attribs, values );
}

static BOOL icd_get_pixel_format_attrib_fv( HDC hdc, int format, int layer, UINT count, const int *attribs, FLOAT *values )
{
    PFN_wglGetPixelFormatAttribfvARB func = icd_dc_proc( hdc, "wglGetPixelFormatAttribfvARB" );

    if (!func)
    {
        SetLastError( ERROR_INVALID_FUNCTION );
        return FALSE;
    }
    return func( hdc, format, layer, count, attribs, values );
}

static const char *icd_get_extensions_string_arb( HDC hdc )
{
    PFN_wglGetExtensionsStringARB func = icd_dc_proc( hdc, "wglGetExtensionsStringARB" );
    return func ? func( hdc ) : NULL;
}

static const char *icd_get_extensions_string_ext( void )
{
    PFN_wglGetExtensionsStringEXT func = icd_current_proc( "wglGetExtensionsStringEXT" );
    return func ? func() : NULL;
}

static BOOL icd_swap_interval( int interval )
{
    PFN_wglSwapIntervalEXT func = icd_current_proc( "wglSwapIntervalEXT" );

    if (!func)
    {
        SetLastError( ERROR_INVALID_FUNCTION );
        return FALSE;
    }
    return func( interval );
}

static int icd_get_swap_interval( void )
{
    PFN_wglGetSwapIntervalEXT func = icd_current_proc( "wglGetSwapIntervalEXT" );
    return func ? func() : 1;
}

static void *icd_allocate_memory_nv( GLsizei size, GLfloat read_frequency, GLfloat write_frequency, GLfloat priority )
{
    PFN_wglAllocateMemoryNV func = icd_current_proc( "wglAllocateMemoryNV" );
    return func ? func( size, read_frequency, write_frequency, priority ) : NULL;
}

static void icd_free_memory_nv( void *pointer )
{
    PFN_wglFreeMemoryNV func = icd_current_proc( "wglFreeMemoryNV" );
    if (func) func( pointer );
}

/* TODO: WGL_ARB_pbuffer over the ICD's pbuffer entry points */
static const struct opengl_funcs icd_funcs_template =
{
    .p_wgl_context_reset = icd_context_reset,
    .p_wgl_context_flush = icd_context_flush,
    .p_wglCopyContext = icd_copy_context,
    .p_wglCreateContext = icd_create_context_marker,
    .p_wglGetPixelFormat = icd_get_pixel_format,
    .p_wglGetProcAddress = icd_get_proc_address,
    .p_wglMakeCurrent = icd_make_current,
    .p_wglSetPixelFormat = icd_set_pixel_format,
    .p_wglSwapBuffers = icd_swap_buffers,
    .p_wglAllocateMemoryNV = icd_allocate_memory_nv,
    .p_wglChoosePixelFormatARB = icd_choose_pixel_format_arb,
    .p_wglCreateContextAttribsARB = icd_create_context_attribs_marker,
    .p_wglFreeMemoryNV = icd_free_memory_nv,
    .p_wglGetExtensionsStringARB = icd_get_extensions_string_arb,
    .p_wglGetExtensionsStringEXT = icd_get_extensions_string_ext,
    .p_wglGetPixelFormatAttribfvARB = icd_get_pixel_format_attrib_fv,
    .p_wglGetPixelFormatAttribivARB = icd_get_pixel_format_attrib_iv,
    .p_wglGetSwapIntervalEXT = icd_get_swap_interval,
    .p_wglMakeContextCurrentARB = icd_make_context_current,
    .p_wglSetPixelFormatWINE = icd_set_pixel_format_wine,
    .p_wglSwapIntervalEXT = icd_swap_interval,
};

const struct opengl_funcs *liberntgl_get_dc_funcs( HDC hdc )
{
    struct icd_dc *dc = icd_get_dc( hdc );
    return dc ? &icd_dc_driver( dc )->funcs : NULL;
}

NTSTATUS liberntgl_get_pixel_formats( HDC hdc, struct wgl_pixel_format *formats, UINT max_formats,
                                      UINT *num_formats, UINT *num_onscreen_formats )
{
    struct icd_dc *dc = icd_get_dc( hdc );
    BOOL software;
    UINT i;

    if (!dc) return STATUS_NOT_IMPLEMENTED;

    /* FIXME: the ARB attributes come from the ICD on request, so every format is reported as an onscreen one */
    *num_formats = *num_onscreen_formats = dc->format_count + GENERIC_FORMAT_COUNT;
    if (!formats) return STATUS_SUCCESS;

    software = icd_is_software_window( hdc );
    if (software) icd_begin_software();
    for (i = 0; i < min( max_formats, dc->format_count ); i++)
        dc->driver->DrvDescribePixelFormat( hdc, i + 1, sizeof(formats[i].pfd), &formats[i].pfd );
    if (software) icd_end_software();
    for (; i < min( max_formats, dc->format_count + GENERIC_FORMAT_COUNT ); i++)
        generic_describe_pixel_format( hdc, i - dc->format_count + 1, sizeof(formats[i].pfd), &formats[i].pfd );
    return STATUS_SUCCESS;
}

BOOL liberntgl_is_memdc( HDC hdc )
{
    return GetObjectType( hdc ) == OBJ_MEMDC;
}

void liberntgl_process_detach( void )
{
    struct icd_driver *driver, *next_driver;
    struct icd_dc *dc, *next_dc;

    EnterCriticalSection( &icd_lock );
    LIST_FOR_EACH_ENTRY_SAFE( dc, next_dc, &icd_dcs, struct icd_dc, entry )
    {
        list_remove( &dc->entry );
        free( dc );
    }
    /* FIXME: the ICD modules stay loaded, since DllMain must not call FreeLibrary */
    LIST_FOR_EACH_ENTRY_SAFE( driver, next_driver, &icd_drivers, struct icd_driver, entry )
    {
        list_remove( &driver->entry );
        free( driver );
    }
    LeaveCriticalSection( &icd_lock );
}

void APIENTRY icd_get_adapter_luid( HDC hdc, LUID *adapter_luid )
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open;
    WCHAR dll_name[MAX_PATH];
    ULONG version, flags;
    struct icd_dc *dc;

    if (!adapter_luid) return;
    memset( adapter_luid, 0, sizeof(*adapter_luid) );
    if (!hdc) return;

    if ((dc = icd_find_dc( hdc )) && dc->driver && dc->adapter_luid_valid)
    {
        *adapter_luid = dc->adapter_luid;
        return;
    }
    if (icd_query_wddm_icd( hdc, dll_name, &version, &flags, adapter_luid )) return;
    if (NT_SUCCESS(icd_open_adapter_from_window_monitor( hdc, &open )) && open.hAdapter)
    {
        *adapter_luid = open.AdapterLuid;
        icd_close_adapter( open.hAdapter );
    }
}

BOOL WINAPI RosOpenGLIsDriverInitializing( void )
{
    return icd_loading_thread == GetCurrentThreadId() || icd_is_initializing();
}

BOOL WINAPI RosOpenGLUseSoftwareIcd( HWND hwnd )
{
    if (!hwnd)
    {
        SetLastError( ERROR_INVALID_WINDOW_HANDLE );
        return FALSE;
    }
    return SetPropW( hwnd, icd_software_window_prop, (HANDLE)1 );
}

BOOL WINAPI RosOpenGLGetAdapterLuid( HDC hdc, LUID *luid )
{
    struct icd_dc *dc;

    if (!hdc || !luid) return FALSE;
    if (!(dc = icd_find_dc( hdc )) || !dc->driver || !dc->adapter_luid_valid) return FALSE;
    *luid = dc->adapter_luid;
    return TRUE;
}
