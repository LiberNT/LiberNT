/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for NtUserConvertMemHandle
 * COPYRIGHT:   Copyright 2025 Max Korostil (mrmks04@yandex.ru)
 */

#include "../win32nt.h"

HGLOBAL createGlobalMemory(const CHAR* pString, DWORD stringLength)
{
    HGLOBAL hGlobalBuffer = NULL;
    CHAR* pLockedBuffer = NULL;

    hGlobalBuffer = GlobalAlloc(GMEM_DDESHARE, stringLength);
    if (hGlobalBuffer == NULL)
    {
        return hGlobalBuffer;
    }

    pLockedBuffer = (CHAR*)GlobalLock(hGlobalBuffer);
    if (pLockedBuffer)
    {
        memcpy(pLockedBuffer, pString, stringLength);
    }

    GlobalUnlock(hGlobalBuffer);

    return hGlobalBuffer;
}

HANDLE setClipboardData(UINT uFormat, HANDLE hGlobalMem)
{
    struct set_clipboard_params params = { 0 };
    NTSTATUS Status;

    params.data = GlobalLock(hGlobalMem);
    params.size = GlobalSize(hGlobalMem);
    Status = NtUserSetClipboardData(uFormat, hGlobalMem, &params);
    GlobalUnlock(hGlobalMem);
    return NT_SUCCESS(Status) ? hGlobalMem : NULL;
}

HANDLE getClipboardData(UINT uFormat)
{
    struct get_clipboard_params params = { 0 };
    BYTE buffer[64];
    HANDLE hGlobal;
    PVOID pData;

    params.data = buffer;
    params.size = sizeof(buffer);
    params.data_only = TRUE;
    if (!NtUserGetClipboardData(uFormat, &params))
        return NULL;
    ok(params.data_size <= sizeof(buffer), "%Iu bytes\n", params.data_size);
    hGlobal = GlobalAlloc(GMEM_DDESHARE | GMEM_MOVEABLE, params.data_size);
    if (hGlobal == NULL)
        return NULL;
    pData = GlobalLock(hGlobal);
    memcpy(pData, buffer, min(params.data_size, sizeof(buffer)));
    GlobalUnlock(hGlobal);
    return hGlobal;
}

START_TEST(NtUserConvertMemHandle)
{
    HANDLE hMem;
    CONST CHAR testString[] = "Test string";
    HGLOBAL  hGlobal = NULL;

    hMem = NtUserConvertMemHandle(UlongToPtr(0xDEADBEEF), 0xFFFF);
    ok_hdl(hMem, NULL);

    // Alloc global memory
    hGlobal = createGlobalMemory(testString, sizeof(testString));
    if (hGlobal == NULL)
    {
        skip("hGlobal is NULL\n");
    }
    else
    {
        HANDLE hMem = NULL;
        HANDLE hRet = NULL;

        OpenClipboard(NULL);
        hRet = setClipboardData(CF_TEXT, hGlobal);
        CloseClipboard();

        if (hRet == NULL)
        {
            skip("Set clipboard data failed\n");
            goto cleanup;
        }

        OpenClipboard(NULL);
        hMem = getClipboardData(CF_TEXT);
        CloseClipboard();

        if (hMem)
        {
            PVOID pData = GlobalLock(hMem);
            ok_long(memcmp(pData, testString, sizeof(testString)), 0);
            GlobalUnlock(hMem);
        }
        else
        {
            skip("Get clipboard data failed\n");
        }

        cleanup:
        GlobalFree(hGlobal);
    }
}
