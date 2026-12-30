/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read connection files with values of every length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, INT;
typedef unsigned int DWORD, UINT;
typedef unsigned short WCHAR, TCHAR;
typedef WCHAR *LPWSTR;
typedef void VOID, *HANDLE;
typedef size_t SIZE_T;

#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define INVALID_FILE_SIZE 0xffffffff
#define GetProcessHeap() 0
#define HeapAlloc(Heap, Flags, Size) malloc(Size)
#define HeapFree(Heap, Flags, Block) free(Block)
#define wcslen TestLength
#define lstrlen(Text) ((int)TestLength(Text))
#define wcscmp TestCompare
#define wcscpy TestCopy
#define wcstok TestToken
#define _wtoi TestNumber
#define MAXKEY 256
#define MAXVALUE 256
#define NUM_SETTINGS 6

typedef struct _SETTINGS
{
    WCHAR Key[MAXKEY];
    WCHAR Type;
    union
    {
        INT i;
        WCHAR s[MAXVALUE];
    } Value;
} SETTINGS, *PSETTINGS;

typedef struct _RDPSETTINGS
{
    PSETTINGS pSettings;
    INT NumSettings;
} RDPSETTINGS, *PRDPSETTINGS;

static const WCHAR *File;
static DWORD FileSize;
static int Failures;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static size_t TestLength(const WCHAR *Text)
{
    size_t Length = 0;

    while (Text && Text[Length])
        Length++;
    return Length;
}

static int TestCompare(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right)
        Left++, Right++;
    return *Left - *Right;
}

static WCHAR *TestCopy(WCHAR *Target, const WCHAR *Source)
{
    size_t Index = 0;

    do
        Target[Index] = Source[Index];
    while (Source[Index++]);
    return Target;
}

static BOOL IsSeparator(WCHAR Character, const WCHAR *Separators)
{
    for (; *Separators; Separators++)
        if (*Separators == Character)
            return TRUE;
    return FALSE;
}

static WCHAR *TestToken(WCHAR *Text, const WCHAR *Separators)
{
    static WCHAR *Next;
    WCHAR *Token = Text ? Text : Next;

    while (*Token && IsSeparator(*Token, Separators))
        Token++;
    Next = Token;
    if (!*Token)
        return NULL;
    while (*Next && !IsSeparator(*Next, Separators))
        Next++;
    if (*Next)
        *Next++ = 0;
    return Token;
}

static int TestNumber(const WCHAR *Text)
{
    int Number = 0;

    while (*Text >= '0' && *Text <= '9')
        Number = Number * 10 + *Text++ - '0';
    return Number;
}

static DWORD GetFileSize(HANDLE Handle, DWORD *High)
{
    (void)High;
    return Handle == INVALID_HANDLE_VALUE ? INVALID_FILE_SIZE : FileSize;
}

static BOOL ReadFile(HANDLE Handle, void *Buffer, DWORD Size, DWORD *Read, void *Overlapped)
{
    (void)Overlapped;
    if (Handle == INVALID_HANDLE_VALUE || Size > FileSize)
        return FALSE;
    memcpy(Buffer, File, Size);
    *Read = Size;
    return TRUE;
}

#include "mstsc_settings_code.h"
#include "mstsc_win32_code.h"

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
    CHECK(Buffer != NULL || !FileSize);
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
        CHECK(Result && TestLength(Result) == (size_t)Length);
    else
        CHECK(!Result);
    uni_to_str(Narrow, Result, MAXVALUE);
    CHECK(strlen(Narrow) == (Length < MAXVALUE ? (size_t)Length : 0));
    Result = GetStringFromSettings(&Settings, Number);
    if (Key != 3)
        CHECK(Result && TestLength(Result) == 6);
    free(Settings.pSettings);

    Load(&Settings, "", 0);
    Widen((WCHAR *)Text, Value);
    CHECK(SetStringToSettings(&Settings, Name, (LPWSTR)Text) == (Length < MAXVALUE));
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
    CHECK(Server ? Result && !TestCompare(Result, Expected) : !Result);
    CHECK(GetIntegerFromSettings(&Settings, WidthName) == Width);
    free(Settings.pSettings);
}

int main(void)
{
    static const int Lengths[] = {1, 254, 255, 256, 257, 1284, 5000};
    size_t Index;
    int Key;

    for (Key = 0; Key < NUM_SETTINGS; Key++)
        for (Index = 0; Index < sizeof(Lengths) / sizeof(Lengths[0]); Index++)
            TestValue(Key, Lengths[Index]);

    TestText("desktopwidth:i:800\r\nfull address:s:server\r\n", 0, "server", 800);
    TestText("full address:s:server:3390\r\ndesktopwidth:i:640", 0, "server:3390", 640);
    TestText("full address:s:\r\ndesktopwidth:i:640\r\n", 0, "", 640);
    TestText("other:s:x\r\ndesktopwidth:i:640\r\n", 0, NULL, 640);
    TestText("desktopwidth", 0, NULL, -1);
    TestText("desktopwidth:i", 0, NULL, 0);
    TestText("full address:s", 0, "", -1);
    TestText("full address:s:", 0, "", -1);
    TestText("desktopwidth:i:8001", 1, NULL, 800);
    CHECK(ReadRdpFile(INVALID_HANDLE_VALUE) == NULL);
    return Failures != 0;
}
