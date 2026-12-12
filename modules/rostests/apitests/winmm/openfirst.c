/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening a wave device returns when it is the first winmm call of the process
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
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

START_TEST(openfirst)
{
    char **argv, cmd[MAX_PATH + 32];
    int argc = winetest_get_mainargs(&argv);
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    BOOL started;
    UINT i;

    if (argc >= 3)
    {
        child(!strcmp(argv[2], "in"));
        return;
    }

    for (i = 0; i < 2; i++)
    {
        sprintf(cmd, "\"%s\" openfirst %s", argv[0], i ? "in" : "out");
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
