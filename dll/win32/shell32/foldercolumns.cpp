/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The columns of a folder: found by property, read as variants, and compared
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The columns every file system folder has, with the type of their values */
static const struct
{
    const GUID *Set;
    UINT Property;
    int Column;
    VARTYPE Type;
} FileColumns[] =
{
    { &FMTID_Storage, PID_STG_NAME, SHFSF_COL_NAME, VT_BSTR },
    { &FMTID_Storage, PID_STG_SIZE, SHFSF_COL_SIZE, VT_UI8 },
    { &FMTID_Storage, PID_STG_STORAGETYPE, SHFSF_COL_TYPE, VT_BSTR },
    { &FMTID_Storage, PID_STG_WRITETIME, SHFSF_COL_MDATE, VT_DATE },
    { &FMTID_Storage, PID_STG_ATTRIBUTES, SHFSF_COL_FATTS, VT_BSTR },
    { &FMTID_SummaryInformation, PIDSI_COMMENTS, SHFSF_COL_COMMENT, VT_BSTR },
};

HRESULT SHELL_MapSCIDToColumn(IShellFolder2 *pSF, const SHCOLUMNID *pscid)
{
    SHCOLUMNID Known;

    for (UINT Column = 0; Column <= SHCIDS_COLUMNMASK && SUCCEEDED(pSF->MapColumnToSCID(Column, &Known)); Column++)
    {
        if (IsEqualPropertyKey(Known, *pscid))
            return Column;
    }
    return E_FAIL;
}

template<class FOLDER> static HRESULT ReadColumn(FOLDER *Folder, PCUITEMID_CHILD Item, UINT Column, VARIANT *Value)
{
    SHELLDETAILS Details;
    HRESULT hr;

    V_VT(Value) = VT_EMPTY;
    Details.str.uType = STRRET_CSTR;
    hr = Folder->GetDetailsOf(Item, Column, &Details);
    if (SUCCEEDED(hr))
        hr = StrRetToBSTR(&Details.str, Item, &V_BSTR(Value));
    if (SUCCEEDED(hr))
        V_VT(Value) = VT_BSTR;
    return hr;
}

HRESULT SHELL_GetDetailsOfAsStringVariant(IShellFolder2 *pSF, PCUITEMID_CHILD pidl, UINT Column, VARIANT *pVar)
{
    return ReadColumn(pSF, pidl, Column, pVar);
}

HRESULT SHELL_GetDetailsOfAsStringVariant(IShellFolder *pSF, PCUITEMID_CHILD pidl, UINT Column, VARIANT *pVar)
{
    CComPtr<IShellFolder2> Folder;
    CComPtr<IShellDetails> Details;
    HRESULT hr;

    if (SUCCEEDED(pSF->QueryInterface(IID_PPV_ARG(IShellFolder2, &Folder))))
        return ReadColumn(Folder.p, pidl, Column, pVar);
    hr = pSF->CreateViewObject(NULL, IID_PPV_ARG(IShellDetails, &Details));
    return SUCCEEDED(hr) ? ReadColumn(Details.p, pidl, Column, pVar) : hr;
}

static VARTYPE TypeOfColumn(IShellFolder2 *Folder, UINT Column)
{
    SHCOLSTATEF State;

    if (FAILED(Folder->GetDefaultColumnState(Column, &State)))
        return VT_BSTR;
    switch (State & SHCOLSTATE_TYPEMASK)
    {
        case SHCOLSTATE_TYPE_INT:
            return VT_I8;
        case SHCOLSTATE_TYPE_DATE:
            return VT_DATE;
        default:
            return VT_BSTR;
    }
}

/* A text that is no number or date stays a text */
HRESULT SHELL_GetDetailsOfColumnAsVariant(IShellFolder2 *pSF, PCUITEMID_CHILD pidl, UINT Column, VARTYPE vt, VARIANT *pVar)
{
    HRESULT hr = ReadColumn(pSF, pidl, Column, pVar);

    if (FAILED(hr))
        return hr;
    if (vt == VT_EMPTY)
        vt = TypeOfColumn(pSF, Column);
    if (vt != VT_BSTR)
        VariantChangeType(pVar, pVar, 0, vt);
    return hr;
}

HRESULT SH32_GetDetailsOfPKeyAsVariant(IShellFolder2 *pSF, PCUITEMID_CHILD pidl, const SHCOLUMNID *pscid, VARIANT *pVar,
                                       BOOL UseFsColMap)
{
    HRESULT hr;

    if (!UseFsColMap)
    {
        hr = SHELL_MapSCIDToColumn(pSF, pscid);
        return SUCCEEDED(hr) ? SHELL_GetDetailsOfColumnAsVariant(pSF, pidl, hr, VT_EMPTY, pVar) : hr;
    }
    for (UINT i = 0; i < _countof(FileColumns); i++)
    {
        if (pscid->fmtid == *FileColumns[i].Set && pscid->pid == FileColumns[i].Property)
            return SHELL_GetDetailsOfColumnAsVariant(pSF, pidl, FileColumns[i].Column, FileColumns[i].Type, pVar);
    }
    return E_INVALIDARG;
}

static HRESULT ReadText(IShellFolder2 *Folder, PCUITEMID_CHILD Item, UINT Column, PWSTR *Text)
{
    SHELLDETAILS Details;
    HRESULT hr = Folder->GetDetailsOf(Item, Column, &Details);

    return SUCCEEDED(hr) ? StrRetToStrW(&Details.str, Item, Text) : hr;
}

HRESULT SHELL32_CompareDetails(IShellFolder2 *isf, LPARAM lParam, LPCITEMIDLIST pidl1, LPCITEMIDLIST pidl2)
{
    CComHeapPtr<WCHAR> Text1, Text2;
    int Result;

    if (FAILED(ReadText(isf, pidl1, LOWORD(lParam), &Text1)) || FAILED(ReadText(isf, pidl2, LOWORD(lParam), &Text2)))
        return MAKE_COMPARE_HRESULT(1);
    Result = CFSFolder::CompareUiStrings(Text1, Text2, lParam);
    return Result ? MAKE_COMPARE_HRESULT(Result) : SHELL32_CompareChildren(isf, lParam, pidl1, pidl2);
}
