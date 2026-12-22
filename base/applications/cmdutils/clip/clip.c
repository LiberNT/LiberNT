/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Clip Command
 * FILE:            base/applications/cmdutils/clip/clip.c
 * PURPOSE:         Provides clipboard management for command-line programs.
 * PROGRAMMERS:     Ricardo Hanke
 */

#include <stdio.h>

#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <winnls.h>
#include <winuser.h>

#include <conutils.h>

#include "resource.h"

VOID PrintError(DWORD dwError)
{
    if (dwError == ERROR_SUCCESS)
        return;

    ConMsgPuts(StdErr, FORMAT_MESSAGE_FROM_SYSTEM,
               NULL, dwError, LANG_USER_DEFAULT);
}

static HGLOBAL DecodeConsoleText(LPCSTR Bytes)
{
    UINT CodePage = GetConsoleOutputCP();
    HGLOBAL Buffer;
    LPWSTR Text;
    int Length;
    DWORD Error;

    if (!CodePage)
        CodePage = CP_OEMCP;

    Length = MultiByteToWideChar(CodePage, 0, Bytes, -1, NULL, 0);
    if (!Length)
        return NULL;

    Buffer = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)Length * sizeof(WCHAR));
    if (!Buffer)
        return NULL;

    Text = GlobalLock(Buffer);
    if (Text && MultiByteToWideChar(CodePage, 0, Bytes, -1, Text, Length))
    {
        GlobalUnlock(Buffer);
        return Buffer;
    }

    Error = GetLastError();
    if (Text)
        GlobalUnlock(Buffer);
    GlobalFree(Buffer);
    SetLastError(Error);
    return NULL;
}

static HGLOBAL GetUnicodeText(HGLOBAL Buffer)
{
    LPCSTR Bytes = GlobalLock(Buffer);
    HGLOBAL Text;
    DWORD Error;

    if (!Bytes)
        return NULL;

    if (IsTextUnicode(Bytes, GlobalSize(Buffer), NULL))
        Text = Buffer;
    else
        Text = DecodeConsoleText(Bytes);

    Error = GetLastError();
    GlobalUnlock(Buffer);
    if (!Text)
        SetLastError(Error);
    return Text;
}

int wmain(int argc, wchar_t** argv)
{
    HANDLE hInput;
    DWORD dwBytesRead, dwError;
    BOOL bStatus;
    HGLOBAL hBuffer;
    HGLOBAL hTemp;
    LPBYTE lpBuffer;
    SIZE_T dwSize = 0;

    /* Initialize the Console Standard Streams */
    hInput = GetStdHandle(STD_INPUT_HANDLE);
    ConInitStdStreams();

    /* Check for usage */
    if (argc > 1 && wcsncmp(argv[1], L"/?", 2) == 0)
    {
        ConResPuts(StdOut, IDS_HELP);
        return 0;
    }

    if (GetFileType(hInput) == FILE_TYPE_CHAR)
    {
        ConResPuts(StdOut, IDS_USAGE);
        return 0;
    }

    /* Initialize a growable buffer for holding clipboard data */
    hBuffer = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 4096);
    if (!hBuffer)
        goto Failure;

    /*
     * Read data from the input stream by chunks of 4096 bytes
     * and resize the buffer each time when needed.
     */
    do
    {
        lpBuffer = GlobalLock(hBuffer);
        if (!lpBuffer)
            goto Failure;

        bStatus = ReadFile(hInput, lpBuffer + dwSize, 4096, &dwBytesRead, NULL);
        dwSize += dwBytesRead;
        GlobalUnlock(hBuffer);

        hTemp = GlobalReAlloc(hBuffer, GlobalSize(hBuffer) + 4096, GMEM_ZEROINIT);
        if (!hTemp)
            goto Failure;

        hBuffer = hTemp;
    }
    while (bStatus && dwBytesRead > 0);

    /*
     * Resize the buffer to the total size of data read.
     * Note that, if the call fails, we still have the old buffer valid.
     * The old buffer would be larger than the actual size of data it contains,
     * but this is not a problem for us.
     */
    hTemp = GlobalReAlloc(hBuffer, dwSize + sizeof(WCHAR), GMEM_ZEROINIT);
    if (hTemp)
        hBuffer = hTemp;

    hTemp = GetUnicodeText(hBuffer);
    if (!hTemp)
        goto Failure;
    if (hTemp != hBuffer)
    {
        GlobalFree(hBuffer);
        hBuffer = hTemp;
    }

    /* Attempt to open the clipboard */
    if (!OpenClipboard(NULL))
        goto Failure;

    /* Empty it, copy our data, then close it */
    if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, hBuffer))
    {
        dwError = GetLastError();
        CloseClipboard();
        SetLastError(dwError);
        goto Failure;
    }

    CloseClipboard();
    return 0;

Failure:
    dwError = GetLastError();
    if (hBuffer) GlobalFree(hBuffer);
    PrintError(dwError);
    return -1;
}
