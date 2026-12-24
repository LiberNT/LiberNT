/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that 32-bit and 64-bit programs find the MCI drivers and file types Windows 11 registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <mmsystem.h>

static const struct
{
    const char *Type, *File;
} Drivers[] =
{
    { "AVIVideo", "mciavi32.dll" }, { "CDAudio", "mcicda.dll" }, { "MPEGVideo", "mciqtz32.dll" },
    { "Sequencer", "mciseq.dll" }, { "WaveAudio", "mciwave.dll" },
};

static const char VideoTypes[] =
    "3g2 3gp 3gp2 3gpp aac adt adts aif aifc aiff asf asx au dat ivf m1v m2t m2ts m2v m3u m4a m4v mod mov mp2 mp2v mp3 "
    "mp4 mp4v mpa mpe mpeg mpg mpv2 mts snd ts tts wax wm wma wmv wmx wpl wvx";

static void
CheckValue(HKEY Key, const char *Name, const char *Expected)
{
    char Data[MAX_PATH] = "";
    DWORD Size = sizeof(Data);
    LONG Error = RegQueryValueExA(Key, Name, NULL, NULL, (BYTE *)Data, &Size);

    ok(!Error && !lstrcmpiA(Data, Expected), "%s: error %ld, [%s], expected [%s]\n", Name, Error, Data, Expected);
}

START_TEST(mcidrivers)
{
    static const char Prefix[] = "Software\\Microsoft\\Windows NT\\CurrentVersion\\";
    char Command[128], Result[128], Types[sizeof(VideoTypes)], *Name;
    unsigned int Index;
    MCIERROR Error;
    HKEY Key;

    sprintf(Command, "%sMCI", Prefix);
    ok(RegOpenKeyA(HKEY_LOCAL_MACHINE, Command, &Key) == ERROR_FILE_NOT_FOUND, "The key MCI exists\n");
    sprintf(Command, "%sMCI32", Prefix);
    ok(!RegOpenKeyA(HKEY_LOCAL_MACHINE, Command, &Key), "The key MCI32 is missing\n");
    for (Index = 0; Index < ARRAYSIZE(Drivers); Index++)
        CheckValue(Key, Drivers[Index].Type, Drivers[Index].File);
    RegCloseKey(Key);

    sprintf(Command, "%sMCI Extensions", Prefix);
    ok(!RegOpenKeyA(HKEY_LOCAL_MACHINE, Command, &Key), "The key MCI Extensions is missing\n");
    strcpy(Types, VideoTypes);
    for (Name = strtok(Types, " "); Name; Name = strtok(NULL, " "))
        CheckValue(Key, Name, "MPEGVideo");
    CheckValue(Key, "avi", "AVIVideo");
    CheckValue(Key, "cda", "CDAudio");
    CheckValue(Key, "mid", "Sequencer");
    CheckValue(Key, "rmi", "Sequencer");
    CheckValue(Key, "wav", "WaveAudio");
    RegCloseKey(Key);

    Error = mciSendStringA("sysinfo all quantity", Result, sizeof(Result), NULL);
    ok(!Error && atoi(Result) == ARRAYSIZE(Drivers), "sysinfo returned %lu, [%s]\n", Error, Result);
    for (Index = 0; Index <= ARRAYSIZE(Drivers) + 1; Index++)
    {
        BOOL Valid = Index && Index <= ARRAYSIZE(Drivers);

        sprintf(Command, "sysinfo all name %u", Index);
        strcpy(Result, "X");
        Error = mciSendStringA(Command, Result, sizeof(Result), NULL);
        ok(Error == (Valid ? 0 : MCIERR_OUTOFRANGE), "Name %u returned %lu\n", Index, Error);
        ok(!strcmp(Result, Valid ? Drivers[Index - 1].Type : ""), "Name %u is [%s]\n", Index, Result);
    }
    Error = mciSendStringA("capability waveaudio can play", Result, sizeof(Result), NULL);
    ok(!Error && !strcmp(Result, "true"), "capability returned %lu, [%s]\n", Error, Result);
    Error = mciSendStringA("open new type waveaudio alias sound", Result, sizeof(Result), NULL);
    ok(!Error, "open returned %lu\n", Error);
    Error = mciSendStringA("status sound length", Result, sizeof(Result), NULL);
    ok(!Error && !strcmp(Result, "0"), "status returned %lu, [%s]\n", Error, Result);
    Error = mciSendStringA("close sound", NULL, 0, NULL);
    ok(!Error, "close returned %lu\n", Error);
}
