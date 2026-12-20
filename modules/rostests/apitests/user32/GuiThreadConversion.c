/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the conversion of threads to GUI threads by their first window manager call
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define CONVERTED_THREADS 16

typedef struct _CONVERT_THREAD
{
    HANDLE Thread;
    HANDLE Go;
    HANDLE Done;
    HANDLE Release;
    BOOL GuiBefore;
    BOOL Converted;
    BOOL GuiAfter;
} CONVERT_THREAD, *PCONVERT_THREAD;

static DWORD WINAPI
ConvertThreadProc(LPVOID Parameter)
{
    PCONVERT_THREAD Info = Parameter;

    WaitForSingleObject(Info->Go, INFINITE);
    Info->GuiBefore = IsGUIThread(FALSE);
    Info->Converted = IsGUIThread(TRUE);
    Info->GuiAfter = IsGUIThread(FALSE);
    SetEvent(Info->Done);
    WaitForSingleObject(Info->Release, INFINITE);
    return 0;
}

START_TEST(GuiThreadConversion)
{
    CONVERT_THREAD Threads[CONVERTED_THREADS];
    HANDLE Release;
    ULONG i;

    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Release != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Release == NULL)
        return;

    ZeroMemory(Threads, sizeof(Threads));
    for (i = 0; i < CONVERTED_THREADS; i++)
    {
        Threads[i].Go = CreateEventW(NULL, FALSE, FALSE, NULL);
        Threads[i].Done = CreateEventW(NULL, FALSE, FALSE, NULL);
        Threads[i].Release = Release;
        ok(Threads[i].Go != NULL && Threads[i].Done != NULL, "Thread %lu: CreateEventW failed with %lu\n", i, GetLastError());
        Threads[i].Thread = CreateThread(NULL, 0, ConvertThreadProc, &Threads[i], 0, NULL);
        ok(Threads[i].Thread != NULL, "Thread %lu: CreateThread failed with %lu\n", i, GetLastError());
        if (Threads[i].Thread == NULL)
            break;
    }

    for (i = 0; i < CONVERTED_THREADS && Threads[i].Thread != NULL; i++)
    {
        SetEvent(Threads[i].Go);
        WaitForSingleObject(Threads[i].Done, INFINITE);
        ok(!Threads[i].GuiBefore, "Thread %lu was a GUI thread before its first call\n", i);
        ok(Threads[i].Converted, "Thread %lu: IsGUIThread(TRUE) returned FALSE\n", i);
        ok(Threads[i].GuiAfter, "Thread %lu is not a GUI thread after the conversion\n", i);
    }

    SetEvent(Release);
    for (i = 0; i < CONVERTED_THREADS; i++)
    {
        if (Threads[i].Thread != NULL)
        {
            ok(WaitForSingleObject(Threads[i].Thread, INFINITE) == WAIT_OBJECT_0, "Thread %lu did not end\n", i);
            CloseHandle(Threads[i].Thread);
        }
        if (Threads[i].Go != NULL)
            CloseHandle(Threads[i].Go);
        if (Threads[i].Done != NULL)
            CloseHandle(Threads[i].Done);
    }
    CloseHandle(Release);
}
