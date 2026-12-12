/*
 * msftedit main file
 *
 * Copyright (C) 2008 Rico Schüller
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
 *
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "wingdi.h"
#include "winuser.h"
#include "richedit.h"
#include "imm.h"
#include "oleidl.h"
#include "initguid.h"
#include "textserv.h"

/***********************************************************************
 * DllMain.
 */
#ifdef __REACTOS__
static BOOL register_classes(void)
{
    WNDCLASSW wcW;
    WNDCLASSA wcA;

    if (!GetClassInfoW( NULL, RICHEDIT_CLASS20W, &wcW )) return FALSE;
    wcW.style |= CS_GLOBALCLASS;
    wcW.hInstance = NULL;
    wcW.lpszClassName = MSFTEDIT_CLASS;
    if (!RegisterClassW( &wcW )) return FALSE;

    if (GetClassInfoA( NULL, RICHEDIT_CLASS20A, &wcA ))
    {
        wcA.style |= CS_GLOBALCLASS;
        wcA.hInstance = NULL;
        wcA.lpszClassName = "RichEdit50A";
        if (RegisterClassA( &wcA )) return TRUE;
    }

    UnregisterClassW( MSFTEDIT_CLASS, NULL );
    return FALSE;
}
#endif

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    static HMODULE richedit;

    switch(reason)
    {
    case DLL_PROCESS_ATTACH:
        /* explicitly load riched20 since it creates the window classes at dll attach time */
        richedit = LoadLibraryW( L"riched20.dll" );
        DisableThreadLibraryCalls(inst);
#ifdef __REACTOS__
        if (!richedit) return FALSE;
        if (!register_classes())
        {
            FreeLibrary( richedit );
            return FALSE;
        }
#endif
        break;
    case DLL_PROCESS_DETACH:
#ifdef __REACTOS__
        if (!reserved)
        {
            UnregisterClassW( MSFTEDIT_CLASS, NULL );
            UnregisterClassA( "RichEdit50A", NULL );
        }
#endif
        FreeLibrary( richedit );
        break;
    }
    return TRUE;
}
