/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The visual style hook is registered for the 32-bit processes of a 64-bit system too
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <hostcheck.h>
#include <string.h>

typedef struct
{
    DWORD m_size;
    LPCWSTR m_dllname1;
    LPCWSTR m_funname1;
    LPCWSTR m_dllname2;
    LPCWSTR m_funname2;
} USERAPIHOOKINFO, *PUSERAPIHOOKINFO;
typedef BOOL (WINAPI *PREGISTER_UAH)(PUSERAPIHOOKINFO puah);

static ULONG Registrations, Broadcasts;

static BOOL WINAPI Register(PUSERAPIHOOKINFO Info)
{
    Registrations++;
    HOST_CHECK(Info->m_size == sizeof(*Info));
    HOST_CHECK(Info->m_dllname1 != NULL && Info->m_funname1 != NULL);
    HOST_CHECK(Info->m_dllname2 != NULL && Info->m_funname2 != NULL);
    if (Info->m_dllname2 != NULL && Info->m_funname2 != NULL)
    {
        HOST_CHECK(!memcmp(Info->m_dllname1, Info->m_dllname2, sizeof(L"uxtheme.dll")));
        HOST_CHECK(!memcmp(Info->m_funname1, Info->m_funname2, sizeof(L"ThemeInitApiHook")));
    }
    return TRUE;
}

static HMODULE TestGetModuleHandleW(LPCWSTR Name) { (void)Name; return (HMODULE)1; }
static PVOID TestGetProcAddress(HMODULE Module, LPCSTR Name)
{
    HOST_CHECK(Module != NULL && !strcmp(Name, "RegisterUserApiHook"));
    return (PVOID)Register;
}
static void UXTHEME_broadcast_theme_changed(HWND Window, BOOL Active) { (void)Window; (void)Active; Broadcasts++; }

#define GetModuleHandleW TestGetModuleHandleW
#define GetProcAddress TestGetProcAddress
#include "theme_hook_bitness.h"

int main(void)
{
    HOST_CHECK(ThemeHooksInstall());
    HOST_CHECK(Registrations == 1 && Broadcasts == 1);
    return HOST_CHECK_DONE();
}
