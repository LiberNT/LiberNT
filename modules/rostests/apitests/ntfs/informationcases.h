/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What files, directories and volumes answer to information requests and to directory lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/*
 * The API test asks the mounted volume, the host test asks the driver in its own process. Each of them defines before:
 * OPENED                               an open file
 * EXPECT(Condition, Format, ...)       the check
 * InformationOpen, InformationOpenId, InformationClose
 * InformationWrite, InformationMakeJunction, InformationLink
 * InformationWait                      lets the clock go on
 * InformationQuery, InformationSet, InformationList    the requests
 * InformationJournal                   a value that a record in the change journal changes
 */
enum
{
    INFORMATION_FILE,           /* 100 bytes */
    INFORMATION_STREAM,         /* 10000 bytes in a named stream of an empty file */
    INFORMATION_DIRECTORY,
    INFORMATION_JUNCTION,
    INFORMATION_ROOT,           /* this one and the next two without DELETE */
    INFORMATION_VOLUME,
    INFORMATION_ID,             /* the first file, opened by its identifier */
    INFORMATION_DELETED,        /* 100 bytes, waits for its deletion */
    INFORMATION_HANDLES
};

#ifndef FILE_DISPOSITION_DELETE
#define FILE_DISPOSITION_DELETE 0x01
#define FILE_DISPOSITION_POSIX_SEMANTICS 0x02
#define FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE 0x10
#endif

#define INFORMATION_ROOT_ACCESS (FILE_ALL_ACCESS & ~DELETE)
#define INFORMATION_PATH(Name) L"\\FileInformation\\" Name

typedef struct
{
    ULONG Class;
    ULONG Least;
    ULONG Length;
    PCSTR Answers;              /* one for each handle: the low half of an error, or status:length; - is not asked */
} INFORMATION_CASE;

static const INFORMATION_CASE InformationQueries[] =
{
    { FileBasicInformation, 40, 40, "0:40 0:40 0:40 0:40 0:40 d 0:40 0:40" },
    { FileStandardInformation, 24, 24, "0:24 0:24 0:24 0:24 0:24 d 0:24 0:24" },
    { FileInternalInformation, 8, 8, "0:8 0:8 0:8 0:8 0:8 d 0:8 0:8" },
    { FileEaInformation, 4, 4, "0:4 0:4 0:4 0:4 0:4 d 0:4 0:4" },
    { FileNameInformation, 8, 8, "80000005:8 80000005:8 80000005:8 80000005:8 0:6 d 80000005:8 80000005:8" },
    { FileNameInformation, 8, 13, "80000005:12 80000005:12 80000005:12 80000005:12 0:6 d 80000005:12 80000005:12" },
    { FileNameInformation, 8, 300, "0:46 0:54 0:56 0:54 0:6 d 0:46 0:52" },
    { FilePositionInformation, 8, 8, "0:8 0:8 0:8 0:8 0:8 0:8 0:8 0:8" },
    { FileAllInformation, 104, 105, "80000005:104 80000005:104 80000005:104 80000005:104 0:102 d 80000005:104 80000005:104" },
    { FileAllInformation, 104, 300, "0:142 0:150 0:152 0:150 0:102 d 0:142 0:148" },
    { FileAlternateNameInformation, 8, 300, "34 34 34 34 0:6 d d 34" },
    { FileStreamInformation, 32, 37, "80000005:0 80000005:0 0:0 0:0 0:0 d 80000005:0 80000005:0" },
    { FileStreamInformation, 32, 79, "0:38 80000005:38 0:0 0:0 0:0 d 0:38 0:38" },
    { FileStreamInformation, 32, 80, "0:38 0:80 0:0 0:0 0:0 d 0:38 0:38" },
    { FilePipeInformation, 8, 8, "d d d d d d d d" },
    { FileCompressionInformation, 16, 16, "0:16 0:16 0:16 0:16 0:16 d 0:16 0:16" },
    { FileObjectIdInformation, 72, 72, "d d d d d d d d" },
    { FileQuotaInformation, 56, 56, "d d d d d d d d" },
    { FileReparsePointInformation, 16, 16, "d d d d d d d d" },
    { FileNetworkOpenInformation, 56, 56, "0:56 0:56 0:56 0:56 0:56 d 0:56 0:56" },
    { FileAttributeTagInformation, 8, 8, "0:8 0:8 0:8 0:8 0:8 d 0:8 0:8" },
    { FileHardLinkInformation, 32, 32, "80000005:8 80000005:8 80000005:8 80000005:8 0:32 d 80000005:8 80000005:8" },
    { FileHardLinkInformation, 32, 40, "0:40 0:40 80000005:8 80000005:8 0:32 d 0:40 80000005:8" },
    { FileHardLinkInformation, 32, 48, "0:40 0:40 0:48 0:48 0:32 d 0:40 0:48" },
    { FileNormalizedNameInformation, 8, 11, "80000005:10 80000005:10 80000005:10 80000005:10 0:6 d 80000005:10 80000005:10" },
    { FileNormalizedNameInformation, 8, 300, "0:46 0:54 0:56 0:54 0:6 d 0:46 0:52" },
    { FileIdInformation, 24, 24, "0:24 0:24 0:24 0:24 0:24 d 0:24 0:24" },
    { FileStatInformation, 72, 72, "0:72 0:72 0:72 0:72 0:72 d 0:72 0:72" },
    { FileStatLxInformation, 96, 96, "0:96 0:96 0:96 0:96 0:96 d 0:96 0:96" },
    { FileCaseSensitiveInformation, 4, 4, "0:4 0:4 0:4 0:4 0:4 d 0:4 0:4" },
};

/* The data are zeroes; the last file waits for its deletion and has to go on with that */
static const INFORMATION_CASE InformationChanges[] =
{
    { FileBasicInformation, 40, 40, "0:0 0:0 0:0 0:0 0:0 d 0:0 0:0" },
    { FileRenameInformation, 24, 24, "d d d d 22 22 22 d" },
    { FileLinkInformation, 24, 24, "d d d d d d d d" },
    { FileDispositionInformation, 1, 1, "0:0 0:0 0:0 0:0 22 22 22 -" },
    { FilePositionInformation, 8, 8, "0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { FileValidDataLengthInformation, 8, 8, "61 61 d d d d 61 61" },
    { FileAllocationInformation, 8, 8, "0:0 0:0 d d d d 0:0 0:0" },
    { FileEndOfFileInformation, 8, 8, "0:0 0:0 d d d d 0:0 0:0" },
    { FileObjectIdInformation, 72, 72, "d d d d d d d d" },
    { FileQuotaInformation, 56, 56, "d d d d d d d d" },
    { FileDispositionInformationEx, 4, 4, "0:0 0:0 0:0 0:0 22 22 22 -" },
    { FileRenameInformationEx, 24, 24, "d d d d 22 22 22 d" },
    { FileCaseSensitiveInformation, 4, 4, "d d 0:0 0:0 0:0 d d d" },
};

static OPENED InformationHandles[INFORMATION_HANDLES];
static DECLSPEC_ALIGN(16) UCHAR InformationBuffer[4096];
static ULONG_PTR InformationLength;
static CHAR InformationText[1024];

static
VOID
InformationDescribe(_In_ NTSTATUS Status, _In_ ULONG_PTR Length)
{
    if ((ULONG)Status >= 0xC0000000)
        sprintf(InformationText, "%x", (unsigned int)Status & 0xFFFF);
    else
        sprintf(InformationText, "%x:%u", (unsigned int)Status, (unsigned int)Length);
}

/* Names of the tests have no character above 7F */
static
VOID
InformationAddName(_In_reads_bytes_(Bytes) const VOID *Name, _In_ ULONG Bytes)
{
    const WCHAR *Source = (const WCHAR *)Name;
    PSTR Text = InformationText + strlen(InformationText);

    for (; Bytes >= sizeof(WCHAR) && Text < InformationText + sizeof(InformationText) - 1; Bytes -= sizeof(WCHAR))
        *Text++ = (CHAR)*Source++;
    *Text = 0;
}

static
VOID
InformationExpect(_In_ PCSTR What, _In_ PCSTR Expected)
{
    EXPECT(!strcmp(InformationText, Expected), "%s: %s, expected %s", What, InformationText, Expected);
}

static
NTSTATUS
InformationAsk(_In_ OPENED File, _In_ ULONG Class, _In_ ULONG Length)
{
    memset(InformationBuffer, 0xCC, sizeof(InformationBuffer));
    return InformationQuery(File, Class, InformationBuffer, Length, &InformationLength);
}

/* The value at an offset of one class */
static
ULONG
InformationValue(_In_ OPENED File, _In_ ULONG Class, _In_ ULONG Length, _In_ ULONG Offset)
{
    NTSTATUS Status = InformationAsk(File, Class, Length);

    EXPECT(Status == STATUS_SUCCESS, "class %u: %x", (unsigned int)Class, (unsigned int)Status);
    return *(PULONG)(InformationBuffer + Offset);
}

static
NTSTATUS
InformationSetAttributes(_In_ OPENED File, _In_ ULONG Attributes)
{
    FILE_BASIC_INFORMATION Basic;

    memset(&Basic, 0, sizeof(Basic));
    Basic.FileAttributes = Attributes;
    return InformationSet(File, FileBasicInformation, &Basic, sizeof(Basic));
}

static
NTSTATUS
InformationSetFlags(_In_ OPENED File, _In_ ULONG Flags)
{
    return InformationSet(File, FileDispositionInformationEx, &Flags, sizeof(Flags));
}

static
VOID
InformationErase(_In_ PCWSTR Path)
{
    OPENED File = InformationOpen(Path, DELETE | FILE_WRITE_ATTRIBUTES, FILE_OPEN, FILE_OPEN_REPARSE_POINT);

    if (!File)
        return;
    EXPECT(InformationSetFlags(File, FILE_DISPOSITION_DELETE | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE) == STATUS_SUCCESS,
           "a file of the test stays");
    InformationClose(File);
}

static
VOID
InformationMake(_In_ PCWSTR Path, _In_ ULONG Bytes)
{
    OPENED File = InformationOpen(Path, FILE_GENERIC_WRITE, FILE_OVERWRITE_IF, 0);

    EXPECT(File != 0, "a file of the test was not made");
    if (Bytes)
        InformationWrite(File, 0, Bytes);
    InformationClose(File);
}

static
VOID
InformationOpenAll(VOID)
{
    PULONGLONG Id = (PULONGLONG)InformationBuffer;
    ULONG Index;

    InformationClose(InformationOpen(L"\\FileInformation", FILE_GENERIC_READ, FILE_OPEN_IF, FILE_DIRECTORY_FILE));
    InformationMake(INFORMATION_PATH(L"file"), 100);
    InformationMake(INFORMATION_PATH(L"stream:s"), 10000);
    InformationMake(INFORMATION_PATH(L"deleted"), 100);
    InformationHandles[INFORMATION_FILE] = InformationOpen(INFORMATION_PATH(L"file"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    InformationHandles[INFORMATION_STREAM] = InformationOpen(INFORMATION_PATH(L"stream:s"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    InformationHandles[INFORMATION_DIRECTORY] = InformationOpen(INFORMATION_PATH(L"directory"), FILE_ALL_ACCESS, FILE_OPEN_IF,
                                                                FILE_DIRECTORY_FILE);
    InformationMakeJunction(INFORMATION_PATH(L"junction"));
    InformationHandles[INFORMATION_JUNCTION] = InformationOpen(INFORMATION_PATH(L"junction"), FILE_ALL_ACCESS, FILE_OPEN,
                                                               FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
    InformationHandles[INFORMATION_ROOT] = InformationOpen(L"\\", INFORMATION_ROOT_ACCESS, FILE_OPEN, FILE_DIRECTORY_FILE);
    InformationHandles[INFORMATION_VOLUME] = InformationOpen(L"", FILE_GENERIC_READ | FILE_GENERIC_WRITE, FILE_OPEN, 0);
    InformationAsk(InformationHandles[INFORMATION_FILE], FileInternalInformation, 8);
    InformationHandles[INFORMATION_ID] = InformationOpenId(*Id, INFORMATION_ROOT_ACCESS);
    InformationHandles[INFORMATION_DELETED] = InformationOpen(INFORMATION_PATH(L"deleted"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    for (Index = 0; Index < INFORMATION_HANDLES; Index++)
        EXPECT(InformationHandles[Index] != 0, "handle %u was not opened", (unsigned int)Index);
    EXPECT(InformationSetFlags(InformationHandles[INFORMATION_DELETED], FILE_DISPOSITION_DELETE) == STATUS_SUCCESS, "no deletion");
}

static
VOID
InformationCloseAll(VOID)
{
    ULONG Index;

    for (Index = 0; Index < INFORMATION_HANDLES; Index++)
        InformationClose(InformationHandles[Index]);
    InformationErase(INFORMATION_PATH(L"file"));
    InformationErase(INFORMATION_PATH(L"stream"));
    InformationErase(INFORMATION_PATH(L"directory"));
    InformationErase(INFORMATION_PATH(L"junction"));
    InformationErase(L"\\FileInformation");
}

static
VOID
InformationCheckAnswers(_In_ PCSTR When, _In_ const INFORMATION_CASE *Case, _In_ BOOLEAN Setting)
{
    static UCHAR Zeroes[512];
    PCSTR Answers = Case->Answers;
    ULONG Handle;

    for (Handle = 0; Handle < INFORMATION_HANDLES; Handle++)
    {
        OPENED File = InformationHandles[Handle];
        CHAR Expected[32];
        ULONG Length = 0;
        NTSTATUS Status;

        while (*Answers && *Answers != ' ')
            Expected[Length++] = *Answers++;
        Expected[Length] = 0;
        while (*Answers == ' ')
            Answers++;
        if (!strcmp(Expected, "-"))
            continue;

        if (Setting)
            Status = InformationSet(File, Case->Class, Zeroes, Case->Least - 1);
        else
            Status = InformationAsk(File, Case->Class, Case->Least - 1);
        EXPECT(Status == STATUS_INFO_LENGTH_MISMATCH, "%s%s class %u, handle %u, too short: %x", When, Setting ? "set" : "query",
               (unsigned int)Case->Class, (unsigned int)Handle, (unsigned int)Status);
        InformationLength = 0;
        if (Setting)
            Status = InformationSet(File, Case->Class, Zeroes, Case->Length);
        else
            Status = InformationAsk(File, Case->Class, Case->Length);
        InformationDescribe(Status, InformationLength);

        /* Not every volume makes short names */
        if (Case->Class == FileAlternateNameInformation && !Setting && !strcmp(Expected, "34") && Status == STATUS_SUCCESS)
        {
            EXPECT(*(PULONG)InformationBuffer == InformationLength - sizeof(ULONG) && *(PULONG)InformationBuffer <= 12 * sizeof(WCHAR),
                   "%sthe short name of handle %u has %u bytes", When, (unsigned int)Handle, (unsigned int)*(PULONG)InformationBuffer);
            continue;
        }
        EXPECT(!strcmp(InformationText, Expected), "%s%s class %u, handle %u, %u bytes: %s, expected %s", When,
               Setting ? "set" : "query", (unsigned int)Case->Class, (unsigned int)Handle, (unsigned int)Case->Length,
               InformationText, Expected);
    }
}

static
VOID
TestInformationAnswers(VOID)
{
    ULONG Index;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(InformationQueries); Index++)
        InformationCheckAnswers("", &InformationQueries[Index], FALSE);
    for (Index = 0; Index < RTL_NUMBER_OF(InformationChanges); Index++)
        InformationCheckAnswers("", &InformationChanges[Index], TRUE);
    InformationCloseAll();
}

/* The same fact is in several classes, and each of them has to tell the same */
static
VOID
TestInformationContents(VOID)
{
    static const struct
    {
        ULONG Handle, Attributes, Tag, Allocation, EndOfFile, Links, Flags;
        PCSTR Name;
    } Files[] =
    {
        { INFORMATION_FILE, 0x20, 0, 104, 100, 1, 0, "\\FileInformation\\file" },
        { INFORMATION_STREAM, 0x20, 0, 12288, 10000, 1, 0x10000, "\\FileInformation\\stream:s" },
        { INFORMATION_DIRECTORY, 0x10, 0, 0, 0, 1, 0x100, "\\FileInformation\\directory" },
        { INFORMATION_JUNCTION, 0x410, 0xA0000003, 0, 0, 1, 0x100, "\\FileInformation\\junction" },
        { INFORMATION_ID, 0x20, 0, 104, 100, 1, 0, "\\FileInformation\\file" },
        { INFORMATION_DELETED, 0x20, 0, 104, 100, 0, 1, "\\FileInformation\\deleted" },
    };
    ULONG Index;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Files); Index++)
    {
        OPENED File = InformationHandles[Files[Index].Handle];
        PULONG Values = (PULONG)InformationBuffer;
        CHAR What[32];

        sprintf(What, "handle %u", (unsigned int)Files[Index].Handle);
#define SAME(Class, Length, First, FirstValue, Second, SecondValue) \
        do { \
            ULONG FirstFound = InformationValue(File, Class, Length, First), SecondFound = *(PULONG)(InformationBuffer + (Second)); \
            EXPECT(FirstFound == (FirstValue) && SecondFound == (SecondValue), "%s, class %u: %x and %x", What, (unsigned int)Class, \
                   (unsigned int)FirstFound, (unsigned int)SecondFound); \
        } while (0)
        SAME(FileBasicInformation, 40, 32, Files[Index].Attributes, 36, 0);
        SAME(FileNetworkOpenInformation, 56, 48, Files[Index].Attributes, 52, 0);
        SAME(FileAttributeTagInformation, 8, 0, Files[Index].Attributes, 4, Files[Index].Tag);
        SAME(FileStatInformation, 72, 56, Files[Index].Attributes, 60, Files[Index].Tag);
        SAME(FileAllInformation, 300, 32, Files[Index].Attributes, 36, 0);
        SAME(FileStandardInformation, 24, 0, Files[Index].Allocation, 8, Files[Index].EndOfFile);
        SAME(FileStandardInformation, 24, 16, Files[Index].Links, 20, Files[Index].Flags);
        SAME(FileAllInformation, 300, 40, Files[Index].Allocation, 48, Files[Index].EndOfFile);
        SAME(FileAllInformation, 300, 56, Files[Index].Links, 60, Files[Index].Flags);
        SAME(FileNetworkOpenInformation, 56, 32, Files[Index].Allocation, 40, Files[Index].EndOfFile);
        SAME(FileStatInformation, 72, 40, Files[Index].Allocation, 48, Files[Index].EndOfFile);
        SAME(FileCompressionInformation, 16, 0, Files[Index].EndOfFile, 8, 0);
        EXPECT(Values[3] == 0, "%s, the compression ends with %x", What, (unsigned int)Values[3]);
#undef SAME

        InformationText[0] = 0;
        InformationAsk(File, FileNameInformation, 300);
        InformationAddName(Values + 1, Values[0]);
        InformationExpect(What, Files[Index].Name);
        InformationText[0] = 0;
        InformationAsk(File, FileNormalizedNameInformation, 300);
        InformationAddName(Values + 1, Values[0]);
        InformationExpect(What, Files[Index].Name);
        InformationText[0] = 0;
        InformationAsk(File, FileAllInformation, 300);
        InformationAddName(Values + 25, Values[24]);
        InformationExpect(What, Files[Index].Name);
        InformationAsk(File, FileNameInformation, 12);
        EXPECT(Values[0] == strlen(Files[Index].Name) * sizeof(WCHAR), "%s, the cut name has a length of %u", What,
               (unsigned int)Values[0]);
    }
    InformationCloseAll();
}

/* The names come from the disk and not from the open */
static
VOID
TestInformationNames(VOID)
{
    static const struct { PCWSTR Path; ULONG Options; PCSTR Name; } Names[] =
    {
        { L"\\FILEINFORMATION\\FILE", 0, "\\FileInformation\\file" },
        { L"\\fileinformation\\File::$DATA", 0, "\\FileInformation\\file" },
        { L"\\FileInformation\\STREAM:S:$data", 0, "\\FileInformation\\stream:s" },
        { L"\\FileInformation\\DIRECTORY:$I30:$INDEX_ALLOCATION", 0, "\\FileInformation\\directory" },
    };
    PFILE_NAME_INFORMATION Name = (PFILE_NAME_INFORMATION)InformationBuffer;
    PFILE_STREAM_INFORMATION Stream = (PFILE_STREAM_INFORMATION)InformationBuffer;
    ULONG Index;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Names); Index++)
    {
        OPENED File = InformationOpen(Names[Index].Path, FILE_READ_ATTRIBUTES, FILE_OPEN, Names[Index].Options);

        EXPECT(File != 0, "%s was not opened", Names[Index].Name);
        if (!File)
            continue;
        InformationText[0] = 0;
        InformationAsk(File, FileNameInformation, 300);
        InformationAddName(Name->FileName, Name->FileNameLength);
        InformationExpect("the name", Names[Index].Name);
        InformationClose(File);
    }

    InformationText[0] = 0;
    InformationAsk(InformationHandles[INFORMATION_STREAM], FileStreamInformation, 80);
    EXPECT(Stream->NextEntryOffset == 40 && Stream->StreamSize.QuadPart == 0 && Stream->StreamAllocationSize.QuadPart == 0,
           "the first stream is not the empty data");
    InformationAddName(Stream->StreamName, Stream->StreamNameLength);
    Stream = (PFILE_STREAM_INFORMATION)(InformationBuffer + 40);
    EXPECT(Stream->NextEntryOffset == 0 && Stream->StreamSize.QuadPart == 10000 && Stream->StreamAllocationSize.QuadPart == 12288,
           "the second stream has not the right sizes");
    InformationAddName(Stream->StreamName, Stream->StreamNameLength);
    InformationExpect("the streams", "::$DATA:s:$DATA");
    InformationAsk(InformationHandles[INFORMATION_STREAM], FileStreamInformation, 79);
    EXPECT(((PFILE_STREAM_INFORMATION)InformationBuffer)->NextEntryOffset == 0, "the last stream that fits points to another one");
    InformationCloseAll();
}

static
VOID
TestInformationLinks(VOID)
{
    static const struct { ULONG Length; PCSTR Answer; ULONG Entries, Next; } Lengths[] =
    {
        { 39, "80000005:8", 0, 0xCCCCCCCC }, { 40, "80000005:40", 1, 0 }, { 71, "80000005:40", 1, 0 }, { 72, "0:72", 2, 32 },
    };
    PFILE_LINKS_INFORMATION Links = (PFILE_LINKS_INFORMATION)InformationBuffer;
    OPENED One, Second, Again;
    ULONG Index;

    InformationOpenAll();
    InformationMake(INFORMATION_PATH(L"one"), 0);
    One = InformationOpen(INFORMATION_PATH(L"one"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    EXPECT(InformationLink(One, INFORMATION_PATH(L"directory\\two")) == STATUS_SUCCESS, "no second name");
    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        NTSTATUS Status = InformationAsk(One, FileHardLinkInformation, Lengths[Index].Length);

        InformationDescribe(Status, InformationLength);
        InformationExpect("the links", Lengths[Index].Answer);
        EXPECT(Links->BytesNeeded == 72 && Links->EntriesReturned == Lengths[Index].Entries, "%u links in %u bytes need %u",
               (unsigned int)Links->EntriesReturned, (unsigned int)Lengths[Index].Length, (unsigned int)Links->BytesNeeded);
        EXPECT(Links->Entry.NextEntryOffset == Lengths[Index].Next, "the next link is at %x", (unsigned int)Links->Entry.NextEntryOffset);
    }

    /* The count is the one of the names that stay, and the handles of one name share its deletion */
    Second = InformationOpen(INFORMATION_PATH(L"directory\\two"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    Again = InformationOpen(INFORMATION_PATH(L"directory\\two"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    EXPECT(InformationSetFlags(Second, FILE_DISPOSITION_DELETE) == STATUS_SUCCESS, "the second name stays");
#define COUNT(File, Links, Flags) \
    EXPECT(InformationValue(File, FileStandardInformation, 24, 16) == (Links) && *(PULONG)(InformationBuffer + 20) == (Flags), \
           "%u names and the flags %x", (unsigned int)*(PULONG)(InformationBuffer + 16), (unsigned int)*(PULONG)(InformationBuffer + 20))
    COUNT(One, 1, 0);
    COUNT(Second, 1, 1);
    COUNT(Again, 1, 1);
    InformationClose(Again);
    InformationClose(Second);
    COUNT(One, 1, 0);
    EXPECT(InformationSetFlags(One, FILE_DISPOSITION_DELETE) == STATUS_SUCCESS, "the first name stays");
    COUNT(One, 0, 1);
    InformationClose(One);
#undef COUNT

    /* A handle whose name is gone tells nothing about its deletion any more */
    InformationMake(INFORMATION_PATH(L"one"), 0);
    One = InformationOpen(INFORMATION_PATH(L"one"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    Second = InformationOpen(INFORMATION_PATH(L"one"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    EXPECT(InformationSetFlags(One, FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS) == STATUS_SUCCESS, "the name stays");
    InformationClose(One);
    InformationDescribe(InformationSetFlags(Second, 0), 0);
    InformationExpect("undoing the deletion of a deleted file", "123");
    InformationDescribe(InformationSetFlags(Second, FILE_DISPOSITION_DELETE), 0);
    InformationExpect("deleting a deleted file", "123");
    EXPECT(InformationAsk(Second, FileNormalizedNameInformation, 300) == STATUS_SUCCESS, "a deleted file has no name");
    InformationClose(Second);
    InformationCloseAll();
}

static
VOID
TestInformationTimes(VOID)
{
#define FIRST_TIME 0x01D0000000000000LL
    static const struct { PCSTR What; LONGLONG Times[4]; ULONG Attributes; PCSTR Answer; } Steps[] =
    {
        { "nothing", { 0, 0, 0, 0 }, 0, "0:0 same same same same 80" },
        { "creation", { FIRST_TIME, 0, 0, 0 }, 0, "0:0 set same same now 80" },
        { "creation again", { FIRST_TIME, 0, 0, 0 }, 0, "0:0 same same same now 80" },
        { "last access", { 0, FIRST_TIME, 0, 0 }, 0, "0:0 same set same now 80" },
        { "last write", { 0, 0, 1, 0 }, 0, "0:0 same same set now 80" },
        { "largest time", { MAXLONGLONG, 0, 0, 0 }, 0, "0:0 set same same now 80" },
        { "other negative time", { -3, 0, 0, 0 }, 0, "d same same same same 80" },
        { "smallest time", { 0, 0, 0, MINLONGLONG }, 0, "d same same same same 80" },
        { "hidden", { 0, 0, 0, 0 }, 2, "0:0 same same same now 2" },
        { "hidden again", { 0, 0, 0, 0 }, 2, "0:0 same same same same 2" },
        { "temporary bit of a directory", { 0, 0, 0, 0 }, 0x10, "d same same same same 2" },
        { "unknown bit", { 0, 0, 0, 0 }, 0x40, "0:0 same same same now 80" },
        { "sparse and compressed", { 0, 0, 0, 0 }, 0xA00, "0:0 same same same same 80" },
        { "no automatic times", { -1, -1, -1, -1 }, 0, "0:0 same same same same 80" },
        { "creation without them", { FIRST_TIME + 1, 0, 0, 0 }, 0, "0:0 set same same same 80" },
        { "automatic times", { -2, -2, -2, -2 }, 0, "0:0 same same same same 80" },
        { "creation with them", { FIRST_TIME + 2, 0, 0, 0 }, 0, "0:0 set same same now 80" },
        { "creation while they end", { FIRST_TIME + 3, 0, 0, -1 }, 0, "0:0 set same same same 80" },
        { "creation while they begin", { FIRST_TIME + 4, 0, 0, -2 }, 0, "0:0 set same same same 80" },
        { "change", { 0, 0, 0, FIRST_TIME }, 0, "0:0 same same same set 80" },
        { "creation after a change time", { FIRST_TIME + 5, 0, 0, 0 }, 0, "0:0 set same same same 80" },
    };
    LONGLONG Before[5], After[5];
    OPENED File;
    ULONG Index, Field;

    InformationOpenAll();
    InformationMake(INFORMATION_PATH(L"times"), 0);
    File = InformationOpen(INFORMATION_PATH(L"times"), FILE_ALL_ACCESS, FILE_OPEN, 0);
    EXPECT(InformationSetAttributes(File, FILE_ATTRIBUTE_NORMAL) == STATUS_SUCCESS, "no normal file");
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); Index++)
    {
        FILE_BASIC_INFORMATION Basic;

        InformationAsk(File, FileBasicInformation, sizeof(Basic));
        memcpy(Before, InformationBuffer, sizeof(Before));
        memset(&Basic, 0, sizeof(Basic));
        memcpy(&Basic, Steps[Index].Times, sizeof(Steps[Index].Times));
        Basic.FileAttributes = Steps[Index].Attributes;
        InformationWait();
        InformationDescribe(InformationSet(File, FileBasicInformation, &Basic, sizeof(Basic)), 0);
        InformationAsk(File, FileBasicInformation, sizeof(Basic));
        memcpy(After, InformationBuffer, sizeof(After));
        for (Field = 0; Field < 4; Field++)
        {
            strcat(InformationText, After[Field] == Before[Field] ? " same" :
                                    After[Field] == Steps[Index].Times[Field] ? " set" : After[Field] > Before[Field] ? " now" : " bad");
        }
        sprintf(InformationText + strlen(InformationText), " %x", (unsigned int)After[4]);
        InformationExpect(Steps[Index].What, Steps[Index].Answer);
    }
    InformationClose(File);
    InformationErase(INFORMATION_PATH(L"times"));
    InformationCloseAll();
}

static
VOID
TestInformationAttributes(VOID)
{
    static const struct { ULONG Asked; PCSTR File, Directory; } Attributes[] =
    {
        { 0x01, "0:0 1", "0:0 11" }, { 0x02, "0:0 2", "0:0 12" }, { 0x04, "0:0 4", "0:0 14" }, { 0x08, "0:0 80", "0:0 10" },
        { 0x10, "d 80", "0:0 10" }, { 0x20, "0:0 20", "0:0 30" }, { 0x40, "0:0 80", "0:0 10" }, { 0x80, "0:0 80", "0:0 10" },
        { 0x81, "0:0 1", "0:0 11" }, { 0x100, "0:0 100", "d 10" }, { 0x200, "0:0 80", "0:0 10" }, { 0x400, "0:0 80", "0:0 10" },
        { 0x800, "0:0 80", "0:0 10" }, { 0x1000, "0:0 1000", "0:0 1010" }, { 0x2000, "0:0 2000", "0:0 2010" },
        { 0x4000, "0:0 80", "0:0 10" }, { 0x20000, "0:0 20000", "0:0 20010" }, { 0x80000000, "0:0 80", "0:0 10" },
        { 0xFFFFFFFF, "d 80", "d 10" },
    };
    ULONG Index, Directory;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Attributes); Index++)
    {
        for (Directory = 0; Directory < 2; Directory++)
        {
            OPENED File = InformationHandles[Directory ? INFORMATION_DIRECTORY : INFORMATION_STREAM];
            CHAR What[32];

            EXPECT(InformationSetAttributes(File, FILE_ATTRIBUTE_NORMAL) == STATUS_SUCCESS, "no normal file");
            InformationDescribe(InformationSetAttributes(File, Attributes[Index].Asked), 0);
            sprintf(InformationText + strlen(InformationText), " %x", (unsigned int)InformationValue(File, FileBasicInformation, 40, 32));
            sprintf(What, "attributes %x", (unsigned int)Attributes[Index].Asked);
            InformationExpect(What, Directory ? Attributes[Index].Directory : Attributes[Index].File);
            InformationSetAttributes(File, FILE_ATTRIBUTE_NORMAL);
        }
    }
    InformationCloseAll();
}

/* A change that gives the file what it has is none for the journal */
static
VOID
TestInformationJournal(VOID)
{
    static const struct { PCSTR What; LONGLONG Creation, Change; ULONG Attributes; BOOLEAN Recorded; } Steps[] =
    {
        { "nothing", 0, 0, 0, FALSE },
        { "creation", FIRST_TIME, 0, 0, TRUE },
        { "creation again", FIRST_TIME, 0, 0, FALSE },
        { "change", 0, FIRST_TIME, 0, TRUE },
        { "change again", 0, FIRST_TIME, 0, FALSE },
        { "no automatic times", -1, -1, 0, FALSE },
        { "hidden", 0, 0, 2, TRUE },
        { "hidden again", 0, 0, 2, FALSE },
        { "hidden and an unknown bit", 0, 0, 0x42, FALSE },
        { "normal", 0, 0, 0x80, TRUE },
    };
    OPENED File;
    ULONG Index;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); Index++)
    {
        FILE_BASIC_INFORMATION Basic;
        LONGLONG Before;
        BOOLEAN Recorded;

        /* The journal gets each reason once for as long as the file stays open */
        File = InformationOpen(INFORMATION_PATH(L"journal"), FILE_ALL_ACCESS, FILE_OPEN_IF, 0);
        memset(&Basic, 0, sizeof(Basic));
        Basic.CreationTime.QuadPart = Steps[Index].Creation;
        Basic.ChangeTime.QuadPart = Steps[Index].Change;
        Basic.FileAttributes = Steps[Index].Attributes;
        Before = InformationJournal(File);
        EXPECT(InformationSet(File, FileBasicInformation, &Basic, sizeof(Basic)) == STATUS_SUCCESS, "%s failed", Steps[Index].What);
        Recorded = InformationJournal(File) != Before;
        EXPECT(Recorded == Steps[Index].Recorded, "%s is %s the journal", Steps[Index].What, Recorded ? "in" : "not in");
        InformationClose(File);
    }
    InformationErase(INFORMATION_PATH(L"journal"));
    InformationCloseAll();
}
#undef FIRST_TIME

static
VOID
TestInformationSizes(VOID)
{
    static const struct { ULONG Class; LONGLONG Value; PCSTR File, Directory; } Sizes[] =
    {
        { FileAllocationInformation, -1, "d", "d" },
        { FileAllocationInformation, 0xFFFFFFF0001LL, "d", "d" },
        { FileAllocationInformation, 0xFFFFFFF0000LL, "7f", "d" },
        { FileAllocationInformation, 50000, "0:0", "d" },
        { FileEndOfFileInformation, -1, "d", "d" },
        { FileEndOfFileInformation, MAXLONGLONG, "d", "d" },
        { FileEndOfFileInformation, 0xFFFFFFF0001LL, "d", "d" },
        { FileEndOfFileInformation, 0xFFFFFFF0000LL, "7f", "d" },
        { FileEndOfFileInformation, 50000, "0:0", "d" },
        { FilePositionInformation, -1, "d", "d" },
        { FilePositionInformation, MAXLONGLONG, "0:0", "0:0" },
        { FilePositionInformation, 0, "0:0", "0:0" },
    };
    static const struct { LONGLONG Position; PCSTR Answer; } Positions[] = { { 512, "0:0" }, { 768, "d" }, { 1024, "0:0" } };
    static const struct { ULONG Handle, Value; PCSTR Answer; ULONG Flags; } Cases[] =
    {
        { INFORMATION_FILE, 1, "d", 0 }, { INFORMATION_STREAM, 0, "d", 0 }, { INFORMATION_DIRECTORY, 2, "0:0", 0 },
        { INFORMATION_DIRECTORY, 3, "0:0", 1 }, { INFORMATION_DIRECTORY, 0, "0:0", 0 }, { INFORMATION_ROOT, 0, "0:0", 0 },
    };
    ULONG Index;
    OPENED File;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        LONGLONG Value = Sizes[Index].Value;
        CHAR What[64];

        sprintf(What, "class %u, %x%08x", (unsigned int)Sizes[Index].Class, (unsigned int)(Value >> 32), (unsigned int)Value);
        InformationDescribe(InformationSet(InformationHandles[INFORMATION_FILE], Sizes[Index].Class, &Value, sizeof(Value)), 0);
        InformationExpect(What, Sizes[Index].File);
        InformationDescribe(InformationSet(InformationHandles[INFORMATION_DIRECTORY], Sizes[Index].Class, &Value, sizeof(Value)), 0);
        InformationExpect(What, Sizes[Index].Directory);
    }
    EXPECT(InformationValue(InformationHandles[INFORMATION_FILE], FileStandardInformation, 24, 8) == 50000, "the end of file is %u",
           (unsigned int)*(PULONG)(InformationBuffer + 8));

    File = InformationOpen(INFORMATION_PATH(L"file"), FILE_GENERIC_READ, FILE_OPEN, FILE_NO_INTERMEDIATE_BUFFERING);
    for (Index = 0; Index < RTL_NUMBER_OF(Positions); Index++)
    {
        InformationDescribe(InformationSet(File, FilePositionInformation, (PVOID)&Positions[Index].Position, sizeof(LONGLONG)), 0);
        InformationExpect("the position of an unbuffered handle", Positions[Index].Answer);
    }
    InformationClose(File);

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ULONG Value = Cases[Index].Value;

        File = InformationHandles[Cases[Index].Handle];
        InformationDescribe(InformationSet(File, FileCaseSensitiveInformation, &Value, sizeof(Value)), 0);
        InformationExpect("case", Cases[Index].Answer);
        EXPECT(InformationValue(File, FileCaseSensitiveInformation, 4, 0) == Cases[Index].Flags, "handle %u has the case flags %x",
               (unsigned int)Cases[Index].Handle, (unsigned int)*(PULONG)InformationBuffer);
    }
    InformationCloseAll();
}

static
VOID
TestInformationDisposition(VOID)
{
    enum { PLAIN, READ_ONLY, ON_CLOSE, FULL, BARE };
    static const struct { PCSTR What; ULONG Kind, Flags; PCSTR Answer; BOOLEAN Stays; } Cases[] =
    {
        /* what the handle says then about its deletion and its names, and whether the file is there after the undo and the close */
        { "delete", PLAIN, 0x01, "0:0 1 0", TRUE },
        { "delete at once", PLAIN, 0x03, "0:0 1 0", TRUE },
        { "delete, check the image", PLAIN, 0x05, "0:0 1 0", TRUE },
        { "no delete on close", PLAIN, 0x08, "0:0 0 1", TRUE },
        { "delete on close", PLAIN, 0x09, "bb 0 1", TRUE },
        { "all known flags", PLAIN, 0x15, "0:0 1 0", TRUE },
        { "unknown flag", PLAIN, 0x20, "bb 0 1", TRUE },
        { "unknown flag and delete", PLAIN, 0x80000001, "bb 0 1", TRUE },
        { "read-only", READ_ONLY, 0x01, "121 0 1", TRUE },
        { "read-only, at once", READ_ONLY, 0x03, "121 0 1", TRUE },
        { "read-only, ignored", READ_ONLY, 0x11, "0:0 1 0", TRUE },
        { "read-only, on close", READ_ONLY, 0x09, "bb 0 1", TRUE },
        { "opened for it", ON_CLOSE, 0x01, "0:0 1 0", FALSE },
        { "opened for it, no longer", ON_CLOSE, 0x08, "0:0 0 1", TRUE },
        { "opened for it, still", ON_CLOSE, 0x09, "0:0 0 1", FALSE },
        { "full directory", FULL, 0x01, "101 0 1", TRUE },
        { "full directory, at once", FULL, 0x13, "101 0 1", TRUE },
        { "full directory, no", FULL, 0x08, "0:0 0 1", TRUE },
        { "empty directory", BARE, 0x01, "0:0 1 0", TRUE },
    };
    static const UCHAR Yes = TRUE, No = FALSE;
    OPENED File, Inner, Root;
    ULONG Index;

    InformationOpenAll();
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ULONG Kind = Cases[Index].Kind;
        BOOLEAN Directory = Kind == FULL || Kind == BARE;

        File = InformationOpen(INFORMATION_PATH(L"target"), FILE_ALL_ACCESS, FILE_OPEN_IF,
                               Directory ? FILE_DIRECTORY_FILE : Kind == ON_CLOSE ? FILE_DELETE_ON_CLOSE : 0);
        if (Kind == READ_ONLY)
            InformationSetAttributes(File, FILE_ATTRIBUTE_READONLY);
        if (Kind == FULL)
            InformationMake(INFORMATION_PATH(L"target\\inner"), 0);
        InformationDescribe(InformationSetFlags(File, Cases[Index].Flags), 0);
        InformationAsk(File, FileStandardInformation, 24);
        sprintf(InformationText + strlen(InformationText), " %u %u", InformationBuffer[20], (unsigned int)*(PULONG)(InformationBuffer + 16));
        InformationExpect(Cases[Index].What, Cases[Index].Answer);
        EXPECT(InformationSetFlags(File, 0) == STATUS_SUCCESS, "%s was not undone", Cases[Index].What);
        InformationClose(File);
        File = InformationOpen(INFORMATION_PATH(L"target"), FILE_READ_ATTRIBUTES, FILE_OPEN, 0);
        EXPECT((File != 0) == Cases[Index].Stays, "%s: the file is %s", Cases[Index].What, File ? "there" : "gone");
        if (File)
            InformationClose(File);
        if (Kind == FULL)
            InformationErase(INFORMATION_PATH(L"target\\inner"));
        InformationErase(INFORMATION_PATH(L"target"));
    }

    /* A stream goes alone, a full directory holds back only itself, and the root stays */
    Inner = InformationOpen(INFORMATION_PATH(L"directory\\inner"), FILE_ALL_ACCESS, FILE_CREATE, FILE_DELETE_ON_CLOSE);
    File = InformationOpen(INFORMATION_PATH(L"directory:s"), FILE_ALL_ACCESS, FILE_CREATE, 0);
#define DISPOSE(File, Delete, What, Answer) \
    do { \
        InformationDescribe(InformationSet(File, FileDispositionInformation, (PVOID)&Delete, 1), 0); \
        InformationExpect(What, Answer); \
    } while (0)
    DISPOSE(File, Yes, "the stream of a full directory", "0:0");
    EXPECT(InformationValue(File, FileStandardInformation, 24, 16) == 1 && InformationBuffer[20] == 1, "the stream does not wait");
    EXPECT(InformationValue(InformationHandles[INFORMATION_DIRECTORY], FileStandardInformation, 24, 16) == 1 && !InformationBuffer[20],
           "the directory goes with its stream");
    InformationClose(File);
    DISPOSE(InformationHandles[INFORMATION_DIRECTORY], Yes, "the full directory", "101");
    InformationClose(Inner);
    DISPOSE(InformationHandles[INFORMATION_DIRECTORY], Yes, "the empty directory", "0:0");
    DISPOSE(InformationHandles[INFORMATION_DIRECTORY], No, "the directory, undone", "0:0");
    Root = InformationOpen(L"\\", FILE_ALL_ACCESS, FILE_OPEN, FILE_DIRECTORY_FILE);
    DISPOSE(Root, Yes, "the root", "101");
    DISPOSE(Root, No, "the root, undone", "0:0");
    InformationClose(Root);
#undef DISPOSE
    InformationCloseAll();
}

/* status:length and the names that a list request gave */
static
VOID
InformationGetList(_In_ OPENED Directory, _In_ ULONG Class, _In_ ULONG Length, _In_ BOOLEAN Single, _In_opt_ PCWSTR Pattern,
                   _In_ BOOLEAN Restart)
{
    static const UCHAR NameOffsets[] =
    {
        [FileDirectoryInformation] = 64, [FileFullDirectoryInformation] = 68, [FileBothDirectoryInformation] = 94,
        [FileNamesInformation] = 12, [FileIdBothDirectoryInformation] = 104, [FileIdFullDirectoryInformation] = 80,
    };
    ULONG NameOffset = NameOffsets[Class], LengthOffset = Class == FileNamesInformation ? 8 : 60, Offset = 0, Next;
    NTSTATUS Status;

    memset(InformationBuffer, 0xCC, sizeof(InformationBuffer));
    InformationLength = 0;
    Status = InformationList(Directory, Class, InformationBuffer, Length, Single, Pattern, Restart, &InformationLength);
    InformationDescribe(Status, InformationLength);
    if (Status != STATUS_SUCCESS && Status != STATUS_BUFFER_OVERFLOW)
        return;
    do
    {
        ULONG NameLength = *(PULONG)(InformationBuffer + Offset + LengthOffset);

        Next = *(PULONG)(InformationBuffer + Offset);
        strcat(InformationText, " ");
        InformationAddName(InformationBuffer + Offset + NameOffset, min(NameLength, (ULONG)InformationLength - Offset - NameOffset));
        EXPECT((Next & 7) == 0 && (Next == 0 || Next >= NameOffset + NameLength), "an entry of %u bytes in class %u", (unsigned int)Next,
               (unsigned int)Class);
        Offset += Next;
    } while (Next && Offset < InformationLength);
}

static
VOID
InformationExpectList(_In_ OPENED Directory, _In_ ULONG Class, _In_ ULONG Length, _In_ BOOLEAN Single, _In_opt_ PCWSTR Pattern,
                      _In_ BOOLEAN Restart, _In_ PCSTR What, _In_ PCSTR Expected)
{
    InformationGetList(Directory, Class, Length, Single, Pattern, Restart);
    EXPECT(!strcmp(InformationText, Expected), "%s, class %u, %u bytes: %s, expected %s", What, (unsigned int)Class,
           (unsigned int)Length, InformationText, Expected);
}

#define INFORMATION_LIST INFORMATION_PATH(L"directory")
#define OPEN_LIST() InformationOpen(INFORMATION_LIST, FILE_GENERIC_READ, FILE_OPEN, FILE_DIRECTORY_FILE)
#define ALL_NAMES ". .. a b.c longer.text sub ytt"

static
VOID
InformationMakeList(VOID)
{
    InformationOpenAll();
    InformationClose(InformationOpen(INFORMATION_LIST L"\\sub", FILE_GENERIC_READ, FILE_OPEN_IF, FILE_DIRECTORY_FILE));
    InformationMake(INFORMATION_LIST L"\\a", 10);
    InformationMake(INFORMATION_LIST L"\\b.c", 10000);
    InformationMake(INFORMATION_LIST L"\\longer.text", 0);
    InformationMake(INFORMATION_LIST L"\\ytt", 0);
}

static
VOID
InformationEraseList(VOID)
{
    InformationErase(INFORMATION_LIST L"\\sub");
    InformationErase(INFORMATION_LIST L"\\a");
    InformationErase(INFORMATION_LIST L"\\b.c");
    InformationErase(INFORMATION_LIST L"\\longer.text");
    InformationErase(INFORMATION_LIST L"\\ytt");
    InformationCloseAll();
}

static
VOID
TestInformationPatterns(VOID)
{
    static const struct { PCSTR What; PCWSTR Pattern; PCSTR First, Second; } Patterns[] =
    {
        { "no pattern", NULL, "0:154 " ALL_NAMES, "6" },
        { "an empty pattern", L"", "0:154 " ALL_NAMES, "6" },
        { "*", L"*", "0:154 " ALL_NAMES, "6" },
        { "*.*", L"*.*", "0:90 . .. b.c longer.text", "6" },
        { "<", L"<", "0:90 . .. a sub ytt", "6" },
        { "<.*", L"<.*", "0:90 . .. b.c longer.text", "6" },
        { "?", L"?", "0:46 . .. a", "6" },
        { ">", L">", "0:46 . .. a", "6" },
        { "*.", L"*.", "0:32 . ..", "6" },
        { ".*", L".*", "0:32 . ..", "6" },
        { "A*", L"A*", "0:14 a", "6" },
        { "SUB", L"SUB", "0:18 sub", "6" },
        { "b?c", L"b?c", "0:18 b.c", "6" },
        { "*r", L"*r", "f", "6" },
        { "a.", L"a.", "f", "6" },
        { "a and a space", L"a ", "f", "6" },
        { "...", L"...", "f", "6" },
        { "nothing", L"nothing", "f", "6" },
        /* A refused pattern does not begin the scan */
        { ".", L".", "33", "0:154 " ALL_NAMES },
        { "..", L"..", "33", "0:154 " ALL_NAMES },
        { "\\a", L"\\a", "33", "0:154 " ALL_NAMES },
        { "a/b", L"a/b", "33", "0:154 " ALL_NAMES },
        { "a:b", L"a:b", "33", "0:154 " ALL_NAMES },
        { "a|b", L"a|b", "33", "0:154 " ALL_NAMES },
        { "a and a control character", L"a\x001F", "33", "0:154 " ALL_NAMES },
    };
    WCHAR Long[257];
    OPENED File;
    ULONG Index;

    InformationMakeList();
    for (Index = 0; Index < RTL_NUMBER_OF(Patterns); Index++)
    {
        File = OPEN_LIST();
        InformationExpectList(File, FileNamesInformation, 1000, FALSE, Patterns[Index].Pattern, FALSE, Patterns[Index].What,
                              Patterns[Index].First);
        InformationGetList(File, FileNamesInformation, 1000, FALSE, NULL, FALSE);
        if (!strcmp(InformationText, "80000006:0"))
            strcpy(InformationText, "6");
        InformationExpect(Patterns[Index].What, Patterns[Index].Second);
        InformationClose(File);
    }

    for (Index = 0; Index < 256; Index++)
        Long[Index] = L'x';
    Long[256] = 0;
    File = OPEN_LIST();
    InformationExpectList(File, FileNamesInformation, 1000, FALSE, Long, FALSE, "256 characters", "d");
    InformationExpectList(File, FileNamesInformation, 1000, FALSE, Long + 1, FALSE, "255 characters", "f");
    InformationClose(File);
    InformationEraseList();
}

static
VOID
TestInformationScan(VOID)
{
    OPENED File;
    ULONG Index;

#define NAMES(Single, Pattern, Restart, What, Expected) \
    InformationExpectList(File, FileNamesInformation, 1000, Single, Pattern, Restart, What, Expected)
    InformationMakeList();
    File = OPEN_LIST();
    NAMES(TRUE, L"*", FALSE, "one", "0:14 .");
    NAMES(TRUE, L"b*", FALSE, "a later pattern", "0:16 ..");
    NAMES(TRUE, NULL, FALSE, "the third", "0:14 a");
    InformationMake(INFORMATION_LIST L"\\bb", 0);
    InformationErase(INFORMATION_LIST L"\\b.c");
    NAMES(TRUE, NULL, FALSE, "after a change", "0:16 bb");
    InformationErase(INFORMATION_LIST L"\\bb");
    InformationMake(INFORMATION_LIST L"\\b.c", 0);
    NAMES(FALSE, NULL, FALSE, "the rest", "0:82 longer.text sub ytt");
    NAMES(FALSE, NULL, FALSE, "the end", "80000006:0");
    NAMES(FALSE, NULL, TRUE, "from the beginning", "0:154 " ALL_NAMES);
    NAMES(FALSE, L"b*", TRUE, "with another pattern", "0:18 b.c");
    NAMES(FALSE, L"", TRUE, "with the same pattern", "0:18 b.c");
    NAMES(FALSE, NULL, TRUE, "with that pattern still", "0:18 b.c");
    NAMES(FALSE, L"zz", TRUE, "with one that fits nothing", "80000006:0");
    NAMES(FALSE, L".", TRUE, "with a dot", "0:32 . ..");
    NAMES(FALSE, L"..", TRUE, "with two dots", "80000006:0");
    NAMES(FALSE, L"a/b", TRUE, "with a refused character", "33");
    NAMES(FALSE, L"*", TRUE, "with all", "0:154 " ALL_NAMES);
    InformationClose(File);

    /* The entry that does not fit waits for a larger buffer */
    File = OPEN_LIST();
#define BOTH(Length, What, Expected) \
    InformationExpectList(File, FileBothDirectoryInformation, Length, FALSE, L"b*", FALSE, What, Expected)
    BOTH(95, "less than one entry", "4");
    BOTH(97, "a cut name", "80000005:97 b");
    EXPECT(*(PULONG)(InformationBuffer + 60) == 6 && *(PULONG)InformationBuffer == 0, "the cut name has a length of %u",
           (unsigned int)*(PULONG)(InformationBuffer + 60));
    BOTH(99, "a cut name again", "80000005:99 b.");
    BOTH(100, "the whole name", "0:100 b.c");
    BOTH(100, "nothing more", "80000006:0");
    InformationClose(File);

    {
        static const struct { ULONG Class, Least; PCSTR Two, Three; } Classes[] =
        {
            { FileDirectoryInformation, 72, "0:140 . ..", "0:210 . .. a" },
            { FileFullDirectoryInformation, 72, "0:144 . ..", "0:214 . .. a" },
            { FileBothDirectoryInformation, 96, "0:194 . ..", "0:296 . .. a" },
            { FileNamesInformation, 16, "0:32 . ..", "0:46 . .. a" },
            { FileIdBothDirectoryInformation, 112, "0:220 . ..", "0:330 . .. a" },
            { FileIdFullDirectoryInformation, 88, "0:172 . ..", "0:258 . .. a" },
        };

        File = OPEN_LIST();
        for (Index = 0; Index < RTL_NUMBER_OF(Classes); Index++)
        {
            ULONG Class = Classes[Index].Class, Two = atoi(Classes[Index].Two + 2), Three = atoi(Classes[Index].Three + 2);

            InformationExpectList(File, Class, Classes[Index].Least - 1, FALSE, NULL, TRUE, "too short", "4");
            InformationExpectList(File, Class, Two, FALSE, NULL, TRUE, "two entries", Classes[Index].Two);
            InformationExpectList(File, Class, Three - 1, FALSE, NULL, TRUE, "two entries and a bit", Classes[Index].Two);
            InformationExpectList(File, Class, Three, FALSE, NULL, TRUE, "three entries", Classes[Index].Three);
        }
        InformationClose(File);
    }
    InformationEraseList();
#undef NAMES
#undef BOTH
}

/* The entries have the facts of the files, those of the dots are the ones of the directory and of its parent */
static
VOID
TestInformationEntries(VOID)
{
    static const PCSTR Kinds[] = { "file", "stream", "junction", "junction's parent" };
    PFILE_BOTH_DIR_INFORMATION Entry = (PFILE_BOTH_DIR_INFORMATION)InformationBuffer;
    PLONGLONG EntryId = (PLONGLONG)(InformationBuffer + 96);
    FILE_BASIC_INFORMATION Basic;
    LONGLONG Ids[INFORMATION_HANDLES];
    ULONG Handle;
    OPENED File;

    InformationMakeList();
    for (Handle = 0; Handle < INFORMATION_VOLUME; Handle++)
    {
        InformationAsk(InformationHandles[Handle], FileInternalInformation, 8);
        Ids[Handle] = *(PLONGLONG)InformationBuffer;
    }
#define ENTRY(What, Id, Attributes, Tag, End, Allocation) \
    EXPECT(*EntryId == (Id) && Entry->FileAttributes == (Attributes) && Entry->EaSize == (Tag) && \
           Entry->EndOfFile.QuadPart == (End) && Entry->AllocationSize.QuadPart == (Allocation), \
           "%s: attributes %x, tag %x, sizes %x and %x, %s identifier", What, (unsigned int)Entry->FileAttributes, (unsigned int)Entry->EaSize, \
           (unsigned int)Entry->EndOfFile.QuadPart, (unsigned int)Entry->AllocationSize.QuadPart, \
           *EntryId == (Id) ? "its" : "another")
#define TIMES(What, File) \
    EXPECT(InformationQuery(File, FileBasicInformation, &Basic, sizeof(Basic), &InformationLength) == STATUS_SUCCESS && \
           !memcmp(&Basic, &Entry->CreationTime, 4 * sizeof(LONGLONG)), "%s has other times", What)

    File = InformationOpen(L"\\FileInformation", FILE_GENERIC_READ, FILE_OPEN, FILE_DIRECTORY_FILE);
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, L"file", FALSE, Kinds[0], "0:112 file");
    ENTRY(Kinds[0], Ids[INFORMATION_FILE], 0x20, 0, 100, 104);
    TIMES(Kinds[0], InformationHandles[INFORMATION_FILE]);
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, L"stream", TRUE, Kinds[1], "0:116 stream");
    ENTRY(Kinds[1], Ids[INFORMATION_STREAM], 0x20, 0, 0, 0);
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, L"junction", TRUE, Kinds[2], "0:120 junction");
    ENTRY(Kinds[2], Ids[INFORMATION_JUNCTION], 0x410, 0xA0000003, 0, 0);
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, L"*", TRUE, "the dot", "0:106 .");
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, NULL, FALSE, "the two dots", "0:108 ..");
    EXPECT(*EntryId == Ids[INFORMATION_ROOT] && (Entry->FileAttributes & ~FILE_ATTRIBUTE_ARCHIVE) == 0x16, "the parent has the attributes %x",
           (unsigned int)Entry->FileAttributes);
    TIMES("the two dots", InformationHandles[INFORMATION_ROOT]);
    InformationClose(File);

    File = InformationHandles[INFORMATION_JUNCTION];
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, NULL, FALSE, Kinds[2], "0:106 .");
    ENTRY(Kinds[2], Ids[INFORMATION_JUNCTION], 0x410, 0xA0000003, 0, 0);
    InformationExpectList(File, FileIdBothDirectoryInformation, 1000, TRUE, NULL, FALSE, Kinds[3], "0:108 ..");
    EXPECT(Entry->FileAttributes == 0x10 && Entry->EaSize == 0, "%s has the attributes %x", Kinds[3], (unsigned int)Entry->FileAttributes);

    /* The root has no parent and no dots */
    InformationExpectList(InformationHandles[INFORMATION_ROOT], FileNamesInformation, 1000, FALSE, L".*", FALSE, "the root", "f");
    InformationExpectList(InformationHandles[INFORMATION_ROOT], FileNamesInformation, 1000, FALSE, L"FileInf*", TRUE, "the root",
                          "0:42 FileInformation");
    for (Handle = 0; Handle < INFORMATION_HANDLES; Handle++)
    {
        if (Handle != INFORMATION_DIRECTORY && Handle != INFORMATION_JUNCTION && Handle != INFORMATION_ROOT)
            InformationExpectList(InformationHandles[Handle], FileNamesInformation, 1000, FALSE, NULL, TRUE, "no directory", "d");
    }
#undef ENTRY
#undef TIMES
    InformationEraseList();
}

static
VOID
TestInformation(VOID)
{
    TestInformationAnswers();
    TestInformationContents();
    TestInformationNames();
    TestInformationLinks();
    TestInformationTimes();
    TestInformationAttributes();
    TestInformationJournal();
    TestInformationSizes();
    TestInformationDisposition();
    TestInformationPatterns();
    TestInformationScan();
    TestInformationEntries();
}
