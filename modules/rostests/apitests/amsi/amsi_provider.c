/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loads in place of an antimalware provider and hands its class requests to the test
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <windows.h>
#include <objbase.h>

typedef HRESULT (WINAPI *CLASS_OBJECT_HANDLER)(REFCLSID, REFIID, LPVOID *);

static CLASS_OBJECT_HANDLER ClassObjectHandler;

VOID
WINAPI
SetClassObjectHandler(CLASS_OBJECT_HANDLER Handler)
{
    ClassObjectHandler = Handler;
}

HRESULT
WINAPI
DllGetClassObject(REFCLSID ClassId, REFIID InterfaceId, LPVOID *Object)
{
    *Object = NULL;
    return ClassObjectHandler ? ClassObjectHandler(ClassId, InterfaceId, Object) : CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return S_FALSE;
}

BOOL
WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    return TRUE;
}
