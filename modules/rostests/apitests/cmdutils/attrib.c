/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output, errors and effects of the attrib command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include "run.h"
#include <winioctl.h>
#include <ndk/umtypes.h>
#include <ndk/iotypes.h>

#define ATTR_NONE MAXDWORD

typedef struct _ATTRIB_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
    PCWSTR Name;
    DWORD Attributes;
} ATTRIB_TEST;

static WCHAR Folder[MAX_PATH];
static CHAR Folder8[MAX_PATH];
static CHAR Expected[2][8192];
static CHAR Shown[2][8192];

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\r')
            Used += sprintf(Target + Used, "\\r");
        else if (Character == '\n')
            Used += sprintf(Target + Used, "\\n");
        else if (Character < 0x20 || Character >= 0x7F)
            Used += sprintf(Target + Used, "\\x%02x", Character);
        else
            Target[Used++] = (CHAR)Character;
    }
    Target[Used] = 0;
    return Target;
}

static PCSTR
Expand(ULONG Slot, PCSTR Text)
{
    PSTR Target = Expected[Slot];
    SIZE_T Used = 0, Length = strlen(Folder8);

    for (; *Text && Used + Length + 1 < sizeof(Expected[Slot]); ++Text)
    {
        if (Text[0] == '{' && Text[1] == 'D' && Text[2] == '}')
        {
            memcpy(Target + Used, Folder8, Length);
            Used += Length;
            Text += 2;
            continue;
        }
        Target[Used++] = *Text;
    }
    Target[Used] = 0;
    return Target;
}

static VOID
SetAttributes(PCWSTR Name, DWORD Attributes)
{
    ok(SetFileAttributesW(Name, Attributes), "SetFileAttributes(%ls, 0x%lx) failed: %lu\n",
       Name, Attributes, GetLastError());
}

static VOID
RunCases(const ATTRIB_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const ATTRIB_TEST *Test = &Tests[Index];
        DWORD Result, Attributes;

        Result = RunTool(L"attrib", Test->Arguments, NULL);
        ok(Result == Test->Result, "%lu: attrib %ls returned %lu\n", Index, Test->Arguments, Result);
        if (IsEnglish())
        {
            Expand(0, Test->Output);
            Expand(1, Test->Errors);
            ok(!strcmp(Output, Expected[0]), "%lu: attrib %ls wrote '%s'\n",
               Index, Test->Arguments, Visible(0, Output));
            ok(!strcmp(Errors, Expected[1]), "%lu: attrib %ls reported '%s'\n",
               Index, Test->Arguments, Visible(1, Errors));
        }
        if (Test->Name)
        {
            Attributes = GetFileAttributesW(Test->Name);
            ok(Attributes == Test->Attributes, "%lu: attrib %ls left %ls at 0x%lx, expected 0x%lx\n",
               Index, Test->Arguments, Test->Name, Attributes, Test->Attributes);
        }
    }
}

static VOID
TestListing(VOID)
{
    static const ATTRIB_TEST Tests[] =
    {
        { L"a.txt", 0, "A                    {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"a.txt", 0, "A    R               {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-r -a a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_NORMAL },
        { L"a.txt", 0, "                     {D}\\a.txt\r\n", "", NULL, 0 },
        { L"+h +s a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"a.txt", 0, "   SH                {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-h a.txt", 0, "Not resetting system file - {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-s a.txt", 0, "Not resetting hidden file - {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-h -s +a a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+i a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED },
        { L"a.txt", 0, "A       I            {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-i +o a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_OFFLINE },
        { L"a.txt", 0, "A      O             {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-o a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"missing.txt", 0, "File not found - missing.txt\r\n", "", NULL, 0 },
        { L"+q a.txt", 0, "Invalid switch - +q\r\n", "", NULL, 0 },
        { L"*.txt", 0, "A                    {D}\\a.txt\r\n", "", NULL, 0 },
        { L"/s *.txt", 0, "A                    {D}\\sub\\c.txt\r\nA                    {D}\\a.txt\r\n", "", NULL, 0 },
        { L"sub", 0, "                     {D}\\sub\r\n", "", NULL, 0 },
        { L"+h sub", 0, "", "", L"sub", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN },
        { L"/d sub*", 0, "    H                {D}\\sub\r\n", "", NULL, 0 },
        { L"-h /d sub", 0, "", "", L"sub", FILE_ATTRIBUTE_DIRECTORY },
        { L"", 0, "A                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n", "", NULL, 0 },
        { L"a.txt b.log", 0, "Parameter format not correct -\r\n", "", NULL, 0 },
        { L"nosuch\\x.txt", 0, "Path not found - {D}\\nosuch\r\n", "", NULL, 0 },
        { L"*.zzz", 0, "File not found - *.zzz\r\n", "", NULL, 0 },
        { L"/s missing.txt", 0, "File not found - missing.txt\r\n", "", NULL, 0 },
        { L"/z a.txt", 0, "Invalid switch - /z\r\n", "", NULL, 0 },
        { L"+", 0, "Invalid switch - +\r\n", "", NULL, 0 },
        { L"+rh a.txt", 0, "Invalid switch - +rh\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"-r", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/d", 0, "A                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n                     {D}\\sub\r\n                     {D}\\zz\r\n", "", NULL, 0 },
        { L"+x a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NO_SCRUB_DATA },
        { L"a.txt", 0, "A          X         {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-x a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+p a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED },
        { L"a.txt", 0, "A            P       {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-p +u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_UNPINNED },
        { L"a.txt", 0, "A             U      {D}\\a.txt\r\n", "", NULL, 0 },
        { L"+p +u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED | FILE_ATTRIBUTE_UNPINNED },
        { L"-u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED },
        { L"-p a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r a.txt sub", 0, "Parameter format not correct -\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/s /d", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\c.txt\r\n                     {D}\\sub\\deep\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n                     {D}\\sub\r\n                     {D}\\zz\r\n", "", NULL, 0 },
        { L"/s *.log", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA                    {D}\\b.log\r\n", "", NULL, 0 },
        { L"/s x*", 0, "A                    {D}\\sub\\x.log\r\n", "", NULL, 0 },
        { L"/S /D zz", 0, "                     {D}\\zz\r\n", "", NULL, 0 },
        { L"+h b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"+r b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"+s b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"*.log", 0, "A   H                {D}\\b.log\r\n", "", NULL, 0 },
        { L"+s +h b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"+r b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-a b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"/s *.log", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA  SH                {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-h -s -a b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_NORMAL },
        { L"+A b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestLink(VOID)
{
    static const ATTRIB_TEST Tests[] =
    {
        { L"lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"/l lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"+h /l lnk.txt", 0, "", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"a.txt", 0, "A                    {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/l lnk.txt", 0, "A   H                {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"-h /l lnk.txt", 0, "", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"+r lnk.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"lnk.txt", 0, "A    R               {D}\\lnk.txt\r\n", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"/l lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"-r lnk.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
    };

    if (!CreateSymbolicLinkW(L"lnk.txt", L"a.txt", 0))
    {
        skip("Cannot create a symbolic link: %lu\n", GetLastError());
        return;
    }
    RunCases(Tests, ARRAYSIZE(Tests));
    ok(DeleteFileW(L"lnk.txt"), "Cannot delete lnk.txt: %lu\n", GetLastError());
}

static BOOL
CreateJunction(PCWSTR Name, PCWSTR Target)
{
    BYTE Buffer[1024];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    WCHAR Substitute[MAX_PATH];
    USHORT SubstituteSize, PrintSize;
    HANDLE Handle;
    DWORD Returned;
    BOOL Done;

    _snwprintf(Substitute, ARRAYSIZE(Substitute), L"\\??\\%ls", Target);
    SubstituteSize = (USHORT)(wcslen(Substitute) * sizeof(WCHAR));
    PrintSize = (USHORT)(wcslen(Target) * sizeof(WCHAR));
    if (!CreateDirectoryW(Name, NULL))
        return FALSE;
    ZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = SubstituteSize;
    Reparse->MountPointReparseBuffer.PrintNameOffset = SubstituteSize + sizeof(WCHAR);
    Reparse->MountPointReparseBuffer.PrintNameLength = PrintSize;
    memcpy(Reparse->MountPointReparseBuffer.PathBuffer, Substitute, SubstituteSize + sizeof(WCHAR));
    memcpy((PBYTE)Reparse->MountPointReparseBuffer.PathBuffer + SubstituteSize + sizeof(WCHAR), Target, PrintSize + sizeof(WCHAR));
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer) +
                                          SubstituteSize + PrintSize + 2 * sizeof(WCHAR));
    Handle = CreateFileW(Name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                           FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer) + Reparse->ReparseDataLength,
                           NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Done;
}

#define LOOP_NAME L"loop-through-the-parent-folder-of-the-linked-folder-test-tree"
#define FIELD_ARCHIVE "A                    "
#define FIELD_READONLY "A    R               "
#define FIELD_FOLDER "                     "

typedef enum _LINK_NODE
{
    NodeNet,
    NodeLk,
    NodeIn,
    NodeSide,
    NodeCount
} LINK_NODE;

typedef struct _LINK_ENTRY
{
    PCWSTR Name;
    BOOL Folder;
    LINK_NODE Target;
} LINK_ENTRY;

static const LINK_ENTRY NetEntries[] = { { L"a.log", FALSE, NodeNet }, { L"lk", TRUE, NodeLk }, { L"side", TRUE, NodeSide } };
static const LINK_ENTRY LkEntries[] = { { L"in", TRUE, NodeIn }, { L"jn", TRUE, NodeSide }, { LOOP_NAME, TRUE, NodeNet } };
static const LINK_ENTRY InEntries[] = { { L"f.log", FALSE, NodeIn } };
static const LINK_ENTRY SideEntries[] = { { L"g.log", FALSE, NodeSide } };

static const struct
{
    const LINK_ENTRY *Entries;
    ULONG Count;
} LinkTree[NodeCount] =
{
    { NetEntries, ARRAYSIZE(NetEntries) },
    { LkEntries, ARRAYSIZE(LkEntries) },
    { InEntries, ARRAYSIZE(InEntries) },
    { SideEntries, ARRAYSIZE(SideEntries) },
};

static CHAR Generated[32768];
static SIZE_T GeneratedLength;
static BOOL GeneratedOverflow;

static VOID
AppendGenerated(PCSTR Field, PCWSTR Path)
{
    int Written = _snprintf(Generated + GeneratedLength, sizeof(Generated) - GeneratedLength, "%s%ls\r\n", Field, Path);

    if (Written > 0 && (SIZE_T)Written < sizeof(Generated) - GeneratedLength)
        GeneratedLength += Written;
    else
        GeneratedOverflow = TRUE;
}

static BOOL
EndsWith(PCWSTR Name, PCWSTR Suffix)
{
    SIZE_T NameLength = wcslen(Name), SuffixLength = wcslen(Suffix);

    return NameLength >= SuffixLength && !_wcsicmp(Name + NameLength - SuffixLength, Suffix);
}

static VOID
WalkLinkTree(PWSTR Path, SIZE_T Length, LINK_NODE Node, PCWSTR Suffix, BOOL Folders, PCSTR FileField)
{
    ULONG Index;

    if (Length + 1 < MAX_PATH)
    {
        for (Index = 0; Index < LinkTree[Node].Count; ++Index)
        {
            const LINK_ENTRY *Entry = &LinkTree[Node].Entries[Index];
            SIZE_T Next = Length + wcslen(Entry->Name);

            if (!Entry->Folder || Next >= MAX_PATH)
                continue;
            wcscpy(Path + Length, Entry->Name);
            wcscpy(Path + Next, L"\\");
            WalkLinkTree(Path, Next + 1, Entry->Target, Suffix, Folders, FileField);
        }
    }
    if (Length + 1 + wcslen(Suffix) >= MAX_PATH)
        return;
    for (Index = 0; Index < LinkTree[Node].Count; ++Index)
    {
        const LINK_ENTRY *Entry = &LinkTree[Node].Entries[Index];

        if ((Entry->Folder && !Folders) || !EndsWith(Entry->Name, Suffix) || Length + wcslen(Entry->Name) >= MAX_PATH)
            continue;
        wcscpy(Path + Length, Entry->Name);
        AppendGenerated(Entry->Folder ? FIELD_FOLDER : FileField, Path);
    }
    Path[Length] = UNICODE_NULL;
}

static VOID
GenerateListing(PCWSTR Start, LINK_NODE Node, PCWSTR Suffix, BOOL Folders, PCSTR FileField)
{
    WCHAR Path[MAX_PATH + 64];
    SIZE_T Length;

    GeneratedLength = 0;
    GeneratedOverflow = FALSE;
    Generated[0] = 0;
    _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\", Folder, Start);
    Length = wcslen(Path);
    WalkLinkTree(Path, Length, Node, Suffix, Folders, FileField);
}

static VOID
RunGenerated(PCWSTR Arguments, PCSTR Text, PCWSTR Name, DWORD Attributes)
{
    DWORD Result;

    Result = RunTool(L"attrib", Arguments, NULL);
    ok(Result == 0, "attrib %ls returned %lu\n", Arguments, Result);
    if (IsEnglish())
    {
        ok(!strcmp(Output, Text), "attrib %ls wrote %lu bytes, expected %Iu: '%s'\n",
           Arguments, OutputLength, strlen(Text), Visible(0, Output));
        ok(!strcmp(Errors, ""), "attrib %ls reported '%s'\n", Arguments, Visible(1, Errors));
    }
    if (Name)
    {
        DWORD Found = GetFileAttributesW(Name);

        ok(Found == Attributes, "attrib %ls left %ls at 0x%lx, expected 0x%lx\n", Arguments, Name, Found, Attributes);
    }
}

static VOID
TestLinkedFolders(VOID)
{
    static const struct
    {
        PCWSTR Arguments;
        PCWSTR Start;
        LINK_NODE Node;
        PCWSTR Suffix;
        BOOL Folders;
        PCSTR FileField;
        PCWSTR Name;
        DWORD Attributes;
    } Tests[] =
    {
        { L"/s net\\lk\\*.log", L"net\\lk", NodeLk, L".log", FALSE, FIELD_ARCHIVE, NULL, 0 },
        { L"/s /l net\\lk\\*.log", L"net\\lk", NodeLk, L".log", FALSE, FIELD_ARCHIVE, NULL, 0 },
        { L"/s /d net\\lk\\*", L"net\\lk", NodeLk, L"", TRUE, FIELD_ARCHIVE, NULL, 0 },
        { L"/s /d /l net\\lk\\*", L"net\\lk", NodeLk, L"", TRUE, FIELD_ARCHIVE, NULL, 0 },
        { L"+r /s net\\lk\\*.log", NULL, NodeLk, NULL, FALSE, NULL, L"net\\side\\g.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"/s net\\*.log", L"net", NodeNet, L".log", FALSE, FIELD_READONLY, NULL, 0 },
        { L"-r /s /l net\\lk\\*.log", NULL, NodeLk, NULL, FALSE, NULL, L"net\\a.log", FILE_ATTRIBUTE_ARCHIVE },
        { L"/s net\\*.log", L"net", NodeNet, L".log", FALSE, FIELD_ARCHIVE, NULL, 0 },
    };
    WCHAR Target[MAX_PATH];
    BOOL Loop, Junction;
    ULONG Index;

    CreateTestFile(Folder, L"net", NULL);
    CreateTestFile(Folder, L"net\\a.log", "a\r\n");
    CreateTestFile(Folder, L"net\\lk", NULL);
    CreateTestFile(Folder, L"net\\lk\\in", NULL);
    CreateTestFile(Folder, L"net\\lk\\in\\f.log", "f\r\n");
    CreateTestFile(Folder, L"net\\side", NULL);
    CreateTestFile(Folder, L"net\\side\\g.log", "g\r\n");
    SetAttributes(L"net\\a.log", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"net\\lk\\in\\f.log", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"net\\side\\g.log", FILE_ATTRIBUTE_ARCHIVE);
    _snwprintf(Target, ARRAYSIZE(Target), L"%ls\\net\\side", Folder);
    Loop = CreateSymbolicLinkW(L"net\\lk\\" LOOP_NAME, L"..", SYMBOLIC_LINK_FLAG_DIRECTORY);
    Junction = CreateJunction(L"net\\lk\\jn", Target);
    if (Loop && Junction)
    {
        for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
        {
            if (Tests[Index].Start)
                GenerateListing(Tests[Index].Start, Tests[Index].Node, Tests[Index].Suffix, Tests[Index].Folders,
                                Tests[Index].FileField);
            else
                Generated[0] = 0;
            ok(!GeneratedOverflow, "%lu: the expected listing does not fit\n", Index);
            RunGenerated(Tests[Index].Arguments, Generated, Tests[Index].Name, Tests[Index].Attributes);
        }
    }
    else
    {
        skip("Cannot create the linked folders: %lu\n", GetLastError());
    }
    if (Loop)
        ok(RemoveDirectoryW(L"net\\lk\\" LOOP_NAME), "Cannot remove the loop: %lu\n", GetLastError());
    if (GetFileAttributesW(L"net\\lk\\jn") != INVALID_FILE_ATTRIBUTES)
        ok(RemoveDirectoryW(L"net\\lk\\jn"), "Cannot remove the junction: %lu\n", GetLastError());
}

static VOID
TestLongPaths(VOID)
{
    WCHAR Arguments[512];
    CHAR Line[MAX_PATH + 64];
    SIZE_T Joined, Typed, Dots, Index;
    PCWSTR File;
    PCSTR Shown;

    SetAttributes(L"net\\a.log", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"net\\side\\g.log", FILE_ATTRIBUTE_ARCHIVE);
    for (Joined = MAX_PATH - 1; Joined <= MAX_PATH; ++Joined)
    {
        Typed = Joined - wcslen(Folder) - 1;
        File = (Typed - wcslen(L"net\\a.log")) % 2 ? L"net\\side\\g.log" : L"net\\a.log";
        Dots = (Typed - wcslen(File)) / 2;
        Arguments[0] = UNICODE_NULL;
        for (Index = 0; Index < Dots; ++Index)
            wcscat(Arguments, L".\\");
        wcscat(Arguments, File);
        ok(wcslen(Arguments) == Typed, "Typed %lu characters, wanted %lu\n", (ULONG)wcslen(Arguments), (ULONG)Typed);
        _snprintf(Line, sizeof(Line), "%s%s\\%ls\r\n", FIELD_ARCHIVE, Folder8, File);
        Shown = Joined < MAX_PATH ? Line : "";
        RunGenerated(Arguments, Shown, NULL, 0);
    }
    for (Typed = MAX_PATH - 1; Typed <= MAX_PATH; ++Typed)
    {
        File = (Typed - wcslen(L"net\\a.log")) % 2 ? L"net\\side\\g.log" : L"net\\a.log";
        Dots = (Typed - wcslen(File)) / 2;
        Arguments[0] = UNICODE_NULL;
        for (Index = 0; Index < Dots; ++Index)
            wcscat(Arguments, L".\\");
        wcscat(Arguments, File);
        RunGenerated(Arguments, Typed < MAX_PATH ? "" : "Parameter format not correct -\r\n", NULL, 0);
    }
}

static VOID
TestNames(VOID)
{
    static const ATTRIB_TEST Tests[] =
    {
        { L"nm\\\x00e9.txt", 0, "A                    {D}\\nm\\\xe9.txt\r\n", "", NULL, 0 },
        { L"nm\\\x0398.txt", 0, "A                    {D}\\nm\\T.txt\r\n", "", NULL, 0 },
        { L"nm\\\x00e9*.zz", 0, "File not found - nm\\\xe9*.zz\r\n", "", NULL, 0 },
    };
    BOOL Ready;

    if (GetACP() != 1252)
    {
        skip("These names are written for ANSI code page 1252, not %u\n", GetACP());
        return;
    }
    CreateTestFile(Folder, L"nm", NULL);
    CreateTestFile(Folder, L"nm\\\x00e9.txt", "e\r\n");
    CreateTestFile(Folder, L"nm\\\x0398.txt", "t\r\n");
    Ready = SetFileAttributesW(L"nm\\\x00e9.txt", FILE_ATTRIBUTE_ARCHIVE) &&
            SetFileAttributesW(L"nm\\\x0398.txt", FILE_ATTRIBUTE_ARCHIVE);
    ok(Ready, "The named files were not created: %lu\n", GetLastError());
    if (Ready)
        RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestHelp(VOID)
{
    static const PCSTR Lines[] =
    {
        "\r\nATTRIB [+R | -R] [+A | -A] [+S | -S] [+H | -H] [+O | -O] [+I | -I] [+X | -X] [+P | -P] [+U | -U]\r\n",
        "\r\n       [drive:][path][filename] [/S [/D]] [/L]\r\n",
        "\r\n  +   ", "\r\n  -   ", "\r\n  R   ", "\r\n  A   ", "\r\n  S   ", "\r\n  H   ", "\r\n  O   ",
        "\r\n  I   ", "\r\n  X   ", "\r\n  V   ", "\r\n  P   ", "\r\n  U   ", "\r\n  B   ",
        "\r\n  [drive:][path][filename]\r\n", "\r\n  /S  ", "\r\n  /D  ", "\r\n  /L  ",
    };
    DWORD Result;
    ULONG Index;

    Result = RunTool(L"attrib", L"/?", NULL);
    ok(Result == 0, "attrib /? returned %lu\n", Result);
    ok(!Errors[0], "attrib /? reported '%s'\n", Visible(1, Errors));
    if (!IsEnglish())
        return;
    for (Index = 0; Index < ARRAYSIZE(Lines); ++Index)
        ok(strstr(Output, Lines[Index]) != NULL, "attrib /? lacks '%s'\n", Visible(0, Lines[Index]));
    ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"), "attrib /? does not end its last line\n");
}

START_TEST(attrib)
{
    if (!CreateTestFolder(Folder))
        return;
    WideCharToMultiByte(CP_ACP, 0, Folder, -1, Folder8, sizeof(Folder8), NULL, NULL);
    EnterTestFolder(Folder);
    CreateTestFile(Folder, L"a.txt", "a\r\n");
    CreateTestFile(Folder, L"b.log", "b\r\n");
    CreateTestFile(Folder, L"sub", NULL);
    CreateTestFile(Folder, L"sub\\c.txt", "c\r\n");
    CreateTestFile(Folder, L"sub\\deep", NULL);
    CreateTestFile(Folder, L"sub\\deep\\d.log", "d\r\n");
    CreateTestFile(Folder, L"sub\\x.log", "x\r\n");
    CreateTestFile(Folder, L"zz", NULL);
    CreateTestFile(Folder, L"zz\\e.log", "e\r\n");
    SetAttributes(L"a.txt", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"b.log", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"sub\\c.txt", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"sub", FILE_ATTRIBUTE_DIRECTORY);

    TestListing();
    TestLink();
    TestLinkedFolders();
    TestLongPaths();
    TestNames();
    TestHelp();

    SetAttributes(L"a.txt", FILE_ATTRIBUTE_NORMAL);
    SetAttributes(L"sub", FILE_ATTRIBUTE_NORMAL);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
