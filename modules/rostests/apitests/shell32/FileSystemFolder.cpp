/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the names, attributes, icons and handlers a file system folder gives its items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <winioctl.h>
#include <shellutils.h>

EXTERN_C INT WINAPI Shell_GetCachedImageIndexW(PCWSTR File, INT Index, UINT Flags);

#define CLASSES     L"Software\\Classes\\"
#define TYPE        L".lntfolder"
#define LONG_NAME   L"a name with more than twenty characters.txt"
#define CLASS_TEXT  L"{6E2B6D27-6A1C-4B5F-8B0E-5B1D3C1F7A10}"

static WCHAR s_Root[MAX_PATH];
static CComPtr<IShellFolder> s_Desktop;

static void MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchCopyW(Path, MAX_PATH, s_Root);
    PathAppendW(Path, Name);
}

static void MakeFile(PCWSTR Name, PCSTR Text = "")
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Name, GetLastError());
    WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
}

static void MakeDirectory(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    ok(CreateDirectoryW(Path, NULL), "%S: error %lu\n", Name, GetLastError());
}

static BOOL Exists(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static LSTATUS SetClass(PCWSTR Key, PCWSTR Value)
{
    WCHAR Path[MAX_PATH] = CLASSES;

    StringCchCatW(Path, _countof(Path), Key);
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, Path, NULL, REG_SZ, Value, (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR));
}

static HRESULT OpenFolder(PCWSTR Name, REFIID Id, void **Object)
{
    CComHeapPtr<ITEMIDLIST> List;
    WCHAR Path[MAX_PATH];
    HRESULT hr;

    MakePath(Path, Name);
    hr = s_Desktop->ParseDisplayName(NULL, NULL, Path, NULL, (PIDLIST_RELATIVE *)&List, NULL);
    return SUCCEEDED(hr) ? s_Desktop->BindToObject(List, NULL, Id, Object) : hr;
}

static HRESULT Parse(IShellFolder *Folder, PCWSTR Name, PIDLIST_RELATIVE *Item)
{
    WCHAR Text[1024];

    StringCchCopyW(Text, _countof(Text), Name);
    return Folder->ParseDisplayName(NULL, NULL, Text, NULL, Item, NULL);
}

/* Says what a file is, so that nobody looks for it */
class CDescription : public IFileSystemBindData
{
    WIN32_FIND_DATAW m_Data;

public:
    CDescription() : m_Data() { m_Data.dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE; }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        *Object = IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, IID_IFileSystemBindData) ? this : NULL;
        return *Object ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *Data) { m_Data = *Data; return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) { *Data = m_Data; return S_OK; }
};

static void TestDescribed(IShellFolder *Folder)
{
    WCHAR Known[] = L"no such folder\\no such file", Double[] = L"x\\\\y", Long[600];
    PIDLIST_RELATIVE Item = NULL;
    CDescription Description;
    CComPtr<IBindCtx> Context;

    ok_hr(CreateBindCtx(0, &Context), S_OK);
    ok_hr(Context->RegisterObjectParam(const_cast<LPOLESTR>(STR_FILE_SYS_BIND_DATA), &Description), S_OK);
    ok_hr(Folder->ParseDisplayName(NULL, Context, Known, NULL, &Item, NULL), S_OK);
    ok(Item && !ILIsEmpty(ILGetNext(Item)), "no list of two items\n");
    ILFree(Item);
    ok_hr(Folder->ParseDisplayName(NULL, Context, Double, NULL, &Item, NULL), E_INVALIDARG);
    ok_ptr(Item, NULL);
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'n';
    Long[_countof(Long) - 1] = UNICODE_NULL;
    ok_hr(Folder->ParseDisplayName(NULL, Context, Long, NULL, &Item, NULL), HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
    ok_ptr(Item, NULL);
}

static void TestParse(IShellFolder *Folder)
{
    PIDLIST_RELATIVE Item = (PIDLIST_RELATIVE)(ULONG_PTR)1;
    WCHAR Long[600];

    ok_hr(Folder->ParseDisplayName(NULL, NULL, NULL, NULL, &Item, NULL), E_INVALIDARG);
    ok_hr(Parse(Folder, L"", &Item), E_INVALIDARG);
    ok_ptr(Item, NULL);
    ok_hr(Parse(Folder, L"missing", &Item), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    ok_ptr(Item, NULL);
    ok_hr(Parse(Folder, L"sub\\missing", &Item), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    ok_ptr(Item, NULL);
    ok_hr(Parse(Folder, L"NUL", &Item), HRESULT_FROM_WIN32(ERROR_BAD_DEVICE));
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'n';
    Long[_countof(Long) - 1] = UNICODE_NULL;
    ok_hr(Parse(Folder, Long, &Item), HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
    ok_ptr(Item, NULL);
    ok_hr(Parse(Folder, L"sub\\", &Item), S_OK);
    ILFree(Item);
}

static void TestAttributes(IShellFolder *Folder)
{
    PIDLIST_RELATIVE File = NULL, Gone = NULL, Drive = NULL;
    PCUITEMID_CHILD Items[2];
    SFGAOF Attributes;

    MakeFile(L"gone.txt");
    ok_hr(Parse(Folder, L"file.txt", &File), S_OK);
    ok_hr(Parse(Folder, L"gone.txt", &Gone), S_OK);
    Items[0] = File;
    Items[1] = Gone;

    Attributes = SFGAO_CANCOPY;
    ok_hr(Folder->GetAttributesOf(2, Items, &Attributes), S_OK);
    ok_hex(Attributes, 0x40000145);
    Attributes = SFGAO_CANDELETE;
    ok_hr(Folder->GetAttributesOf(2, Items, &Attributes), S_OK);
    ok_hex(Attributes, 0x40000177);
    Attributes = SFGAO_CANCOPY;
    ok_hr(Folder->GetAttributesOf(0, NULL, &Attributes), S_OK);
    ok_hex(Attributes, 0x40000145);

    WCHAR Path[MAX_PATH];
    MakePath(Path, L"gone.txt");
    DeleteFileW(Path);
    Attributes = SFGAO_VALIDATE | SFGAO_FILESYSTEM;
    ok_hr(Folder->GetAttributesOf(1, &Items[1], &Attributes), E_FAIL);
    Attributes = SFGAO_VALIDATE | SFGAO_FILESYSTEM;
    ok_hr(Folder->GetAttributesOf(1, &Items[0], &Attributes), S_OK);
    ok_hex(Attributes & (SFGAO_VALIDATE | SFGAO_FILESYSTEM), SFGAO_FILESYSTEM);

    ok_hr(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, (PIDLIST_ABSOLUTE *)&Drive), S_OK);
    Items[0] = Drive;
    Attributes = SFGAO_CANCOPY;
    ok_hr(Folder->GetAttributesOf(1, Items, &Attributes), S_OK);
    ok_hex(Attributes, 0x40000145);
    ILFree(File);
    ILFree(Gone);
    ILFree(Drive);
}

static void TestCompare(IShellFolder *Folder)
{
    PIDLIST_RELATIVE File = NULL;
    ITEMIDLIST Empty = {};

    ok_hr(Parse(Folder, L"file.txt", &File), S_OK);
    ok_hr(Folder->CompareIDs(0, File, File), S_OK);
    ok_hr(Folder->CompareIDs(0, File, &Empty), E_INVALIDARG);
    ok_hr(Folder->CompareIDs(0, &Empty, File), E_INVALIDARG);
    ok_hr(Folder->CompareIDs(0, File, NULL), E_INVALIDARG);
    ILFree(File);
}

static void TestNames(IShellFolder *Folder)
{
    PERSIST_FOLDER_TARGET_INFO Info = {};
    CComPtr<IPersistFolder3> Persist;
    CComPtr<IShellFolder> Far;
    CComHeapPtr<ITEMIDLIST> Root;
    PIDLIST_RELATIVE File = NULL;
    PITEMID_CHILD Renamed = NULL;
    CComHeapPtr<WCHAR> Name;
    WCHAR Long[300], Path[MAX_PATH];
    PCWSTR Prefix;
    STRRET Value;

    /* A folder whose path leaves no room for the name gives the short name, or without one the whole name with a prefix */
    MakePath(Path, LONG_NAME);
    GetShortPathNameW(Path, Path, _countof(Path));
    ok_hr(Parse(Folder, LONG_NAME, &File), S_OK);
    ok_hr(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Root), S_OK);
    ok_hr(CoCreateInstance(CLSID_ShellFSFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IPersistFolder3, &Persist)), S_OK);
    StringCchCopyW(Info.szTargetParsingName, _countof(Info.szTargetParsingName), L"C:\\");
    for (UINT i = 3; i < 240; i++)
        Info.szTargetParsingName[i] = L'd';
    Info.csidl = -1;
    Info.dwAttributes = FILE_ATTRIBUTE_DIRECTORY;
    ok_hr(Persist->InitializeEx(NULL, Root, &Info), S_OK);
    ok_hr(Persist->QueryInterface(IID_PPV_ARG(IShellFolder, &Far)), S_OK);
    Value.uType = STRRET_CSTR;
    Value.cStr[0] = ANSI_NULL;
    if (Far)
        ok_hr(Far->GetDisplayNameOf(File, SHGDN_FORPARSING, &Value), S_OK);
    ok_hr(StrRetToStrW(&Value, File, &Name), S_OK);
    Prefix = wcscmp(PathFindFileNameW(Path), LONG_NAME) ? L"" : L"\\\\?\\";
    StringCchPrintfW(Long, _countof(Long), L"%s%s\\%s", Prefix, Info.szTargetParsingName, PathFindFileNameW(Path));
    ok(Name && !wcscmp(Name, Long), "name: %S\n", Name ? (PWSTR)Name : L"none");
    ILFree(File);

    ok_hr(Parse(Folder, L"file.txt", &File), S_OK);
    ok_hr(Folder->SetNameOf(NULL, File, L"", SHGDN_FORPARSING | SHGDN_INFOLDER, &Renamed), E_INVALIDARG);
    ok_ptr(Renamed, NULL);
    ok_hr(Folder->SetNameOf(NULL, File, L"   ", SHGDN_FORPARSING | SHGDN_INFOLDER, &Renamed), E_INVALIDARG);
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'n';
    Long[_countof(Long) - 1] = UNICODE_NULL;
    ok(FAILED(Folder->SetNameOf(NULL, File, Long, SHGDN_FORPARSING | SHGDN_INFOLDER, &Renamed)), "a long name was taken\n");
    ok(Exists(L"file.txt"), "file.txt is gone\n");
    ILFree(File);
}

/* Dots at the front belong to the name */
static void TestDots(IShellFolder *Folder)
{
    static const PCWSTR Names[] = { L"..foo", L"...foo", L".foo" };

    for (UINT i = 0; i < _countof(Names); i++)
    {
        PIDLIST_RELATIVE Item = NULL;
        CComHeapPtr<WCHAR> Name;
        WCHAR Path[MAX_PATH];
        STRRET Value = {};
        HANDLE File;

        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", s_Root, Names[i]);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Names[i], GetLastError());
        CloseHandle(File);
        ok_hr(Parse(Folder, Names[i], &Item), S_OK);
        if (Item)
        {
            ok_hr(Folder->GetDisplayNameOf(Item, SHGDN_FORPARSING, &Value), S_OK);
            ok_hr(StrRetToStrW(&Value, Item, &Name), S_OK);
            ok(Name && !wcscmp(Name, Path), "%S: %S\n", Names[i], Name ? (PWSTR)Name : L"none");
            ILFree(Item);
        }
        ok(DeleteFileW(Path), "%S: error %lu\n", Names[i], GetLastError());
    }
}

/* A target that has no directory is no reason to refuse the folder */
static void TestTargets(void)
{
    static const int Folders[] = { CSIDL_WINDOWS, CSIDL_DESKTOPDIRECTORY, CSIDL_CDBURN_AREA, CSIDL_DRIVES, 0x7f, -1 };
    CComHeapPtr<ITEMIDLIST> Drives;

    ok_hr(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Drives), S_OK);
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        PERSIST_FOLDER_TARGET_INFO Info = {};
        CComPtr<IPersistFolder3> Persist;

        ok_hr(CoCreateInstance(CLSID_ShellFSFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IPersistFolder3, &Persist)), S_OK);
        Info.csidl = Folders[i];
        Info.dwAttributes = -1;
        Info.pidlTargetFolder = Folders[i] == -1 ? (PIDLIST_ABSOLUTE)Drives : NULL;
        ok_hr(Persist->InitializeEx(NULL, Drives, &Info), S_OK);
    }
}

static HRESULT AskForDrop(IShellFolder *Folder, PCWSTR Name)
{
    CComPtr<IDropTarget> Target;
    PIDLIST_RELATIVE Item = NULL;
    PCUITEMID_CHILD Child;
    HRESULT hr = Parse(Folder, Name, &Item);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return S_FALSE;
    Child = Item;
    hr = Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IDropTarget, &Target));
    ok(SUCCEEDED(hr) == (Target != NULL), "result %lx, target %p\n", hr, (void *)Target);
    ILFree(Item);
    return hr;
}

static void TestTypes(IShellFolder *Folder)
{
    WCHAR Name[256];
    UINT Room = MAX_PATH - 2 - (UINT)wcslen(s_Root), i;

    ok_hr(AskForDrop(Folder, L"sub"), S_OK);
    ok_hr(AskForDrop(Folder, L"nothing" TYPE), E_NOTIMPL);

    StringCchCopyW(Name, _countof(Name), L"a.");
    for (i = 2; i < Room && i < 250; i++)
        Name[i] = L'x';
    Name[i] = UNICODE_NULL;
    MakeFile(Name);
    ok_hr(AskForDrop(Folder, Name), E_NOTIMPL);

    ok_hr(AskForDrop(Folder, L"handled" TYPE L"2"), REGDB_E_CLASSNOTREG);
}

static void TestIcon(IShellFolder *Folder, PCWSTR Name, PCSTR Format, PCWSTR File, int Index)
{
    CComPtr<IExtractIconW> Icon;
    PIDLIST_RELATIVE Item = NULL;
    PCUITEMID_CHILD Child;
    WCHAR Path[MAX_PATH], Location[MAX_PATH] = L"";
    CHAR System[MAX_PATH], Settings[1024];
    int Found = 0;
    UINT Flags = 0;

    GetSystemDirectoryA(System, _countof(System));
    StringCchPrintfA(Settings, _countof(Settings), Format, System, System);
    MakeDirectory(Name);
    StringCchPrintfW(Path, _countof(Path), L"%s\\desktop.ini", Name);
    MakeFile(Path, Settings);
    MakePath(Path, Name);
    SetFileAttributesW(Path, FILE_ATTRIBUTE_READONLY);
    ok_hr(Parse(Folder, Name, &Item), S_OK);
    Child = Item;
    ok_hr(Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)), S_OK);
    if (Icon)
        ok_hr(Icon->GetIconLocation(GIL_FORSHELL, Location, _countof(Location), &Found, &Flags), S_OK);
    if (Flags & GIL_NOTFILENAME)
    {
        GetSystemDirectoryW(Path, _countof(Path));
        PathAppendW(Path, File);
        ok_wstr(Location, L"*");
        ok_int(Found, Shell_GetCachedImageIndexW(Path, Index, 0));
    }
    else
    {
        ok(!_wcsicmp(PathFindFileNameW(Location), File), "%S: %S\n", Name, Location);
        ok(Found == Index, "%S: index %d\n", Name, Found);
    }
    ILFree(Item);
}

static void TestIcons(IShellFolder *Folder)
{
    WCHAR Icon[MAX_PATH];

    GetSystemDirectoryW(Icon, _countof(Icon));
    StringCchCatW(Icon, _countof(Icon), L"\\user32.dll,-103");
    ok_long(SetClass(L"CLSID\\" CLASS_TEXT L"\\DefaultIcon", Icon), ERROR_SUCCESS);
    TestIcon(Folder, L"icon1", "[.ShellClassInfo]\r\nIconFile=%s\\shell32.dll\r\nIconIndex=4\r\n", L"shell32.dll", 4);
    TestIcon(Folder, L"icon2", "[.ShellClassInfo]\r\nIconFile=%s\\shell32.dll\r\nIconIndex=4\r\n"
             "IconResource=%s\\user32.dll,-1234\r\n", L"user32.dll", -1234);
    TestIcon(Folder, L"icon3", "[.ShellClassInfo]\r\nCLSID={6E2B6D27-6A1C-4B5F-8B0E-5B1D3C1F7A10}\r\n", L"user32.dll", -103);
}

/* A mount point needs no privilege, a symbolic link does */
static BOOL MakeJunction(PCWSTR Name, PCWSTR Target)
{
    struct
    {
        DWORD Tag;
        WORD Length, Reserved, NameOffset, NameLength, PrintOffset, PrintLength;
        WCHAR Path[MAX_PATH + 8];
    } Data = {};
    WCHAR Path[MAX_PATH], Full[MAX_PATH];
    HANDLE Directory;
    DWORD Returned;
    BOOL Done;

    MakeDirectory(Name);
    MakePath(Path, Name);
    MakePath(Full, Target);
    StringCchPrintfW(Data.Path, _countof(Data.Path), L"\\??\\%s", Full);
    Data.Tag = IO_REPARSE_TAG_MOUNT_POINT;
    Data.NameLength = (WORD)(wcslen(Data.Path) * sizeof(WCHAR));
    Data.PrintOffset = Data.NameLength + sizeof(WCHAR);
    Data.Length = Data.PrintOffset + sizeof(WCHAR) + 4 * sizeof(WORD);
    Directory = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    Done = DeviceIoControl(Directory, FSCTL_SET_REPARSE_POINT, &Data, Data.Length + 8, NULL, 0, &Returned, NULL);
    CloseHandle(Directory);
    return Done;
}

static void TestStorage(void)
{
    CComPtr<IStorage> Storage;

    MakeDirectory(L"store");
    MakeDirectory(L"store\\inner");
    MakeDirectory(L"store\\inner\\deep");
    MakeDirectory(L"target");
    MakeFile(L"target\\kept.txt");
    ok_hr(OpenFolder(L"store\\inner", IID_PPV_ARG(IStorage, &Storage)), S_OK);
    if (!Storage)
        return;
    if (MakeJunction(L"store\\inner\\deep\\link", L"target"))
    {
        ok(Exists(L"store\\inner\\deep\\link\\kept.txt"), "the link leads nowhere\n");
        ok_hr(Storage->DestroyElement(L"deep"), S_OK);
        ok(!Exists(L"store\\inner\\deep"), "deep is still there\n");
        ok(Exists(L"target\\kept.txt"), "the target of the link was emptied\n");
    }
    else
    {
        skip("no link: error %lu\n", GetLastError());
    }
}

static void RemoveAll(PCWSTR Path)
{
    WCHAR Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Search;

    StringCchPrintfW(Child, _countof(Child), L"%s\\*", Path);
    Search = FindFirstFileW(Child, &Data);
    if (Search != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            StringCchPrintfW(Child, _countof(Child), L"%s\\%s", Path, Data.cFileName);
            SetFileAttributesW(Child, FILE_ATTRIBUTE_NORMAL);
            if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileW(Child);
            else if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                RemoveDirectoryW(Child);
            else
                RemoveAll(Child);
        } while (FindNextFileW(Search, &Data));
        FindClose(Search);
    }
    RemoveDirectoryW(Path);
}

START_TEST(FileSystemFolder)
{
    CComPtr<IShellFolder> Folder;
    WCHAR Temp[MAX_PATH];

    ok_hr(CoInitialize(NULL), S_OK);
    GetTempPathW(_countof(Temp), Temp);
    GetLongPathNameW(Temp, Temp, _countof(Temp));
    StringCchPrintfW(s_Root, _countof(s_Root), L"%slntfolder%lx", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(s_Root, NULL), "error %lu\n", GetLastError());
    MakeDirectory(L"sub");
    MakeFile(L"file.txt");
    MakeFile(LONG_NAME);
    MakeFile(L"nothing" TYPE);

    MakeFile(L"handled" TYPE L"2");
    ok_long(SetClass(TYPE L"2\\shellex\\DropHandler", CLASS_TEXT), ERROR_SUCCESS);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);

    ok_hr(SHGetDesktopFolder(&s_Desktop), S_OK);
    ok_hr(OpenFolder(L"", IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
    if (Folder)
    {
        TestParse(Folder);
        TestDescribed(Folder);
        TestAttributes(Folder);
        TestCompare(Folder);
        TestNames(Folder);
        TestDots(Folder);
        TestTargets();
        TestTypes(Folder);
        TestIcons(Folder);
        TestStorage();
    }

    Folder.Release();
    s_Desktop.Release();
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASSES TYPE L"2");
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASSES L"CLSID\\" CLASS_TEXT);
    RemoveAll(s_Root);
    CoUninitialize();
}
