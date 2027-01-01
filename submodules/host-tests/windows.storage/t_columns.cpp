/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The columns of a folder: their headers, the value of each item and the order of two
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define KNOWN_TEXT L"{11111111-2222-3333-4444-555555555555}"

static const DWORD Defaults[] =
{
    SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, SHCOLSTATE_TYPE_INT | SHCOLSTATE_ONBYDEFAULT,
    SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, SHCOLSTATE_TYPE_DATE | SHCOLSTATE_ONBYDEFAULT,
    SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, SHCOLSTATE_TYPE_STR | SHCOLSTATE_SLOW
};

static BOOL ColumnShows(CFSFolder *Folder, LPCITEMIDLIST Item, UINT Column, const WCHAR *Expected, HRESULT Wanted = S_OK)
{
    SHELLDETAILS Details = {};
    HRESULT Result = Folder->GetDetailsOf(Item, Column, &Details);
    BOOL Equal;

    if (Result != Wanted || Details.str.uType != STRRET_WSTR)
        return FALSE;
    Equal = !wcscmp(Details.str.pOleStr, Expected);
    CoTaskMemFree(Details.str.pOleStr);
    return Equal;
}

static void Headers(void)
{
    static const UINT Titles[] =
    {
        IDS_SHV_COLUMN_NAME, IDS_SHV_COLUMN_SIZE, IDS_SHV_COLUMN_ITEMTYPE, IDS_SHV_COLUMN_MODIFIED,
        IDS_SHV_COLUMN_ATTRIBUTES, IDS_SHV_COLUMN_COMMENTS
    };
    static const UINT Properties[] = { PID_STG_NAME, PID_STG_SIZE, PID_STG_STORAGETYPE, PID_STG_WRITETIME, PID_STG_ATTRIBUTES, PIDSI_COMMENTS };
    CComPtr<CFSFolder> Folder;
    SHELLDETAILS Details;
    SHCOLUMNID Id;
    ULONG Sort = 9, Display = 9;
    WCHAR Title[32];
    DWORD State;

    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    for (UINT Column = 0; Column < _countof(Titles); Column++)
    {
        _snwprintf(Title, _countof(Title), L"string %u", Titles[Column]);
        HOST_CHECK(ColumnShows(Folder, NULL, Column, Title));
        HOST_CHECK(Folder->GetDefaultColumnState(Column, &State) == S_OK && State == Defaults[Column]);
        HOST_CHECK(Folder->MapColumnToSCID(Column, &Id) == S_OK && Id.pid == Properties[Column]);
        HOST_CHECK(IsEqualGUID(Id.fmtid, Column == SHFSF_COL_COMMENT ? FMTID_SummaryInformation : FMTID_Storage));
    }
    HOST_CHECK(Folder->GetDetailsOf(NULL, SHFSF_COL_SIZE, &Details) == S_OK && Details.fmt == LVCFMT_RIGHT && Details.cxChar == 10);
    CoTaskMemFree(Details.str.pOleStr);
    HOST_CHECK(Folder->GetDetailsOf(NULL, _countof(Titles), &Details) == E_INVALIDARG);
    HOST_CHECK(Folder->GetDetailsOf(NULL, 0, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->MapColumnToSCID(_countof(Titles), &Id) == E_INVALIDARG);
    HOST_CHECK(Folder->GetDefaultColumnState(_countof(Titles), &State) == E_INVALIDARG);
    HOST_CHECK(Folder->GetDefaultColumnState(0, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->GetDefaultColumn(0, &Sort, &Display) == S_OK && !Sort && !Display);
    HOST_CHECK(Folder->GetDefaultColumn(0, NULL, NULL) == S_OK);
    Folder.Release();
    Forget();
}

static void ItemValues(void)
{
    const SHCOLUMNID Size = { FMTID_Storage, PID_STG_SIZE }, Attributes = { FMTID_Storage, PID_STG_ATTRIBUTES },
                     Written = { FMTID_Storage, PID_STG_WRITETIME }, Kind = { FMTID_ShellDetails, PID_DESCRIPTIONID };
    LPITEMIDLIST File = MakeItem(L"a.abc", FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE, 3000), Drive = _ILCreateDrive(L"C:\\"),
                 Directory = MakeItem(L"d", FILE_ATTRIBUTE_DIRECTORY), Big = MakeItem(L"big", FILE_ATTRIBUTE_ARCHIVE, 5),
                 Classed = MakeItem(L"c." KNOWN_TEXT, FILE_ATTRIBUTE_DIRECTORY);
    CComPtr<CFSFolder> Folder;
    SHDESCRIPTIONID *Description;
    SHELLDETAILS Details;
    CLSID Known;
    VARIANT Value;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\big", FILE_ATTRIBUTE_ARCHIVE, 0x200000005ull);
    RegistryValue(L"HKCR\\.abc\\CLSID", NULL, KNOWN_TEXT);
    CLSIDFromString(KNOWN_TEXT, &Known);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_NAME, L"a.abc"));
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_SIZE, L"3 KB"));
    HOST_CHECK(ColumnShows(Folder, Big, SHFSF_COL_SIZE, L"8388609 KB"));
    HOST_CHECK(ColumnShows(Folder, Directory, SHFSF_COL_SIZE, L""));
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_TYPE, L".abc type"));
    HOST_CHECK(ColumnShows(Folder, Directory, SHFSF_COL_TYPE, L"File folder"));
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_MDATE, L"date 5a210000"));
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_FATTS, L"RA"));
    HOST_CHECK(ColumnShows(Folder, File, SHFSF_COL_COMMENT, L""));
    FailAllocationAfter = 0;
    HOST_CHECK(Folder->GetDetailsOf(File, SHFSF_COL_SIZE, &Details) == E_OUTOFMEMORY);
    FailAllocationAfter = -1;

    HOST_CHECK(Folder->GetDetailsEx(Big, &Size, &Value) == S_OK && V_VT(&Value) == VT_UI8 && V_UI8(&Value) == 0x200000005ull);
    HOST_CHECK(Folder->GetDetailsEx(File, &Attributes, &Value) == S_OK && V_VT(&Value) == VT_UI4 &&
               V_UI4(&Value) == (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE));
    HOST_CHECK(Folder->GetDetailsEx(File, &Written, &Value) == S_OK && V_VT(&Value) == VT_DATE && V_DATE(&Value) > 1);
    HOST_CHECK(Folder->GetDetailsEx(File, &Kind, &Value) == S_OK);
    Description = (SHDESCRIPTIONID *)V_ARRAY(&Value)->pvData;
    HOST_CHECK(Description->dwDescriptionId == SHDID_FS_FILE && IsEqualCLSID(Description->clsid, Known));
    HOST_CHECK(Folder->GetDetailsEx(Classed, &Kind, &Value) == S_OK);
    HOST_CHECK(Description->dwDescriptionId == SHDID_FS_DIRECTORY && IsEqualCLSID(Description->clsid, Known));
    HOST_CHECK(Folder->GetDetailsEx(Directory, &Kind, &Value) == S_OK);
    HOST_CHECK(Description->dwDescriptionId == SHDID_FS_DIRECTORY && IsEqualCLSID(Description->clsid, CLSID_NULL));
    HOST_CHECK(Folder->GetDetailsEx(Drive, &Size, &Value) == E_INVALIDARG);
    HOST_CHECK(Folder->GetDetailsEx(NULL, &Size, &Value) == E_INVALIDARG);
    Folder.Release();
    ILFree(File);
    ILFree(Drive);
    ILFree(Directory);
    ILFree(Big);
    ILFree(Classed);
    Forget();
}

/* -1, 0 or 1 as the first item comes before, with or behind the second, 2 for a refusal */
static int Order(CFSFolder *Folder, LPARAM How, LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    HRESULT Result = Folder->CompareIDs(How, First, Second);

    return FAILED(Result) ? 2 : (SHORT)HRESULT_CODE(Result);
}

#define IS_ORDER(How, First, Second, Expected) \
    HOST_CHECK_MSG(Order(Folder, How, First, Second) == (Expected) && Order(Folder, How, Second, First) == -(Expected), \
                   "column %d: %d", (int)LOWORD(How), Order(Folder, How, First, Second))

static LPITEMIDLIST Below(const WCHAR *Parent, const WCHAR *Name)
{
    LPITEMIDLIST Directory = MakeItem(Parent, FILE_ATTRIBUTE_DIRECTORY), File = MakeItem(Name, FILE_ATTRIBUTE_ARCHIVE);
    LPITEMIDLIST Both = ILCombine(Directory, File);

    ILFree(Directory);
    ILFree(File);
    return Both;
}

static void Orders(void)
{
    LPITEMIDLIST A = MakeItem(L"a.txt", FILE_ATTRIBUTE_ARCHIVE, 9), B = MakeItem(L"b.abc", FILE_ATTRIBUTE_ARCHIVE, 5),
                 Z = MakeItem(L"z", FILE_ATTRIBUTE_DIRECTORY), Big = MakeItem(L"big", FILE_ATTRIBUTE_ARCHIVE, 1),
                 Drive = _ILCreateDrive(L"C:\\"), First = Below(L"d", L"x"), Second = Below(L"d", L"y"), Upper = MakeItem(L"A.TXT", 0, 9);
    ITEMIDLIST Empty = {};
    CComPtr<CFSFolder> Folder;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\d", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\big", FILE_ATTRIBUTE_ARCHIVE, 0x200000001ull);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    IS_ORDER(SHFSF_COL_NAME, A, B, -1);
    IS_ORDER(SHFSF_COL_NAME, A, Upper, 0);
    IS_ORDER(SHFSF_COL_SIZE, B, A, -1);
    IS_ORDER(SHFSF_COL_SIZE, A, Big, -1);
    IS_ORDER(SHFSF_COL_TYPE, B, A, -1);
    IS_ORDER(SHFSF_COL_MDATE, A, B, 0);
    IS_ORDER(SHFSF_COL_COMMENT, A, B, 0);
    IS_ORDER(SHFSF_COL_NAME, First, Second, -1);
    IS_ORDER(SHFSF_COL_NAME, First, First, 0);
    for (int Column = SHFSF_COL_NAME; Column <= SHFSF_COL_COMMENT; Column++)
        IS_ORDER(Column, Z, A, -1);
    HOST_CHECK(Order(Folder, SHFSF_COL_COMMENT + 1, A, B) == 2);
    HOST_CHECK(Folder->CompareIDs(0, A, Drive) == E_INVALIDARG);
    HOST_CHECK(Folder->CompareIDs(0, Drive, A) == E_INVALIDARG);
    HOST_CHECK(Folder->CompareIDs(0, &Empty, A) == E_INVALIDARG);
    HOST_CHECK(Folder->CompareIDs(0, A, &Empty) == E_INVALIDARG);
    HOST_CHECK(Folder->CompareIDs(0, A, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->CompareIDs(0, NULL, A) == E_INVALIDARG);
    Folder.Release();
    ILFree(A);
    ILFree(B);
    ILFree(Z);
    ILFree(Big);
    ILFree(Drive);
    ILFree(First);
    ILFree(Second);
    ILFree(Upper);
    Forget();
}

int main(void)
{
    Headers();
    ItemValues();
    Orders();
    return HOST_CHECK_DONE();
}
