/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the parameters and statuses of the activation context functions of ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEEP RTL_QUERY_ACTIVATION_CONTEXT_FLAG_NO_ADDREF

static const GUID Clsid = { 0x12345678, 0x1234, 0x1234, { 0x12, 0x34, 0x11, 0x11, 0x22, 0x22, 0x33, 0x33 } };
static const GUID OtherGuid = { 1 };
static DECLSPEC_ALIGN(16) UCHAR Buffer[4096];

static NTSTATUS (NTAPI *pFindGuid)(ULONG, const GUID *, ULONG, const GUID *, PVOID);
static NTSTATUS (NTAPI *pSettings)(ULONG, HANDLE, PCWSTR, PCWSTR, PWSTR, SIZE_T, SIZE_T *);

static HANDLE
CreateContext(void)
{
    static const CHAR Text[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"k32rtl\" version=\"1.0.0.0\"/>"
        "<file name=\"k32rtl.dll\"><comClass clsid=\"{12345678-1234-1234-1234-111122223333}\"/></file>"
        "<application xmlns=\"urn:schemas-microsoft-com:asm.v3\"><windowsSettings>"
        "<dpiAware xmlns=\"http://schemas.microsoft.com/SMI/2005/WindowsSettings\">true</dpiAware>"
        "</windowsSettings></application></assembly>";
    ACTCTXW Request = { sizeof(Request) };
    WCHAR Path[MAX_PATH];
    HANDLE File, Context;
    DWORD Written;

    GetTempPathW(MAX_PATH, Path);
    wcscat(Path, L"k32rtl.manifest");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL);
    CloseHandle(File);
    Request.lpSource = Path;
    Context = CreateActCtxW(&Request);
    ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    DeleteFileW(Path);
    return Context;
}

static NTSTATUS
Query(ULONG Flags, HANDLE Context, PVOID SubInstance, ULONG Class, PVOID Data, SIZE_T Length, SIZE_T *Required)
{
    if (Required)
        *Required = 99;
    return RtlQueryInformationActivationContext(Flags, Context, SubInstance, Class, Data, Length, Required);
}

static void
TestQuery(HANDLE Context)
{
    HANDLE Module = GetModuleHandleW(NULL), Address = (HANDLE)TestQuery;
    SIZE_T Size;
    ULONG i, Class, Index = 0;
    const struct
    {
        ULONG Flags;
        NTSTATUS None, Other, Image, Inside;
    } Lookups[] =
    {
        { 1, STATUS_SUCCESS, STATUS_INVALID_PARAMETER_2, STATUS_INVALID_PARAMETER_2, STATUS_INVALID_PARAMETER_2 },
        { 2, STATUS_INVALID_PARAMETER_2, STATUS_DLL_NOT_FOUND, STATUS_SUCCESS, STATUS_DLL_NOT_FOUND },
        { 3, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1 },
        { 4, STATUS_INVALID_PARAMETER_2, STATUS_DLL_NOT_FOUND, STATUS_SUCCESS, STATUS_SUCCESS },
        { 5, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1 },
        { 6, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1 },
        { 8, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1 },
        { 0x10, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1, STATUS_INVALID_PARAMETER_1 }
    };

    for (i = 0; i < 2 * RTL_NUMBER_OF(Lookups); i++)
    {
        ULONG Row = i / 2, Flags = Lookups[Row].Flags | ((i & 1) ? KEEP : 0);

        winetest_push_context("flags %lx", Flags);
        ok_hex(Query(Flags, NULL, NULL, 1, Buffer, sizeof(Buffer), &Size), Lookups[Row].None);
        ok(Size == (Lookups[Row].None ? 0 : sizeof(ACTIVATION_CONTEXT_BASIC_INFORMATION)), "size %Iu\n", (size_t)Size);
        ok_hex(Query(Flags, Context, NULL, 1, Buffer, sizeof(Buffer), &Size), Lookups[Row].Other);
        ok_hex(Query(Flags, Module, NULL, 1, Buffer, sizeof(Buffer), &Size), Lookups[Row].Image);
        ok_hex(Query(Flags, Address, NULL, 1, Buffer, sizeof(Buffer), &Size), Lookups[Row].Inside);
        winetest_pop_context();
    }

    for (Class = 0; Class < 10; Class++)
    {
        BOOL Known = Class >= 1 && Class <= 7;

        winetest_push_context("class %lu", Class);
        ok_hex(Query(KEEP, Context, Class == 3 ? &Index : NULL, Class, Buffer, sizeof(Buffer), &Size),
               (Class == 1 || Class == 5 || Class == 6) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_1);
        ok_hex(Query(0, Context, &Index, Class, NULL, 64, &Size), Known ? STATUS_INVALID_PARAMETER_4 : STATUS_INVALID_PARAMETER_3);
        ok(Size == 0, "size %Iu\n", (size_t)Size);
        ok_hex(Query(0, Context, &Index, Class, NULL, 0, NULL), Known ? STATUS_INVALID_PARAMETER_6 : STATUS_INVALID_PARAMETER_3);
        ok_hex(Query(1, Context, NULL, Class, Buffer, sizeof(Buffer), &Size),
               Known ? STATUS_INVALID_PARAMETER_2 : STATUS_INVALID_PARAMETER_3);
        if (Known && Class != 4)
        {
            ok_hex(Query(0, Context, &Index, Class, NULL, 0, &Size), STATUS_BUFFER_TOO_SMALL);
            ok(Size != 0, "no size\n");
            ok_hex(Query(0, Context, &Index, Class, Buffer, sizeof(Buffer), NULL), STATUS_SUCCESS);
        }
        winetest_pop_context();
    }

    *(PULONG)Buffer = 0xcccccccc;
    ok_hex(Query(0, Context, NULL, 7, Buffer, sizeof(ULONG), &Size), STATUS_SUCCESS);
    ok(Size == sizeof(ULONG), "size %Iu\n", (size_t)Size);
    ok_long(*(PULONG)Buffer, 0);
}

static void
TestFind(HANDLE Context)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"k32rtl.dll"), Unknown = RTL_CONSTANT_STRING(L"no"), Empty = { 0 };
    const ULONG Full = RTL_SIZEOF_THROUGH_FIELD(ACTCTX_SECTION_KEYED_DATA, AssemblyMetadata);
    PACTIVATION_CONTEXT_DATA_ASSEMBLY_INFORMATION Information;
    ACTCTX_SECTION_KEYED_DATA Data;
    ULONG Flags, Size, Kind, Needed;
    NTSTATUS Status, Expected;

    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Flags = 0; Flags < 10; Flags++)
        {
            Needed = (Flags & 4) ? Full : (Flags & 2) ? RTL_SIZEOF_THROUGH_FIELD(ACTCTX_SECTION_KEYED_DATA, ulFlags) :
                                                        FIELD_OFFSET(ACTCTX_SECTION_KEYED_DATA, ulAssemblyRosterIndex);
            for (Size = Needed - 4; Size <= Needed; Size += 4)
            {
                winetest_push_context("%s flags %lx size %lu", Kind ? "guid" : "string", Flags, Size);
                memset(&Data, 0xcc, sizeof(Data));
                Data.cbSize = Size;
                Expected = Size < Needed || Flags > 7 ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
                Status = Kind ? pFindGuid(Flags, NULL, 4, &Clsid, &Data) : RtlFindActivationContextSectionString(Flags, NULL, 2, &Name, &Data);
                ok_hex(Status, Expected);
                if (!Status && (Flags & 2))
                    ok_long(Data.ulFlags, 0);
                if (!Status && (Flags & 1))
                {
                    ok(Data.hActCtx == Context, "context %p\n", Data.hActCtx);
                    RtlReleaseActivationContext(Data.hActCtx);
                }
                if (!Status && (Flags & 4))
                {
                    Information = Data.AssemblyMetadata.lpInformation;
                    ok((PUCHAR)Information > (PUCHAR)Data.AssemblyMetadata.lpSectionBase &&
                       (PUCHAR)(Information + 1) <= (PUCHAR)Data.AssemblyMetadata.lpSectionBase + Data.AssemblyMetadata.ulSectionLength,
                       "information %p, section %p length %lx\n", Information, Data.AssemblyMetadata.lpSectionBase,
                       Data.AssemblyMetadata.ulSectionLength);
                    ok_long(Data.AssemblyMetadata.ulSectionGlobalDataLength, 0);
                    ok_long(Information->Size, sizeof(*Information));
                    ok_long(Information->Flags & 1, 1);
                    ok(!wcsncmp((PWSTR)((PUCHAR)Data.AssemblyMetadata.lpSectionBase + Information->EncodedAssemblyIdentityOffset),
                                L"k32rtl,type=\"win32\",version=\"1.0.0.0\"", Information->EncodedAssemblyIdentityLength / sizeof(WCHAR)),
                       "another identity\n");
                }
                winetest_pop_context();
            }
        }
    }

    Data.cbSize = sizeof(Data);
    ok_hex(RtlFindActivationContextSectionString(0, NULL, 2, &Unknown, &Data), STATUS_SXS_KEY_NOT_FOUND);
    ok_hex(RtlFindActivationContextSectionString(0, NULL, 2, &Empty, &Data), STATUS_SXS_KEY_NOT_FOUND);
    ok_hex(RtlFindActivationContextSectionString(0, NULL, 2, NULL, &Data), STATUS_INVALID_PARAMETER);
    ok_hex(RtlFindActivationContextSectionString(0, NULL, 2, &Name, NULL), STATUS_SUCCESS);
    ok_hex(RtlFindActivationContextSectionString(1, NULL, 2, &Name, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(RtlFindActivationContextSectionString(2, NULL, 2, &Name, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(RtlFindActivationContextSectionString(0, &OtherGuid, 2, &Name, &Data), STATUS_SXS_SECTION_NOT_FOUND);
    ok_hex(RtlFindActivationContextSectionString(0, NULL, 99, &Name, &Data), STATUS_SXS_SECTION_NOT_FOUND);
    ok_hex(pFindGuid(0, NULL, 4, &OtherGuid, &Data), STATUS_SXS_KEY_NOT_FOUND);
    ok_hex(pFindGuid(0, NULL, 4, NULL, &Data), STATUS_INVALID_PARAMETER);
    ok_hex(pFindGuid(0, NULL, 4, &Clsid, NULL), STATUS_SUCCESS);
    ok_hex(pFindGuid(1, NULL, 4, &Clsid, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(pFindGuid(0, &OtherGuid, 4, &Clsid, &Data), STATUS_SXS_SECTION_NOT_FOUND);
}

static void
TestSettings(HANDLE Context)
{
    static const PCWSTR Spaces[] = { NULL, L"http://schemas.microsoft.com/SMI/2005/WindowsSettings", L"bad", L"" };
    static const PCWSTR Names[] = { L"dpiAware", NULL, L"zzz", L"" };
    WCHAR Value[16];
    ULONG Flags, Space, Name;
    SIZE_T Size;
    BOOL Found, Valid;

    for (Flags = 0; Flags < 3; Flags++)
    {
        for (Space = 0; Space < RTL_NUMBER_OF(Spaces); Space++)
        {
            for (Name = 0; Name < RTL_NUMBER_OF(Names); Name++)
            {
                winetest_push_context("flags %lu space %lu name %lu", Flags, Space, Name);
                Found = Space < 2 && !Name;
                Size = 99;
                ok_hex(pSettings(Flags, Context, Spaces[Space], Names[Name], Value, RTL_NUMBER_OF(Value), &Size),
                       Found ? STATUS_SUCCESS : STATUS_SXS_KEY_NOT_FOUND);
                ok(Size == (Found ? 5 : 99), "size %Iu\n", (size_t)Size);
                if (Found)
                    ok(!wcscmp(Value, L"true"), "value %S\n", Value);

                Valid = !Flags && Space < 2 && Names[Name];
                Size = 99;
                SetLastError(0xdead);
                ok_int(QueryActCtxSettingsW(Flags, Context, Spaces[Space], Names[Name], Value, RTL_NUMBER_OF(Value), &Size), Valid && Found);
                ok_long(GetLastError(), !Valid ? ERROR_INVALID_PARAMETER : Found ? 0xdead : ERROR_SXS_KEY_NOT_FOUND);
                ok(Size == (Valid && Found ? 5 : 0), "size %Iu\n", (size_t)Size);
                winetest_pop_context();
            }
        }
    }
    ok_hex(pSettings(0, Context, NULL, L"dpiAware", NULL, 0, &Size), STATUS_BUFFER_TOO_SMALL);
    ok(Size == 5, "size %Iu\n", (size_t)Size);
    ok_hex(pSettings(0, Context, NULL, L"dpiAware", Value, RTL_NUMBER_OF(Value), NULL), STATUS_SUCCESS);
}

/* The source of a context can be the identity of a shared assembly */
static void
TestReferences(void)
{
#if defined(_M_ARM64)
#define MACHINE L"arm64"
#elif defined(_M_AMD64)
#define MACHINE L"amd64"
#else
#define MACHINE L"x86"
#endif
    static const PCWSTR Parts[] =
    {
        L",version=\"6.0.0.0\"", L",type=\"win32\"", L",publicKeyToken=\"6595b64144ccf1df\"", L",processorArchitecture=\"" MACHINE L"\"",
        L",language=\"*\""
    };
    static const struct
    {
        PCWSTR Source;
        DWORD Error;
    } Others[] =
    {
        { L"Microsoft.Windows.Common-Controls,processorArchitecture=\"" MACHINE L"\",publicKeyToken=\"6595B64144CCF1DF\",type=\"win32\",version=\"6.0.0.0\"", ERROR_SUCCESS },
        { L"nosuch,version=\"6.0.0.0\",type=\"win32\",publicKeyToken=\"6595b64144ccf1df\",processorArchitecture=\"" MACHINE L"\"", ERROR_SXS_CANT_GEN_ACTCTX },
        { L"nosuch", ERROR_SXS_CANT_GEN_ACTCTX }, { L",", ERROR_SXS_CANT_GEN_ACTCTX }, { L"nosuch,version=\"6.0", ERROR_SXS_CANT_GEN_ACTCTX },
        { L"", ERROR_INVALID_PARAMETER }
    };
    PACTIVATION_CONTEXT_DETAILED_INFORMATION Detailed = (PVOID)Buffer;
    ACTCTXW Request = { sizeof(Request), ACTCTX_FLAG_SOURCE_IS_ASSEMBLYREF };
    WCHAR Source[400];
    HANDLE Context;
    ULONG Mask, i;

    Request.lpSource = Source;
    for (Mask = 0; Mask < 32 + RTL_NUMBER_OF(Others); Mask++)
    {
        DWORD Error = Mask == 15 ? ERROR_SUCCESS : ERROR_SXS_CANT_GEN_ACTCTX;

        winetest_push_context("reference %lu", Mask);
        if (Mask < 32)
        {
            wcscpy(Source, L"Microsoft.Windows.Common-Controls");
            for (i = 0; i < RTL_NUMBER_OF(Parts); i++)
            {
                if (Mask & (1 << i))
                    wcscat(Source, Parts[i]);
            }
        }
        else
        {
            wcscpy(Source, Others[Mask - 32].Source);
            Error = Others[Mask - 32].Error;
        }
        SetLastError(0xdead);
        Context = CreateActCtxW(&Request);
        ok((Context != INVALID_HANDLE_VALUE) == (Error == ERROR_SUCCESS), "context %p, error %lu\n", Context, GetLastError());
        if (Error)
            ok_long(GetLastError(), Error);
        if (Context != INVALID_HANDLE_VALUE)
        {
            ok_hex(RtlQueryInformationActivationContext(0, Context, NULL, ActivationContextDetailedInformation, Buffer, sizeof(Buffer), NULL),
                   STATUS_SUCCESS);
            ok(Detailed->ulAssemblyCount >= 1, "%lu assemblies\n", Detailed->ulAssemblyCount);
            ok(Detailed->lpRootManifestPath && wcsstr(_wcslwr((PWSTR)Detailed->lpRootManifestPath), L"\\winsxs\\manifests\\"), "manifest %S\n",
               Detailed->lpRootManifestPath);
            ok(Detailed->lpAppDirPath && wcsstr(_wcslwr((PWSTR)Detailed->lpAppDirPath), L"\\winsxs\\"), "directory %S\n", Detailed->lpAppDirPath);
            ReleaseActCtx(Context);
        }
        winetest_pop_context();
    }
}

START_TEST(RtlActCtxParameters)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    HANDLE Context = CreateContext();
    ACTCTXW Request = { sizeof(Request) };
    PACTIVATION_CONTEXT Created;
    ULONG_PTR Cookie;

    if (Context == INVALID_HANDLE_VALUE)
        return;
    pFindGuid = (PVOID)GetProcAddress(Ntdll, "RtlFindActivationContextSectionGuid");
    pSettings = (PVOID)GetProcAddress(Ntdll, "RtlQueryActivationContextApplicationSettings");

    ok_hex(RtlCreateActivationContext(0, NULL, 0, NULL, NULL, &Created), STATUS_INVALID_PARAMETER);
    ok_hex(RtlCreateActivationContext(0, (PVOID)&Request, 0, NULL, NULL, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(RtlActivateActivationContext(0, Context, NULL), STATUS_INVALID_PARAMETER);
    ok_hex(RtlGetActiveActivationContext(NULL), STATUS_INVALID_PARAMETER);

    ok_hex(RtlActivateActivationContext(0, Context, &Cookie), STATUS_SUCCESS);
    TestQuery(Context);
    TestFind(Context);
    TestSettings(Context);
    RtlDeactivateActivationContext(0, Cookie);
    TestReferences();
    ReleaseActCtx(Context);
}
