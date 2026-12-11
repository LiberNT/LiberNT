/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the Quick access navigation pins
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "cabinet.h"

using ATL::CComHeapPtr;
using ATL::CComPtr;
using ATL::CStringW;

static const WCHAR PinsKey[] = L"Software\\LiberNT\\Explorer";
static const WCHAR PinsValue[] = L"NavigationPins";
static const KNOWNFOLDERID *const DefaultFolders[] =
{
    &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Documents, &FOLDERID_Pictures,
    &FOLDERID_Music, &FOLDERID_Videos
};

static int DefaultFolderIndex(PCWSTR key)
{
    if (key[0] == L'@' && key[1] >= L'0' && key[1] < L'0' + ARRAYSIZE(DefaultFolders) && !key[2])
        return key[1] - L'0';
    return -1;
}

static BOOL CabinetPins_IsDefault(PCWSTR key)
{
    return DefaultFolderIndex(key) >= 0;
}

HRESULT CabinetPins_Defaults(CabinetPinKeys &keys)
{
    WCHAR token[] = L"@0";
    for (UINT i = 0; i < ARRAYSIZE(DefaultFolders); ++i)
    {
        token[1] = L'0' + i;
        if (!keys.Add(token))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

static BOOL ValidFolderKey(PCWSTR key)
{
    return PathIsUNCW(key) ||
           (PathGetDriveNumberW(key) >= 0 && (key[2] == L'\\' || key[2] == L'/'));
}

HRESULT CabinetPins_OpenItem(PCWSTR key, IShellItem **item)
{
    int index = DefaultFolderIndex(key);
    if (index >= 0)
        return SHGetKnownFolderItem(*DefaultFolders[index], KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, item));
    if (!ValidFolderKey(key))
        return E_INVALIDARG;

    CComPtr<IShellItem> folder;
    HRESULT hr = SHCreateItemFromParsingName(key, NULL, IID_PPV_ARG(IShellItem, &folder));
    if (FAILED(hr))
        return hr;
    SFGAOF attributes = 0;
    hr = folder->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM, &attributes);
    if (FAILED(hr))
        return hr;
    if ((attributes & (SFGAO_FOLDER | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
        return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
    *item = folder.Detach();
    return S_OK;
}

HRESULT CabinetPins_Read(CabinetPinKeys &keys)
{
    DWORD bytes = 0;
    LONG error = RegGetValueW(HKEY_CURRENT_USER, PinsKey, PinsValue, RRF_RT_REG_MULTI_SZ, NULL, NULL, &bytes);
    if (error == ERROR_FILE_NOT_FOUND)
        return CabinetPins_Defaults(keys);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);
    if (bytes > MAXDWORD - 2 * sizeof(WCHAR) || bytes % sizeof(WCHAR))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    CComHeapPtr<WCHAR> buffer;
    bytes += 2 * sizeof(WCHAR);
    if (!buffer.AllocateBytes(bytes))
        return E_OUTOFMEMORY;
    ZeroMemory(buffer, bytes);
    error = RegGetValueW(HKEY_CURRENT_USER, PinsKey, PinsValue, RRF_RT_REG_MULTI_SZ, NULL, buffer, &bytes);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);

    for (PCWSTR key = buffer; *key; key += lstrlenW(key) + 1)
    {
        if (!CabinetPins_IsDefault(key) && !ValidFolderKey(key))
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (!keys.Add(key))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

