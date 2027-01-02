/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the assemblies and files that an activation context tells about
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/rtlfuncs.h>

#define HEAD "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
#define ROOT HEAD "<assemblyIdentity type=\"win32\" name=\"k32root\" version=\"1.2.3.4\"/>"
#define DEPENDENCY(Name) \
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"" Name "\" version=\"1.2.3.4\"/></dependentAssembly></dependency>"
#define TAIL "</assembly>"
#define VERSION L",type=\"win32\",version=\"1.2.3.4\""

#define ASSEMBLY_INFORMATION AssemblyDetailedInformationInActivationContext
#define FILE_INFORMATION FileInformationInAssemblyOfAssemblyInActivationContext

static DECLSPEC_ALIGN(16) UCHAR Buffer[4096];
static WCHAR Directory[MAX_PATH];

static void
WriteText(PCWSTR Name, PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    wcscpy(Path, Directory);
    wcscat(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);
}

static HANDLE
CreateContext(PCSTR Text)
{
    ACTCTXW Request = { sizeof(Request) };
    WCHAR Path[MAX_PATH];
    HANDLE Context;

    WriteText(L"k32info.manifest", Text);
    wcscpy(Path, Directory);
    wcscat(Path, L"k32info.manifest");
    Request.lpSource = Path;
    Context = CreateActCtxW(&Request);
    DeleteFileW(Path);
    return Context;
}

static NTSTATUS
Query(ULONG Flags, HANDLE Context, PVOID SubInstance, ULONG Class, SIZE_T Length, SIZE_T *Required)
{
    memset(Buffer, 0xaa, sizeof(Buffer));
    *Required = 99;
    return RtlQueryInformationActivationContext(Flags, Context, SubInstance, Class, Length ? Buffer : NULL, Length, Required);
}

static BOOL
IsZero(SIZE_T Length)
{
    SIZE_T i;

    for (i = 0; i < Length; i++)
    {
        if (Buffer[i])
            return FALSE;
    }
    return Buffer[Length] == 0xaa;
}

static void
TestIdentities(void)
{
    static const struct
    {
        PCSTR Attributes;
        PCWSTR Identity;
    } Tests[] =
    {
        { NULL, NULL },
        { "type='win32' name='a' version='1.2.3.4'", L"a" VERSION },
        { "name='a' version='1.2.3.4'", L"a,version=\"1.2.3.4\"" },
        { "type='win32' name='a' version='1.2.3.4' language='en-US'", L"a,language=\"en-US\"" VERSION },
        { "type='win32' name='a' version='1.2.3.4' language='x-ww'", L"a,language=\"x-ww\"" VERSION },
        { "type='win32' name='a' version='1.2.3.4' language='Neutral'", L"a" VERSION },
        { "type='win32' name='a' version='1.2.3.4' language=''", L"a" VERSION },
        { "type='win32' name='a' version='1.2.3.4' processorArchitecture='*'", L"a,processorArchitecture=\"&#x2a;\"" VERSION },
        { "type='win32' name='a' version='1.2.3.4' publicKeyToken='6595B64144CCF1DF' language='fr' processorArchitecture='x86'",
          L"a,language=\"fr\",processorArchitecture=\"x86\",publicKeyToken=\"6595B64144CCF1DF\"" VERSION },
        { "type='win32' name='A-b_c.9' version='01.002.3.4'", L"A-b_c.9,type=\"win32\",version=\"01.002.3.4\"" },
        { "type='win32' name='a' version='...'", L"a,type=\"win32\",version=\"...\"" },
        { "type='win32' name='a' version='1.2.3.'", L"a,type=\"win32\",version=\"1.2.3.\"" },
        { "type='win32' name='a' version='1..3'", NULL },
        { "type='win32' name='a' version=''", NULL },
        { "type='win32' name=' a,b=c;' version='1.2.3.4'", L"&#x20;a&#x2c;b&#x3d;c&#x3b;" VERSION },
        { "type='win32' name='a/b\\c' version='1.2.3.4'", L"a&#x2f;b&#x5c;c" VERSION },
        { "type='win32' name='a&amp;&lt;>&quot;&apos;' version='1.2.3.4'", L"a&amp;&lt;&gt;&quot;&apos;" VERSION },
        { "type='win32' name='&#65;&#x062;&#x4E00;' version='1.2.3.4'", L"Ab&#x4e00;" VERSION },
        { "type='win32' name='\xc3\xa9\xf0\x9f\x98\x80' version='1.2.3.4'", L"&#xe9;&#xd83d;&#xde00;" VERSION },
        { "type='win32' name='a&#1;&#xffef;' version='1.2.3.4'", L"a&#x1;&#xffef;" VERSION },
        { "type='win32' name='a&#0;' version='1.2.3.4'", NULL },
        { "type='win32' name='a&#xfff0;' version='1.2.3.4'", NULL },
        { "type='win32' name='a&#x1f600;' version='1.2.3.4'", NULL },
        { "type='win32' name='a&#X41;' version='1.2.3.4'", NULL },
        { "type='win32' name='a&other;' version='1.2.3.4'", NULL }
    };
    PACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION Information = (PVOID)Buffer;
    CHAR Text[500];
    SIZE_T Size, Length;
    HANDLE Context;
    ULONG i, Index;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("identity %lu", i);
        strcpy(Text, HEAD);
        if (Tests[i].Attributes)
            sprintf(Text + strlen(Text), "<assemblyIdentity %s/>", Tests[i].Attributes);
        strcat(Text, TAIL);
        SetLastError(0xdead);
        Context = CreateContext(Text);
        ok((Context != INVALID_HANDLE_VALUE) == (!Tests[i].Attributes || Tests[i].Identity), "context %p, error %lu\n",
           Context, GetLastError());
        if (Context != INVALID_HANDLE_VALUE)
        {
            Index = 1;
            Length = Tests[i].Identity ? wcslen(Tests[i].Identity) * sizeof(WCHAR) : 0;
            ok_hex(Query(0, Context, &Index, ASSEMBLY_INFORMATION, sizeof(Buffer), &Size), STATUS_SUCCESS);
            ok(Information->ulEncodedAssemblyIdentityLength == Length, "length %lu, expected %Iu\n",
               Information->ulEncodedAssemblyIdentityLength, (size_t)Length);
            if (!Tests[i].Identity)
                ok_ptr(Information->lpAssemblyEncodedAssemblyIdentity, NULL);
            else
                ok(!wcscmp(Information->lpAssemblyEncodedAssemblyIdentity, Tests[i].Identity), "identity %s, expected %s\n",
                   wine_dbgstr_w(Information->lpAssemblyEncodedAssemblyIdentity), wine_dbgstr_w(Tests[i].Identity));
            ok(Size == sizeof(*Information) + (Length ? Length + sizeof(WCHAR) : 0) + Information->ulManifestPathLength + sizeof(WCHAR),
               "size %Iu\n", (size_t)Size);
            ok(Information->liPolicyLastWriteTime.QuadPart == 0, "time %I64x\n", Information->liPolicyLastWriteTime.QuadPart);
            ok_long(Information->ulFileCount, 0);
            Index = 2;
            ok_hex(Query(0, Context, &Index, ASSEMBLY_INFORMATION, sizeof(Buffer), &Size), STATUS_INVALID_PARAMETER);
            ReleaseActCtx(Context);
        }
        winetest_pop_context();
    }
}

static void
TestFileNames(void)
{
    static const struct
    {
        PCSTR Text;
        PCWSTR Name;
    } Tests[] =
    {
        { "k&amp;b.dll", L"k&b.dll" }, { "k&#65;b.dll", L"kAb.dll" }, { "k&#x41;b.dll", L"kAb.dll" }, { "k&apos;b.dll", L"k'b.dll" },
        { "k'b.dll", L"k'b.dll" }
    };
    PASSEMBLY_FILE_DETAILED_INFORMATION Information = (PVOID)Buffer;
    ACTIVATION_CONTEXT_QUERY_INDEX Index = { 0, 0 };
    ACTCTX_SECTION_KEYED_DATA Data = { sizeof(Data) };
    CHAR Text[500];
    ULONG_PTR Cookie;
    HANDLE Context;
    SIZE_T Size;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("file %s", Tests[i].Text);
        sprintf(Text, ROOT "<file name=\"%s\"/>" TAIL, Tests[i].Text);
        Context = CreateContext(Text);
        ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
        ok_hex(Query(0, Context, &Index, FILE_INFORMATION, sizeof(Buffer), &Size), STATUS_SUCCESS);
        ok(!wcscmp(Information->lpFileName, Tests[i].Name), "name %s\n", wine_dbgstr_w(Information->lpFileName));
        ok(ActivateActCtx(Context, &Cookie), "error %lu\n", GetLastError());
        ok(FindActCtxSectionStringW(0, NULL, ACTIVATION_CONTEXT_SECTION_DLL_REDIRECTION, Tests[i].Name, &Data), "error %lu\n", GetLastError());
        DeactivateActCtx(0, Cookie);
        ReleaseActCtx(Context);
        winetest_pop_context();
    }
}

static void
TestFiles(void)
{
    static const struct
    {
        PCSTR Text;
        ULONG Assemblies, Files[3];
    } Tests[] =
    {
        { ROOT TAIL, 1, { 0 } },
        { ROOT "<file name=\"x.dll\"/>" TAIL, 1, { 1 } },
        { ROOT DEPENDENCY("k32two") TAIL, 2, { 0, 2 } },
        { ROOT "<file name=\"x.dll\"/>" DEPENDENCY("k32none") TAIL, 2, { 1, 0 } },
        { ROOT "<file name=\"x.dll\"/><file name=\"y.dll\"/>" DEPENDENCY("k32none") DEPENDENCY("k32two") TAIL, 3, { 2, 0, 2 } }
    };
    const SIZE_T Zeroes = sizeof(ACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION);
    ULONG i, j, Total;

    WriteText(L"k32none.manifest", HEAD "<assemblyIdentity type=\"win32\" name=\"k32none\" version=\"1.2.3.4\"/>" TAIL);
    WriteText(L"k32two.manifest", HEAD "<assemblyIdentity type=\"win32\" name=\"k32two\" version=\"1.2.3.4\"/>"
                                  "<file name=\"a.dll\"/><file name=\"b.dll\"/>" TAIL);
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        HANDLE Context = CreateContext(Tests[i].Text);

        ok(Context != INVALID_HANDLE_VALUE, "context %lu: error %lu\n", i, GetLastError());
        Total = Tests[i].Files[0] + Tests[i].Files[1] + Tests[i].Files[2];
        for (j = 0; j < 20; j++)
        {
            ACTIVATION_CONTEXT_QUERY_INDEX Index = { j / 5, j % 5 };
            NTSTATUS Expected = STATUS_SUCCESS;
            SIZE_T Size;

            winetest_push_context("context %lu, assembly %lu, file %lu", i, j / 5, j % 5);
            if (Index.ulAssemblyIndex >= Tests[i].Assemblies || (Total && Index.ulFileIndexInAssembly >= Total))
                Expected = STATUS_INVALID_PARAMETER;
            else if (Total && Index.ulFileIndexInAssembly >= Tests[i].Files[Index.ulAssemblyIndex])
                Expected = STATUS_SXS_CORRUPTION;
            ok_hex(Query(0, Context, &Index, FILE_INFORMATION, 0, &Size), Expected ? Expected : STATUS_BUFFER_TOO_SMALL);
            ok((Size != 0) == (!Expected && Total), "size %Iu\n", (size_t)Size);
            ok_hex(Query(0, Context, &Index, FILE_INFORMATION, sizeof(Buffer), &Size), Expected);
            ok(Size == ((Expected || Total) ? 0 : Zeroes), "size %Iu\n", (size_t)Size);
            if (!Expected && !Total)
            {
                ok(IsZero(Zeroes), "unexpected data\n");
                ok_hex(Query(0, Context, &Index, FILE_INFORMATION, Zeroes, &Size), STATUS_SUCCESS);
                ok_hex(Query(0, Context, &Index, FILE_INFORMATION, Zeroes - 1, &Size), STATUS_BUFFER_TOO_SMALL);
                ok(Size == 0, "size %Iu\n", (size_t)Size);
            }
            winetest_pop_context();
        }
        ReleaseActCtx(Context);
    }
}

/* Neither the process nor the system modules have a context of their own here */
static void
TestNoContext(void)
{
    static const struct
    {
        ULONG Class;
        SIZE_T Small, Length, Written;
    } Tests[] =
    {
        { ActivationContextDetailedInformation, 0, sizeof(ACTIVATION_CONTEXT_DETAILED_INFORMATION), sizeof(ACTIVATION_CONTEXT_DETAILED_INFORMATION) },
        { ASSEMBLY_INFORMATION, 0, sizeof(ACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION), sizeof(ACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION) },
        { RunlevelInformationInActivationContext, sizeof(ACTIVATION_CONTEXT_RUN_LEVEL_INFORMATION),
          sizeof(ACTIVATION_CONTEXT_RUN_LEVEL_INFORMATION), sizeof(ACTIVATION_CONTEXT_RUN_LEVEL_INFORMATION) },
        { CompatibilityInformationInActivationContext, 0, 0, 0 },
        { 7, sizeof(ULONG), sizeof(ULONG), sizeof(ULONG) }
    };
    const struct
    {
        ULONG Flags;
        HANDLE Handle;
    } Lookups[] =
    {
        { 0, NULL },
        { RTL_QUERY_ACTIVATION_CONTEXT_FLAG_USE_ACTIVE_ACTIVATION_CONTEXT, NULL },
        { RTL_QUERY_ACTIVATION_CONTEXT_FLAG_IS_HMODULE, GetModuleHandleW(L"ntdll.dll") },
        { RTL_QUERY_ACTIVATION_CONTEXT_FLAG_IS_ADDRESS, (HANDLE)TestNoContext }
    };
    ACTIVATION_CONTEXT_QUERY_INDEX Index = { 0, 0 };
    ULONG i, j;
    SIZE_T Size;

    for (i = 0; i < RTL_NUMBER_OF(Lookups); i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Tests); j++)
        {
            winetest_push_context("lookup %lu, class %lu", i, Tests[j].Class);
            ok_hex(Query(Lookups[i].Flags, Lookups[i].Handle, &Index, Tests[j].Class, sizeof(Buffer), &Size), STATUS_SUCCESS);
            ok(Size == Tests[j].Length, "size %Iu\n", (size_t)Size);
            ok(IsZero(Tests[j].Written), "unexpected data\n");
            ok_hex(Query(Lookups[i].Flags, Lookups[i].Handle, &Index, Tests[j].Class, 0, &Size),
                   Tests[j].Length ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS);
            ok(Size == Tests[j].Small, "size %Iu\n", (size_t)Size);
            if (Tests[j].Length)
            {
                ok_hex(Query(Lookups[i].Flags, Lookups[i].Handle, &Index, Tests[j].Class, Tests[j].Length - 1, &Size), STATUS_BUFFER_TOO_SMALL);
                ok(Size == Tests[j].Small, "size %Iu\n", (size_t)Size);
                ok_hex(Query(Lookups[i].Flags, Lookups[i].Handle, &Index, Tests[j].Class, Tests[j].Length, &Size), STATUS_SUCCESS);
            }
            winetest_pop_context();
        }
        ok_hex(Query(Lookups[i].Flags, Lookups[i].Handle, &Index, FILE_INFORMATION, sizeof(Buffer), &Size), STATUS_INVALID_PARAMETER);
    }
}

static void
TestCompatibility(void)
{
    HANDLE Context = CreateContext(ROOT TAIL);
    SIZE_T Size;

    ok(Context != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok_hex(Query(0, Context, NULL, CompatibilityInformationInActivationContext, sizeof(Buffer), &Size), STATUS_SUCCESS);
    ok(Size == 8, "size %Iu\n", (size_t)Size);
    ok(IsZero(8), "unexpected data\n");
    ReleaseActCtx(Context);
}

START_TEST(ActCtxInformation)
{
    WCHAR Path[MAX_PATH];
    ULONG i;

    GetTempPathW(MAX_PATH, Directory);
    TestIdentities();
    TestFileNames();
    TestFiles();
    TestNoContext();
    TestCompatibility();
    for (i = 0; i < 2; i++)
    {
        wcscpy(Path, Directory);
        wcscat(Path, i ? L"k32none.manifest" : L"k32two.manifest");
        DeleteFileW(Path);
    }
}
