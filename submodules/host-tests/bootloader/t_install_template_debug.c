/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The installed system's boot configuration keeps the debug settings of the build's boot entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define BOOTMGR "{9dea862c-5cdd-4e70-acc1-f32b344d4795}"

static unsigned Checks, Failures;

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
    if (fread(Text, 1, Size, File) != (size_t)Size)
        Text[0] = 0;
    fclose(File);
    return Text;
}

/* The data of an element, the text after its type, or NULL when the object has no such element */
static const char *Element(const char *Inf, const char *Object, const char *Id, char *Data, size_t Size)
{
    char Key[160];
    const char *Line, *End, *Field;
    int Commas;

    snprintf(Key, sizeof(Key), "BCD,\"BCD00000000\\Objects\\%s\\Elements\\%s\",", Object, Id);
    for (Line = Inf; (Line = strstr(Line, Key)) != NULL; Line++)
    {
        if (Line != Inf && Line[-1] != '\n')
            continue;
        for (Field = Line, Commas = 0; *Field && *Field != '\n' && Commas < 4; Field++)
            Commas += *Field == ',';
        End = strchr(Field, '\n');
        if (!End)
            End = Field + strlen(Field);
        if (End > Field && End[-1] == '\r')
            End--;
        snprintf(Data, Size, "%.*s", (int)(End - Field), Field);
        return Data;
    }
    return NULL;
}

static int Same(const char *Left, const char *Right)
{
    return (!Left && !Right) || (Left && Right && !strcasecmp(Left, Right));
}

int main(int argc, char **argv)
{
    static const char *const Copied[] = { "260000a0", "26000091", "12000030" };
    char *Image, *Template, Entry[128], ImageEntry[128], Left[4096], Right[4096];
    const char *Debug;
    size_t i;

    if (argc != 4)
        return 2;
    Image = ReadText(argv[1]);
    Template = ReadText(argv[2]);
    CHECK(Image && Template, "the boot configuration data of %s or its install template could not be read", argv[1]);
    if (!Image || !Template)
        return 1;
    CHECK(Element(Image, BOOTMGR, "23000003", Entry, sizeof(Entry)) != NULL, "the image has no default boot entry");
    CHECK(Element(Template, BOOTMGR, "23000003", ImageEntry, sizeof(ImageEntry)) != NULL,
          "the install template has no default boot entry");
    if (Failures)
        return 1;
    Entry[strcspn(Entry, ",")] = 0;
    ImageEntry[strcspn(ImageEntry, ",")] = 0;
    memmove(Entry, Entry + (Entry[0] == '"'), strlen(Entry));
    Entry[strcspn(Entry, "\"")] = 0;
    memmove(ImageEntry, ImageEntry + (ImageEntry[0] == '"'), strlen(ImageEntry));
    ImageEntry[strcspn(ImageEntry, "\"")] = 0;

    Debug = Element(Template, ImageEntry, "260000a0", Right, sizeof(Right));
    CHECK(Debug && !strcmp(Debug, strcmp(argv[3], "ON") ? "00" : "01"),
          "the installed system has the kernel debugger %s", strcmp(argv[3], "ON") ? "on" : "off");
    for (i = 0; i < sizeof(Copied) / sizeof(Copied[0]); i++)
        CHECK(Same(Element(Image, Entry, Copied[i], Left, sizeof(Left)), Element(Template, ImageEntry, Copied[i], Right, sizeof(Right))),
              "the installed system's element %s differs from the build's boot entry", Copied[i]);
    CHECK(Same(Element(Image, BOOTMGR, "16000010", Left, sizeof(Left)), Element(Template, BOOTMGR, "16000010", Right, sizeof(Right))),
          "the installed boot manager logs differently from the build's boot manager");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
