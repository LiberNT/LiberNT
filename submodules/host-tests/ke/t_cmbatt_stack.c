/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The battery driver keeps its static battery information and string buffers off the kernel stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <dirent.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LARGE_TYPES "ACPI_BATT_STATIC_INFO|ACPI_BIX_DATA|ACPI_BIF_DATA"

static const char *LargeTypes[] = { "ACPI_BATT_STATIC_INFO", "ACPI_BIX_DATA", "ACPI_BIF_DATA" };
static int Failures, Functions;

static char *ReadFile(const char *Path)
{
    FILE *File = fopen(Path, "rb");
    char *Text;
    long Size;

    if (!File)
    {
        printf("FAIL cannot read %s\n", Path);
        exit(1);
    }
    fseek(File, 0, SEEK_END);
    Size = ftell(File);
    fseek(File, 0, SEEK_SET);
    Text = malloc(Size + 1);
    if (!Text || fread(Text, 1, Size, File) != (size_t)Size)
    {
        printf("FAIL cannot read %s\n", Path);
        exit(1);
    }
    Text[Size] = 0;
    fclose(File);
    return Text;
}

static void Compile(regex_t *Regex, const char *Pattern)
{
    if (regcomp(Regex, Pattern, REG_EXTENDED | REG_NEWLINE) != 0)
    {
        printf("FAIL bad pattern %s\n", Pattern);
        exit(1);
    }
}

/* ^ also matches after every newline, as Python's re.M does */
static int Search(const regex_t *Regex, const char *Text, size_t Start, size_t End, regmatch_t *Match, size_t Count)
{
    int Flags = (Start == 0 || Text[Start - 1] == '\n') ? 0 : REG_NOTBOL;
    size_t i;

    Match[0].rm_so = 0;
    Match[0].rm_eo = (regoff_t)(End - Start);
    if (regexec(Regex, Text + Start, Count, Match, Flags | REG_STARTEND) != 0)
        return 0;
    for (i = 0; i < Count; i++)
    {
        if (Match[i].rm_so < 0)
            continue;
        Match[i].rm_so += (regoff_t)Start;
        Match[i].rm_eo += (regoff_t)Start;
    }
    return 1;
}

static void CheckBody(const char *Text, size_t Begin, size_t End, const char *Name,
                      const regex_t *Local, const regex_t *Array)
{
    regmatch_t Match[4];
    size_t Position;

    for (Position = Begin; Position < End && Search(Local, Text, Position, End, Match, 4); Position = Match[0].rm_eo)
    {
        printf("FAIL %s keeps a %.*s (%.*s) on the kernel stack\n", Name,
               (int)(Match[2].rm_eo - Match[2].rm_so), Text + Match[2].rm_so,
               (int)(Match[3].rm_eo - Match[3].rm_so), Text + Match[3].rm_so);
        Failures++;
    }
    for (Position = Begin; Position < End && Search(Array, Text, Position, End, Match, 4); Position = Match[0].rm_eo)
    {
        int Length = (int)(Match[3].rm_eo - Match[3].rm_so);
        const char *Size = Text + Match[3].rm_so;
        long Elements = (Length == 17 && !strncmp(Size, "ASCIIZ_MAX_LENGTH", 17)) ? 256 : strtol(Size, NULL, 10);

        if (Elements >= 256)
        {
            printf("FAIL %s keeps a %.*s-element string buffer (%.*s) on the kernel stack\n", Name, Length, Size,
                   (int)(Match[2].rm_eo - Match[2].rm_so), Text + Match[2].rm_so);
            Failures++;
        }
    }
}

static void CheckSource(const char *Path, const regex_t *Function, const regex_t *Local, const regex_t *Array)
{
    char *Text = ReadFile(Path), Name[128];
    size_t Length = strlen(Text), Position = 0;
    regmatch_t Match[4];

    while (Position < Length && Search(Function, Text, Position, Length, Match, 4))
    {
        const char *Opening = strchr(Text + Match[0].rm_eo, '{');
        size_t End;
        int Depth = 1;

        Position = Match[0].rm_eo;
        snprintf(Name, sizeof(Name), "%.*s", (int)(Match[3].rm_eo - Match[3].rm_so), Text + Match[3].rm_so);
        if (!Opening)
            break;
        for (End = (size_t)(Opening - Text) + 1; Depth && End < Length; End++)
            Depth += (Text[End] == '{') - (Text[End] == '}');
        CheckBody(Text, (size_t)(Opening - Text), End, Name, Local, Array);
        Functions++;
    }
    free(Text);
}

static int CompareNames(const void *A, const void *B)
{
    return strcmp(*(char * const *)A, *(char * const *)B);
}

/* argv[1]: drivers/acpi/cmbatt */
int main(int argc, char **argv)
{
    regex_t Function, Local, Array;
    char Path[4096], *Header, *Names[64];
    size_t Count = 0, i;
    DIR *Directory;
    struct dirent *Entry;

    if (argc != 2)
        return 2;
    snprintf(Path, sizeof(Path), "%s/cmbatt.h", argv[1]);
    Header = ReadFile(Path);
    for (i = 0; i < sizeof(LargeTypes) / sizeof(LargeTypes[0]); i++)
    {
        regex_t Defined;
        regmatch_t Match[1];
        char Pattern[128];

        snprintf(Pattern, sizeof(Pattern), "\\}[[:space:]]*%s([^A-Za-z0-9_]|$)", LargeTypes[i]);
        Compile(&Defined, Pattern);
        if (!Search(&Defined, Header, 0, strlen(Header), Match, 1))
        {
            printf("FAIL cmbatt.h no longer defines %s\n", LargeTypes[i]);
            return 1;
        }
        regfree(&Defined);
    }
    free(Header);

    Compile(&Function, "^(static[[:space:]]+)?[A-Za-z0-9_]+[[:space:]]*\n(NTAPI[[:space:]]*\n)?([A-Za-z0-9_]+)[[:space:]]*[(]");
    Compile(&Local, "^[[:space:]]+(const[[:space:]]+)?(" LARGE_TYPES ")[[:space:]]+([A-Za-z0-9_]+)[[:space:]]*[;=[]");
    Compile(&Array, "^[[:space:]]+(CHAR|WCHAR|UCHAR)[[:space:]]+([A-Za-z0-9_]+)[[:space:]]*\\[[[:space:]]*([0-9]+|ASCIIZ_MAX_LENGTH)[[:space:]]*\\]");

    Directory = opendir(argv[1]);
    if (!Directory)
    {
        printf("FAIL cannot list %s\n", argv[1]);
        return 1;
    }
    while ((Entry = readdir(Directory)) && Count < sizeof(Names) / sizeof(Names[0]))
    {
        size_t NameLength = strlen(Entry->d_name);

        if (NameLength > 2 && !strcmp(Entry->d_name + NameLength - 2, ".c"))
            Names[Count++] = strdup(Entry->d_name);
    }
    closedir(Directory);
    qsort(Names, Count, sizeof(Names[0]), CompareNames);
    for (i = 0; i < Count; i++)
    {
        snprintf(Path, sizeof(Path), "%s/%s", argv[1], Names[i]);
        CheckSource(Path, &Function, &Local, &Array);
        free(Names[i]);
    }

    if (Functions < 30)
    {
        printf("FAIL found only %d functions in the cmbatt sources\n", Functions);
        Failures++;
    }
    if (!Failures)
        printf("PASS no cmbatt function keeps battery static information or a string buffer on the kernel stack (%d functions)\n", Functions);
    return Failures != 0;
}
