/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every first-boot component can be detected once installed and declares the space its package needs
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINES 1024
#define MAX_LINE 512

static char Lines[MAX_LINES][MAX_LINE];
static int LineCount;
static int Failures;

static void CheckIcu(const char *Arch, const char *Marker, const char *Version);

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

static const char *
SectionValue(int Section, const char *Key)
{
    size_t Length = strlen(Key);
    int Index;

    for (Index = Section + 1; Index < LineCount && Lines[Index][0] != '['; Index++)
    {
        const char *Line = Lines[Index];

        if (strncmp(Line, Key, Length) == 0 && (Line[Length] == '=' || isspace((unsigned char)Line[Length])))
        {
            Line = strchr(Line, '=');
            if (!Line)
                return NULL;
            Line++;
            while (isspace((unsigned char)*Line) || *Line == '"')
                Line++;
            return Line;
        }
    }
    return NULL;
}

static void
CheckSoftwareGraphicsPackage(void)
{
    int Index;

    for (Index = 0; Index < LineCount; Index++)
    {
        if (strstr(Lines[Index], "LLVMpipe") || strstr(Lines[Index], "SoftwareGraphics"))
        {
            printf("System graphics must not be an optional component: %s\n", Lines[Index]);
            Failures++;
        }
    }
}

/* The most drive space that downloading and installing each pinned package took at once, in units of 1048576 bytes
 * as Setup counts it: the download, the copy Windows Installer keeps, the installed files and its temporary files */
static const struct
{
    const char *Section;
    unsigned long Needed;
} PackageSpace[] =
{
    { "FFmpeg.amd64", 13 },
    { "FFmpeg.arm64", 6 },
    { "ICU.amd64", 93 },
    { "ICU.arm64", 92 },
    { "ICU.x86", 93 },
    { "PowerShell.x64", 514 },
    { "PowerShell.x86", 487 },
    { "WineMono.x86", 394 },
};

/* A whole, positive decimal number that fits the 32-bit value Setup reads it into, or 0 */
static unsigned long
ParseSpace(const char *Text)
{
    unsigned long long Value;
    char *End;

    if (!Text || !isdigit((unsigned char)*Text))
        return 0;
    errno = 0;
    Value = strtoull(Text, &End, 10);
    return errno || *End || Value > UINT32_MAX ? 0 : (unsigned long)Value;
}

static void
CheckPackageSpace(void)
{
    size_t Index;

    for (Index = 0; Index < sizeof(PackageSpace) / sizeof(PackageSpace[0]); Index++)
    {
        int Section = FindSection(PackageSpace[Index].Section);
        const char *Space = Section < 0 ? NULL : SectionValue(Section, "Space");

        if (ParseSpace(Space) < PackageSpace[Index].Needed)
        {
            printf("%s: declares Space = %s, its installation needs %lu\n", PackageSpace[Index].Section,
                   Space ? Space : "nothing", PackageSpace[Index].Needed);
            Failures++;
        }
    }
}

/* Microsoft's packages install silently, so Setup shows their terms from the folder next to the list. */
static void
CheckTerms(const char *ListPath)
{
    const char *Slash = strrchr(ListPath, '/');
    int Index, Section = -1, Packages = 0;

    for (Index = 0; Index < LineCount; Index++)
    {
        const char *Terms;
        char Path[4096], Start[6] = "";
        FILE *File;

        if (Lines[Index][0] == '[')
            Section = Index;
        if (Section < 0 || strcmp(Lines[Index], "Signer = \"Microsoft Corporation\"") != 0)
            continue;
        Packages++;
        Terms = SectionValue(Section, "Terms");
        snprintf(Path, sizeof(Path), "%.*sterms/1033/%.*s", Slash ? (int)(Slash - ListPath) + 1 : 0, ListPath,
                 Terms ? (int)strcspn(Terms, "\"") : 0, Terms ? Terms : "");
        File = Terms ? fopen(Path, "rb") : NULL;
        if (!File || fread(Start, 1, 5, File) != 5 || strcmp(Start, "{\\rtf") != 0)
        {
            printf("%s has no license terms to show\n", Lines[Section]);
            Failures++;
        }
        if (File)
            fclose(File);
    }
    if (!Packages)
    {
        printf("no Microsoft package was found\n");
        Failures++;
    }
}

/* The WebView2 Runtime license forbids giving a third party a download of it and offering it on its own. */
static void
CheckNoWebView2(void)
{
    int Index;

    for (Index = 0; Index < LineCount; Index++)
    {
        if (!strstr(Lines[Index], "WebView2"))
            continue;
        printf("the WebView2 Runtime is offered: %s\n", Lines[Index]);
        Failures++;
    }
}

/* Wine Mono registers itself as the .NET Framework, so only Microsoft's own files tell the two apart. */
static void
CheckDotNetChoice(void)
{
    int Net = FindSection("NETFramework.x64"), Mono = FindSection("WineMono.x86"), Index, Offered = 0, NetOffered = 0;
    const char *Detect = Net < 0 ? NULL : SectionValue(Net, "Detect");
    const char *ReplacedBy = Mono < 0 ? NULL : SectionValue(Mono, "ReplacedBy");

    if (!Detect || !strstr(Detect, "\\clr.dll") || !strstr(Detect, "\\mscoreei.dll") || SectionHasKey(Net, "DetectRegistry"))
    {
        printf("NETFramework.x64: Wine Mono passes for it\n");
        Failures++;
    }
    if (Net >= 0 && (SectionHasKey(Net, "Url") || SectionHasKey(Net, "File")))
    {
        printf("NETFramework.x64: is still downloaded\n");
        Failures++;
    }
    if (!ReplacedBy || strcmp(ReplacedBy, "NETFramework.x64") != 0 || SectionHasKey(Mono, "Preselected"))
    {
        printf("WineMono.x86: is not the default that NETFramework.x64 replaces\n");
        Failures++;
    }
    for (Index = 0; Index < LineCount; Index++)
    {
        Offered += strncmp(Lines[Index], "WineMono.", 9) == 0;
        NetOffered += strcmp(Lines[Index], "NETFramework.x64") == 0;
    }
    if (NetOffered != 0)
    {
        printf("NETFramework.x64: is offered next to Wine Mono\n");
        Failures++;
    }
    if (Offered != 3)
    {
        printf("Wine Mono is offered on %d architectures\n", Offered);
        Failures++;
    }
}

static void
CopyValue(const char *Value, char *Text, size_t Size)
{
    size_t Length;

    snprintf(Text, Size, "%s", Value ? Value : "");
    Length = strlen(Text);
    while (Length && (Text[Length - 1] == '"' || isspace((unsigned char)Text[Length - 1])))
        Text[--Length] = '\0';
}

static int
ListOffers(int Apps, const char *Section)
{
    int Index;

    for (Index = Apps + 1; Index < LineCount && Lines[Index][0] != '['; Index++)
    {
        if (strcmp(Lines[Index], Section) == 0)
            return 1;
    }
    return 0;
}

static void
CheckRequirements(void)
{
    char Required[MAX_LINE];
    int Index, Entry;

    for (Index = 0; Index < LineCount; Index++)
    {
        if (strncmp(Lines[Index], "[Apps.", 6) != 0)
            continue;
        for (Entry = Index + 1; Entry < LineCount && Lines[Entry][0] != '['; Entry++)
        {
            int Section = Lines[Entry][0] ? FindSection(Lines[Entry]) : -1;

            if (Section < 0 || !SectionHasKey(Section, "Requires"))
                continue;
            CopyValue(SectionValue(Section, "Requires"), Required, sizeof(Required));
            if (!Required[0] || strcmp(Required, Lines[Entry]) == 0 || !ListOffers(Index, Required) ||
                FindSection(Required) < 0)
            {
                printf("%s: %s requires %s, which the list does not offer\n", Lines[Index], Lines[Entry], Required);
                Failures++;
            }
        }
    }
}

static int
FieldEquals(int Section, const char *Key, const char *Expected)
{
    const char *Value = SectionValue(Section, Key);
    size_t Length = strlen(Expected);

    return Value && !strncmp(Value, Expected, Length) &&
           (!Value[Length] || !strcmp(Value + Length, "\""));
}

static void
CheckPowerShell(const char *Architecture, const char *Component, const char *Icu, const char *Msi)
{
    char Value[MAX_LINE], Url[MAX_LINE];
    int Apps = FindSection(Architecture);
    int Section = FindSection(Component);

    snprintf(Url, sizeof(Url), "https://github.com/PowerShell/PowerShell/releases/download/v7.6.11/%s", Msi);
    if (Apps < 0 || Section < 0 || !ListOffers(Apps, Component) || !ListOffers(Apps, Icu))
    {
        printf("%s: does not offer %s with %s\n", Architecture, Component, Icu);
        Failures++;
        return;
    }
    CopyValue(SectionValue(Section, "Requires"), Value, sizeof(Value));
    if (strcmp(Value, Icu) != 0)
    {
        printf("%s: requires %s instead of %s\n", Component, Value, Icu);
        Failures++;
    }
    CopyValue(SectionValue(Section, "Arguments"), Value, sizeof(Value));
    if (!strstr(Value, "PWRSHPLUGIN_VERSION=") || !strstr(Value, "USE_MU=0") || !strstr(Value, "ENABLE_MU=0"))
    {
        printf("%s: wrong installer properties %s\n", Component, Value);
        Failures++;
    }
    if (!FieldEquals(Section, "Type", "msi") || !FieldEquals(Section, "File", Msi) || !FieldEquals(Section, "Url", Url) ||
        !FieldEquals(Section, "Detect", "%16422%\\PowerShell\\7\\pwsh.exe") || !ParseSpace(SectionValue(Section, "Space")))
    {
        printf("%s: missing or incorrect PowerShell installer\n", Component);
        Failures++;
    }
}

static const char *
FirstSectionItem(int Section)
{
    int Index;

    if (Section < 0)
        return NULL;
    for (Index = Section + 1; Index < LineCount && Lines[Index][0] != '['; Index++)
    {
        if (Lines[Index][0] && Lines[Index][0] != ';')
            return Lines[Index];
    }
    return NULL;
}

static void
CheckDownloadableImeDefaults(void)
{
    static const char *ArchSections[] = { "Apps.amd64", "Apps.arm64" };
    int Gji = FindSection("GJI.x64");
    const char *Preselected = Gji < 0 ? NULL : SectionValue(Gji, "Preselected");
    size_t Arch;

    if (Gji < 0 || !Preselected || strcmp(Preselected, "no") != 0 || SectionHasKey(Gji, "Unattended"))
    {
        printf("GJI.x64: downloadable IME must default to off outside interactive language selection\n");
        Failures++;
    }
    for (Arch = 0; Arch < sizeof(ArchSections) / sizeof(ArchSections[0]); Arch++)
    {
        const char *First = FirstSectionItem(FindSection(ArchSections[Arch]));
        if (!First || strcmp(First, "GJI.x64") != 0)
        {
            printf("%s: downloadable IME GJI.x64 must be listed first (got %s)\n",
                   ArchSections[Arch], First ? First : "none");
            Failures++;
        }
    }
    if (Gji < 0 || !FieldEquals(Gji, "Languages", "0411"))
    {
        printf("GJI.x64: recommend only for the Japanese display language\n");
        Failures++;
    }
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
    CheckIcu("ICU.amd64", "%10%\\3rdParty\\ICU-LICENSE", "%11%\\icu.dll\", 72");
    CheckIcu("ICU.arm64", "%10%\\3rdParty\\ICU-LICENSE", "%11%\\icu.dll\", 72");
    CheckIcu("ICU.x86", "%10%\\3rdParty\\ICU-LICENSE-x86", "%16425%\\icu.dll\", 72");
    CheckSoftwareGraphicsPackage();
    CheckPackageSpace();
    CheckDotNetChoice();
    CheckNoWebView2();
    CheckDownloadableImeDefaults();
    CheckTerms(argv[1]);
    CheckRequirements();
    CheckPowerShell("Apps.amd64", "PowerShell.x64", "ICU.amd64", "PowerShell-7.6.11-win-x64.msi");
    CheckPowerShell("Apps.arm64", "PowerShell.arm64", "ICU.arm64", "PowerShell-7.6.11-win-arm64.msi");
    CheckPowerShell("Apps.x86", "PowerShell.x86", "ICU.x86", "PowerShell-7.6.11-win-x86.msi");
    printf("oobeapps detection: %d components, %d failure(s)\n", Checked, Failures);
    return Failures != 0;
}

static void
CheckIcu(const char *Arch, const char *Marker, const char *Version)
{
    int Section = FindSection(Arch);

    if (Section < 0 || !FieldEquals(Section, "Detect", Marker) ||
        !FieldEquals(Section, "DetectFileVersion", Version))
    {
        printf("%s: ICU detection must check its license and DLL version\n", Arch);
        Failures++;
    }
}
