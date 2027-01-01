/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The columns of a file system folder, their values and their order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

/* In the order of the SHFSF_COL_ indices */
static const struct
{
    WORD Title, State, Format, Width;
    const GUID *Set;
    UINT Property;
} Columns[] =
{
    { IDS_SHV_COLUMN_NAME, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 18, &FMTID_Storage, PID_STG_NAME },
    { IDS_SHV_COLUMN_SIZE, SHCOLSTATE_TYPE_INT | SHCOLSTATE_ONBYDEFAULT, LVCFMT_RIGHT, 10, &FMTID_Storage, PID_STG_SIZE },
    { IDS_SHV_COLUMN_ITEMTYPE, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 10, &FMTID_Storage, PID_STG_STORAGETYPE },
    { IDS_SHV_COLUMN_MODIFIED, SHCOLSTATE_TYPE_DATE | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 15, &FMTID_Storage, PID_STG_WRITETIME },
    { IDS_SHV_COLUMN_ATTRIBUTES, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 8, &FMTID_Storage, PID_STG_ATTRIBUTES },
    { IDS_SHV_COLUMN_COMMENTS, SHCOLSTATE_TYPE_STR | SHCOLSTATE_SLOW, LVCFMT_LEFT, 10, &FMTID_SummaryInformation, PIDSI_COMMENTS },
};

HRESULT CFSFolder::GetFSColumnDetails(UINT iColumn, SHELLDETAILS &sd)
{
    if (iColumn >= _countof(Columns))
        return E_INVALIDARG;
    sd.fmt = Columns[iColumn].Format;
    sd.cxChar = Columns[iColumn].Width;
    return SHSetStrRet(&sd.str, Columns[iColumn].Title);
}

HRESULT CFSFolder::GetDefaultFSColumnState(UINT iColumn, SHCOLSTATEF &csFlags)
{
    if (iColumn >= _countof(Columns))
        return E_INVALIDARG;
    csFlags = Columns[iColumn].State;
    return S_OK;
}

HRESULT WINAPI CFSFolder::GetDefaultColumn(DWORD dwRes, ULONG *pSort, ULONG *pDisplay)
{
    if (pSort)
        *pSort = SHFSF_COL_NAME;
    if (pDisplay)
        *pDisplay = SHFSF_COL_NAME;
    return S_OK;
}

HRESULT WINAPI CFSFolder::GetDefaultColumnState(UINT iColumn, SHCOLSTATEF *pcsFlags)
{
    return pcsFlags ? GetDefaultFSColumnState(iColumn, *pcsFlags) : E_INVALIDARG;
}

HRESULT WINAPI CFSFolder::MapColumnToSCID(UINT column, SHCOLUMNID *pscid)
{
    return column < _countof(Columns) ? MakeSCID(*pscid, *Columns[column].Set, Columns[column].Property) : E_INVALIDARG;
}

/* An item id holds the low half of the size only */
ULONGLONG CFSFolder::_GetItemSize(PCUITEMID_CHILD pidl)
{
    WCHAR szPath[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (!(_ILGetFSType(pidl) & PT_FS_FILE_FLAG))
        return 0;
    if (SUCCEEDED(FsItemPath(m_sPathTarget, pidl, szPath)) &&
        GetFileAttributesExW(szPath, GetFileExInfoStandard, &Data))
    {
        return ((ULONGLONG)Data.nFileSizeHigh << 32) | Data.nFileSizeLow;
    }
    return _ILGetFileSize(pidl, NULL, 0);
}

static HRESULT DescribeType(PCUITEMID_CHILD Item, PWSTR Text, UINT Count)
{
    WCHAR Name[MAX_PATH];

    if (_ILIsFolder(Item))
        return SHELL32_AssocGetFSDirectoryDescription(Text, Count);
    return FsItemName(Item, Name) ? SHELL32_AssocGetFileDescription(Name, Text, Count) : E_INVALIDARG;
}

HRESULT WINAPI CFSFolder::GetDetailsOf(PCUITEMID_CHILD pidl, UINT iColumn, SHELLDETAILS *psd)
{
    WCHAR Text[MAX_PATH] = L"";
    HRESULT hr = S_OK, hrText;
    FILETIME Time;

    if (!psd || iColumn >= _countof(Columns))
        return E_INVALIDARG;
    if (!pidl)
        return GetFSColumnDetails(iColumn, *psd);

    switch (iColumn)
    {
        case SHFSF_COL_NAME:
            return GetDisplayNameOf(pidl, SHGDN_NORMAL | SHGDN_INFOLDER, &psd->str);
        case SHFSF_COL_SIZE:
            if (_ILGetFSType(pidl) & PT_FS_FILE_FLAG)
                StrFormatKBSizeW(_GetItemSize(pidl), Text, _countof(Text));
            break;
        case SHFSF_COL_TYPE:
            if (FAILED(DescribeType(pidl, Text, _countof(Text))))
                Text[0] = UNICODE_NULL;
            break;
        case SHFSF_COL_MDATE:
            if (!_ILGetFileDateTime(pidl, &Time) || FAILED(FormatDateTime(Time, Text, _countof(Text))))
            {
                Text[0] = UNICODE_NULL;
                hr = S_FALSE;
            }
            break;
        case SHFSF_COL_FATTS:
            _ILGetFileAttributes(pidl, Text, _countof(Text));
            break;
        default:
            /* TODO: the comment of a shortcut or of desktop.ini */
            break;
    }
    hrText = SHSetStrRet(&psd->str, Text);
    return FAILED(hrText) ? hrText : hr;
}

static HRESULT DescribeItem(PCUITEMID_CHILD Item, VARIANT *Value)
{
    SHDESCRIPTIONID *Description;
    HRESULT hr = SHELL_CreateVariantBuffer(Value, sizeof(*Description));

    if (FAILED(hr))
        return hr;
    Description = static_cast<SHDESCRIPTIONID *>(V_ARRAY(Value)->pvData);
    if (_ILIsFolder(Item))
        Description->dwDescriptionId = SHDID_FS_DIRECTORY;
    else
        Description->dwDescriptionId = (_ILGetFSType(Item) & PT_FS_FILE_FLAG) ? SHDID_FS_FILE : SHDID_FS_OTHER;
    if (FAILED(FsItemClass(Item, &Description->clsid)))
        Description->clsid = CLSID_NULL;
    return S_OK;
}

HRESULT WINAPI CFSFolder::GetDetailsEx(PCUITEMID_CHILD pidl, const SHCOLUMNID *pscid, VARIANT *pv)
{
    if (!_ILGetFSType(pidl) || !pscid || !pv)
        return E_INVALIDARG;
    if (pscid->fmtid == FMTID_ShellDetails && pscid->pid == PID_DESCRIPTIONID)
        return DescribeItem(pidl, pv);

    if (pscid->fmtid == FMTID_Storage)
    {
        const FileStruct &File = _ILGetDataPointer(pidl)->u.file;

        switch (pscid->pid)
        {
            case PID_STG_NAME:
                return SHELL_GetDetailsOfAsStringVariant(static_cast<IShellFolder2 *>(this), pidl, SHFSF_COL_NAME, pv);
            case PID_STG_SIZE:
                V_VT(pv) = VT_UI8;
                V_UI8(pv) = _GetItemSize(pidl);
                return S_OK;
            case PID_STG_ATTRIBUTES:
                V_UI4(pv) = File.uFileAttribs;
                pv->vt = VT_UI4;
                return S_OK;
            case PID_STG_WRITETIME:
                pv->vt = VT_DATE;
                if (DosDateTimeToVariantTime(File.uFileDate, File.uFileTime, &V_DATE(pv)))
                    return S_OK;
                break;
            default:
                break;
        }
    }
    return SH32_GetDetailsOfPKeyAsVariant(this, pidl, pscid, pv, TRUE);
}

static int CompareValues(ULONGLONG First, ULONGLONG Second)
{
    return (First > Second) - (First < Second);
}

static ULONG WriteTime(PCUIDLIST_RELATIVE Item)
{
    const FileStruct &File = _ILGetDataPointer(Item)->u.file;

    return MAKELONG(File.uFileTime, File.uFileDate);
}

HRESULT WINAPI CFSFolder::CompareIDs(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH];
    int Result = 0;
    HRESULT hr;

    if (LOWORD(lParam) >= _countof(Columns) || !FsItemName(pidl1, First) || !FsItemName(pidl2, Second))
        return E_INVALIDARG;
    hr = CompareSortFoldersFirst(pidl1, pidl2);
    if (SUCCEEDED(hr))
        return hr;

    switch (LOWORD(lParam))
    {
        case SHFSF_COL_NAME:
            Result = CompareUiStrings(First, Second, lParam);
            break;
        case SHFSF_COL_SIZE:
            Result = CompareValues(_GetItemSize(pidl1), _GetItemSize(pidl2));
            break;
        case SHFSF_COL_TYPE:
            if (SUCCEEDED(DescribeType(pidl1, First, _countof(First))) && SUCCEEDED(DescribeType(pidl2, Second, _countof(Second))))
                Result = CompareUiStrings(First, Second, lParam);
            break;
        case SHFSF_COL_MDATE:
            Result = CompareValues(WriteTime(pidl1), WriteTime(pidl2));
            break;
        case SHFSF_COL_FATTS:
            /* The letters are compared, not the bits */
            hr = SHELL32_CompareDetails(this, lParam, pidl1, pidl2);
            return hr;
        default:
            break;
    }
    return Result ? MAKE_COMPARE_HRESULT(Result) : SHELL32_CompareChildren(this, lParam, pidl1, pidl2);
}
