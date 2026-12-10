/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every first-boot component can be detected once installed
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define MAX_LINES 1024
#define MAX_LINE 512

static char Lines[MAX_LINES][MAX_LINE];
static int LineCount;
static int Failures;

static char *
Trim(char *Text)
{
    char *End;

    while (isspace((unsigned char)*Text))
        Text++;
    End = Text + strlen(Text);
    while (End > Text && isspace((unsigned char)End[-1]))
        *--End = '\0';
    return Text;
}

static int
FindSection(const char *Name)
{
    char Header[MAX_LINE];
    int Index;

    snprintf(Header, sizeof(Header), "[%s]", Name);
    for (Index = 0; Index < LineCount; Index++)
    {
        if (strcmp(Lines[Index], Header) == 0)
            return Index;
    }
    return -1;
}

static int
SectionHasKey(int Section, const char *Key)
{
    size_t Length = strlen(Key);
    int Index;

    for (Index = Section + 1; Index < LineCount && Lines[Index][0] != '['; Index++)
    {
        const char *Line = Lines[Index];

        if (strncmp(Line, Key, Length) == 0 && (Line[Length] == '=' || isspace((unsigned char)Line[Length])))
            return 1;
    }
    return 0;
}

int
main(int argc, char **argv)
{
    char Buffer[MAX_LINE];
    int Index, Checked = 0;
    FILE *File;

    if (argc != 2 || !(File = fopen(argv[1], "r")))
    {
        printf("cannot open the component list\n");
        return 1;
    }
    while (LineCount < MAX_LINES && fgets(Buffer, sizeof(Buffer), File))
        strcpy(Lines[LineCount++], Trim(Buffer));
    fclose(File);

    for (Index = 0; Index < LineCount; Index++)
    {
        int Entry;

        if (strncmp(Lines[Index], "[Apps.", 6) != 0)
            continue;
        for (Entry = Index + 1; Entry < LineCount && Lines[Entry][0] != '['; Entry++)
        {
            int Section;

            if (!Lines[Entry][0] || Lines[Entry][0] == ';')
                continue;
            Section = FindSection(Lines[Entry]);
            Checked++;
            if (Section < 0)
            {
                printf("%s: section %s is missing\n", Lines[Index], Lines[Entry]);
                Failures++;
            }
            else if (!SectionHasKey(Section, "Detect") && !SectionHasKey(Section, "DetectRegistry"))
            {
                printf("%s: %s has no Detect or DetectRegistry entry\n", Lines[Index], Lines[Entry]);
                Failures++;
            }
        }
    }

    if (Checked == 0)
    {
        printf("no components found\n");
        Failures++;
    }
    printf("oobeapps detection: %d components, %d failure(s)\n", Checked, Failures);
    return Failures != 0;
}
