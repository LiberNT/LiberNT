/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the shell's folders share: columns, order, association keys, menu answers and opening a folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define KNOWN_TEXT L"{11111111-2222-3333-4444-555555555555}"

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

static struct
{
    HRESULT Apartment, Desktop;
    BOOL Shell, ShellTakes, ExecuteWorks;
    unsigned InShell, Executed;
    WCHAR Opened[TEXT_ROOM], Parameters[TEXT_ROOM];
} World;

extern "C" {

HRESULT WINAPI CoGetApartmentType(APTTYPE *, APTTYPEQUALIFIER *) { return World.Apartment; }
HWND WINAPI GetShellWindow(void) { return World.Shell ? (HWND)0x77 : NULL; }

BOOL WINAPI SHCreateFromDesktop(PEXPLORER_CMDLINE_PARSE_RESULTS Request)
{
    World.InShell++;
    HOST_CHECK(Request->dwFlags == (SH_EXPLORER_CMDLINE_FLAG_IDLIST | SH_EXPLORER_CMDLINE_FLAG_SELECT));
    SHGetPathFromIDListW(Request->pidlPath, World.Opened);
    return World.ShellTakes;
}

BOOL WINAPI ShellExecuteExW(LPSHELLEXECUTEINFOW Info)
{
    World.Executed++;
    HOST_CHECK(!wcscmp(Info->lpFile, L"explorer.exe") && Info->nShow == SW_SHOWNORMAL);
    wcscpy(World.Parameters, Info->lpParameters);
    return World.ExecuteWorks;
}

/* The desktop of these tests names an item by its path */
HRESULT WINAPI SHGetDesktopFolder(IShellFolder **Folder)
{
    class CDesktop : public CFSFolder
    {
    public:
        STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, DWORD, LPSTRRET Value) override
        {
            WCHAR Path[MAX_PATH];

            return SHGetPathFromIDListW(Item, Path) ? SHSetStrRet(Value, Path) : E_INVALIDARG;
        }
    };

    *Folder = NULL;
    return FAILED(World.Desktop) ? World.Desktop : ShellObjectCreator<CDesktop>(IID_PPV_ARG(IShellFolder, Folder));
}

}

static void ListedItems(void)
{
    const SFGAOF All = SFGAO_FOLDER | SFGAO_HIDDEN | SFGAO_SYSTEM | SFGAO_NONENUMERATED;
    const SHCONTF Both = SHCONTF_FOLDERS | SHCONTF_NONFOLDERS;
    LPITEMIDLIST File = MakeItem(L"a", 0), Directory = MakeItem(L"d", FILE_ATTRIBUTE_DIRECTORY),
                 Hidden = MakeItem(L"h", FILE_ATTRIBUTE_HIDDEN), Super = MakeItem(L"s", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
    CComPtr<CFSFolder> Folder;

    HOST_CHECK(SHELL_GetDefaultFolderEnumSHCONTF() == Both);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(SHELL_IncludeItemInFolderEnum(Folder, File, All, Both));
    HOST_CHECK(SHELL_IncludeItemInFolderEnum(Folder, File, All, SHCONTF_NONFOLDERS));
    HOST_CHECK(!SHELL_IncludeItemInFolderEnum(Folder, File, All, SHCONTF_FOLDERS));
    HOST_CHECK(SHELL_IncludeItemInFolderEnum(Folder, Directory, All, SHCONTF_FOLDERS));
    HOST_CHECK(!SHELL_IncludeItemInFolderEnum(Folder, Directory, All, SHCONTF_NONFOLDERS));
    HOST_CHECK(!SHELL_IncludeItemInFolderEnum(Folder, Hidden, SFGAO_HIDDEN, Both));
    HOST_CHECK(SHELL_IncludeItemInFolderEnum(Folder, Hidden, SFGAO_HIDDEN, Both | SHCONTF_INCLUDEHIDDEN));
    HOST_CHECK(!SHELL_IncludeItemInFolderEnum(Folder, Super, SFGAO_HIDDEN | SFGAO_SYSTEM, Both | SHCONTF_INCLUDEHIDDEN));
    HOST_CHECK(SHELL_IncludeItemInFolderEnum(Folder, Super, SFGAO_HIDDEN | SFGAO_SYSTEM,
                                             Both | SHCONTF_INCLUDEHIDDEN | SHCONTF_INCLUDESUPERHIDDEN));
    HOST_CHECK(!SHELL_IncludeItemInFolderEnum(Folder, Hidden, SFGAO_NONENUMERATED, Both));
    Folder.Release();
    ILFree(File);
    ILFree(Directory);
    ILFree(Hidden);
    ILFree(Super);
    Forget();
}

static void ColumnValues(void)
{
    const SHCOLUMNID Name = { FMTID_Storage, PID_STG_NAME }, Kind = { FMTID_Storage, PID_STG_STORAGETYPE },
                     Comment = { FMTID_SummaryInformation, PIDSI_COMMENTS }, None = { FMTID_Storage, 99 };
    LPITEMIDLIST File = MakeItem(L"a.abc", FILE_ATTRIBUTE_ARCHIVE, 3000);
    CComPtr<CFSFolder> Folder;
    VARIANT Value;

    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(SHELL_MapSCIDToColumn(Folder, &Name) == SHFSF_COL_NAME);
    HOST_CHECK(SHELL_MapSCIDToColumn(Folder, &Comment) == SHFSF_COL_COMMENT);
    HOST_CHECK(SHELL_MapSCIDToColumn(Folder, &None) == E_FAIL);
    for (int Fast = 0; Fast < 2; Fast++)
    {
        HOST_CHECK(SH32_GetDetailsOfPKeyAsVariant(Folder, File, &Kind, &Value, Fast) == S_OK);
        HOST_CHECK(V_VT(&Value) == VT_BSTR && !wcscmp(V_BSTR(&Value), L".abc type"));
        CoTaskMemFree(V_BSTR(&Value));
        HOST_CHECK(FAILED(SH32_GetDetailsOfPKeyAsVariant(Folder, File, &None, &Value, Fast)));
    }
    HOST_CHECK(SHELL_GetDetailsOfAsStringVariant(static_cast<IShellFolder *>(static_cast<IShellFolder2 *>(Folder)), File,
                                                 SHFSF_COL_SIZE, &Value) == S_OK);
    HOST_CHECK(V_VT(&Value) == VT_BSTR && !wcscmp(V_BSTR(&Value), L"3 KB"));
    CoTaskMemFree(V_BSTR(&Value));
    HOST_CHECK(SHELL_GetDetailsOfAsStringVariant(static_cast<IShellFolder2 *>(Folder), File, 99, &Value) == E_INVALIDARG);
    HOST_CHECK(V_VT(&Value) == VT_EMPTY);
    Folder.Release();
    ILFree(File);
    Forget();
}

static void ItemOrders(void)
{
    LPITEMIDLIST Read = MakeItem(L"a", FILE_ATTRIBUTE_READONLY), Archive = MakeItem(L"b", FILE_ATTRIBUTE_ARCHIVE),
                 Directory = MakeItem(L"d", FILE_ATTRIBUTE_DIRECTORY), One = ILCombine(Directory, Read), Two = ILCombine(Directory, Archive);
    CComPtr<CFSFolder> Folder;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK((SHORT)HRESULT_CODE(SHELL32_CompareDetails(Folder, SHFSF_COL_FATTS, Archive, Read)) < 0);
    HOST_CHECK((SHORT)HRESULT_CODE(SHELL32_CompareDetails(Folder, SHFSF_COL_FATTS, Read, Archive)) > 0);
    HOST_CHECK(SHELL32_CompareDetails(Folder, SHFSF_COL_FATTS, Read, Read) == S_OK);
    HOST_CHECK(SHELL32_CompareDetails(Folder, SHCIDS_CANONICALONLY | SHFSF_COL_FATTS, Read, Read) == S_OK);
    HOST_CHECK((SHORT)HRESULT_CODE(SHELL32_CompareChildren(Folder, 0, One, Two)) < 0);
    HOST_CHECK((SHORT)HRESULT_CODE(SHELL32_CompareChildren(Folder, 0, Directory, One)) < 0);
    HOST_CHECK((SHORT)HRESULT_CODE(SHELL32_CompareChildren(Folder, 0, One, Directory)) > 0);
    HOST_CHECK(SHELL32_CompareChildren(Folder, 0, Directory, Directory) == S_OK);
    Folder.Release();
    ILFree(Read);
    ILFree(Archive);
    ILFree(Directory);
    ILFree(One);
    ILFree(Two);
    Forget();
}

/* The keys of an item, one line each, without the root */
static void HasKeys(LPCITEMIDLIST Item, UINT Count, const WCHAR *Expected)
{
    PCUITEMID_CHILD Items[2] = { Item, Item };
    CRegKeyHandleArray Keys_;
    NAME All;

    All.Text[0] = 0;
    AddFSClassKeysToArray(Count, Items, Keys_, Keys_);
    for (UINT Index = 0; Index < Keys_.cKeys; Index++)
    {
        wcscat(All.Text, ((HOST_KEY *)Keys_.hKeys[Index])->Path + 5);
        wcscat(All.Text, L";");
    }
    HOST_CHECK_MSG(!wcscmp(All.Text, Expected), "%u keys", Keys_.cKeys);
}

static LPITEMIDLIST LongItem(size_t Length)
{
    NAME Name;
    LPITEMIDLIST Short = MakeItem(L"a", 0), Item;
    const size_t Start = (BYTE *)_ILGetFileStructW(Short)->wszName - (BYTE *)Short, Size = Start + (Length + 1) * sizeof(WCHAR) + sizeof(WORD);

    Item = (LPITEMIDLIST)SHAlloc((DWORD)Size + sizeof(WORD));
    memcpy(Item, Short, Start);
    memcpy((BYTE *)Item + Start, Repeat(Name.Text, L"a.", 'x', Length), (Length + 1) * sizeof(WCHAR));
    Item->mkid.cb = (USHORT)Size;
    *(WORD *)((BYTE *)Item + Size - sizeof(WORD)) = (WORD)((BYTE *)_ILGetFileStructW(Short) - (BYTE *)Short);
    *(WORD *)((BYTE *)Item + Size) = 0;
    ((FileStructW *)((BYTE *)Item + (Start - FIELD_OFFSET(FileStructW, wszName))))->cbLen = (WORD)(Size - Start + FIELD_OFFSET(FileStructW, wszName));
    ILFree(Short);
    return Item;
}

static void AssociationKeys(void)
{
    static const WCHAR *const Common[] = { L"HKCR\\*", L"HKCR\\AllFilesystemObjects", L"HKCR\\Folder", L"HKCR\\Directory",
                                           L"HKCR\\Drive", L"HKCR\\Unknown", L"HKCR\\SystemFileAssociations\\.abc",
                                           L"HKCR\\SystemFileAssociations\\text", L"HKCR\\CLSID\\" KNOWN_TEXT };
    LPITEMIDLIST File = MakeItem(L"a.abc", 0), Directory = MakeItem(L"d.abc", FILE_ATTRIBUTE_DIRECTORY), Bare = MakeItem(L"bare", 0),
                 Drive = _ILCreateDrive(L"C:\\"), Long;
    CRegKeyHandleArray Many;
    CLSID Class;
    NAME Key;

    for (unsigned Index = 0; Index < _countof(Common); Index++)
        RegistryValue(Common[Index], NULL, L"");
    HasKeys(Directory, 1, L"Folder;AllFilesystemObjects;Directory;");
    HasKeys(Drive, 1, L"Drive;Folder;");
    HasKeys(File, 1, L"Unknown;SystemFileAssociations\\.abc;*;AllFilesystemObjects;");
    HasKeys(File, 2, L"SystemFileAssociations\\.abc;*;AllFilesystemObjects;");
    RegistryValue(L"HKCR\\.abc", NULL, L"abcfile");
    RegistryValue(L"HKCR\\.abc", L"PerceivedType", L"text");
    HasKeys(File, 1, L".abc;Unknown;SystemFileAssociations\\.abc;SystemFileAssociations\\text;*;AllFilesystemObjects;");
    RegistryValue(L"HKCR\\abcfile", NULL, L"");
    HasKeys(File, 1, L"abcfile;SystemFileAssociations\\.abc;SystemFileAssociations\\text;*;AllFilesystemObjects;");
    UserChoice = L"chosen";
    HasKeys(File, 1, L"abcfile;SystemFileAssociations\\.abc;SystemFileAssociations\\text;*;AllFilesystemObjects;");
    RegistryValue(L"HKCR\\chosen", NULL, L"");
    HasKeys(File, 1, L"chosen;SystemFileAssociations\\.abc;SystemFileAssociations\\text;*;AllFilesystemObjects;");
    UserChoice = NULL;

    CLSIDFromString(KNOWN_TEXT, &Class);
    HOST_CHECK(!AddClsidKeyToArray(Class, Many, Many) && Many.cKeys == 1);
    HOST_CHECK(AddClassKeyToArray(L"nothing", Many, Many) == ERROR_FILE_NOT_FOUND && Many.cKeys == 1);
    for (unsigned Index = 1; Index < 16; Index++)
        HOST_CHECK(!AddClassKeyToArray(L"Folder", Many, Many));
    HOST_CHECK(AddClassKeyToArray(L"Folder", Many, Many) == ERROR_MORE_DATA && Many.cKeys == 16);
    CloseRegKeyArray(Many.hKeys, Many.cKeys);
    Many.cKeys = 0;

    AddPidlClassKeysToArray(Directory, Many, Many);
    HOST_CHECK(Many.cKeys == 3);
    CloseRegKeyArray(Many.hKeys, Many.cKeys);
    Many.cKeys = 0;
    HasKeys(Bare, 1, L"Unknown;*;AllFilesystemObjects;");

    /* An item can come from another program with a name no file has */
    RegistryValue(L"HKCR\\.abc", L"PerceivedType", L"");
    wcscpy(Key.Text, L"HKCR\\SystemFileAssociations\\");
    Long = LongItem(255);
    HasKeys(Long, 2, L"*;AllFilesystemObjects;");
    ILFree(Long);
    Long = LongItem(900);
    HasKeys(Long, 2, L"*;AllFilesystemObjects;");
    ILFree(Long);

    ILFree(File);
    ILFree(Directory);
    ILFree(Bare);
    ILFree(Drive);
    Forget();
}

static void MenuAnswers(void)
{
    IDataObject *Data = (IDataObject *)0x1000;

    HOST_CHECK(SHELL32_DefaultContextMenuCallBack(NULL, Data, DFM_MERGECONTEXTMENU) == S_OK);
    HOST_CHECK(SHELL32_DefaultContextMenuCallBack(NULL, Data, DFM_INVOKECOMMAND) == S_FALSE);
    HOST_CHECK(SHELL32_DefaultContextMenuCallBack(NULL, Data, DFM_GETDEFSTATICID) == S_FALSE);
    HOST_CHECK(SHELL32_DefaultContextMenuCallBack(NULL, Data, DFM_VALIDATECMD) == E_NOTIMPL);
    HOST_CHECK(SHELL32_ShowPropertiesDialog(NULL) == E_INVALIDARG);
    HOST_CHECK(SHCreateLinks(NULL, NULL, Data, 0, NULL) == E_NOTIMPL);
}

static void Children(void)
{
    LPITEMIDLIST Directory = MakeItem(L"sub", FILE_ATTRIBUTE_DIRECTORY), File = MakeItem(L"a.txt", 0), Both = ILCombine(Directory, File),
                 List = NULL, Parsed;
    CComPtr<CFSFolder> Folder;
    WCHAR Path[MAX_PATH], Rest[] = L"a.txt", Missing[] = L"none";
    STRRET Name;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub\\a.txt", 0, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(SHELL32_GetDisplayNameOfChild(Folder, Both, SHGDN_FORPARSING, &Name) == S_OK && !wcscmp(Name.pOleStr, L"C:\\dir\\sub\\a.txt"));
    CoTaskMemFree(Name.pOleStr);
    HOST_CHECK(SHELL32_GetDisplayNameOfChild(Folder, Directory, SHGDN_FORPARSING, &Name) == S_OK && !wcscmp(Name.pOleStr, L"C:\\dir\\sub"));
    CoTaskMemFree(Name.pOleStr);
    FailAllocationAfter = 0;
    HOST_CHECK(SHELL32_GetDisplayNameOfChild(Folder, Both, SHGDN_FORPARSING, &Name) == E_OUTOFMEMORY);
    FailAllocationAfter = -1;
    HOST_CHECK(SHELL_CreateAbsolutePidl(Folder, Both, &List) == S_OK && SHGetPathFromIDListW(List, Path) &&
               !wcscmp(Path, L"C:\\dir\\sub\\a.txt"));
    ILFree(List);
    HOST_CHECK(SHELL_QueryInfoTipAlloc(Folder, 0, NULL, NULL) == E_INVALIDARG);

    Parsed = ILClone(Directory);
    HOST_CHECK(SHELL32_ParseNextElement(Folder, NULL, NULL, &Parsed, Missing, NULL, NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    HOST_CHECK(ILIsEqual(Parsed, Directory));
    HOST_CHECK(SHELL32_ParseNextElement(Folder, NULL, NULL, &Parsed, Rest, NULL, NULL) == S_OK && ILGetNext(Parsed)->mkid.cb);
    ILFree(Parsed);
    Folder.Release();
    ILFree(Directory);
    ILFree(File);
    ILFree(Both);
    Forget();
}

static HRESULT Open(const WCHAR *Folder, const WCHAR *Item, BOOL Shell, BOOL ShellTakes, BOOL ExecuteWorks)
{
    LPITEMIDLIST List = MakeList(Folder), Child = Item ? MakeItem(Item, 0) : NULL;
    PCUITEMID_CHILD Children[1] = { Child };
    HRESULT Result;

    memset(&World, 0, sizeof(World));
    World.Shell = Shell;
    World.ShellTakes = ShellTakes;
    World.ExecuteWorks = ExecuteWorks;
    Result = SHOpenFolderAndSelectItems(List, Item ? 1 : 0, Item ? Children : NULL, 0);
    ILFree(List);
    ILFree(Child);
    return Result;
}

static void OpenFolders(void)
{
    LPITEMIDLIST List = MakeList(L"C:\\dir"), Whole = MakeList(L"C:\\dir\\b.txt");
    PCUITEMID_CHILD Children[1] = { Whole };
    NAME Long;

    HOST_CHECK(Open(L"C:\\dir", L"a.txt", TRUE, TRUE, FALSE) == S_OK && World.InShell == 1 && !World.Executed);
    HOST_CHECK(!wcscmp(World.Opened, L"C:\\dir\\a.txt"));
    HOST_CHECK(Open(L"C:\\dir", NULL, TRUE, TRUE, FALSE) == S_OK && !wcscmp(World.Opened, L"C:\\dir"));
    HOST_CHECK(Open(L"C:\\dir", L"a.txt", TRUE, FALSE, TRUE) == S_OK && World.InShell == 1 && World.Executed == 1);
    HOST_CHECK(!wcscmp(World.Parameters, L"/select,\"C:\\dir\\a.txt\""));
    HOST_CHECK(Open(L"C:\\dir", L"a.txt", FALSE, TRUE, TRUE) == S_OK && !World.InShell && World.Executed == 1);
    HOST_CHECK(Open(L"C:\\dir", L"a.txt", FALSE, TRUE, FALSE) == E_FAIL && World.Executed == 1);
    HOST_CHECK(FAILED(Open(Repeat(Long.Text, L"C:\\d", 'd', 250), L"a long name.txt", FALSE, TRUE, TRUE)) && !World.Executed);

    /* Some programs give the whole list where only the child belongs */
    memset(&World, 0, sizeof(World));
    World.Shell = World.ShellTakes = TRUE;
    HOST_CHECK(SHOpenFolderAndSelectItems(List, 1, Children, 0) == S_OK && !wcscmp(World.Opened, L"C:\\dir\\b.txt"));
    HOST_CHECK(SHOpenFolderAndSelectItems(NULL, 0, NULL, 0) == E_INVALIDARG);
    HOST_CHECK(SHOpenFolderAndSelectItems(List, 1, NULL, 0) == E_INVALIDARG);
    World.Apartment = CO_E_NOTINITIALIZED;
    HOST_CHECK(SHOpenFolderAndSelectItems(List, 0, NULL, 0) == CO_E_NOTINITIALIZED);
    World.Apartment = S_OK;
    World.Shell = FALSE;
    World.Desktop = E_OUTOFMEMORY;
    HOST_CHECK(SHOpenFolderAndSelectItems(List, 0, NULL, 0) == E_OUTOFMEMORY);
    ILFree(List);
    ILFree(Whole);
    Forget();
}

int main(int Count, char **Arguments)
{
    static const struct { const char *Name; void (*Run)(void); } Parts[] =
    {
        { "items", ListedItems }, { "columns", ColumnValues }, { "orders", ItemOrders }, { "answers", MenuAnswers }, { "children", Children },
        { "open", OpenFolders }, { "keys", AssociationKeys }
    };

    for (unsigned Index = 0; Index < _countof(Parts); Index++)
    {
        if (Count < 2 || !strcmp(Arguments[1], Parts[Index].Name))
            Parts[Index].Run();
    }
    return HOST_CHECK_DONE();
}
