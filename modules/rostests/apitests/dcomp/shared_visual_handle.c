/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the shared composition handles of dcomp
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <winternl.h>

DEFINE_GUID(IID_AnyInspectable, 0xaf86e2e0, 0xb12d, 0x4c6a, 0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90);
DEFINE_GUID(IID_CompositionTarget, 0xeacdd04c, 0x117e, 0x4e17, 0x88, 0xf4, 0xd1, 0xb1, 0x2b, 0x0e, 0x3d, 0x89);

static DWORD GrantedAccess(HANDLE Handle)
{
    PUBLIC_OBJECT_BASIC_INFORMATION Information = { 0 };

    NtQueryObject(Handle, ObjectBasicInformation, &Information, sizeof(Information), NULL);
    return Information.GrantedAccess;
}

static void CheckTarget(const char *Name, HRESULT (WINAPI *CreateTarget)(HANDLE, IUnknown **), HANDLE Handle)
{
    IUnknown *Target = NULL, *Other = (IUnknown *)1;

    ok(CreateTarget(Handle, &Target) == S_OK && Target, "%s: no target\n", Name);
    if (!Target)
        return;
    ok_hex(IUnknown_QueryInterface(Target, &IID_AnyInspectable, (void **)&Other), E_NOINTERFACE);
    ok(!Other, "%s: a missing interface left %p\n", Name, Other);
    ok_hex(IUnknown_QueryInterface(Target, &IID_CompositionTarget, (void **)&Other), S_OK);
    ok(Other == Target, "%s: %p is not %p\n", Name, Other, Target);
    if (Other)
        IUnknown_Release(Other);
    ok_int(IUnknown_Release(Target), 0);
}

START_TEST(shared_visual_handle)
{
    HMODULE Module = LoadLibraryW(L"dcomp.dll");
    HRESULT (WINAPI *CreateTarget)(HANDLE, IUnknown **);
    HRESULT (WINAPI *CreateHandle)(HANDLE *);
    HANDLE First = NULL, Second = NULL, Event;
    IUnknown *Target;
    DWORD Flags = 77;

    CreateTarget = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(1038));
    CreateHandle = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(1040));
    ok(CreateTarget && CreateHandle, "an export by number is missing: %p %p\n", CreateTarget, CreateHandle);
    if (!CreateTarget || !CreateHandle)
        return;

    ok_hex(CreateHandle(NULL), E_INVALIDARG);
    ok_hex(CreateHandle(&First), S_OK);
    ok_hex(CreateHandle(&Second), S_OK);
    ok(First && Second && First != Second, "handles %p and %p\n", First, Second);
    ok_hex(GrantedAccess(First), 3);
    ok(GetHandleInformation(First, &Flags) && !Flags, "handle flags 0x%lx\n", Flags);

    Target = (IUnknown *)1;
    ok_hex(CreateTarget(NULL, &Target), E_INVALIDARG);
    ok(Target == (IUnknown *)1, "a refused call wrote %p\n", Target);
    ok_hex(CreateTarget(First, NULL), E_INVALIDARG);
    ok_hex(CreateTarget((HANDLE)0x1234, &Target), S_OK);
    ok(!Target, "a wrong handle gave %p\n", Target);

    CheckTarget("shared visual", CreateTarget, First);
    CheckTarget("shared visual again", CreateTarget, First);
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    CheckTarget("event", CreateTarget, Event);
    CloseHandle(Event);
    ok(CloseHandle(First), "error %lu\n", GetLastError());
    ok(CloseHandle(Second), "error %lu\n", GetLastError());
}
