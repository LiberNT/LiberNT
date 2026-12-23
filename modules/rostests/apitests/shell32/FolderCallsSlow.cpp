/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a window asks of a folder does not wait for its server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <undocshell.h>
#include <shellutils.h>
#include <heldserver.h>
#include <uncshare.h>

typedef struct _CALL
{
    PCWSTR Root;
    PCWSTR Child;
    void (*Ask)(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item);
} CALL;

/* a directory with attributes that make the shell look for its desktop.ini */
class CUnaskedDirectory : public IFileSystemBindData
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IFileSystemBindData ? static_cast<IFileSystemBindData *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *) override { return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        ZeroMemory(Data, sizeof(*Data));
        Data->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY;
        return S_OK;
    }
};

static void AskName(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    STRRET Name;

    ok_hr(Parent->GetDisplayNameOf(Child, SHGDN_INFOLDER, &Name), S_OK);
    StrRetToBufW(&Name, Child, NULL, 0);
}

static void AskTitle(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComHeapPtr<WCHAR> Name;

    ok_hr(SHGetNameFromIDList(Item, SIGDN_NORMALDISPLAY, &Name), S_OK);
}

static void AskAttributes(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    SFGAOF Attributes = SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_CANRENAME | SFGAO_CANDELETE | SFGAO_DROPTARGET;

    ok_hr(Parent->GetAttributesOf(1, &Child, &Attributes), S_OK);
    ok(Attributes & SFGAO_FOLDER, "Attributes 0x%lx\n", Attributes);
}

static void AskFolder(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IShellFolder> Folder;

    ok_hr(Parent->BindToObject(Child, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
}

static HRESULT CreateView(IShellFolder *Folder, IShellFolderView **View)
{
    CComPtr<IShellView> Created;
    HRESULT hr = Folder->CreateViewObject(NULL, IID_PPV_ARG(IShellView, &Created));

    return SUCCEEDED(hr) ? Created->QueryInterface(IID_PPV_ARG(IShellFolderView, View)) : hr;
}

static void AskBackground(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IShellFolder> Folder;
    CComPtr<IShellFolderView> View;
    CComPtr<IShellFolderViewCB> Callback;
    SFVM_CUSTOMVIEWINFO_DATA Data = { sizeof(Data) };

    ok_hr(Parent->BindToObject(Child, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
    ok_hr(CreateView(Folder, &View), S_OK);
    ok_hr(View->SetCallback(NULL, &Callback), S_OK);
    ok(Callback != NULL, "The view has no callback\n");
    if (Callback)
        ok_hr(Callback->MessageSFVCB(SFVM_GET_CUSTOMVIEWINFO, 0, (LPARAM)&Data), E_ACCESSDENIED);
}

static void AskViewState(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IPropertyBag> Bag;
    CComVariant Value;

    Value.vt = VT_BSTR;
    if (SUCCEEDED(SHGetViewStatePropertyBag(Item, L"Shell", SHGVSPB_FOLDER, IID_PPV_ARG(IPropertyBag, &Bag))))
        Bag->Read(L"FolderType", &Value, NULL);
}

static void AskDrop(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IDropTarget> Target;
    CComPtr<IDataObject> Data;
    DWORD Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    WCHAR Path[MAX_PATH];
    PIDLIST_ABSOLUTE File;
    POINTL Point = {};

    GetSystemDirectoryW(Path, _countof(Path));
    File = ILCreateFromPathW(Path);
    ok_hr(SHCreateDataObject(NULL, 1, (PCUITEMID_CHILD_ARRAY)&File, NULL, IID_PPV_ARG(IDataObject, &Data)), S_OK);
    ILFree(File);
    ok_hr(Parent->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IDropTarget, &Target)), S_OK);
    if (!Target || !Data)
        return;
    ok_hr(Target->DragEnter(Data, MK_LBUTTON, Point, &Effect), S_OK);
    ok_hr(Target->DragOver(MK_LBUTTON, Point, &Effect), S_OK);
    ok_hr(Target->DragLeave(), S_OK);
}

static void AskIcon(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IExtractIconW> Icon;
    WCHAR File[MAX_PATH];
    UINT Flags;
    int Index;

    ok_hr(Parent->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)), S_OK);
    if (Icon)
        ok_hr(Icon->GetIconLocation(GIL_FORSHELL, File, _countof(File), &Index, &Flags), S_OK);
}

static void AskNameLength(IShellFolder *Parent, PCUITEMID_CHILD Child, PCIDLIST_ABSOLUTE Item)
{
    CComPtr<IItemNameLimits> Limits;
    int Length = 0;

    if (SUCCEEDED(Parent->QueryInterface(IID_PPV_ARG(IItemNameLimits, &Limits))))
        Limits->GetMaxLength(L"Q:\\", &Length);
}

static DWORD WINAPI AskThread(PVOID Parameter)
{
    const CALL *Call = (const CALL *)Parameter;
    CCoInit Init;
    CUnaskedDirectory Data;
    CComPtr<IBindCtx> Context;
    CComPtr<IShellFolder> Parent;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;
    PCUITEMID_CHILD Child;

    if (Call->Child)
    {
        ok_hr(CreateBindCtx(0, &Context), S_OK);
        ok_hr(Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data), S_OK);
    }
    ok_hr(SHParseDisplayName(Call->Child ? Call->Child : Call->Root, Context, &Item, 0, NULL), S_OK);
    if (Item)
        ok_hr(SHBindToParent(Item, IID_PPV_ARG(IShellFolder, &Parent), &Child), S_OK);
    if (Parent)
        Call->Ask(Parent, Child, Item);
    return 0;
}

static void TestCall(PCSTR What, UCHAR Number, BOOL Drive, void (*Ask)(IShellFolder *, PCUITEMID_CHILD, PCIDLIST_ABSOLUTE))
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH];
    CALL Call = { L"Q:\\", NULL, Ask };
    HELD_SERVER Server;
    HANDLE Events[2];
    DWORD First;

    winetest_push_context("%s", What);
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        winetest_pop_context();
        return;
    }
    if (Drive)
    {
        wsprintfW(Target, L"\\Device\\LanmanRedirector\\;Q:\\127.0.0.%u\\lntheld", Number);
        ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH, L"Q:", Target), "error %lu\n", GetLastError());
        ok(GetDriveTypeW(L"Q:\\") == DRIVE_REMOTE, "Type %u\n", GetDriveTypeW(L"Q:\\"));
    }
    else
    {
        HeldServerPath(Number, L"\\lntheld\\folder", Path, _countof(Path));
        Call.Child = Path;
    }
    Events[1] = Server.Asked;
    Events[0] = CreateThread(NULL, 0, AskThread, &Call, 0, NULL);
    First = WaitForMultipleObjects(2, Events, FALSE, INFINITE);
    ok(First == WAIT_OBJECT_0, "The server was asked\n");
    EndHeldServer(&Server);
    WaitForSingleObject(Events[0], INFINITE);
    CloseHandle(Events[0]);
    if (Drive)
        DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_RAW_TARGET_PATH | DDD_EXACT_MATCH_ON_REMOVE, L"Q:", Target);
    winetest_pop_context();
}

/* what desktop.ini says of a folder is still known */
static void TestDesktopIni(void)
{
    static const WCHAR Entry[] = L"@%SystemRoot%\\system32\\shell32.dll,-9216";
    WCHAR Root[MAX_PATH], Path[MAX_PATH], IniFile[MAX_PATH], Name[MAX_PATH] = L"", Expected[MAX_PATH] = L"";
    CComPtr<IShellFolder> Parent;
    CComPtr<IEnumIDList> Items;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;
    CComPtr<IExtractIconW> Icon;
    PITEMID_CHILD Child;
    CCoInit Init;
    STRRET String;
    UINT Flags;
    int Index;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    StringCchCatW(Root, _countof(Root), L"\\" UNC_SCRATCH_PREFIX L"ini");
    PathCombineW(Path, Root, L"named");
    PathCombineW(IniFile, Path, L"desktop.ini");
    ok(CreateDirectoryW(Root, NULL) && CreateDirectoryW(Path, NULL), "error %lu\n", GetLastError());
    ok(WritePrivateProfileStringW(L".ShellClassInfo", L"LocalizedResourceName", Entry, IniFile), "error %lu\n", GetLastError());
    ok(WritePrivateProfileStringW(L".ShellClassInfo", L"IconResource", L"%SystemRoot%\\system32\\shell32.dll,-235", IniFile),
       "error %lu\n", GetLastError());
    WritePrivateProfileStringW(NULL, NULL, NULL, IniFile);
    ok(SetFileAttributesW(Path, FILE_ATTRIBUTE_READONLY), "error %lu\n", GetLastError());
    ok(GetFileAttributesW(Path) & FILE_ATTRIBUTE_READONLY, "Attributes 0x%lx\n", GetFileAttributesW(Path));
    ok_hr(SHLoadIndirectString(Entry, Expected, _countof(Expected), NULL), S_OK);

    ok_hr(SHParseDisplayName(Path, NULL, &Item, 0, NULL), S_OK);
    ok_hr(SHBindToParent(Item, IID_PPV_ARG(IShellFolder, &Parent), NULL), S_OK);
    ok_hr(Parent->GetDisplayNameOf(ILFindLastID(Item), SHGDN_INFOLDER, &String), S_OK);
    ok_hr(StrRetToBufW(&String, NULL, Name, _countof(Name)), S_OK);
    ok(!wcscmp(Name, Expected), "The parsed folder is %S instead of %S\n", Name, Expected);

    ok_hr(Parent->EnumObjects(NULL, SHCONTF_FOLDERS, &Items), S_OK);
    ok_hr(Items->Next(1, &Child, NULL), S_OK);
    ok_hr(Parent->GetDisplayNameOf(Child, SHGDN_INFOLDER, &String), S_OK);
    ok_hr(StrRetToBufW(&String, Child, Name, _countof(Name)), S_OK);
    ok(!wcscmp(Name, Expected), "The listed folder is %S instead of %S\n", Name, Expected);
    ok_hr(Parent->GetDisplayNameOf(Child, SHGDN_INFOLDER | SHGDN_FORPARSING, &String), S_OK);
    ok_hr(StrRetToBufW(&String, Child, Name, _countof(Name)), S_OK);
    ok(!wcscmp(Name, L"named"), "The listed folder is %S\n", Name);
    ok_hr(Parent->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)), S_OK);
    ok_hr(Icon->GetIconLocation(GIL_FORSHELL, Name, _countof(Name), &Index, &Flags), S_OK);
    ok(!_wcsicmp(PathFindFileNameW(Name), L"shell32.dll") && Index == -235, "The icon is %S,%d\n", Name, Index);
    ILFree(Child);

    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    ok(DeleteFileW(IniFile), "error %lu\n", GetLastError());
    ok(RemoveDirectoryW(Path) && RemoveDirectoryW(Root), "error %lu\n", GetLastError());
}

START_TEST(FolderCallsSlow)
{
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    TestCall("Name", 51, FALSE, AskName);
    TestCall("Title", 52, FALSE, AskTitle);
    TestCall("Attributes", 53, FALSE, AskAttributes);
    TestCall("Folder", 54, FALSE, AskFolder);
    TestCall("Background", 55, FALSE, AskBackground);
    TestCall("View state", 56, FALSE, AskViewState);
    TestCall("Drop", 57, FALSE, AskDrop);
    TestCall("Icon", 58, FALSE, AskIcon);
    TestCall("Drive name", 61, TRUE, AskName);
    TestCall("Drive title", 62, TRUE, AskTitle);
    TestCall("Drive attributes", 63, TRUE, AskAttributes);
    TestCall("Drive name length", 64, TRUE, AskNameLength);
    TestCall("Drive drop", 65, TRUE, AskDrop);
    TestCall("Drive folder", 66, TRUE, AskFolder);
    TestCall("Drive icon", 67, TRUE, AskIcon);
    WSACleanup();
    TestDesktopIni();
}
