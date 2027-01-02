/*
 * USER Input processing
 *
 * Copyright 1993 Bob Amstadt
 * Copyright 1996 Albrecht Kleine
 * Copyright 1997 David Faure
 * Copyright 1998 Morten Welinder
 * Copyright 1998 Ulrich Weigand
 * Copyright 2012 Henri Verbeet
 * Copyright 2018 Zebediah Figura for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "user_private.h"
#include "dbt.h"
#include "wine/debug.h"
#include "cfgmgr32.h"
#include <w32kshared.h>

WINE_DEFAULT_DEBUG_CHANNEL(win);

typedef void *(WINAPI *kbd_layer_descriptor_func)(void);

static BOOL get_layout_value( HKEY root, const WCHAR *path, const WCHAR *name, WCHAR *value, DWORD count )
{
    DWORD size = count * sizeof(WCHAR), type;
    HKEY hkey;
    LONG ret;

    if (RegOpenKeyExW( root, path, 0, KEY_READ, &hkey )) return FALSE;
    ret = RegQueryValueExW( hkey, name, NULL, &type, (BYTE *)value, &size );
    RegCloseKey( hkey );
    if (ret || type != REG_SZ || size < sizeof(WCHAR)) return FALSE;
    value[min( size / sizeof(WCHAR), count - 1 )] = 0;
    return TRUE;
}

static HANDLE open_keyboard_layout_file( const WCHAR *klid, DWORD *offset, DWORD *nls_offset, DWORD *layout_id )
{
    WCHAR key[MAX_PATH], file[MAX_PATH], path[MAX_PATH], value[16];
    kbd_layer_descriptor_func descriptor;
    HMODULE module;
    BYTE *tables;
    HANDLE handle;
    UINT length;

    *offset = *nls_offset = 0;
    *layout_id = 0;
    swprintf( key, ARRAY_SIZE(key), L"System\\CurrentControlSet\\Control\\Keyboard Layouts\\%s", klid );
    if (!get_layout_value( HKEY_LOCAL_MACHINE, key, L"Layout File", file, ARRAY_SIZE(file) )) return NULL;
    if (get_layout_value( HKEY_LOCAL_MACHINE, key, L"Layout Id", value, ARRAY_SIZE(value) ))
        *layout_id = wcstoul( value, NULL, 16 );
    if (wcschr( file, '\\' ) || wcschr( file, '/' )) return NULL;

    length = GetSystemDirectoryW( path, ARRAY_SIZE(path) );
    if (!length || length + 1 + wcslen( file ) >= ARRAY_SIZE(path)) return NULL;
    path[length++] = '\\';
    wcscpy( path + length, file );

    if (!(module = LoadLibraryExW( path, NULL, DONT_RESOLVE_DLL_REFERENCES ))) return NULL;
    descriptor = (kbd_layer_descriptor_func)GetProcAddress( module, "KbdLayerDescriptor" );
    tables = descriptor ? descriptor() : NULL;
    if (tables && tables > (BYTE *)module) *offset = (DWORD)(tables - (BYTE *)module);
    descriptor = (kbd_layer_descriptor_func)GetProcAddress( module, "KbdNlsLayerDescriptor" );
    tables = descriptor ? descriptor() : NULL;
    if (tables && tables > (BYTE *)module) *nls_offset = (DWORD)(tables - (BYTE *)module);
    FreeLibrary( module );
    if (!*offset) return NULL;

    handle = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL );
    return (handle == INVALID_HANDLE_VALUE) ? NULL : handle;
}

static HKL load_keyboard_layout( HKL unload, const WCHAR *name, UINT flags )
{
    WCHAR klid[KL_NAMELENGTH], substitute[KL_NAMELENGTH];
    UNICODE_STRING klid_str;
    DWORD id, offset, nls_offset, layout_id;
    HANDLE file;
    HKL layout;
    WORD lang;

    if (!name || wcslen( name ) != KL_NAMELENGTH - 1) return NULL;
    lstrcpynW( klid, name, ARRAY_SIZE(klid) );
    if ((flags & KLF_SUBSTITUTE_OK) &&
        get_layout_value( HKEY_CURRENT_USER, L"Keyboard Layout\\Substitutes", klid, substitute, ARRAY_SIZE(substitute) ) &&
        wcslen( substitute ) == KL_NAMELENGTH - 1)
        lstrcpyW( klid, substitute );

    id = wcstoul( klid, NULL, 16 );
    lang = LOWORD( wcstoul( name, NULL, 16 ));
    file = open_keyboard_layout_file( klid, &offset, &nls_offset, &layout_id );
    if ((HIWORD( id ) & 0xf000) == 0xe000) layout = LongToHandle( id );
    else if (HIWORD( id ) && layout_id) layout = LongToHandle( MAKELONG( lang, 0xf000 | (layout_id & 0xfff) ) );
    else layout = LongToHandle( MAKELONG( lang, LOWORD( id )) );

    RtlInitUnicodeString( &klid_str, klid );
    layout = (NtUserLoadKeyboardLayoutEx)( file, offset, nls_offset, NULL, unload, &klid_str,
                                           HandleToUlong( layout ), flags );
    if (file) CloseHandle( file );
    return layout;
}

/***********************************************************************
 *		keybd_event (USER32.@)
 */
void WINAPI keybd_event( BYTE bVk, BYTE bScan,
                         DWORD dwFlags, ULONG_PTR dwExtraInfo )
{
    INPUT input;

    input.type = INPUT_KEYBOARD;
    input.ki.wVk = bVk;
    input.ki.wScan = bScan;
    input.ki.dwFlags = dwFlags;
    input.ki.time = 0;
    input.ki.dwExtraInfo = dwExtraInfo;
    NtUserSendInput( 1, &input, sizeof(input) );
}


/***********************************************************************
 *		mouse_event (USER32.@)
 */
void WINAPI mouse_event( DWORD dwFlags, DWORD dx, DWORD dy,
                         DWORD dwData, ULONG_PTR dwExtraInfo )
{
    INPUT input;

    input.type = INPUT_MOUSE;
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.mouseData = dwData;
    input.mi.dwFlags = dwFlags;
    input.mi.time = 0;
    input.mi.dwExtraInfo = dwExtraInfo;
    NtUserSendInput( 1, &input, sizeof(input) );
}


/***********************************************************************
 *		GetCursorPos (USER32.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH GetCursorPos( POINT *pt )
{
    return NtUserGetCursorPos( pt );
}


/**********************************************************************
 *		GetCapture (USER32.@)
 */
HWND WINAPI GetCapture(void)
{
    return (HWND)NtUserGetThreadState( UserThreadStateCaptureWindow );
}


/***********************************************************************
 *		GetInputState   (USER32.@)
 */
BOOL WINAPI GetInputState(void)
{
    return NtUserGetThreadState( UserThreadStateInputState );
}


/******************************************************************
 *              GetLastInputInfo (USER32.@)
 */
BOOL WINAPI GetLastInputInfo(PLASTINPUTINFO plii)
{
    TRACE("%p\n", plii);

    if (plii->cbSize != sizeof (*plii) )
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    plii->dwTime = NtUserGetLastInputTime();
    return TRUE;
}


/**********************************************************************
 *		VkKeyScanA (USER32.@)
 *
 * VkKeyScan translates an ANSI character to a virtual-key and shift code
 * for the current keyboard.
 * high-order byte yields :
 *	0	Unshifted
 *	1	Shift
 *	2	Ctrl
 *	3-5	Shift-key combinations that are not used for characters
 *	6	Ctrl-Alt
 *	7	Ctrl-Alt-Shift
 *	I.e. :	Shift = 1, Ctrl = 2, Alt = 4.
 * FIXME : works ok except for dead chars :
 * VkKeyScan '^'(0x5e, 94) ... got keycode 00 ... returning 00
 * VkKeyScan '`'(0x60, 96) ... got keycode 00 ... returning 00
 */
SHORT WINAPI VkKeyScanA(CHAR cChar)
{
    WCHAR wChar;

    if (IsDBCSLeadByte(cChar)) return -1;

    MultiByteToWideChar(CP_ACP, 0, &cChar, 1, &wChar, 1);
    return VkKeyScanW(wChar);
}

/******************************************************************************
 *		VkKeyScanW (USER32.@)
 */
SHORT WINAPI VkKeyScanW(WCHAR cChar)
{
    return NtUserVkKeyScanEx( cChar, NtUserGetKeyboardLayout(0) );
}

/**********************************************************************
 *		VkKeyScanExA (USER32.@)
 */
SHORT WINAPI VkKeyScanExA(CHAR cChar, HKL dwhkl)
{
    WCHAR wChar;

    if (IsDBCSLeadByte(cChar)) return -1;

    MultiByteToWideChar(CP_ACP, 0, &cChar, 1, &wChar, 1);
    return NtUserVkKeyScanEx( wChar, dwhkl );
}

/**********************************************************************
 *		OemKeyScan (USER32.@)
 */
DWORD WINAPI OemKeyScan( WORD oem )
{
    WCHAR wchr;
    DWORD vkey, scan;
    char oem_char = LOBYTE( oem );

    if (!OemToCharBuffW( &oem_char, &wchr, 1 ))
        return -1;

    vkey = VkKeyScanW( wchr );
    scan = MapVirtualKeyW( LOBYTE( vkey ), MAPVK_VK_TO_VSC );
    if (!scan) return -1;

    vkey &= 0xff00;
    vkey <<= 8;
    return vkey | scan;
}

/******************************************************************************
 *		MapVirtualKeyA (USER32.@)
 */
UINT WINAPI MapVirtualKeyA(UINT code, UINT maptype)
{
    return MapVirtualKeyExA( code, maptype, NtUserGetKeyboardLayout(0) );
}

/******************************************************************************
 *		MapVirtualKeyW (USER32.@)
 */
UINT WINAPI MapVirtualKeyW(UINT code, UINT maptype)
{
    return NtUserMapVirtualKeyEx( code, maptype, NtUserGetKeyboardLayout(0) );
}

/******************************************************************************
 *		MapVirtualKeyExA (USER32.@)
 */
UINT WINAPI MapVirtualKeyExA(UINT code, UINT maptype, HKL hkl)
{
    UINT ret;

    ret = NtUserMapVirtualKeyEx( code, maptype, hkl );
    if (maptype == MAPVK_VK_TO_CHAR)
    {
        BYTE ch = 0;
        WCHAR wch = ret;

        WideCharToMultiByte( CP_ACP, 0, &wch, 1, (LPSTR)&ch, 1, NULL, NULL );
        ret = ch;
    }
    return ret;
}

/****************************************************************************
 *		GetKBCodePage (USER32.@)
 */
UINT WINAPI GetKBCodePage(void)
{
    return GetOEMCP();
}

/****************************************************************************
 *		GetKeyboardLayoutNameA (USER32.@)
 */
BOOL WINAPI GetKeyboardLayoutNameA(LPSTR pszKLID)
{
    WCHAR buf[KL_NAMELENGTH];

    if (GetKeyboardLayoutNameW( buf ))
        return WideCharToMultiByte( CP_ACP, 0, buf, -1, pszKLID, KL_NAMELENGTH, NULL, NULL ) != 0;
    return FALSE;
}

/****************************************************************************
 *		GetKeyboardLayoutNameW (USER32.@)
 */
BOOL WINAPI GetKeyboardLayoutNameW(LPWSTR pwszKLID)
{
    UNICODE_STRING name = { 0, KL_NAMELENGTH * sizeof(WCHAR), pwszKLID };

    return NtUserGetKeyboardLayoutName( &name );
}

/****************************************************************************
 *		GetKeyNameTextA (USER32.@)
 */
INT WINAPI GetKeyNameTextA(LONG lParam, LPSTR lpBuffer, INT nSize)
{
    WCHAR buf[256];
    INT ret;

    if (!nSize || !NtUserGetKeyNameText( lParam, buf, ARRAYSIZE(buf) ))
    {
        lpBuffer[0] = 0;
        return 0;
    }
    ret = WideCharToMultiByte(CP_ACP, 0, buf, -1, lpBuffer, nSize, NULL, NULL);
    if (!ret && nSize)
    {
        ret = nSize - 1;
        lpBuffer[ret] = 0;
    }
    else ret--;

    return ret;
}

/****************************************************************************
 *		ToUnicode (USER32.@)
 */
INT WINAPI ToUnicode( UINT virt, UINT scan, const BYTE *state, LPWSTR str, int size, UINT flags )
{
    return NtUserToUnicodeEx( virt, scan, state, str, size, flags, NtUserGetKeyboardLayout(0) );
}

/****************************************************************************
 *		ToAscii (USER32.@)
 */
INT WINAPI ToAscii( UINT virtKey, UINT scanCode, const BYTE *lpKeyState,
                    LPWORD lpChar, UINT flags )
{
    return ToAsciiEx( virtKey, scanCode, lpKeyState, lpChar, flags,
                      NtUserGetKeyboardLayout(0) );
}

/****************************************************************************
 *		ToAsciiEx (USER32.@)
 */
INT WINAPI ToAsciiEx( UINT virtKey, UINT scanCode, const BYTE *lpKeyState,
                      LPWORD lpChar, UINT flags, HKL dwhkl )
{
    WCHAR uni_chars[2];
    INT ret, n_ret;

    ret = NtUserToUnicodeEx( virtKey, scanCode, lpKeyState, uni_chars, 2, flags, dwhkl );
    if (ret < 0) n_ret = 1; /* FIXME: make ToUnicode return 2 for dead chars */
    else n_ret = ret;
    WideCharToMultiByte(CP_ACP, 0, uni_chars, n_ret, (LPSTR)lpChar, 2, NULL, NULL);
    return ret;
}

/***********************************************************************
 *		LoadKeyboardLayoutW (USER32.@)
 */
HKL WINAPI LoadKeyboardLayoutW( const WCHAR *name, UINT flags )
{
    return load_keyboard_layout( NULL, name, flags );
}

/***********************************************************************
 *		LoadKeyboardLayoutA (USER32.@)
 */
HKL WINAPI LoadKeyboardLayoutA(LPCSTR pwszKLID, UINT Flags)
{
    HKL ret;
    UNICODE_STRING pwszKLIDW;

    if (pwszKLID) RtlCreateUnicodeStringFromAsciiz(&pwszKLIDW, pwszKLID);
    else pwszKLIDW.Buffer = NULL;

    ret = LoadKeyboardLayoutW(pwszKLIDW.Buffer, Flags);
    RtlFreeUnicodeString(&pwszKLIDW);
    return ret;
}


/***********************************************************************
 *		LoadKeyboardLayoutEx (USER32.@)
 */
HKL WINAPI LoadKeyboardLayoutEx( HKL layout, const WCHAR *name, UINT flags )
{
    if (!layout) return NULL;
    return load_keyboard_layout( layout, name, flags );
}

/***********************************************************************
 *		UnloadKeyboardLayout (USER32.@)
 */
BOOL WINAPI UnloadKeyboardLayout( HKL layout )
{
    return NtUserUnloadKeyboardLayout( layout );
}


/***********************************************************************
 *		RegisterDeviceNotificationA (USER32.@)
 *
 * See RegisterDeviceNotificationW.
 */
HDEVNOTIFY WINAPI RegisterDeviceNotificationA( HANDLE handle, void *filter, DWORD flags )
{
    return RegisterDeviceNotificationW( handle, filter, flags );
}

CONFIGRET WINAPI CMP_RegisterNotification( HANDLE recipient, void *filter, ULONG flags, HDEVNOTIFY *notify );
CONFIGRET WINAPI CMP_UnregisterNotification( HDEVNOTIFY notify );

static DWORD device_notify_error( CONFIGRET ret )
{
    switch (ret)
    {
    case CR_OUT_OF_MEMORY:   return ERROR_NOT_ENOUGH_MEMORY;
    case CR_INVALID_POINTER:
    case CR_INVALID_FLAG:    return ERROR_INVALID_PARAMETER;
    case CR_INVALID_DATA:    return ERROR_INVALID_DATA;
    default:                 return ERROR_SERVICE_SPECIFIC_ERROR;
    }
}

/***********************************************************************
 *		RegisterDeviceNotificationW (USER32.@)
 *
 * cfgmgr32 sends the events to the window, for each receiving thread on its own.
 */
HDEVNOTIFY WINAPI RegisterDeviceNotificationW( HANDLE handle, void *filter, DWORD flags )
{
    HDEVNOTIFY notify = NULL;
    CONFIGRET ret;

    TRACE("handle %p, filter %p, flags %#lx\n", handle, filter, flags);

    if (!(flags & DEVICE_NOTIFY_SERVICE_HANDLE) && !IsWindow( handle ))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    if ((ret = CMP_RegisterNotification( handle, filter, flags, &notify )))
    {
        SetLastError( device_notify_error( ret ) );
        return NULL;
    }
    return notify;
}

/***********************************************************************
 *		UnregisterDeviceNotification (USER32.@)
 */
BOOL WINAPI UnregisterDeviceNotification( HDEVNOTIFY handle )
{
    CONFIGRET ret = CMP_UnregisterNotification( handle );

    TRACE("%p\n", handle);

    if (ret) SetLastError( device_notify_error( ret ) );
    return !ret;
}

/***********************************************************************
 *              GetRawInputDeviceInfoA   (USER32.@)
 */
UINT WINAPI GetRawInputDeviceInfoA( HANDLE device, UINT command, void *data, UINT *size )
{
    TRACE( "device %p, command %#x, data %p, size %p.\n", device, command, data, size );

    /* RIDI_DEVICENAME size is in chars, not bytes */
    if (command == RIDI_DEVICENAME)
    {
        WCHAR *nameW;
        UINT ret, sizeW;

        if (!size) return ~0U;

        sizeW = *size;

        if (data && sizeW > 0)
            nameW = HeapAlloc( GetProcessHeap(), 0, sizeof(WCHAR) * sizeW );
        else
            nameW = NULL;

        ret = NtUserGetRawInputDeviceInfo( device, command, nameW, &sizeW );

        if (ret && ret != ~0U)
            WideCharToMultiByte( CP_ACP, 0, nameW, -1, data, *size, NULL, NULL );

        *size = sizeW;

        HeapFree( GetProcessHeap(), 0, nameW );

        return ret;
    }

    return NtUserGetRawInputDeviceInfo( device, command, data, size );
}

/***********************************************************************
 *              DefRawInputProc   (USER32.@)
 */
LRESULT WINAPI DefRawInputProc( RAWINPUT **data, INT data_count, UINT header_size )
{
    TRACE( "data %p, data_count %d, header_size %u.\n", data, data_count, header_size );

    return header_size == sizeof(RAWINPUTHEADER) ? 0 : -1;
}

/*****************************************************************************
 * CloseTouchInputHandle (USER32.@)
 */
BOOL WINAPI CloseTouchInputHandle( HTOUCHINPUT handle )
{
    FIXME( "handle %p stub!\n", handle );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

BOOL WINAPI NtUserModifyWindowTouchCapability( HWND hwnd, ULONG set, ULONG clear );

/*****************************************************************************
 * RegisterTouchWindow (USER32.@)
 */
BOOL WINAPI RegisterTouchWindow( HWND hwnd, ULONG flags )
{
    return NtUserModifyWindowTouchCapability( hwnd, W32K_TOUCH_CAPABLE | flags,
                                              ~flags & (TWF_FINETOUCH | TWF_WANTPALM) );
}

/*****************************************************************************
 * UnregisterTouchWindow (USER32.@)
 */
BOOL WINAPI UnregisterTouchWindow( HWND hwnd )
{
    return NtUserModifyWindowTouchCapability( hwnd, 0, W32K_TOUCH_CAPABLE | TWF_FINETOUCH | TWF_WANTPALM );
}

/*****************************************************************************
 * GetGestureInfo (USER32.@)
 */
BOOL WINAPI CloseGestureInfoHandle( HGESTUREINFO handle )
{
    FIXME( "handle %p stub!\n", handle );
    SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
    return FALSE;
}

BOOL WINAPI EnterMoveSizeLoop( HWND hwnd, POINT cursor, MOVESIZE_OPERATION op )
{
    return NtUserEnterMoveSizeLoop( hwnd, cursor.x, cursor.y, op );
}

BOOL WINAPI RegisterPointerInputTarget( HWND hwnd, POINTER_INPUT_TYPE type )
{
    return NtUserRegisterPointerInputTarget( hwnd, type, TRUE, FALSE );
}

BOOL WINAPI RegisterPointerInputTargetEx( HWND hwnd, POINTER_INPUT_TYPE type, BOOL observe )
{
    return NtUserRegisterPointerInputTarget( hwnd, type, TRUE, observe );
}

BOOL WINAPI UnregisterPointerInputTarget( HWND hwnd, POINTER_INPUT_TYPE type )
{
    return NtUserRegisterPointerInputTarget( hwnd, type, FALSE, FALSE );
}

BOOL WINAPI UnregisterPointerInputTargetEx( HWND hwnd, POINTER_INPUT_TYPE type )
{
    return NtUserRegisterPointerInputTarget( hwnd, type, FALSE, TRUE );
}

BOOL WINAPI GetPointerPenInfo( UINT32 id, POINTER_PEN_INFO *info )
{
    UINT32 count = 1;

    TRACE( "id %u, info %p\n", id, info );

    if (!info)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    return NtUserGetPointerInfoList( id, PT_PEN, 0, 0, sizeof(*info), &count, &count, info );
}

BOOL WINAPI GetPointerTouchInfo( UINT32 id, POINTER_TOUCH_INFO *info )
{
    UINT32 count = 1;

    TRACE( "id %u, info %p\n", id, info );

    if (!info)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    return NtUserGetPointerInfoList( id, PT_TOUCH, 0, 0, sizeof(*info), &count, &count, info );
}

BOOL WINAPI GetPointerTouchInfoHistory( UINT32 id, UINT32 *count, POINTER_TOUCH_INFO *info )
{
    UINT32 pointers = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_TOUCH, 0, 0, sizeof(*info), count, &pointers, info );
}

BOOL WINAPI GetPointerPenInfoHistory( UINT32 id, UINT32 *count, POINTER_PEN_INFO *info )
{
    UINT32 pointers = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_PEN, 0, 0, sizeof(*info), count, &pointers, info );
}

BOOL WINAPI GetPointerFrameTouchInfo( UINT32 id, UINT32 *count, POINTER_TOUCH_INFO *info )
{
    UINT32 entries = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_TOUCH, 0, 0, sizeof(*info), &entries, count, info );
}

BOOL WINAPI GetPointerFramePenInfo( UINT32 id, UINT32 *count, POINTER_PEN_INFO *info )
{
    UINT32 entries = 1;

    TRACE( "id %u, count %p, info %p\n", id, count, info );

    return NtUserGetPointerInfoList( id, PT_PEN, 0, 0, sizeof(*info), &entries, count, info );
}

BOOL WINAPI GetPointerFrameTouchInfoHistory( UINT32 id, UINT32 *entries, UINT32 *pointers, POINTER_TOUCH_INFO *info )
{
    TRACE( "id %u, entries %p, pointers %p, info %p\n", id, entries, pointers, info );
    return NtUserGetPointerInfoList( id, PT_TOUCH, 0, 0, sizeof(*info), entries, pointers, info );
}

BOOL WINAPI GetPointerFramePenInfoHistory( UINT32 id, UINT32 *entries, UINT32 *pointers, POINTER_PEN_INFO *info )
{
    TRACE( "id %u, entries %p, pointers %p, info %p\n", id, entries, pointers, info );
    return NtUserGetPointerInfoList( id, PT_PEN, 0, 0, sizeof(*info), entries, pointers, info );
}


/*******************************************************************
 *           GetActiveWindow  (USER32.@)
 */
HWND WINAPI GetActiveWindow(void)
{
    return (HWND)NtUserGetThreadState( UserThreadStateActiveWindow );
}


/*****************************************************************
 *           GetFocus  (USER32.@)
 */
HWND WINAPI GetFocus(void)
{
    return (HWND)NtUserGetThreadState( UserThreadStateFocusWindow );
}


/*******************************************************************
 *           SetShellWindow (USER32.@)
 */
BOOL WINAPI SetShellWindow( HWND hwnd )
{
    return NtUserSetShellWindowEx( hwnd, hwnd );
}


/*******************************************************************
 *           GetShellWindow (USER32.@)
 */
HWND WINAPI GetShellWindow(void)
{
    return NtUserGetShellWindow();
}


/***********************************************************************
 *           GetProgmanWindow (USER32.@)
 */
HWND WINAPI GetProgmanWindow(void)
{
    return NtUserGetProgmanWindow();
}


/***********************************************************************
 *           GetTaskmanWindow (USER32.@)
 */
HWND WINAPI GetTaskmanWindow(void)
{
    return NtUserGetTaskmanWindow();
}

HWND WINAPI GetShellChangeNotifyWindow(void)
{
    return NtUserGetShellChangeNotifyWindow();
}

HSYNTHETICPOINTERDEVICE WINAPI CreateSyntheticPointerDevice(POINTER_INPUT_TYPE type, ULONG max_count, POINTER_FEEDBACK_MODE mode)
{
    SYNTHETIC_DEVICE_CREATION_PARAMS params = { type, max_count, mode };

    return NtUserCreateSyntheticPointerDevice2( &params, NULL );
}

HSYNTHETICPOINTERDEVICE WINAPI CreateSyntheticPointerDevice2( SYNTHETIC_DEVICE_CREATION_PARAMS *params )
{
    return NtUserCreateSyntheticPointerDevice2( params, NULL );
}
