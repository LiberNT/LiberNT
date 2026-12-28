/*
 * PROJECT:     LiberNT shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load file URL icons through the shell folder's icon handler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

BOOL CIconSizes::LoadHandler(IExtractIconW *handler, LPCWSTR location)
{
    for (INT i = 0; i < m_Sizes.GetSize(); ++i)
    {
        SIZED &sized = m_Sizes[i];
        if (sized.loaded)
            continue;

        HRESULT hr = handler->Extract(location, m_Index, &sized.icon, NULL, MAKELONG(sized.size, sized.size));
        if (hr != S_OK || !sized.icon)
            return FALSE;
        sized.loaded = TRUE;
    }
    return TRUE;
}

static INT
SIC_GetHandlerIconIndex(IExtractIconW *handler, LPCWSTR location, INT index, UINT flags, UINT request)
{
    WCHAR path[MAX_PATH];
    DWORD length = _countof(path);

    if (!(flags & GIL_NOTFILENAME) || !UrlIsW(location, URLIS_FILEURL))
        return SIC_GetIconIndex(location, index, request);
    if (FAILED(PathCreateFromUrlW(location, path, &length, 0)) || PathIsRelativeW(path))
        return INVALID_INDEX;

    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data))
        return INVALID_INDEX;

    CIconSizes sizes(path, index);
    SIC_ENTRY key = {};
    key.sSourceFile = path;
    key.dwSourceIndex = index;
    key.dwFlags = request;

    EnterCriticalSection(&SHELL32_SicCS);
    SIC_SyncTheme();
    INT slot = SIC_FindEntry(&key);
    SIC_ENTRY *entry = slot == INVALID_INDEX ? NULL : (SIC_ENTRY *)DPA_GetPtr(sic_hdpa, slot);
    if (entry && !(flags & GIL_DONTCACHE) && !CompareFileTime(&entry->lastWrite, &data.ftLastWriteTime))
    {
        INT result = entry->dwListIndex;
        LeaveCriticalSection(&SHELL32_SicCS);
        return result;
    }

    FILETIME previous = entry ? entry->lastWrite : FILETIME{};
    while (sizes.Need())
    {
        LeaveCriticalSection(&SHELL32_SicCS);
        if (!sizes.LoadHandler(handler, location))
            return INVALID_INDEX;
        EnterCriticalSection(&SHELL32_SicCS);
        SIC_SyncTheme();
    }

    slot = SIC_FindEntry(&key);
    entry = slot == INVALID_INDEX ? NULL : (SIC_ENTRY *)DPA_GetPtr(sic_hdpa, slot);
    if (entry && CompareFileTime(&previous, &entry->lastWrite))
    {
        INT result = entry->dwListIndex;
        LeaveCriticalSection(&SHELL32_SicCS);
        return result;
    }

    INT result;
    s_NewIcon = &sizes;
    if (!entry)
    {
        result = SIC_LoadIcon(path, index, request);
        slot = SIC_FindEntry(&key);
    }
    else
    {
        result = entry->dwListIndex;
        SIC_ReplaceEntryIcons(entry);
        if (entry->hSource)
        {
            HICON source = NULL;
            if (sizes.Copy(path, index, SIC_SOURCE_SIZE, &source) && source)
            {
                DestroyIcon(entry->hSource);
                entry->hSource = source;
            }
        }
    }
    s_NewIcon = NULL;
    if (slot != INVALID_INDEX)
        ((SIC_ENTRY *)DPA_GetPtr(sic_hdpa, slot))->lastWrite = data.ftLastWriteTime;
    LeaveCriticalSection(&SHELL32_SicCS);
    return result;
}
