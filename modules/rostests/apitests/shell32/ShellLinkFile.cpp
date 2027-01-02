/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a shell link reads and writes, and when it counts as changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>
#include <undocshell.h>

static const PROPERTYKEY CommentKey =
    { { 0xf29f85e0, 0x4ff9, 0x1068, { 0xab, 0x91, 0x08, 0x00, 0x2b, 0x27, 0xb3, 0xd9 } }, 6 };
static const PROPERTYKEY OwnKey =
    { { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } }, 5 };

struct TEST_LINK
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    CComPtr<IPersistStream> Stream;
    CComPtr<IShellLinkDataList> Data;
    CComPtr<IPropertyStore> Store;
    BOOL Ready;

    TEST_LINK()
    {
        Ready = SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistStream, &Stream))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IShellLinkDataList, &Data))) &&
                SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store)));
        ok(Ready, "The link object lacks an interface\n");
    }
};

/* A stream without contents that reports a chosen result */
class CEmptyStream : public IStream
{
public:
    CEmptyStream(HRESULT Result) : m_Result(Result) {}
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP Read(void *, ULONG, ULONG *Read) override
    {
        if (Read)
            *Read = 0;
        return m_Result;
    }
    STDMETHODIMP Write(const void *, ULONG, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) override { return E_NOTIMPL; }

private:
    HRESULT m_Result;
};

static WCHAR s_Folder[MAX_PATH], s_Text[1024];

static void MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchCopyW(Path, MAX_PATH, s_Folder);
    PathAppendW(Path, Name);
}

static void Rewind(IStream *Stream)
{
    LARGE_INTEGER Start = {};

    ok_hr(Stream->Seek(Start, STREAM_SEEK_SET, NULL), S_OK);
}

static void PutHeader(IStream *Stream, DWORD Flags, INT Command)
{
    SHELL_LINK_HEADER Header = {};

    Header.dwSize = sizeof(Header);
    Header.clsid = CLSID_ShellLink;
    Header.dwFlags = SLDF_UNICODE | Flags;
    Header.nShowCommand = Command;
    Stream->Write(&Header, sizeof(Header), NULL);
}

static void PutString(IStream *Stream, WORD Count)
{
    static WCHAR Text[0x10000];

    for (UINT i = 0; i < Count; i++)
        Text[i] = L'x';
    Stream->Write(&Count, sizeof(Count), NULL);
    Stream->Write(Text, Count * sizeof(WCHAR), NULL);
}

static void Test_SavedStrings(void)
{
    static const WCHAR Description[] = L"text";
    CComPtr<IStream> Stream;
    WCHAR Text[4];
    TEST_LINK Link;
    WORD Count = 0;
    LARGE_INTEGER Offset;

    if (!Link.Ready)
        return;
    Stream.Attach(SHCreateMemStream(NULL, 0));
    ok_hr(Link.Link->SetDescription(Description), S_OK);
    ok_hr(Link.Stream->Save(Stream, TRUE), S_OK);
    Offset.QuadPart = sizeof(SHELL_LINK_HEADER);
    ok_hr(Stream->Seek(Offset, STREAM_SEEK_SET, NULL), S_OK);
    ok_hr(Stream->Read(&Count, sizeof(Count), NULL), S_OK);
    ok_int(Count, 4);
    ok_hr(Stream->Read(Text, sizeof(Text), NULL), S_OK);
    ok(!memcmp(Text, Description, sizeof(Text)), "The description differs\n");
}

static void Test_Load(void)
{
    static const struct { INT Stored, Shown; } Commands[] =
        { { 0, 1 }, { 1, 1 }, { 2, 1 }, { 3, 3 }, { 5, 1 }, { 7, 7 }, { 10, 1 }, { 0x1000, 1 } };
    TEST_LINK Link;

    if (!Link.Ready)
        return;
    for (UINT i = 0; i < _countof(Commands); i++)
    {
        CComPtr<IStream> Stream;
        DWORD End = 0;
        INT Command = -1;

        Stream.Attach(SHCreateMemStream(NULL, 0));
        PutHeader(Stream, 0, Commands[i].Stored);
        Stream->Write(&End, sizeof(End), NULL);
        Rewind(Stream);
        ok_hr(Link.Stream->Load(Stream), S_OK);
        ok_hr(Link.Link->GetShowCmd(&Command), S_OK);
        ok(Command == Commands[i].Shown, "%u: got %d, expected %d\n", i, Command, Commands[i].Shown);
    }

    /* Nothing at all is an empty link, and the stream says how the reading went */
    static const HRESULT Results[] = { S_OK, S_FALSE, STG_E_READFAULT };
    for (UINT i = 0; i < _countof(Results); i++)
    {
        CEmptyStream Empty(Results[i]);

        ok_hr(Link.Link->SetDescription(L"text"), S_OK);
        ok_hr(Link.Stream->Load(&Empty), Results[i]);
        ok_hr(Link.Link->GetDescription(s_Text, _countof(s_Text)), S_OK);
        ok_wstr(s_Text, L"");
    }
}

static void Test_EmptyFile(void)
{
    WCHAR Path[MAX_PATH];
    CComPtr<IStream> Stream;
    TEST_LINK Link;
    HANDLE File;
    DWORD Size;

    if (!Link.Ready)
        return;
    MakePath(Path, L"empty.lnk");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CloseHandle(File);
    ok_hr(SHCreateStreamOnFileW(Path, STGM_READ, &Stream), S_OK);
    if (Stream)
        ok_hr(Stream->Read(&Size, sizeof(Size), NULL), S_FALSE);
    Stream.Release();
    ok_hr(Link.Link->SetDescription(L"text"), S_OK);
    ok_hr(Link.File->Load(Path, STGM_READ), S_OK);
    ok_hr(Link.Link->GetDescription(s_Text, _countof(s_Text)), S_OK);
    ok_wstr(s_Text, L"");
    DeleteFileW(Path);
}

/* Strings longer than any path must not reach past the buffers they are put together in */
static void Test_LongStrings(void)
{
    static const WORD Counts[] = { 259, 260, 519, 520, 1000, 40000, 65535 };
    WCHAR Path[MAX_PATH];

    MakePath(Path, L"long.lnk");
    for (UINT i = 0; i < _countof(Counts); i++)
    {
        CComPtr<IStream> Stream;
        TEST_LINK Link;
        DWORD End = 0;

        if (!Link.Ready)
            return;
        ok_hr(SHCreateStreamOnFileW(Path, STGM_WRITE | STGM_CREATE, &Stream), S_OK);
        if (!Stream)
            return;
        PutHeader(Stream, SLDF_HAS_RELPATH | SLDF_HAS_WORKINGDIR, SW_SHOWNORMAL);
        PutString(Stream, Counts[i]);
        PutString(Stream, Counts[i]);
        Stream->Write(&End, sizeof(End), NULL);
        Stream.Release();

        Link.File->Load(Path, STGM_READ);
        Link.Link->Resolve(NULL, SLR_NO_UI | SLR_NOSEARCH | SLR_NOTRACK | SLR_NOUPDATE);
        s_Text[MAX_PATH] = 0x1234;
        Link.Link->GetWorkingDirectory(s_Text, MAX_PATH);
        ok(s_Text[MAX_PATH] == 0x1234, "%u: the working directory is longer than the buffer\n", Counts[i]);
    }
    DeleteFileW(Path);
}

static void Test_SetPath(void)
{
    WCHAR Long[600], Small[4];
    TEST_LINK Link;

    if (!Link.Ready)
        return;
    ok_hr(Link.Link->SetPath(NULL), E_INVALIDARG);
    ok_hr(Link.Link->SetPath(L"C:\\Windows"), S_OK);
    StringCchCopyW(Long, _countof(Long), L"C:\\");
    for (UINT i = 3; i < _countof(Long); i++)
        Long[i] = i + 1 < _countof(Long) ? L'x' : UNICODE_NULL;
    ok_hr(Link.Link->SetPath(Long), E_FAIL);
    ok_hr(Link.Link->GetPath(s_Text, MAX_PATH, NULL, 0), S_OK);
    ok(!_wcsicmp(s_Text, L"C:\\Windows"), "got %S\n", s_Text);
    ok_hr(Link.Link->GetPath(Small, _countof(Small), NULL, 0), HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
}

static void Test_Changes(void)
{
    CComPtr<IStream> Stream;
    TEST_LINK Link;
    DWORD Flags = 0;
    INT Command = 0;
    WORD Key = 0;

    if (!Link.Ready)
        return;
    Stream.Attach(SHCreateMemStream(NULL, 0));
    ok_hr(Link.Stream->IsDirty(), S_FALSE);
    ok_hr(Link.Link->SetDescription(L"text"), S_OK);
    ok_hr(Link.Stream->IsDirty(), S_OK);
    ok_hr(Link.Stream->Save(Stream, TRUE), S_OK);
    ok_hr(Link.Stream->IsDirty(), S_FALSE);

    ok_hr(Link.Link->SetDescription(L"text"), S_OK);
    ok_hr(Link.Link->GetShowCmd(&Command), S_OK);
    ok_hr(Link.Link->SetShowCmd(Command), S_OK);
    ok_hr(Link.Link->GetHotkey(&Key), S_OK);
    ok_hr(Link.Link->SetHotkey(Key), S_OK);
    ok_hr(Link.Data->GetFlags(&Flags), S_OK);
    ok_hr(Link.Data->SetFlags(Flags), S_FALSE);
    ok_hr(Link.Stream->IsDirty(), S_FALSE);
    ok_hr(Link.Data->SetFlags(Flags ^ SLDF_RUNAS_USER), S_OK);
    ok_hr(Link.Stream->IsDirty(), S_OK);
}

/* The target is found next to the link after both have moved */
static void Test_RelativePath(void)
{
    WCHAR Old[MAX_PATH], New[MAX_PATH], LinkPath[MAX_PATH], Target[MAX_PATH];
    CComPtr<IStream> Stream;
    TEST_LINK Link, Moved;
    HANDLE File;

    if (!Link.Ready || !Moved.Ready)
        return;
    ok_hr(Link.Link->SetRelativePath(L"C:\\link.lnk", 1), E_INVALIDARG);
    ok_hr(Link.Link->SetRelativePath(L"C:\\link.lnk", 0), S_OK);

    MakePath(Old, L"old");
    MakePath(New, L"new");
    ok(CreateDirectoryW(Old, NULL), "error %lu\n", GetLastError());
    StringCchPrintfW(Target, _countof(Target), L"%s\\target.txt", Old);
    StringCchPrintfW(LinkPath, _countof(LinkPath), L"%s\\link.lnk", Old);
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    CloseHandle(File);
    ok_hr(Link.Link->SetPath(Target), S_OK);
    ok_hr(Link.Link->SetRelativePath(LinkPath, 0), S_OK);
    ok_hr(Link.File->Save(LinkPath, TRUE), S_OK);
    ok(MoveFileW(Old, New), "error %lu\n", GetLastError());

    StringCchPrintfW(Target, _countof(Target), L"%s\\target.txt", New);
    StringCchPrintfW(LinkPath, _countof(LinkPath), L"%s\\link.lnk", New);
    ok_hr(Moved.File->Load(LinkPath, STGM_READ), S_OK);
    ok_hr(Moved.Link->Resolve(NULL, SLR_NO_UI | SLR_NOSEARCH | SLR_NOTRACK | SLR_NOUPDATE), S_OK);
    ok_hr(Moved.Link->GetPath(s_Text, MAX_PATH, NULL, 0), S_OK);
    ok(!_wcsicmp(s_Text, Target), "got %S, expected %S\n", s_Text, Target);
    DeleteFileW(Target);
    DeleteFileW(LinkPath);
    RemoveDirectoryW(New);
}

static void Test_Properties(void)
{
    WCHAR Path[MAX_PATH], Text[] = L"text";
    TEST_LINK Link, Reader;
    PROPVARIANT Value;

    if (!Link.Ready || !Reader.Ready)
        return;
    MakePath(Path, L"properties.lnk");
    Value.vt = VT_LPWSTR;
    Value.pwszVal = Text;
    ok_hr(Link.Store->SetValue(CommentKey, Value), STG_E_ACCESSDENIED);
    ok_hr(Link.Store->SetValue(OwnKey, Value), S_OK);
    ok_hr(Link.Store->Commit(), S_OK);
    ok_hr(Link.File->Save(Path, TRUE), S_OK);

    ok_hr(Reader.File->Load(Path, STGM_READ), S_OK);
    ok_hr(Reader.Store->SetValue(OwnKey, Value), STG_E_ACCESSDENIED);
    PropVariantInit(&Value);
    ok_hr(Reader.Store->GetValue(OwnKey, &Value), S_OK);
    ok(Value.vt == VT_LPWSTR && !wcscmp(Value.pwszVal, Text), "type %u\n", Value.vt);
    PropVariantClear(&Value);
    DeleteFileW(Path);
}

START_TEST(ShellLinkFile)
{
    WCHAR Temp[MAX_PATH];

    ok(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)), "CoInitializeEx failed\n");
    GetTempPathW(_countof(Temp), Temp);
    GetLongPathNameW(Temp, Temp, _countof(Temp));
    StringCchPrintfW(s_Folder, _countof(s_Folder), L"%sShellLinkFile%lu", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(s_Folder, NULL), "error %lu\n", GetLastError());

    Test_SavedStrings();
    Test_Load();
    Test_EmptyFile();
    Test_LongStrings();
    Test_SetPath();
    Test_Changes();
    Test_RelativePath();
    Test_Properties();

    ok(RemoveDirectoryW(s_Folder), "error %lu\n", GetLastError());
    CoUninitialize();
}
