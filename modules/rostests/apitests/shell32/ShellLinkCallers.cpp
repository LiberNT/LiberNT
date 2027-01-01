/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the users of shell links rely on when they read, copy and save them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>
#include <undocshell.h>

static const PROPERTYKEY ArgumentsKey =
    { { 0x436f2667, 0x14e2, 0x4feb, { 0xb3, 0x0a, 0x14, 0x6c, 0x53, 0xb5, 0xb6, 0x74 } }, 100 };
static WCHAR s_Folder[MAX_PATH];

struct CALLER_LINK
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    CComPtr<IPersistStream> Stream;
    CComPtr<IMarshal> Marshal;
    BOOL Ready;

    CALLER_LINK()
    {
        Ready = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistStream, &Stream)));
        ok(Ready, "The link object lacks an interface\n");
        Link->QueryInterface(IID_PPV_ARG(IMarshal, &Marshal));
    }
};

static void MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchCopyW(Path, MAX_PATH, s_Folder);
    PathAppendW(Path, Name);
}

static void PutFile(PCWSTR Name, const void *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
}

static DWORD GetFile(PCWSTR Name, void *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Read = 0;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ReadFile(File, Data, Size, &Read, NULL);
    CloseHandle(File);
    return Read;
}

/* A string that starts with an at sign names a resource, so it is no way to get at such arguments */
static void TestAtSign(void)
{
    static const PCWSTR Texts[] = { L"@list.rsp", L"@list.rsp more", L"@none.dll,-5", L"@" };

    for (UINT i = 0; i < _countof(Texts); i++)
    {
        CALLER_LINK Link;
        CComPtr<IPropertyStore> Store;
        PROPVARIANT Value;
        WCHAR Text[64] = L"untouched";

        ok_hr(Link.Link->SetArguments(Texts[i]), S_OK);
        ok_hr(Link.Link->GetArguments(Text, _countof(Text)), E_FAIL);
        ok_wstr(Text, L"");
        ok_hr(Link.Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store)), S_OK);
        PropVariantInit(&Value);
        ok_hr(Store->GetValue(ArgumentsKey, &Value), S_OK);
        ok(Value.vt == VT_LPWSTR && !wcscmp(Value.pwszVal, Texts[i]), "%S: type %u\n", Texts[i], Value.vt);
        PropVariantClear(&Value);
    }
}

static ULONGLONG SizeOf(IStream *Stream)
{
    STATSTG Stat = {};

    Stream->Stat(&Stat, STATFLAG_NONAME);
    return Stat.cbSize.QuadPart;
}

/* Who asks for the size makes a buffer of it */
static void TestSizes(void)
{
    for (UINT i = 0; i < 2; i++)
    {
        CALLER_LINK Link;
        WCHAR Path[MAX_PATH], From[MAX_PATH];
        CComPtr<IStream> Saved, Marshaled;
        ULARGE_INTEGER Maximum = {};
        DWORD MarshalMaximum = 0;

        MakePath(Path, L"target.txt");
        MakePath(From, L"sub\\folder\\below\\this\\one\\link.lnk");
        Link.Link->SetPath(Path);
        if (i)
            ok_hr(Link.Link->SetRelativePath(From, 0), S_OK);
        CreateStreamOnHGlobal(NULL, TRUE, &Saved);
        CreateStreamOnHGlobal(NULL, TRUE, &Marshaled);
        ok_hr(Link.Stream->GetSizeMax(&Maximum), S_OK);
        ok(Link.Marshal != NULL, "no IMarshal\n");
        if (!Link.Marshal)
            continue;
        ok_hr(Link.Marshal->GetMarshalSizeMax(IID_IShellLinkW, Link.Link, MSHCTX_INPROC, NULL, 0, &MarshalMaximum), S_OK);
        ok_hr(Link.Marshal->MarshalInterface(Marshaled, IID_IShellLinkW, Link.Link, MSHCTX_INPROC, NULL, 0), S_OK);
        ok_hr(Link.Stream->Save(Saved, FALSE), S_OK);
        ok(SizeOf(Saved) <= Maximum.QuadPart, "%u: %lu bytes, at most %lu\n", i, (DWORD)SizeOf(Saved), Maximum.LowPart);
        ok(SizeOf(Marshaled) <= MarshalMaximum, "%u: %lu bytes, at most %lu\n", i, (DWORD)SizeOf(Marshaled), MarshalMaximum);
    }
}

/* The text at a place in a link file, and the place behind it */
static const BYTE *ReadText(const BYTE *Next, PWSTR Text, UINT Count)
{
    const WORD Length = *(const WORD UNALIGNED *)Next;

    ZeroMemory(Text, Count * sizeof(WCHAR));
    CopyMemory(Text, Next + sizeof(WORD), min(Length, Count - 1) * sizeof(WCHAR));
    return Next + sizeof(WORD) + Length * sizeof(WCHAR);
}

/* The relative path in a link file that has no description */
static void ReadRelativePath(PCWSTR Name, PWSTR Text, UINT Count)
{
    static DWORD Data[2048];
    const SHELL_LINK_HEADER *Header = (const SHELL_LINK_HEADER *)Data;
    const BYTE *Next = (const BYTE *)(Header + 1);

    ZeroMemory(Data, sizeof(Data));
    GetFile(Name, Data, sizeof(Data));
    if (Header->dwFlags & SLDF_HAS_ID_LIST)
        Next += sizeof(WORD) + *(const WORD UNALIGNED *)Next;
    if (Header->dwFlags & SLDF_HAS_LINK_INFO)
        Next += *(const DWORD UNALIGNED *)Next;
    Text[0] = 0;
    if (Header->dwFlags & SLDF_HAS_RELPATH)
        ReadText(Next, Text, Count);
}

/* The relative path follows the target when that has a path of its own, and stays when it has none */
static void TestRelativePath(void)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH], Text[MAX_PATH];
    PIDLIST_ABSOLUTE Drives = NULL;
    CALLER_LINK Link;

    MakePath(Path, L"relative.lnk");
    MakePath(Target, L"target.txt");
    ok_hr(Link.Link->SetPath(Target), S_OK);
    ok_hr(Link.File->Save(Path, TRUE), S_OK);
    ReadRelativePath(L"relative.lnk", Text, _countof(Text));
    ok_wstr(Text, L".\\target.txt");
    ok_hr(Link.Link->SetPath(s_Folder), S_OK);
    ok_hr(Link.File->Save(Path, TRUE), S_OK);
    ReadRelativePath(L"relative.lnk", Text, _countof(Text));
    ok(Text[0] && wcscmp(Text, L".\\target.txt"), "path %S\n", Text);
    ok_hr(Link.Link->SetPath(Target), S_OK);
    ok_hr(Link.File->Save(Path, TRUE), S_OK);
    ok_hr(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Drives), S_OK);
    ok_hr(Link.Link->SetIDList(Drives), S_OK);
    ok_hr(Link.File->Save(Path, TRUE), S_OK);
    ReadRelativePath(L"relative.lnk", Text, _countof(Text));
    ok_wstr(Text, L".\\target.txt");
    ILFree(Drives);
}

/* A link that knows its target by a relative path only still knows it after a change */
static void TestRelativeOnly(void)
{
    struct
    {
        SHELL_LINK_HEADER Header;
        WORD Count;
        WCHAR Text[12];
    } Data = {};
    struct
    {
        SHELL_LINK_HEADER Header;
        BYTE Texts[256];
    } After = {};
    WCHAR Path[MAX_PATH], Text[64];
    CALLER_LINK Link;

    Data.Header.dwSize = sizeof(Data.Header);
    Data.Header.clsid = CLSID_ShellLink;
    Data.Header.nShowCommand = SW_SHOWNORMAL;
    Data.Header.dwFlags = SLDF_HAS_RELPATH | SLDF_UNICODE;
    StringCchCopyW(Data.Text, _countof(Data.Text), L"missing.txt");
    Data.Count = (WORD)wcslen(Data.Text);
    PutFile(L"relative.lnk", &Data, sizeof(Data.Header) + sizeof(WORD) + Data.Count * sizeof(WCHAR));
    MakePath(Path, L"relative.lnk");
    ok_hr(Link.File->Load(Path, STGM_READWRITE), S_OK);
    ok_hr(Link.Link->SetDescription(L"changed"), S_OK);
    ok_hr(Link.File->Save(NULL, TRUE), S_OK);
    GetFile(L"relative.lnk", &After, sizeof(After));
    ok_hex(After.Header.dwFlags, SLDF_HAS_RELPATH | SLDF_HAS_NAME | SLDF_UNICODE);
    if (After.Header.dwFlags != (SLDF_HAS_RELPATH | SLDF_HAS_NAME | SLDF_UNICODE))
        return;
    ReadText(ReadText(After.Texts, Text, _countof(Text)), Text, _countof(Text));
    ok_wstr(Text, L"missing.txt");
}

/* The wide strings of the location start on even places, whatever length the others have */
static void TestLocation(void)
{
    static const PCWSTR Names[] = { L"\x0434\x0430.txt", L"\x0434\x0430" L"1.txt" };
    static DWORD Data[1024];

    for (UINT i = 0; i < _countof(Names); i++)
    {
        const SHELL_LINK_HEADER *Header = (const SHELL_LINK_HEADER *)Data;
        const BYTE *Next = (const BYTE *)(Header + 1);
        SHELL_LINK_INFOW Info = {};
        WCHAR Path[MAX_PATH], Target[MAX_PATH];
        CALLER_LINK Link;

        PutFile(Names[i], "x", 1);
        MakePath(Target, Names[i]);
        MakePath(Path, L"wide.lnk");
        ok_hr(Link.Link->SetPath(Target), S_OK);
        ok_hr(Link.File->Save(Path, TRUE), S_OK);
        ZeroMemory(Data, sizeof(Data));
        GetFile(L"wide.lnk", Data, sizeof(Data));
        DeleteFileW(Target);
        ok((Header->dwFlags & (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO)) == (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO), "flags %lx\n",
           Header->dwFlags);
        Next += sizeof(WORD) + *(const WORD UNALIGNED *)Next;
        CopyMemory(&Info, Next, sizeof(Info));
        ok(Info.cbHeaderSize >= sizeof(Info), "%u: header of %lu\n", i, Info.cbHeaderSize);
        ok(!(Info.cbLocalBasePathUnicodeOffset & 1), "%u: path at %lx\n", i, Info.cbLocalBasePathUnicodeOffset);
        ok(!(Info.cbCommonPathSuffixUnicodeOffset & 1), "%u: suffix at %lx\n", i, Info.cbCommonPathSuffixUnicodeOffset);
    }
}

static void TestSaveCopy(void)
{
    CALLER_LINK Link;
    WCHAR Path[MAX_PATH], Copy[MAX_PATH];
    CComHeapPtr<WCHAR> Current;

    MakePath(Path, L"first.lnk");
    MakePath(Copy, L"copy.lnk");
    Link.Link->SetDescription(L"one");
    ok_hr(Link.File->Save(Path, TRUE), S_OK);
    ok_hr(Link.File->IsDirty(), S_FALSE);
    Link.Link->SetDescription(L"two");
    ok_hr(Link.File->Save(Copy, FALSE), S_OK);
    ok_hr(Link.File->IsDirty(), S_FALSE);
    ok_hr(Link.File->GetCurFile(&Current), S_OK);
    ok_wstr(Current ? PathFindFileNameW(Current) : L"none", L"first.lnk");
    SetCurrentDirectoryW(s_Folder);
    ok_hr(Link.File->Save(L"bare.lnk", TRUE), E_INVALIDARG);
}

static HRESULT Invoke(IDispatch *Object, PCWSTR Name, WORD Kind, VARIANT *Argument, VARIANT *Result)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    LPOLESTR Names[] = { const_cast<PWSTR>(Name) };
    DISPPARAMS Parameters = { Argument, Kind == DISPATCH_PROPERTYPUT ? &Put : NULL, Argument ? 1U : 0U,
                              Kind == DISPATCH_PROPERTYPUT ? 1U : 0U };
    HRESULT hr = Object->GetIDsOfNames(IID_NULL, Names, 1, LOCALE_USER_DEFAULT, &Id);

    return SUCCEEDED(hr) ? Object->Invoke(Id, IID_NULL, LOCALE_USER_DEFAULT, Kind, &Parameters, Result, NULL, NULL) : hr;
}

/* Scripts name a shortcut as they like. The name counts from the folder that is current when the object is made */
static void TestScript(void)
{
    static const PCWSTR Names[] = { L"script1.lnk", L".\\script2.lnk" };
    CComPtr<IDispatch> Shell;
    WCHAR Temp[MAX_PATH];
    CLSID Class;

    if (FAILED(CLSIDFromProgID(L"WScript.Shell", &Class)) ||
        FAILED(CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IDispatch, &Shell))))
    {
        skip("no script host\n");
        return;
    }
    GetTempPathW(_countof(Temp), Temp);
    for (UINT i = 0; i < _countof(Names); i++)
    {
        CComVariant Name(Names[i]), Text(L"made by a script"), Shortcut, FullName;
        HRESULT hrPut = E_FAIL, hrName = E_FAIL, hrSave = E_FAIL;
        WCHAR Path[MAX_PATH];

        SetCurrentDirectoryW(s_Folder);
        HRESULT hr = Invoke(Shell, L"CreateShortcut", DISPATCH_METHOD, &Name, &Shortcut);
        SetCurrentDirectoryW(Temp);
        if (SUCCEEDED(hr) && V_VT(&Shortcut) == VT_DISPATCH)
        {
            hrPut = Invoke(V_DISPATCH(&Shortcut), L"Description", DISPATCH_PROPERTYPUT, &Text, NULL);
            hrName = Invoke(V_DISPATCH(&Shortcut), L"FullName", DISPATCH_PROPERTYGET, NULL, &FullName);
            hrSave = Invoke(V_DISPATCH(&Shortcut), L"Save", DISPATCH_METHOD, NULL, NULL);
        }
        MakePath(Path, PathFindFileNameW(Names[i]));
        ok_hr(hr, S_OK);
        ok_hr(hrPut, S_OK);
        ok_hr(hrName, S_OK);
        ok(V_VT(&FullName) == VT_BSTR && !_wcsicmp(V_BSTR(&FullName), Path), "%S: type %u\n", Names[i], V_VT(&FullName));
        ok_hr(hrSave, S_OK);
        ok(PathFileExistsW(Path), "%S is not there\n", Names[i]);
        DeleteFileW(Path);
    }
    SetCurrentDirectoryW(s_Folder);
}

/* A target with variables stays the one that is looked for */
static void TestTargets(void)
{
    WCHAR File[MAX_PATH], Path[MAX_PATH] = L"";
    PIDLIST_ABSOLUTE List;
    CALLER_LINK Link;

    MakePath(File, L"target.txt");
    List = ILCreateFromPathW(File);
    ok_hr(Link.Link->SetPath(L"%SystemRoot%\\System32\\cmd.exe"), S_OK);
    ok_hr(Link.Link->SetIDList(List), S_OK);
    ok_hr(Link.Link->GetPath(Path, _countof(Path), NULL, 0), S_OK);
    ok_wstr(PathFindFileNameW(Path), L"target.txt");
    ok_hr(Link.Link->Resolve(NULL, SLR_NO_UI | SLR_NOSEARCH | SLR_NOTRACK), S_OK);
    ok_hr(Link.Link->GetPath(Path, _countof(Path), NULL, 0), S_OK);
    ok(!_wcsicmp(PathFindFileNameW(Path), L"cmd.exe"), "path %S\n", Path);
    ILFree(List);
}

/* Arguments that are longer than the file format allows do not cost the link: their length loses its upper bits */
static void TestLongArguments(void)
{
    static const UINT Lengths[] = { 1000, 65536, 65537, 70000 };
    static WCHAR Arguments[70001];
    static struct
    {
        SHELL_LINK_HEADER Header;
        BYTE Texts[64];
    } Data;
    WCHAR Path[MAX_PATH], Text[16];

    MakePath(Path, L"kept.lnk");
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        CALLER_LINK Link, Again;

        Link.Link->SetDescription(L"kept");
        ok_hr(Link.File->Save(Path, TRUE), S_OK);
        ok_hr(Again.File->Load(Path, STGM_READWRITE), S_OK);
        for (UINT k = 0; k < _countof(Arguments); k++)
            Arguments[k] = k < Lengths[i] ? L'a' : UNICODE_NULL;
        ok_hr(Again.Link->SetArguments(Arguments), S_OK);
        ok_hr(Again.File->Save(NULL, TRUE), S_OK);
        ok(PathFileExistsW(Path), "%u: the link is gone\n", Lengths[i]);
        ZeroMemory(&Data, sizeof(Data));
        GetFile(L"kept.lnk", &Data, sizeof(Data));
        ok_hex(Data.Header.dwFlags & (SLDF_HAS_NAME | SLDF_HAS_ARGS), SLDF_HAS_NAME | SLDF_HAS_ARGS);
        const WORD UNALIGNED *Count = (const WORD UNALIGNED *)ReadText(Data.Texts, Text, _countof(Text));
        ok_wstr(Text, L"kept");
        ok(*Count == (WORD)Lengths[i], "%u: count %u\n", Lengths[i], *Count);
        DeleteFileW(Path);
    }
}

START_TEST(ShellLinkCallers)
{
    WCHAR Temp[MAX_PATH], Name[MAX_PATH];
    static const PCWSTR Files[] = { L"target.txt", L"relative.lnk", L"wide.lnk", L"first.lnk", L"copy.lnk" };

    ok_hr(CoInitialize(NULL), S_OK);
    GetTempPathW(_countof(Temp), Temp);
    GetLongPathNameW(Temp, Temp, _countof(Temp));
    StringCchPrintfW(s_Folder, _countof(s_Folder), L"%slntlink%lx", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(s_Folder, NULL), "error %lu\n", GetLastError());
    PutFile(L"target.txt", "x", 1);

    TestAtSign();
    TestSizes();
    TestRelativeOnly();
    TestRelativePath();
    TestLocation();
    TestSaveCopy();
    TestTargets();
    TestLongArguments();
    TestScript();

    SetCurrentDirectoryW(Temp);
    for (UINT i = 0; i < _countof(Files); i++)
    {
        MakePath(Name, Files[i]);
        DeleteFileW(Name);
    }
    RemoveDirectoryW(s_Folder);
    CoUninitialize();
}
