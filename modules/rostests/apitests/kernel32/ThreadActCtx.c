/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the activation context of a thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

#define ok_result(Call, Expected, Error) \
    do \
    { \
        BOOL Result; \
        SetLastError(KEPT); \
        Result = (Call); \
        ok(Result == (Expected), #Call " gave %d\n", Result); \
        ok(GetLastError() == (Error), #Call ": error %lu\n", GetLastError()); \
    } while (0)

static WCHAR Path[MAX_PATH];

#define ISOLATION_AWARE 2
#define ACTIVE QUERY_ACTCTX_FLAG_USE_ACTIVE_ACTCTX
#define KEEP QUERY_ACTCTX_FLAG_NO_ADDREF

static HANDLE
CreateContext(void)
{
    static const CHAR Text[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"k32test\" version=\"1.0.0.0\"/>"
        "<file name=\"k32test.dll\"><windowClass>k32class</windowClass>"
        "<comClass clsid=\"{12345678-1234-1234-1234-111122223333}\"/></file></assembly>";
    ACTCTXW Request = { sizeof(Request) };
    HANDLE File, Context;
    DWORD Written;

    GetTempPathW(MAX_PATH, Path);
    wcscat(Path, L"k32test.manifest");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL);
    CloseHandle(File);
    Request.lpSource = Path;
    SetLastError(KEPT);
    Context = CreateActCtxW(&Request);
    ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    /* Only the first context of a process clears the last error */
    ok(GetLastError() == ERROR_SUCCESS, "error %lu\n", GetLastError());
    ReleaseActCtx(Context);
    SetLastError(KEPT);
    Context = CreateActCtxW(&Request);
    ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    return Context;
}

static void
Refused(const ACTCTXW *Request, DWORD Error)
{
    HANDLE Context;

    SetLastError(KEPT);
    Context = CreateActCtxW(Request);
    ok(Context == INVALID_HANDLE_VALUE, "context %p\n", Context);
    ok(GetLastError() == Error, "error %lu, expected %lu\n", GetLastError(), Error);
    if (Context != INVALID_HANDLE_VALUE)
        ReleaseActCtx(Context);
}

static void
CheckSearches(void)
{
    static const WCHAR Class[] = L"k32class";
    static const GUID Guid = { 0x12345678, 0x1234, 0x1234, { 0x12, 0x34, 0x11, 0x11, 0x22, 0x22, 0x33, 0x33 } }, Other = { 1 };
    ACTCTX_SECTION_KEYED_DATA Data;
    ULONG i, Error;

    for (i = 0; i < 33; i++)
    {
        ULONG Flags = i < 32 ? 1ul << i : 7;

        winetest_push_context("flags %lx", Flags);
        Error = Flags & ~7 ? ERROR_INVALID_PARAMETER : KEPT;
        memset(&Data, 0xcc, sizeof(Data));
        Data.cbSize = sizeof(Data);
        Data.hActCtx = NULL;
        ok_result(FindActCtxSectionStringW(Flags, NULL, 3, Class, &Data), Error == KEPT, Error);
        ok(!Data.hActCtx == !(Flags & 1), "context %p\n", Data.hActCtx);
        ok(Data.ulFlags == ((Flags & 2) ? 0 : 0xcccccccc), "flags %lx\n", Data.ulFlags);
        if (Data.hActCtx)
            ReleaseActCtx(Data.hActCtx);
        Data.hActCtx = NULL;
        ok_result(FindActCtxSectionGuid(Flags, NULL, 4, &Guid, &Data), Error == KEPT, Error);
        ok(!Data.hActCtx == !(Flags & 1), "context %p\n", Data.hActCtx);
        if (Data.hActCtx)
            ReleaseActCtx(Data.hActCtx);
        winetest_pop_context();
    }
    ok_result(FindActCtxSectionStringW(0, &Guid, 3, Class, &Data), FALSE, ERROR_SXS_SECTION_NOT_FOUND);
    ok_result(FindActCtxSectionStringW(8, &Guid, 3, Class, &Data), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionStringW(0, NULL, 3, NULL, &Data), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionStringW(0, NULL, 3, Class, NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionStringW(0, NULL, 3, L"no", &Data), FALSE, ERROR_SXS_KEY_NOT_FOUND);
    ok_result(FindActCtxSectionStringW(0, NULL, 99, Class, &Data), FALSE, ERROR_SXS_SECTION_NOT_FOUND);
    ok_result(FindActCtxSectionGuid(0, &Guid, 4, &Guid, &Data), FALSE, ERROR_SXS_SECTION_NOT_FOUND);
    ok_result(FindActCtxSectionGuid(0, &Guid, 4, NULL, &Data), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionGuid(0, NULL, 4, &Guid, NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionGuid(0, NULL, 4, &Other, &Data), FALSE, ERROR_SXS_KEY_NOT_FOUND);
    Data.cbSize = 56;
    ok_result(FindActCtxSectionStringW(0, NULL, 3, Class, &Data), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(FindActCtxSectionGuid(0, NULL, 4, &Guid, &Data), FALSE, ERROR_INVALID_PARAMETER);
}

static void
CheckRequests(void)
{
    static const struct
    {
        DWORD Flags;
        ULONG Size;
    } Fields[] =
    {
        { 0, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpSource) },
        { ACTCTX_FLAG_PROCESSOR_ARCHITECTURE_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, wProcessorArchitecture) },
        { ACTCTX_FLAG_LANGID_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, wLangId) },
        { ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpAssemblyDirectory) },
        { ACTCTX_FLAG_APPLICATION_NAME_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, lpApplicationName) },
        { ACTCTX_FLAG_HMODULE_VALID, RTL_SIZEOF_THROUGH_FIELD(ACTCTXW, hModule) }
    };
    WCHAR Directory[MAX_PATH];
    SYSTEM_INFO System;
    ACTCTXW Full = { sizeof(Full) }, Request;
    HANDLE Context;
    ULONG i;

    GetTempPathW(MAX_PATH, Directory);
    GetNativeSystemInfo(&System);
    Full.lpSource = Path;
    Full.wProcessorArchitecture = System.wProcessorArchitecture;
    Full.wLangId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    Full.lpAssemblyDirectory = Directory;
    Full.lpApplicationName = L"app";

    for (i = 0; i < RTL_NUMBER_OF(Fields); i++)
    {
        winetest_push_context("flags %lx", Fields[i].Flags);
        Request = Full;
        Request.dwFlags = Fields[i].Flags;
        Request.cbSize = Fields[i].Size - 2;
        Refused(&Request, ERROR_INVALID_PARAMETER);
        Request.cbSize = Fields[i].Size;
        SetLastError(KEPT);
        Context = CreateActCtxW(&Request);
        ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
        ok(GetLastError() == ((Fields[i].Flags & ACTCTX_FLAG_LANGID_VALID) ? ERROR_SUCCESS : KEPT), "error %lu\n", GetLastError());
        ReleaseActCtx(Context);
        winetest_pop_context();
    }
    for (i = 8; i < 32; i++)
    {
        winetest_push_context("flag %lu", i);
        Request = Full;
        Request.dwFlags = 1ul << i;
        Refused(&Request, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    Request = Full;
    Request.lpSource = NULL;
    Refused(&Request, ERROR_INVALID_PARAMETER);
    Request = Full;
    Request.dwFlags = ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID;
    Request.lpAssemblyDirectory = NULL;
    Refused(&Request, ERROR_INVALID_PARAMETER);
    Request.lpAssemblyDirectory = L"";
    Refused(&Request, ERROR_INVALID_PARAMETER);
    Request = Full;
    Request.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
    Refused(&Request, ERROR_INVALID_PARAMETER);
    Request = Full;
    Request.lpSource = L"";
    Refused(&Request, ERROR_NOT_ENOUGH_MEMORY);
    Request.dwFlags = ACTCTX_FLAG_SOURCE_IS_ASSEMBLYREF;
    Refused(&Request, ERROR_INVALID_PARAMETER);
    Request.lpSource = L"nosuch";
    Refused(&Request, ERROR_SXS_CANT_GEN_ACTCTX);
    Request.lpSource = NULL;
    Request.dwFlags = ACTCTX_FLAG_HMODULE_VALID;
    Refused(&Request, ERROR_SXS_CANT_GEN_ACTCTX);

    for (i = 0; i < 16; i++)
    {
        winetest_push_context("processor %lu", i);
        Request = Full;
        Request.dwFlags = ACTCTX_FLAG_PROCESSOR_ARCHITECTURE_VALID;
        Request.wProcessorArchitecture = i < 15 ? i : PROCESSOR_ARCHITECTURE_UNKNOWN;
        if (Request.wProcessorArchitecture != Full.wProcessorArchitecture && i < 15)
        {
            Refused(&Request, ERROR_INVALID_PARAMETER);
        }
        else
        {
            Context = CreateActCtxW(&Request);
            ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
            ReleaseActCtx(Context);
        }
        winetest_pop_context();
    }
}

/* A DLL gets a context of its own from the manifest for its imports, and from no other */
static void
CheckModules(void)
{
    static const CHAR Text[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"k32dll\" version=\"1.0.0.0\"/></assembly>";
    ACTIVATION_CONTEXT_BASIC_INFORMATION Basic;
    WCHAR Source[MAX_PATH], Target[MAX_PATH];
    HMODULE Module;
    HANDLE Update;
    SIZE_T Size;
    ULONG i;

    GetSystemDirectoryW(Source, MAX_PATH);
    wcscat(Source, L"\\version.dll");
    for (i = 0; i < 4; i++)
    {
        winetest_push_context("manifest %lu", i);
        GetTempPathW(MAX_PATH, Target);
        StringCchPrintfW(Target + wcslen(Target), 20, L"k32ctx%lu.dll", i);
        ok(CopyFileW(Source, Target, FALSE), "error %lu\n", GetLastError());
        if (i)
        {
            Update = BeginUpdateResourceW(Target, FALSE);
            ok(UpdateResourceW(Update, (PCWSTR)24, (PCWSTR)(ULONG_PTR)i, 0x409, (PVOID)Text, sizeof(Text) - 1), "error %lu\n", GetLastError());
            ok(EndUpdateResourceW(Update, FALSE), "error %lu\n", GetLastError());
        }
        Module = LoadLibraryW(Target);
        ok(Module != NULL, "error %lu\n", GetLastError());
        Basic.hActCtx = INVALID_HANDLE_VALUE;
        ok(QueryActCtxW(QUERY_ACTCTX_FLAG_ACTCTX_IS_HMODULE, Module, NULL, ActivationContextBasicInformation, &Basic, sizeof(Basic), &Size),
           "error %lu\n", GetLastError());
        ok(!Basic.hActCtx == (i != ISOLATION_AWARE), "context %p\n", Basic.hActCtx);
        ReleaseActCtx(Basic.hActCtx);
        FreeLibrary(Module);
        DeleteFileW(Target);
        winetest_pop_context();
    }
}

START_TEST(ThreadActCtx)
{
    HANDLE Context = CreateContext(), Current;
    ACTIVATION_CONTEXT_BASIC_INFORMATION Basic;
    ULONG_PTR Cookie = 0;
    SIZE_T Size;
    ULONG Index = 1, i;
    static DECLSPEC_ALIGN(16) UCHAR Buffer[4096];
    static const struct
    {
        ULONG Flags;
        ULONG Class;
        BOOL SubInstance;
    } Bad[] =
    {
        { 0, 0 }, { 0, 7 }, { 0, 5, TRUE }, { 0, 6, TRUE }, { 1, 1 }, { 6, 1 }, { 9, 1 }, { 0x12, 1 }, { 0x20, 1 }, { ACTIVE | 8, 1 }, { ACTIVE | 0x10, 1 },
        { 0x18, 1 }, { KEEP, 0 }, { KEEP, 2 }, { KEEP, 3, TRUE }, { KEEP, 4, TRUE }, { KEEP, 7 }, { KEEP | ACTIVE, 2 }, { ACTIVE, 7 }
    };

    const struct
    {
        ULONG Flags;
        HANDLE Handle;
    } Good[] =
    {
        { 1, NULL }, { 4, NULL }, { 5, NULL }, { 2, GetModuleHandleW(NULL) }, { 8, GetModuleHandleW(NULL) }, { 10, GetModuleHandleW(NULL) },
        { 3, (HANDLE)CreateContext }, { 0x10, (HANDLE)CreateContext }, { 0x13, (HANDLE)CreateContext }
    };

    if (Context == INVALID_HANDLE_VALUE)
        return;
    CheckRequests();
    CheckModules();
    DeleteFileW(Path);

    ok_result(GetCurrentActCtx(NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(ActivateActCtx(Context, NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(DeactivateActCtx(0, 0), TRUE, KEPT);
    ok_result(DeactivateActCtx(DEACTIVATE_ACTCTX_FLAG_FORCE_EARLY_DEACTIVATION, 0), TRUE, KEPT);
    ok_result(ActivateActCtx(INVALID_HANDLE_VALUE, &Cookie), FALSE, ERROR_INVALID_PARAMETER);

    Current = INVALID_HANDLE_VALUE;
    ok_result(GetCurrentActCtx(&Current), TRUE, KEPT);
    ok(Current == NULL, "context %p\n", Current);

    ok_result(ActivateActCtx(Context, &Cookie), TRUE, KEPT);
    ok(Cookie != 0, "no cookie\n");
    CheckSearches();
    ok_result(GetCurrentActCtx(&Current), TRUE, KEPT);
    ok(Current == Context, "context %p, expected %p\n", Current, Context);
    ReleaseActCtx(Current);
    ok_result(DeactivateActCtx(2, Cookie), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(GetCurrentActCtx(&Current), TRUE, KEPT);
    ok(Current == Context, "context %p, expected %p\n", Current, Context);
    ReleaseActCtx(Current);

    Size = 0;
    ok_result(QueryActCtxW(QUERY_ACTCTX_FLAG_USE_ACTIVE_ACTCTX, NULL, NULL, ActivationContextBasicInformation, &Basic, sizeof(Basic),
                           &Size), TRUE, KEPT);
    ok(Size == sizeof(Basic) && Basic.hActCtx == Context, "size %Iu, context %p\n", (size_t)Size, Basic.hActCtx);
    ReleaseActCtx(Basic.hActCtx);
    ok_result(QueryActCtxW(0, Context, NULL, ActivationContextBasicInformation, NULL, 0, &Size), FALSE, ERROR_INSUFFICIENT_BUFFER);
    ok(Size == sizeof(Basic), "size %Iu\n", (size_t)Size);
    ok_result(QueryActCtxW(0, Context, NULL, 99, &Basic, sizeof(Basic), &Size), FALSE, ERROR_INVALID_PARAMETER);

    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
    {
        winetest_push_context("flags %lx, class %lu", Bad[i].Flags, Bad[i].Class);
        Size = 99;
        ok_result(QueryActCtxW(Bad[i].Flags, (Bad[i].Flags & ACTIVE) ? NULL : Context, Bad[i].SubInstance ? &Index : NULL, Bad[i].Class,
                               Buffer, sizeof(Buffer), &Size), FALSE, ERROR_INVALID_PARAMETER);
        ok(Size == 0, "size %Iu\n", (size_t)Size);
        winetest_pop_context();
    }

    for (i = 0; i < RTL_NUMBER_OF(Good); i++)
    {
        winetest_push_context("flags %lx", Good[i].Flags);
        Size = 0;
        ok_result(QueryActCtxW(Good[i].Flags, Good[i].Handle, NULL, ActivationContextBasicInformation, &Basic, sizeof(Basic), &Size),
                  TRUE, KEPT);
        ok(Size == sizeof(Basic), "size %Iu\n", (size_t)Size);
        ok(Basic.hActCtx == (Good[i].Handle ? NULL : Context), "context %p\n", Basic.hActCtx);
        ReleaseActCtx(Basic.hActCtx);
        winetest_pop_context();
    }
    ok_result(QueryActCtxW(8, Context, NULL, 1, &Basic, sizeof(Basic), &Size), FALSE, ERROR_MOD_NOT_FOUND);
    ok_result(QueryActCtxW(8, (PVOID)CreateContext, NULL, 1, &Basic, sizeof(Basic), &Size), FALSE, ERROR_MOD_NOT_FOUND);
    ok_result(QueryActCtxW(0x10, NULL, NULL, 1, &Basic, sizeof(Basic), &Size), FALSE, ERROR_INVALID_PARAMETER);

    ok_result(DeactivateActCtx(0, Cookie), TRUE, KEPT);
    ok_result(GetCurrentActCtx(&Current), TRUE, KEPT);
    ok(Current == NULL, "context %p\n", Current);

    ok_result(ZombifyActCtx(NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(ZombifyActCtx(INVALID_HANDLE_VALUE), FALSE, ERROR_INVALID_PARAMETER);
    ok_result(ZombifyActCtx(Context), TRUE, KEPT);
    AddRefActCtx(Context);
    ReleaseActCtx(Context);
    ReleaseActCtx(Context);
}
