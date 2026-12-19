/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     In-process dispatch of the Wine OpenGL unix calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef __WINE_WINE_UNIXLIB_H
#define __WINE_WINE_UNIXLIB_H

typedef UINT64 unixlib_handle_t;
typedef NTSTATUS (*unixlib_entry_t)( void *args );
typedef ULONG PTR32;

extern const unixlib_entry_t __wine_unix_call_funcs[];

#define __wine_unixlib_handle ((unixlib_handle_t)1)
#define __wine_init_unix_call() STATUS_SUCCESS
#define WINE_UNIX_CALL( code, args ) __wine_unix_call_funcs[code]( args )

#endif /* __WINE_WINE_UNIXLIB_H */
