/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every system sound the default user and Setup set is a LiberNT PCM wave the build ships
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The host C library has its own timeval and no _countof */
#define timeval setup_timeval
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#include "dll/win32/syssetup/wizard.c"
#undef timeval

static unsigned Checks, Failures;
static char *Shipped;

#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("check failed: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *ReadText(const char *Path)
{
    FILE *File = fopen(Path, "rb");
    char *Text;
    long Size;

    if (!File)
        return NULL;
    fseek(File, 0, SEEK_END);
    Size = ftell(File);
    fseek(File, 0, SEEK_SET);
    Text = calloc(1, Size + 1);
    if (!Text)
    {
        fclose(File);
        return NULL;
    }
    if (fread(Text, 1, Size, File) != (size_t)Size)
        Text[0] = 0;
    fclose(File);
    return Text;
}

static int IsShipped(const char *Name)
{
    char Line[256];

    snprintf(Line, sizeof(Line), "add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/%s DESTINATION libernt/media FOR all)", Name);
    return strstr(Shipped, Line) != NULL;
}

static int IsPcmWave(const char *Name)
{
    char Path[1024];
    unsigned char Header[36];
    FILE *File;
    size_t Read;

    snprintf(Path, sizeof(Path), "%s/media/sounds/%s", SOURCE_ROOT, Name);
    File = fopen(Path, "rb");
    if (!File)
        return 0;
    Read = fread(Header, 1, sizeof(Header), File);
    fclose(File);
    return Read == sizeof(Header) && !memcmp(Header, "RIFF", 4) && !memcmp(Header + 8, "WAVE", 4) &&
           !memcmp(Header + 12, "fmt ", 4) && Header[20] == 1 && Header[21] == 0;
}

/* A sound must be a file of the media folder the build ships, and a PCM wave */
static void CheckFile(const char *Where, const char *Path)
{
    static const char Media[] = "%SystemRoot%\\media\\";
    const char *Name = !strncasecmp(Path, Media, sizeof(Media) - 1) ? Path + sizeof(Media) - 1 : "";

    CHECK(*Name && IsShipped(Name), "%s names %s, which the build does not ship to Windows\\media", Where, *Path ? Path : "no file");
    if (*Name && IsShipped(Name))
        CHECK(IsPcmWave(Name), "%s: %s is not a PCM wave file", Where, Name);
}

static const char *HiveValue(const char *Hive, const char *Event, const char *Value, char *Path, size_t Size)
{
    char Key[256];
    const char *Found, *End;

    snprintf(Key, sizeof(Key), "HKCU,\"AppEvents\\Schemes\\Apps\\.Default\\%s\\%s\",\"\",0x00020000,\"", Event, Value);
    Found = strstr(Hive, Key);
    if (!Found)
        return NULL;
    Found += strlen(Key);
    End = strchr(Found, '"');
    snprintf(Path, Size, "%.*s", (int)(End - Found), Found);
    return Path;
}

static void Narrow(const WCHAR *Wide, char *Text, size_t Size)
{
    size_t i;

    for (i = 0; Wide[i] && i + 1 < Size; i++)
        Text[i] = (char)Wide[i];
    Text[i] = 0;
}

int main(void)
{
    static const char *const Events[] = { "SystemStart", "SystemExit" };
    char *Hive, Path[512], Event[128], Where[256];
    const char *Line;
    size_t i, j;

    Hive = ReadText(SOURCE_ROOT "/image/data/hivedef.inf");
    Shipped = ReadText(SOURCE_ROOT "/media/sounds/CMakeLists.txt");
    CHECK(Hive && Shipped, "the hive and the sound list could not be read");
    if (!Hive || !Shipped)
        return 1;

    for (i = 0; i < _countof(Events); i++)
    {
        BOOL Found = FALSE;

        for (j = 0; j < 2; j++)
        {
            const char *Value = j ? ".Default" : ".Current";
            BOOL Present = HiveValue(Hive, Events[i], Value, Path, sizeof(Path)) != NULL;

            CHECK(Present && *Path, "the default user hive gives %s\\%s no sound", Events[i], Value);
        }
        for (j = 0; j < _countof(s_DefaultSoundEvents); j++)
        {
            Narrow(s_DefaultSoundEvents[j][0], Event, sizeof(Event));
            if (!strcmp(Event, Events[i]))
                Found = s_DefaultSoundEvents[j][1][0] != 0;
        }
        CHECK(Found, "setup gives %s no sound", Events[i]);
    }

    for (Line = strstr(Hive, "HKCU,\"AppEvents\\Schemes\\Apps\\"); Line; Line = strstr(Line + 1, "HKCU,\"AppEvents\\Schemes\\Apps\\"))
    {
        const char *Key = Line + strlen("HKCU,\""), *KeyEnd = strchr(Key, '"'), *Data;

        if (!KeyEnd || strncmp(KeyEnd, "\",\"\",0x00020000,\"", 17))
            continue;
        Data = KeyEnd + 17;
        snprintf(Path, sizeof(Path), "%.*s", (int)(strchr(Data, '"') - Data), Data);
        if (!*Path)
            continue;
        snprintf(Where, sizeof(Where), "the default user hive %.*s", (int)(KeyEnd - Key), Key);
        CheckFile(Where, Path);
    }
    for (j = 0; j < _countof(s_DefaultSoundEvents); j++)
    {
        if (!s_DefaultSoundEvents[j][1][0])
            continue;
        Narrow(s_DefaultSoundEvents[j][0], Event, sizeof(Event));
        Narrow(s_DefaultSoundEvents[j][1], Path, sizeof(Path));
        snprintf(Where, sizeof(Where), "setup %s", Event);
        CheckFile(Where, Path);
    }
    CHECK(!strstr(Shipped, "/ReactOS_"), "a ReactOS sound is still shipped");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
