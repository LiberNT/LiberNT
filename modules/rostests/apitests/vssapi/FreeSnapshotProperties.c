/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for VssFreeSnapshotProperties(Internal)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <vss.h>

typedef void (WINAPI *FREE_PROPERTIES)(VSS_SNAPSHOT_PROP *);

static void *Freed[16];
static ULONG FreedCount;

static HRESULT WINAPI Spy_QueryInterface(IMallocSpy *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMallocSpy))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Spy_AddRef(IMallocSpy *iface) { return 2; }
static ULONG WINAPI Spy_Release(IMallocSpy *iface) { return 1; }
static SIZE_T WINAPI Spy_PreAlloc(IMallocSpy *iface, SIZE_T size) { return size; }
static void *WINAPI Spy_PostAlloc(IMallocSpy *iface, void *ptr) { return ptr; }

static void *WINAPI Spy_PreFree(IMallocSpy *iface, void *ptr, BOOL spyed)
{
    if (ptr && FreedCount < RTL_NUMBER_OF(Freed))
        Freed[FreedCount++] = ptr;
    return ptr;
}

static void WINAPI Spy_PostFree(IMallocSpy *iface, BOOL spyed) { }
static SIZE_T WINAPI Spy_PreRealloc(IMallocSpy *iface, void *ptr, SIZE_T size, void **out, BOOL spyed)
{
    *out = ptr;
    return size;
}
static void *WINAPI Spy_PostRealloc(IMallocSpy *iface, void *ptr, BOOL spyed) { return ptr; }
static void *WINAPI Spy_PreGetSize(IMallocSpy *iface, void *ptr, BOOL spyed) { return ptr; }
static SIZE_T WINAPI Spy_PostGetSize(IMallocSpy *iface, SIZE_T size, BOOL spyed) { return size; }
static void *WINAPI Spy_PreDidAlloc(IMallocSpy *iface, void *ptr, BOOL spyed) { return ptr; }
static int WINAPI Spy_PostDidAlloc(IMallocSpy *iface, void *ptr, BOOL spyed, int actual) { return actual; }
static void WINAPI Spy_PreHeapMinimize(IMallocSpy *iface) { }
static void WINAPI Spy_PostHeapMinimize(IMallocSpy *iface) { }

static IMallocSpyVtbl SpyVtbl =
{
    Spy_QueryInterface, Spy_AddRef, Spy_Release, Spy_PreAlloc, Spy_PostAlloc, Spy_PreFree, Spy_PostFree,
    Spy_PreRealloc, Spy_PostRealloc, Spy_PreGetSize, Spy_PostGetSize, Spy_PreDidAlloc, Spy_PostDidAlloc,
    Spy_PreHeapMinimize, Spy_PostHeapMinimize
};

static IMallocSpy Spy = { &SpyVtbl };

static WCHAR *Duplicate(PCWSTR String)
{
    WCHAR *Copy = CoTaskMemAlloc((wcslen(String) + 1) * sizeof(WCHAR));

    wcscpy(Copy, String);
    return Copy;
}

static BOOL WasFreed(void *Pointer)
{
    ULONG Index;

    for (Index = 0; Index < FreedCount; Index++)
        if (Freed[Index] == Pointer)
            return TRUE;
    return FALSE;
}

static
VOID
TestFree(
    _In_ PCSTR What,
    _In_ FREE_PROPERTIES FreeProperties)
{
    VSS_SNAPSHOT_PROP Properties, Before;
    void *Strings[5];
    ULONG Index;

    memset(&Properties, 0x5a, sizeof(Properties));
    Properties.m_pwszSnapshotDeviceObject = Duplicate(L"device");
    Properties.m_pwszOriginalVolumeName = Duplicate(L"volume");
    Properties.m_pwszOriginatingMachine = Duplicate(L"origin");
    Properties.m_pwszServiceMachine = Duplicate(L"service");
    Properties.m_pwszExposedName = NULL;
    Properties.m_pwszExposedPath = Duplicate(L"path");
    Strings[0] = Properties.m_pwszSnapshotDeviceObject;
    Strings[1] = Properties.m_pwszOriginalVolumeName;
    Strings[2] = Properties.m_pwszOriginatingMachine;
    Strings[3] = Properties.m_pwszServiceMachine;
    Strings[4] = Properties.m_pwszExposedPath;
    Before = Properties;

    FreedCount = 0;
    FreeProperties(&Properties);
    ok(FreedCount == 5, "%s: %lu frees\n", What, FreedCount);
    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
        ok(WasFreed(Strings[Index]), "%s: string %lu was not freed\n", What, Index);
    ok(!memcmp(&Properties, &Before, sizeof(Properties)), "%s: the structure changed\n", What);
}

START_TEST(FreeSnapshotProperties)
{
    HMODULE Vssapi = LoadLibraryW(L"vssapi.dll");
    FREE_PROPERTIES Internal, Plain;
    HRESULT hr;

    ok(Vssapi != NULL, "vssapi.dll is missing\n");
    if (!Vssapi)
        return;
    Internal = (FREE_PROPERTIES)GetProcAddress(Vssapi, "VssFreeSnapshotPropertiesInternal");
    Plain = (FREE_PROPERTIES)GetProcAddress(Vssapi, "VssFreeSnapshotProperties");
    ok(Internal && Plain, "missing exports\n");
    if (!Internal || !Plain)
        return;
    CoInitialize(NULL);
    hr = CoRegisterMallocSpy(&Spy);
    ok(hr == S_OK, "CoRegisterMallocSpy: %lx\n", hr);
    TestFree("VssFreeSnapshotPropertiesInternal", Internal);
    TestFree("VssFreeSnapshotProperties", Plain);
    FreedCount = 0;
    Internal(NULL);
    ok(FreedCount == 0, "NULL: %lu frees\n", FreedCount);
    CoRevokeMallocSpy();
    CoUninitialize();
}
