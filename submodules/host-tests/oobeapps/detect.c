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
#include <unistd.h>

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
TouchFile(const char *Directory, const char *Name)
{
    char Path[MAX_LINE];
    FILE *File;

    snprintf(Path, sizeof(Path), "%s/%s", Directory, Name);
    File = fopen(Path, "w");
    if (File)
        fclose(File);
}

/* Like Setup, which takes a component as installed when every file of its Detect entry is there */
static int
DetectedIn(const char *Directory, const char *Detect)
{
    char Files[MAX_LINE], Path[MAX_LINE * 2];
    char *File;

    snprintf(Files, sizeof(Files), "%s", Detect);
    for (File = strtok(Files, "\", "); File; File = strtok(NULL, "\", "))
    {
        if (strncmp(File, "%11%\\", 5) != 0)
            return -1;
        snprintf(Path, sizeof(Path), "%s/%s", Directory, File + 5);
        if (access(Path, F_OK) != 0)
            return 0;
    }
    return 1;
}

static void
CheckLlvmpipeDetection(const char *Directory, int Expected, const char *State)
{
    int Index;

    for (Index = 0; Index < LineCount; Index++)
    {
        const char *Detect;

        if (strncmp(Lines[Index], "[LLVMpipe.", 10) != 0)
            continue;
        Detect = SectionValue(Index, "Detect");
        if (!Detect || DetectedIn(Directory, Detect) != Expected)
        {
            printf("%s: %s with %s\n", Lines[Index], Expected ? "not detected" : "detected as installed", State);
            Failures++;
        }
    }
}

/* An image that ships the Basic Render Direct3D drivers without the software graphics package still offers it,
 * and so does a system with a package from before it carried the Direct3D drivers */
static void
CheckSoftwareGraphicsPackage(void)
{
    char Directory[] = "/tmp/oobeapps-system32-XXXXXX";
    char Path[MAX_LINE];
    int Index, Found = 0;

    if (!mkdtemp(Directory))
    {
        printf("cannot create a temporary system directory\n");
        Failures++;
        return;
    }
    TouchFile(Directory, "mesa_llvmpipe.dll");
    CheckLlvmpipeDetection(Directory, 0, "a package that has no Direct3D drivers");
    TouchFile(Directory, "softgpud3d.dll");
    CheckLlvmpipeDetection(Directory, 0, "a package that has no Direct3D drivers on an image with the base driver");
    TouchFile(Directory, "softgpud3d12.dll");
    CheckLlvmpipeDetection(Directory, 1, "the whole package");
    snprintf(Path, sizeof(Path), "%s/mesa_llvmpipe.dll", Directory);
    unlink(Path);
    CheckLlvmpipeDetection(Directory, 0, "only the base Direct3D drivers");
    for (Index = 0; Index < LineCount; Index++)
    {
        if (strncmp(Lines[Index], "[LLVMpipe.", 10) != 0)
            continue;
        Found++;
        if (!SectionHasKey(Index, "SoftwareGraphics"))
        {
            printf("%s: Setup does not warn when it is cleared\n", Lines[Index]);
            Failures++;
        }
    }
    if (!Found)
    {
        printf("no software graphics package entry found\n");
        Failures++;
    }
    snprintf(Path, sizeof(Path), "%s/softgpud3d.dll", Directory);
    unlink(Path);
    snprintf(Path, sizeof(Path), "%s/softgpud3d12.dll", Directory);
    unlink(Path);
    rmdir(Directory);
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
    { "LLVMpipe.amd64", 499 },
    { "LLVMpipe.arm64", 565 },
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

static int
FieldEquals(int Section, const char *Key, const char *Expected)
{
    const char *Value = SectionValue(Section, Key);
    size_t Length = strlen(Expected);

    return Value && !strncmp(Value, Expected, Length) &&
           (!Value[Length] || !strcmp(Value + Length, "\""));
}

static void
CheckWebView2(const char *Architecture, const char *Component, const char *File, const char *Url)
{
    int Apps = FindSection(Architecture);
    int Section = FindSection(Component);
    int Index, Count = 0;

    if (Apps >= 0)
    {
        for (Index = Apps + 1; Index < LineCount && Lines[Index][0] != '['; Index++)
        {
            if (strncmp(Lines[Index], "WebView2.", 9) != 0)
                continue;
            if (strcmp(Lines[Index], Component) != 0)
            {
                printf("%s: wrong installer %s\n", Architecture, Lines[Index]);
                Failures++;
            }
            Count++;
        }
    }
    if (Count != 1 || Section < 0 ||
        !FieldEquals(Section, "File", File) || !FieldEquals(Section, "Url", Url) ||
        !FieldEquals(Section, "Type", "exe") || !FieldEquals(Section, "Signer", "Microsoft Corporation") ||
        !FieldEquals(Section, "Arguments", "/silent /install") || !FieldEquals(Section, "Preselected", "no") ||
        !ParseSpace(SectionValue(Section, "Space")) ||
        !FieldEquals(Section, "DetectVersion32", "SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}\", \"pv"))
    {
        printf("%s: missing or incorrect WebView2 Runtime installer\n", Architecture);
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

/* Setup leaves out a component whose requirement is not in the same list */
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

/* PowerShell 7 is a .NET program: it needs the ICU of its own architecture, and its MSI checks for the WinRM plugin
 * of Windows PowerShell, which LiberNT does not have */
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
            else if (!SectionHasKey(Section, "Detect") && !SectionHasKey(Section, "DetectRegistry") &&
                     !SectionHasKey(Section, "DetectVersion32"))
            {
                printf("%s: %s has no installation detector\n", Lines[Index], Lines[Entry]);
                Failures++;
            }
        }
    }

    if (Checked == 0)
    {
        printf("no components found\n");
        Failures++;
    }
    CheckSoftwareGraphicsPackage();
    CheckPackageSpace();
    CheckDotNetChoice();
    CheckRequirements();
    CheckPowerShell("Apps.amd64", "PowerShell.x64", "ICU.amd64", "PowerShell-7.6.11-win-x64.msi");
    CheckPowerShell("Apps.arm64", "PowerShell.arm64", "ICU.arm64", "PowerShell-7.6.11-win-arm64.msi");
    CheckPowerShell("Apps.x86", "PowerShell.x86", "ICU.x86", "PowerShell-7.6.11-win-x86.msi");
    CheckWebView2("Apps.amd64", "WebView2.x64", "MicrosoftEdgeWebView2RuntimeInstallerX64.exe", "https://go.microsoft.com/fwlink/?linkid=2124701");
    CheckWebView2("Apps.x86", "WebView2.x86", "MicrosoftEdgeWebView2RuntimeInstallerX86.exe", "https://go.microsoft.com/fwlink/?linkid=2099617");
    CheckWebView2("Apps.arm64", "WebView2.arm64", "MicrosoftEdgeWebView2RuntimeInstallerARM64.exe", "https://go.microsoft.com/fwlink/?linkid=2099616");
    printf("oobeapps detection: %d components, %d failure(s)\n", Checked, Failures);
    return Failures != 0;
}
