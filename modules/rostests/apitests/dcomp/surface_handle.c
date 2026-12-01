/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test DCompositionCreateSurfaceHandle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <winternl.h>

#define COMPOSITIONOBJECT_READ       0x0001L
#define COMPOSITIONOBJECT_WRITE      0x0002L
#define COMPOSITIONOBJECT_ALL_ACCESS (COMPOSITIONOBJECT_READ | COMPOSITIONOBJECT_WRITE)

typedef HRESULT (WINAPI *PFN_CREATE_SURFACE_HANDLE)(DWORD, SECURITY_ATTRIBUTES *, HANDLE *);
typedef NTSTATUS (NTAPI *PFN_NT_CREATE_SURFACE_HANDLE)(POBJECT_ATTRIBUTES, ACCESS_MASK, PHANDLE);
typedef NTSTATUS (NTAPI *PFN_NT_QUERY_OBJECT)(HANDLE, OBJECT_INFORMATION_CLASS, PVOID, ULONG, PULONG);

static ULONG
GrantedAccess(HANDLE Handle)
{
    PFN_NT_QUERY_OBJECT Query = (PFN_NT_QUERY_OBJECT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
    PUBLIC_OBJECT_BASIC_INFORMATION Info;
    ULONG Length;

    if (!Query || !NT_SUCCESS(Query(Handle, ObjectBasicInformation, &Info, sizeof(Info), &Length)))
        return 0xdeadbeef;
    return Info.GrantedAccess;
}

static void
TestSystemCall(void)
{
    static const struct { ACCESS_MASK Requested, Granted; NTSTATUS Status; } Accesses[] =
    {
        { 0, 0, STATUS_SUCCESS }, { 1, 1, STATUS_SUCCESS }, { 2, 2, STATUS_SUCCESS }, { 3, 3, STATUS_SUCCESS },
        { 4, 0, STATUS_SUCCESS }, { 0x1f0003, 0x1f0003, STATUS_SUCCESS }, { 0x80000004, 0x20001, STATUS_SUCCESS },
        { GENERIC_ALL, 0xf0003, STATUS_SUCCESS }, { GENERIC_READ, 0x20001, STATUS_SUCCESS },
        { GENERIC_WRITE, 0x20002, STATUS_SUCCESS }, { MAXIMUM_ALLOWED, 0xf0003, STATUS_SUCCESS },
        { 0xffffffff, 0, STATUS_PRIVILEGE_NOT_HELD },
    };
    PFN_NT_CREATE_SURFACE_HANDLE Create;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Handle;
    DWORD Flags;
    NTSTATUS Status;
    ULONG Index;

    Create = (PFN_NT_CREATE_SURFACE_HANDLE)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtCreateCompositionSurfaceHandle");
    if (!Create)
    {
        skip("win32u does not export NtCreateCompositionSurfaceHandle\n");
        return;
    }

    Status = Create(NULL, 3, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "NULL handle pointer: 0x%lx\n", Status);
    Handle = (HANDLE)0xdeadbeef;
    Status = Create((POBJECT_ATTRIBUTES)8, 3, &Handle);
    ok(Status == STATUS_ACCESS_VIOLATION, "bad attributes pointer: 0x%lx\n", Status);
    ok(Handle == INVALID_HANDLE_VALUE, "bad attributes pointer: handle %p\n", Handle);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.Length = 1;
    Handle = (HANDLE)0xdeadbeef;
    Status = Create(&Attributes, 3, &Handle);
    ok(Status == STATUS_INVALID_PARAMETER, "bad attributes length: 0x%lx\n", Status);
    ok(Handle == INVALID_HANDLE_VALUE, "bad attributes length: handle %p\n", Handle);
    InitializeObjectAttributes(&Attributes, NULL, 0x4000, NULL, NULL);
    Handle = (HANDLE)0xdeadbeef;
    Status = Create(&Attributes, 3, &Handle);
    ok(Status == STATUS_INVALID_PARAMETER, "unknown attribute: 0x%lx\n", Status);
    ok(Handle == INVALID_HANDLE_VALUE, "unknown attribute: handle %p\n", Handle);

    for (Index = 0; Index < ARRAYSIZE(Accesses); Index++)
    {
        Handle = (HANDLE)0xdeadbeef;
        Status = Create(NULL, Accesses[Index].Requested, &Handle);
        ok(Status == Accesses[Index].Status, "access 0x%lx: 0x%lx\n", Accesses[Index].Requested, Status);
        if (!NT_SUCCESS(Status))
        {
            ok(Handle == NULL, "access 0x%lx: handle %p after a failure\n", Accesses[Index].Requested, Handle);
            continue;
        }
        ok(GrantedAccess(Handle) == Accesses[Index].Granted, "access 0x%lx: granted 0x%lx\n",
           Accesses[Index].Requested, GrantedAccess(Handle));
        ok(CloseHandle(Handle), "closing the handle failed: %lu\n", GetLastError());
    }

    InitializeObjectAttributes(&Attributes, NULL, OBJ_INHERIT, NULL, NULL);
    Handle = NULL;
    Status = Create(&Attributes, 3, &Handle);
    ok(Status == STATUS_SUCCESS, "inheritable handle: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Flags = 0;
        ok(GetHandleInformation(Handle, &Flags) && (Flags & HANDLE_FLAG_INHERIT), "inheritable handle flags 0x%lx\n", Flags);
        CloseHandle(Handle);
    }
}

static void
TraceObjectType(HANDLE Handle)
{
    BYTE Buffer[512] = { 0 };
    PPUBLIC_OBJECT_TYPE_INFORMATION Info = (PPUBLIC_OBJECT_TYPE_INFORMATION)Buffer;
    ULONG Length;

    ok(NT_SUCCESS(NtQueryObject(Handle, ObjectTypeInformation, Info, sizeof(Buffer), &Length)) &&
       Info->TypeName.Length == sizeof(L"DxgkCompositionObject") - sizeof(WCHAR) &&
       !memcmp(Info->TypeName.Buffer, L"DxgkCompositionObject", Info->TypeName.Length),
       "surface handle object type: %.*ls\n", Info->TypeName.Length / (int)sizeof(WCHAR), Info->TypeName.Buffer);
}

START_TEST(surface_handle)
{
    static const DWORD Accesses[] = { COMPOSITIONOBJECT_ALL_ACCESS, COMPOSITIONOBJECT_READ, COMPOSITIONOBJECT_WRITE };
    PFN_CREATE_SURFACE_HANDLE CreateSurfaceHandle;
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    HANDLE Handle, Duplicate;
    HMODULE Module;
    DWORD Flags, Index;
    HRESULT hr;

    Module = LoadLibraryW(L"dcomp.dll");
    CreateSurfaceHandle = Module ? (PFN_CREATE_SURFACE_HANDLE)GetProcAddress(Module, "DCompositionCreateSurfaceHandle") : NULL;
    if (!CreateSurfaceHandle)
    {
        skip("DCompositionCreateSurfaceHandle is not available\n");
        return;
    }

    hr = CreateSurfaceHandle(COMPOSITIONOBJECT_ALL_ACCESS, NULL, NULL);
    ok(hr == E_INVALIDARG, "NULL handle: 0x%lx\n", hr);

    Handle = (HANDLE)0xdeadbeef;
    hr = CreateSurfaceHandle(0, NULL, &Handle);
    ok(hr == S_OK, "no access: 0x%lx\n", hr);
    ok(SUCCEEDED(hr) ? Handle != NULL : Handle == NULL, "no access: handle %p\n", Handle);
    if (SUCCEEDED(hr))
        CloseHandle(Handle);

    Handle = (HANDLE)0xdeadbeef;
    hr = CreateSurfaceHandle(0x4, NULL, &Handle);
    ok(hr == S_OK, "unknown access bit: 0x%lx\n", hr);
    ok(SUCCEEDED(hr) ? Handle != NULL : Handle == NULL, "unknown access bit: handle %p\n", Handle);
    if (SUCCEEDED(hr))
        CloseHandle(Handle);

    for (Index = 0; Index < ARRAYSIZE(Accesses); Index++)
    {
        Handle = NULL;
        hr = CreateSurfaceHandle(Accesses[Index], NULL, &Handle);
        ok(hr == S_OK, "access 0x%lx: 0x%lx\n", Accesses[Index], hr);
        if (FAILED(hr))
        {
            ok(Handle == NULL, "access 0x%lx: handle %p after a failure\n", Accesses[Index], Handle);
            continue;
        }
        ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "access 0x%lx: handle %p\n", Accesses[Index], Handle);
        if (Index == 0)
            TraceObjectType(Handle);
        Flags = 0xdeadbeef;
        ok(GetHandleInformation(Handle, &Flags) && !(Flags & HANDLE_FLAG_INHERIT),
           "access 0x%lx: handle flags 0x%lx\n", Accesses[Index], Flags);
        ok(DuplicateHandle(GetCurrentProcess(), Handle, GetCurrentProcess(), &Duplicate, 0, FALSE, DUPLICATE_SAME_ACCESS),
           "DuplicateHandle failed: %lu\n", GetLastError());
        ok(CloseHandle(Duplicate), "closing the duplicate failed\n");
        ok(CloseHandle(Handle), "closing the handle failed: %lu\n", GetLastError());
    }

    Handle = NULL;
    hr = CreateSurfaceHandle(COMPOSITIONOBJECT_ALL_ACCESS, &Security, &Handle);
    ok(hr == S_OK, "inheritable handle: 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Flags = 0;
        ok(GetHandleInformation(Handle, &Flags) && (Flags & HANDLE_FLAG_INHERIT), "inheritable handle flags 0x%lx\n", Flags);
        CloseHandle(Handle);
    }

    FreeLibrary(Module);
    TestSystemCall();
}
