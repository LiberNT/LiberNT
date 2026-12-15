/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening a wave device and asking for its endpoint work when they are the first winmm call of the process
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <stdio.h>

static void child(BOOL capture)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, 48000, 48000 * 4, 4, 16, 0 };
    HWAVEOUT out;
    HWAVEIN in;
    MMRESULT mr;

    if (capture)
    {
        mr = waveInOpen(&in, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
        ok((mr == MMSYSERR_NOERROR) == (waveInGetNumDevs() != 0), "waveInOpen %u with %u device(s)\n", mr, waveInGetNumDevs());
        if (mr == MMSYSERR_NOERROR)
            ok(waveInClose(in) == MMSYSERR_NOERROR, "waveInClose failed\n");
    }
    else
    {
        mr = waveOutOpen(&out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
        ok((mr == MMSYSERR_NOERROR) == (waveOutGetNumDevs() != 0), "waveOutOpen %u with %u device(s)\n", mr, waveOutGetNumDevs());
        if (mr == MMSYSERR_NOERROR)
            ok(waveOutClose(out) == MMSYSERR_NOERROR, "waveOutClose failed\n");
    }
}

static void child_id(BOOL capture, BOOL size_only)
{
    UINT message = size_only ? DRV_QUERYFUNCTIONINSTANCEIDSIZE : DRV_QUERYFUNCTIONINSTANCEID;
    WCHAR id[256] = L"";
    DWORD_PTR size = 0;
    MMRESULT mr;
    UINT count;

    if (capture)
    {
        mr = waveInMessage((HWAVEIN)0, message, size_only ? (DWORD_PTR)&size : (DWORD_PTR)id, size_only ? 0 : sizeof(id));
        count = waveInGetNumDevs();
    }
    else
    {
        mr = waveOutMessage((HWAVEOUT)0, message, size_only ? (DWORD_PTR)&size : (DWORD_PTR)id, size_only ? 0 : sizeof(id));
        count = waveOutGetNumDevs();
    }
    trace("%s %s: %u with %u device(s)\n", capture ? "in" : "out", size_only ? "size" : "id", mr, count);
    ok((mr == MMSYSERR_NOERROR) == (count != 0), "the endpoint of device 0: %u with %u device(s)\n", mr, count);
    if (mr == MMSYSERR_NOERROR)
        ok(size_only ? size > sizeof(WCHAR) : id[0] != 0, "no endpoint for device 0\n");
}

START_TEST(openfirst)
{
    static const char *const modes[] = { "out", "in", "outid", "inid", "outsize", "insize" };
    char **argv, cmd[MAX_PATH + 32];
    int argc = winetest_get_mainargs(&argv);
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    BOOL started;
    UINT i;

    if (argc >= 3)
    {
        if (strstr(argv[2], "id") || strstr(argv[2], "size"))
            child_id(!strncmp(argv[2], "in", 2), strstr(argv[2], "size") != NULL);
        else
            child(!strcmp(argv[2], "in"));
        return;
    }

    for (i = 0; i < ARRAYSIZE(modes); i++)
    {
        sprintf(cmd, "\"%s\" openfirst %s", argv[0], modes[i]);
        started = CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
        ok(started, "CreateProcess %lu\n", GetLastError());
        if (!started)
            continue;
        winetest_wait_child_process(pi.hProcess);
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}
