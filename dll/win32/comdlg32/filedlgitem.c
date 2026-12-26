/*
 * PROJECT:     LiberNT Common Dialogs
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows GetOpenFileName and GetSaveFileName through the item dialog
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <assert.h>
#include <shobjidl.h>
#include <libernt/netfolder.h>

WINE_DEFAULT_DEBUG_CHANNEL(commdlg);

#define OFN_ITEM_OPTIONS (OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_NOVALIDATE | OFN_ALLOWMULTISELECT | \
                          OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_CREATEPROMPT | OFN_SHAREAWARE | \
                          OFN_NOREADONLYRETURN | OFN_NOTESTFILECREATE | OFN_NODEREFERENCELINKS | \
                          OFN_DONTADDTORECENT | OFN_FORCESHOWHIDDEN)

C_ASSERT(OFN_OVERWRITEPROMPT == FOS_OVERWRITEPROMPT && OFN_NOCHANGEDIR == FOS_NOCHANGEDIR &&
         OFN_NOVALIDATE == FOS_NOVALIDATE && OFN_ALLOWMULTISELECT == FOS_ALLOWMULTISELECT &&
         OFN_PATHMUSTEXIST == FOS_PATHMUSTEXIST && OFN_FILEMUSTEXIST == FOS_FILEMUSTEXIST &&
         OFN_CREATEPROMPT == FOS_CREATEPROMPT && OFN_SHAREAWARE == FOS_SHAREAWARE &&
         OFN_NOREADONLYRETURN == FOS_NOREADONLYRETURN && OFN_NOTESTFILECREATE == FOS_NOTESTFILECREATE &&
         OFN_NODEREFERENCELINKS == FOS_NODEREFERENCELINKS && OFN_DONTADDTORECENT == FOS_DONTADDTORECENT &&
         OFN_FORCESHOWHIDDEN == FOS_FORCESHOWHIDDEN);

BOOL FILEDLG_UseItemDialog(const OPENFILENAMEW *ofn)
{
    return !(ofn->Flags & (OFN_ENABLEHOOK | OFN_ENABLETEMPLATE | OFN_ENABLETEMPLATEHANDLE));
}

static UINT count_filters(LPCWSTR filter)
{
    UINT count = 0;

    while (filter && *filter)
    {
        filter += lstrlenW(filter) + 1;
        if (!*filter)
            break;
        filter += lstrlenW(filter) + 1;
        count++;
    }
    return count;
}

static HRESULT set_file_types(IFileDialog *dialog, LPCWSTR filter, UINT count)
{
    COMDLG_FILTERSPEC *specs;
    HRESULT hr;
    UINT i;

    specs = calloc(count, sizeof(*specs));
    if (!specs)
        return E_OUTOFMEMORY;
    for (i = 0; i < count; i++)
    {
        specs[i].pszName = filter;
        filter += lstrlenW(filter) + 1;
        specs[i].pszSpec = filter;
        filter += lstrlenW(filter) + 1;
    }
    hr = IFileDialog_SetFileTypes(dialog, count, specs);
    free(specs);
    return hr;
}

static void set_initial_location(IFileDialog *dialog, const FileOpenDlgInfos *info)
{
    WCHAR folder[MAX_PATH];
    LPCWSTR name = NULL, dir = info->initdir;
    IShellItem *item;

    if (info->filename && *info->filename)
    {
        name = PathFindFileNameW(info->filename);
        if (name != info->filename && name - info->filename < ARRAY_SIZE(folder))
        {
            lstrcpynW(folder, info->filename, (int)(name - info->filename) + 1);
            if (LntIsSlowPath(folder) || PathIsDirectoryW(folder))
                dir = folder;
            else
                name = info->filename;
        }
    }

    if (dir && *dir && LntIsSlowPath(dir))
        FILEDLG_SetSlowFolder(dialog, dir);
    else if (dir && *dir && SUCCEEDED(SHCreateItemFromParsingName(dir, NULL, &IID_IShellItem, (void **)&item)))
    {
        IFileDialog_SetFolder(dialog, item);
        IShellItem_Release(item);
    }
    /* TODO: Without lpstrInitialDir, pick the folder by the documented OPENFILENAME rules */

    if (name && *name)
        IFileDialog_SetFileName(dialog, name);
}

static HRESULT get_selection(IFileDialog *dialog, BOOL multi, LPWSTR *result, UINT *length, UINT *offset)
{
    IShellItemArray *items = NULL;
    IFileOpenDialog *open;
    IShellItem *item;
    LPWSTR path, buf, name;
    DWORD count = 1, i;
    UINT len, dirlen;
    HRESULT hr;

    if (multi && SUCCEEDED(IFileDialog_QueryInterface(dialog, &IID_IFileOpenDialog, (void **)&open)))
    {
        hr = IFileOpenDialog_GetResults(open, &items);
        IFileOpenDialog_Release(open);
        if (FAILED(hr))
            return hr;
        hr = IShellItemArray_GetCount(items, &count);
        if (FAILED(hr) || !count)
        {
            IShellItemArray_Release(items);
            return FAILED(hr) ? hr : E_FAIL;
        }
    }

    if (count == 1)
    {
        if (items)
            hr = IShellItemArray_GetItemAt(items, 0, &item);
        else
            hr = IFileDialog_GetResult(dialog, &item);
        if (items)
            IShellItemArray_Release(items);
        if (FAILED(hr))
            return hr;
        hr = IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path);
        IShellItem_Release(item);
        if (FAILED(hr))
            return hr;
        len = lstrlenW(path);
        buf = malloc((len + 2) * sizeof(WCHAR));
        if (!buf)
        {
            CoTaskMemFree(path);
            return E_OUTOFMEMORY;
        }
        memcpy(buf, path, (len + 1) * sizeof(WCHAR));
        buf[len + 1] = 0;
        *offset = (UINT)(PathFindFileNameW(buf) - buf);
        *length = len + 1 + (multi ? 1 : 0);
        *result = buf;
        CoTaskMemFree(path);
        return S_OK;
    }

    buf = NULL;
    len = 0;
    dirlen = 0;
    hr = S_OK;
    for (i = 0; i < count && SUCCEEDED(hr); i++)
    {
        LPWSTR grown;
        UINT add;

        hr = IShellItemArray_GetItemAt(items, i, &item);
        if (FAILED(hr))
            break;
        hr = IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path);
        IShellItem_Release(item);
        if (FAILED(hr))
            break;
        name = PathFindFileNameW(path);
        if (!i)
        {
            dirlen = (UINT)(name - path);
            if (dirlen > 3)
                dirlen--;
            add = dirlen + 1 + lstrlenW(name) + 1;
        }
        else
        {
            add = lstrlenW(name) + 1;
        }
        grown = realloc(buf, (len + add + 1) * sizeof(WCHAR));
        if (!grown)
        {
            CoTaskMemFree(path);
            hr = E_OUTOFMEMORY;
            break;
        }
        buf = grown;
        if (!i)
        {
            memcpy(buf, path, dirlen * sizeof(WCHAR));
            buf[dirlen] = 0;
            len = dirlen + 1;
        }
        lstrcpyW(buf + len, name);
        len += lstrlenW(name) + 1;
        buf[len] = 0;
        CoTaskMemFree(path);
    }
    IShellItemArray_Release(items);
    if (FAILED(hr))
    {
        free(buf);
        return hr;
    }
    *offset = dirlen + 1;
    *length = len + 1;
    *result = buf;
    return S_OK;
}

static UINT ext_offset(LPCWSTR path, UINT offset)
{
    LPCWSTR ext = PathFindExtensionW(path + offset);

    return *ext ? (UINT)(ext - path) + 1 : 0;
}

static BOOL store_selection(FileOpenDlgInfos *info, LPCWSTR result, UINT length, UINT offset, BOOL multi)
{
    OPENFILENAMEW *ofn = info->ofnInfos;
    LPCWSTR name = result + offset;
    LPCWSTR ext = PathFindExtensionW(name);

    if (info->unicode)
    {
        if (length > ofn->nMaxFile)
        {
            if (ofn->lpstrFile && ofn->nMaxFile)
                *(WORD *)ofn->lpstrFile = (WORD)length;
            COMDLG32_SetCommDlgExtendedError(FNERR_BUFFERTOOSMALL);
            return FALSE;
        }
        memcpy(ofn->lpstrFile, result, length * sizeof(WCHAR));
        ofn->nFileOffset = (WORD)offset;
        ofn->nFileExtension = multi && result[offset - 1] == 0 ? 0 : (WORD)ext_offset(result, offset);
        if (ofn->lpstrFileTitle && ofn->nMaxFileTitle)
            lstrcpynW(ofn->lpstrFileTitle, name, ofn->nMaxFileTitle);
    }
    else
    {
        OPENFILENAMEA *ofna = (OPENFILENAMEA *)ofn;
        int lena = WideCharToMultiByte(CP_ACP, 0, result, length, NULL, 0, NULL, NULL);

        if (lena <= 0 || (DWORD)lena > ofna->nMaxFile)
        {
            if (ofna->lpstrFile && ofna->nMaxFile >= sizeof(WORD))
                *(WORD *)ofna->lpstrFile = (WORD)lena;
            COMDLG32_SetCommDlgExtendedError(FNERR_BUFFERTOOSMALL);
            return FALSE;
        }
        WideCharToMultiByte(CP_ACP, 0, result, length, ofna->lpstrFile, lena, NULL, NULL);
        ofna->nFileOffset = (WORD)WideCharToMultiByte(CP_ACP, 0, result, offset, NULL, 0, NULL, NULL);
        if (multi && result[offset - 1] == 0)
            ofna->nFileExtension = 0;
        else if (*ext)
            ofna->nFileExtension = (WORD)WideCharToMultiByte(CP_ACP, 0, result, (int)(ext - result) + 1, NULL, 0, NULL, NULL);
        else
            ofna->nFileExtension = 0;
        if (ofna->lpstrFileTitle && ofna->nMaxFileTitle)
            WideCharToMultiByte(CP_ACP, 0, name, -1, ofna->lpstrFileTitle, ofna->nMaxFileTitle, NULL, NULL);
    }

    if (info->defext && lstrcmpiW(*ext ? ext + 1 : ext, info->defext))
        ofn->Flags |= OFN_EXTENSIONDIFFERENT;
    else
        ofn->Flags &= ~OFN_EXTENSIONDIFFERENT;
    return TRUE;
}

static void change_directory(LPCWSTR result, UINT offset, BOOL multi)
{
    WCHAR dir[MAX_PATH];

    if (multi && result[offset - 1] == 0)
    {
        SetCurrentDirectoryW(result);
        return;
    }
    if (offset && offset < ARRAY_SIZE(dir))
    {
        lstrcpynW(dir, result, offset + 1);
        PathRemoveBackslashW(dir);
        if (dir[0] && dir[lstrlenW(dir) - 1] == L':')
            lstrcatW(dir, L"\\");
        SetCurrentDirectoryW(dir);
    }
}

BOOL FILEDLG_ItemDialog(FileOpenDlgInfos *info, BOOL save)
{
    OPENFILENAMEW *ofn = info->ofnInfos;
    BOOL multi = !save && (ofn->Flags & OFN_ALLOWMULTISELECT);
    IFileDialog *dialog;
    FILEOPENDIALOGOPTIONS options;
    LPWSTR result = NULL;
    UINT count, index = 0, length = 0, offset = 0;
    BOOL ole, ret = FALSE;
    HRESULT hr;

    assert(FILEDLG_UseItemDialog(ofn));

    ole = SUCCEEDED(OleInitialize(NULL));
    if (save)
        hr = FileSaveDialog_Constructor(NULL, &IID_IFileDialog, (void **)&dialog);
    else
        hr = FileOpenDialog_Constructor(NULL, &IID_IFileDialog, (void **)&dialog);
    if (FAILED(hr))
    {
        ERR("Cannot create the item dialog: 0x%08lx\n", hr);
        COMDLG32_SetCommDlgExtendedError(CDERR_DIALOGFAILURE);
        goto done_ole;
    }

    options = FOS_FORCEFILESYSTEM | (ofn->Flags & OFN_ITEM_OPTIONS);
    if (save)
        options &= ~FOS_ALLOWMULTISELECT;
    hr = IFileDialog_SetOptions(dialog, options);
    assert(SUCCEEDED(hr));

    count = count_filters(info->filter);
    if (count)
    {
        hr = set_file_types(dialog, info->filter, count);
        if (FAILED(hr))
        {
            COMDLG32_SetCommDlgExtendedError(CDERR_MEMALLOCFAILURE);
            goto done;
        }
        index = ofn->nFilterIndex ? min(ofn->nFilterIndex, count) : 1;
        IFileDialog_SetFileTypeIndex(dialog, index);
    }
    /* TODO: Offer lpstrCustomFilter as a file type */

    if (info->title)
        IFileDialog_SetTitle(dialog, info->title);
    if (info->defext && *info->defext)
        IFileDialog_SetDefaultExtension(dialog, info->defext);
    set_initial_location(dialog, info);

    hr = IFileDialog_Show(dialog, ofn->hwndOwner);
    if (count && SUCCEEDED(IFileDialog_GetFileTypeIndex(dialog, &index)) && index)
        ofn->nFilterIndex = index;
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        goto done;
    if (FAILED(hr))
    {
        ERR("The item dialog failed: 0x%08lx\n", hr);
        COMDLG32_SetCommDlgExtendedError(CDERR_DIALOGFAILURE);
        goto done;
    }

    hr = get_selection(dialog, multi, &result, &length, &offset);
    if (FAILED(hr))
    {
        COMDLG32_SetCommDlgExtendedError(hr == E_OUTOFMEMORY ? CDERR_MEMALLOCFAILURE : CDERR_DIALOGFAILURE);
        goto done;
    }
    assert(offset && offset < length);

    ret = store_selection(info, result, length, offset, multi);
    if (ret)
        change_directory(result, offset, multi);
    free(result);

done:
    IFileDialog_Release(dialog);
done_ole:
    if (ole)
        OleUninitialize();
    return ret;
}
