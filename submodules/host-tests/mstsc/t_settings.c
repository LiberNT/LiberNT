/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read connection files with values of every length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

/* The wcstok of the target keeps its position itself */
static wchar_t *Token;
#define wcstok(Text, Separators) (wcstok)(Text, Separators, &Token)
#include "base/applications/mstsc/settings.c"
#include "base/applications/mstsc/win32.c"
#include <hostcheck.h>
#include <hostkernel32.h>

static const WCHAR *File;
static DWORD FileSize;

DWORD WINAPI
GetFileSize(HANDLE Handle, LPDWORD High)
{
    return Handle == INVALID_HANDLE_VALUE ? INVALID_FILE_SIZE : FileSize;
}

BOOL WINAPI
ReadFile(HANDLE Handle, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    if (Handle == INVALID_HANDLE_VALUE || Size > FileSize)
        return FALSE;
    memcpy(Buffer, File, Size);
    *Read = Size;
    return TRUE;
}

static const char *const Names[NUM_SETTINGS] = {"desktopwidth", "desktopheight", "session bpp",
                                                "full address", "username",      "screen mode id"};

static void Widen(WCHAR *Target, const char *Source)
{
    do
        *Target++ = (unsigned char)*Source;
    while (*Source++);
}

static void Load(PRDPSETTINGS Settings, const char *Text, DWORD Extra)
{
    WCHAR *Content = malloc((strlen(Text) + 1) * sizeof(WCHAR)), *Buffer;
    int Index;

    Settings->NumSettings = NUM_SETTINGS;
    Settings->pSettings = malloc(NUM_SETTINGS * sizeof(SETTINGS));
    for (Index = 0; Index < NUM_SETTINGS; Index++)
    {
        Widen(Settings->pSettings[Index].Key, Names[Index]);
        Settings->pSettings[Index].Type = 0;
        Settings->pSettings[Index].Value.i = 0;
    }
    Widen(Content, Text);
    File = Content;
    FileSize = strlen(Text) * sizeof(WCHAR) - Extra;
    Buffer = ReadRdpFile((HANDLE)1);
    HOST_CHECK(Buffer != NULL || !FileSize);
    if (Buffer)
        ParseSettings(Settings, Buffer);
    free(Buffer);
    free(Content);
}

static void TestValue(int Key, int Length)
{
    char *Text = malloc(2 * Length + 200), *Narrow = malloc(MAXVALUE), *Value = malloc(Length + 1);
    WCHAR Name[MAXKEY], Number[] = L"full address";
    RDPSETTINGS Settings;
    LPWSTR Result;

    memset(Value, 'v', Length);
    Value[Length] = 0;
    sprintf(Text, "%s:s:%s\r\nfull address:s:%s\r\n", Names[Key], Value, Key == 3 ? Value : "server");
    Load(&Settings, Text, 0);
    Widen(Name, Names[Key]);
    Result = GetStringFromSettings(&Settings, Name);
    if (Length < MAXVALUE)
        HOST_CHECK(Result && wcslen(Result) == (size_t)Length);
    else
        HOST_CHECK(!Result);
    uni_to_str(Narrow, Result, MAXVALUE);
    HOST_CHECK(strlen(Narrow) == (Length < MAXVALUE ? (size_t)Length : 0));
    Result = GetStringFromSettings(&Settings, Number);
    if (Key != 3)
        HOST_CHECK(Result && wcslen(Result) == 6);
    free(Settings.pSettings);

    Load(&Settings, "", 0);
    Widen((WCHAR *)Text, Value);
    HOST_CHECK(SetStringToSettings(&Settings, Name, (LPWSTR)Text) == (Length < MAXVALUE));
    free(Settings.pSettings);
    free(Text);
    free(Narrow);
    free(Value);
}

static void TestText(const char *Text, DWORD Extra, const char *Server, int Width)
{
    WCHAR Address[] = L"full address", WidthName[] = L"desktopwidth", Expected[64];
    RDPSETTINGS Settings;
    LPWSTR Result;

    Load(&Settings, Text, Extra);
    Result = GetStringFromSettings(&Settings, Address);
    if (Server)
        Widen(Expected, Server);
    HOST_CHECK(Server ? Result && !wcscmp(Result, Expected) : !Result);
    HOST_CHECK(GetIntegerFromSettings(&Settings, WidthName) == Width);
    free(Settings.pSettings);
}

static void TestNarrow(void)
{
    char Narrow[9];
    WCHAR Fits[] = L"1234567", TooLong[] = L"12345678";

    memset(Narrow, 'x', sizeof(Narrow));
    uni_to_str(Narrow, Fits, 8);
    HOST_CHECK(!strcmp(Narrow, "1234567") && Narrow[8] == 'x');
    uni_to_str(Narrow, TooLong, 8);
    HOST_CHECK(!Narrow[0] && Narrow[8] == 'x');
}

int main(int Count, char *Arguments[])
{
    static const int Lengths[] = {1, 254, 255, 256, 257, 1284, 5000};
    size_t Index;
    int Key;

    for (Key = 0; Key < NUM_SETTINGS; Key++)
        for (Index = 0; Index < sizeof(Lengths) / sizeof(Lengths[0]); Index++)
            TestValue(Key, Lengths[Index]);

    TestNarrow();
    TestText("desktopwidth:i:800\r\nfull address:s:server\r\n", 0, "server", 800);
    TestText("full address:s:server:3390\r\ndesktopwidth:i:640", 0, "server:3390", 640);
    TestText("full address:s:\r\ndesktopwidth:i:640\r\n", 0, "", 640);
    TestText("other:s:x\r\ndesktopwidth:i:640\r\n", 0, NULL, 640);
    TestText("desktopwidth", 0, NULL, -1);
    TestText("desktopwidth:i", 0, NULL, 0);
    TestText("full address:s", 0, "", -1);
    TestText("full address:s:", 0, "", -1);
    TestText("desktopwidth:i:8001", 1, NULL, 800);
    HOST_CHECK(ReadRdpFile(INVALID_HANDLE_VALUE) == NULL);
    return HOST_CHECK_DONE();
}
