/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the sort command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define MESSAGE(x) x "\r\r\n\r\n"
#define BAD_SWITCH MESSAGE("Invalid switch.")
#define BAD_LOCALE MESSAGE("Invalid locale.")
#define BAD_POSITION MESSAGE("Sort position must be greater than zero.")
#define BAD_RECORD MESSAGE("Record maximum cannot exceed 65535.")
#define LONG_RECORD MESSAGE("Input record exceeds maximum length.  Specify larger maximum.")
#define LOW_MEMORY MESSAGE("Warning: the specified memory size is too low and will be adjusted to the minimum.")
#define INPUT_TWICE MESSAGE("Input file specified two times.")
#define NOT_FOUND "The system cannot find the file specified.\r\r\n"

typedef struct _SORT_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} SORT_TEST;

static CHAR Shown[2][8192];

static PCSTR
Visible(ULONG Slot, PCSTR Text, DWORD Length)
{
    PSTR Target = Shown[Slot];
    DWORD Index, Used = 0;

    for (Index = 0; Index < Length && Used + 5 < sizeof(Shown[Slot]); ++Index)
    {
        UCHAR Character = (UCHAR)Text[Index];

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

static VOID
CheckSort(ULONG Index, const SORT_TEST *Test)
{
    DWORD Result = RunTool(L"sort", Test->Arguments, Test->Input);

    ok(Result == Test->Result, "%lu: sort %ls returned %ld\n", Index, Test->Arguments, Result);
    ok(OutputLength == strlen(Test->Output) && !strcmp(Output, Test->Output), "%lu: sort %ls wrote '%s', expected '%s'\n",
       Index, Test->Arguments, Visible(0, Output, OutputLength), Visible(1, Test->Output, (DWORD)strlen(Test->Output)));
    if (!IsEnglish())
        return;
    ok(!strcmp(Errors, Test->Errors), "%lu: sort %ls reported '%s', expected '%s'\n",
       Index, Test->Arguments, Visible(0, Errors, (DWORD)strlen(Errors)), Visible(1, Test->Errors, (DWORD)strlen(Test->Errors)));
}

static VOID
WriteBytes(PCWSTR Name, const VOID *Bytes, DWORD Size)
{
    DWORD Written = 0;
    HANDLE File;

    File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create '%ls': %lu\n", Name, GetLastError());
    ok(WriteFile(File, Bytes, Size, &Written, NULL) && Written == Size, "cannot write '%ls': %lu\n", Name, GetLastError());
    CloseHandle(File);
}

static DWORD
ReadBytes(PCWSTR Name, PSTR Bytes, DWORD Size)
{
    DWORD Read = 0;
    HANDLE File;

    Bytes[0] = 0;
    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return MAXDWORD;
    if (!ReadFile(File, Bytes, Size - 1, &Read, NULL))
        Read = 0;
    Bytes[Read] = 0;
    CloseHandle(File);
    return Read;
}

static VOID
TestHelp(VOID)
{
    DWORD Result;

    Result = RunTool(L"sort", L"/?", NULL);
    ok(Result == 0, "/? returned %lu\n", Result);
    ok(OutputLength > 0, "/? wrote nothing\n");
    ok(!strcmp(Errors, ""), "/? reported '%s'\n", Visible(0, Errors, (DWORD)strlen(Errors)));

    Result = RunTool(L"sort", L"/? /X", NULL);
    ok(Result == 0, "/? /X returned %lu\n", Result);
    ok(OutputLength > 0, "/? /X wrote nothing\n");
}

static VOID
TestRecordLimits(VOID)
{
    static const struct
    {
        PCWSTR Arguments;
        DWORD Length;
        PCSTR End;
        BOOL Accepted;
    } Cases[] =
    {
        { L"long.txt", 4094, "\r\n", TRUE },
        { L"long.txt", 4095, "\r\n", FALSE },
        { L"long.txt", 4095, "\n", TRUE },
        { L"long.txt", 4096, "\n", FALSE },
        { L"long.txt", 4095, "", TRUE },
        { L"long.txt", 4096, "", FALSE },
        { L"/REC 5 long.txt", 126, "\r\n", TRUE },
        { L"/REC 5 long.txt", 127, "\r\n", FALSE },
        { L"/REC 0 long.txt", 126, "\r\n", TRUE },
        { L"/REC 0 long.txt", 127, "\r\n", FALSE },
        { L"/REC -1 long.txt", 126, "\r\n", TRUE },
        { L"/REC -1 long.txt", 127, "\r\n", FALSE },
        { L"/REC abc long.txt", 4094, "\r\n", FALSE },
        { L"/REC 128 long.txt", 126, "\r\n", TRUE },
        { L"/REC 128 long.txt", 127, "\r\n", FALSE },
        { L"/REC 129 long.txt", 127, "\r\n", TRUE },
        { L"/REC 300 long.txt", 298, "\r\n", TRUE },
        { L"/REC 300 long.txt", 299, "\r\n", FALSE },
        { L"/REC 65535 long.txt", 4095, "\r\n", TRUE },
        { L"/REC 5000 long.txt", 4097, "\r\n", TRUE },
    };
    static CHAR Line[5000];
    ULONG Index;
    DWORD Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        memset(Line, 'x', Cases[Index].Length);
        strcpy(Line + Cases[Index].Length, Cases[Index].End);
        WriteBytes(L"long.txt", Line, Cases[Index].Length + (DWORD)strlen(Cases[Index].End));
        Result = RunTool(L"sort", Cases[Index].Arguments, NULL);
        if (Cases[Index].Accepted)
        {
            ok(Result == 0, "record %lu: returned %lu\n", Index, Result);
            ok(OutputLength == Cases[Index].Length + 2 && Output[Cases[Index].Length] == '\r' && !strncmp(Output, Line, Cases[Index].Length),
               "record %lu: wrote %lu bytes\n", Index, OutputLength);
            ok(!strcmp(Errors, ""), "record %lu: reported '%s'\n", Index, Visible(0, Errors, (DWORD)strlen(Errors)));
        }
        else
        {
            ok(Result == 1, "record %lu: returned %lu\n", Index, Result);
            ok(OutputLength == 0, "record %lu: wrote %lu bytes\n", Index, OutputLength);
            if (IsEnglish())
                ok(!strcmp(Errors, LONG_RECORD), "record %lu: reported '%s'\n", Index, Visible(0, Errors, (DWORD)strlen(Errors)));
        }
    }
}

static VOID
TestOutputFile(VOID)
{
    CHAR Bytes[256];
    DWORD Result;

    Result = RunTool(L"sort", L"/O out.txt in.txt", NULL);
    ok(Result == 0, "/O returned %lu\n", Result);
    ok(OutputLength == 0, "/O wrote '%s'\n", Visible(0, Output, OutputLength));
    ok(ReadBytes(L"out.txt", Bytes, sizeof(Bytes)) != MAXDWORD, "out.txt is missing\n");
    ok(!strcmp(Bytes, "apple\r\nbanana\r\ncherry\r\n"), "out.txt holds '%s'\n", Visible(0, Bytes, (DWORD)strlen(Bytes)));

    WriteBytes(L"out.txt", "old contents that are longer than the sorted text\r\n", 51);
    Result = RunTool(L"sort", L"/R /OUTPUT out.txt", "b\r\na\r\n");
    ok(Result == 0, "/OUTPUT returned %lu\n", Result);
    ReadBytes(L"out.txt", Bytes, sizeof(Bytes));
    ok(!strcmp(Bytes, "b\r\na\r\n"), "out.txt holds '%s'\n", Visible(0, Bytes, (DWORD)strlen(Bytes)));

    Result = RunTool(L"sort", L"/OU o1.txt", "b\r\na\r\n");
    ok(Result == 0 && OutputLength == 0, "/OU returned %lu and wrote %lu bytes\n", Result, OutputLength);
    ReadBytes(L"o1.txt", Bytes, sizeof(Bytes));
    ok(!strcmp(Bytes, "a\r\nb\r\n"), "o1.txt holds '%s'\n", Visible(0, Bytes, (DWORD)strlen(Bytes)));

    Result = RunTool(L"sort", L"/OUTP o2.txt", "b\r\na\r\n");
    ok(Result == 0 && OutputLength == 0, "/OUTP returned %lu and wrote %lu bytes\n", Result, OutputLength);
    ReadBytes(L"o2.txt", Bytes, sizeof(Bytes));
    ok(!strcmp(Bytes, "a\r\nb\r\n"), "o2.txt holds '%s'\n", Visible(0, Bytes, (DWORD)strlen(Bytes)));

    WriteBytes(L"same.txt", "b\r\na\r\n", 6);
    Result = RunTool(L"sort", L"/O same.txt same.txt", NULL);
    ReadBytes(L"same.txt", Bytes, sizeof(Bytes));
    ok(Result == 0, "/O same.txt same.txt returned %lu\n", Result);
    ok(!strcmp(Bytes, "a\r\nb\r\n"), "same.txt holds '%s'\n", Visible(0, Bytes, (DWORD)strlen(Bytes)));
}

static VOID
TestReadFailure(VOID)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    HANDLE In, Write;
    CHAR Bytes[64];
    DWORD Result, Written;

    WriteBytes(L"keep.txt", "keep", 4);
    In = CreateFileW(L"writeonly.txt", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security, CREATE_ALWAYS,
                     FILE_ATTRIBUTE_NORMAL, NULL);
    ok(In != INVALID_HANDLE_VALUE, "cannot create writeonly.txt: %lu\n", GetLastError());
    if (In == INVALID_HANDLE_VALUE)
        return;
    Result = RunToolWithStdin(L"sort", L"/O keep.txt", In);
    ok(Result == 1, "a failed read with /O returned %lu\n", Result);
    ok(OutputLength == 0, "a failed read with /O wrote '%s'\n", Visible(0, Output, OutputLength));
    ok(!IsEnglish() || !strcmp(Errors, "<input file>\r\r\nAccess is denied.\r\r\n"), "a failed read with /O reported '%s'\n", Visible(0, Errors, (DWORD)strlen(Errors)));
    ok(ReadBytes(L"keep.txt", Bytes, sizeof(Bytes)) != MAXDWORD && !strcmp(Bytes, "keep"), "keep.txt holds '%s'\n",
       Visible(0, Bytes, (DWORD)strlen(Bytes)));

    Result = RunToolWithStdin(L"sort", L"", In);
    ok(Result == 1, "a failed read returned %lu\n", Result);
    ok(OutputLength == 0, "a failed read wrote '%s'\n", Visible(0, Output, OutputLength));
    ok(!IsEnglish() || !strcmp(Errors, "<input file>\r\r\nAccess is denied.\r\r\n"), "a failed read reported '%s'\n", Visible(0, Errors, (DWORD)strlen(Errors)));
    CloseHandle(In);

    ok(CreatePipe(&In, &Write, &Security, 0), "CreatePipe failed with %lu\n", GetLastError());
    ok(WriteFile(Write, "b\r\na\r\n", 6, &Written, NULL) && Written == 6, "cannot write the pipe: %lu\n", GetLastError());
    CloseHandle(Write);
    Result = RunToolWithStdin(L"sort", L"/O piped.txt", In);
    CloseHandle(In);
    ok(Result == 0, "a closed pipe returned %lu\n", Result);
    ok(!strcmp(Errors, ""), "a closed pipe reported '%s'\n", Visible(0, Errors, (DWORD)strlen(Errors)));
    ok(ReadBytes(L"piped.txt", Bytes, sizeof(Bytes)) != MAXDWORD && !strcmp(Bytes, "a\r\nb\r\n"), "piped.txt holds '%s'\n",
       Visible(0, Bytes, (DWORD)strlen(Bytes)));

}

static VOID
CheckBytes(PCWSTR Arguments, PCSTR Input, const VOID *Expected, DWORD Length)
{
    DWORD Result = RunTool(L"sort", Arguments, Input);

    ok(Result == 0, "sort %ls returned %lu\n", Arguments, Result);
    ok(OutputLength == Length && !memcmp(Output, Expected, Length), "sort %ls wrote %lu bytes '%s'\n",
       Arguments, OutputLength, Visible(0, Output, OutputLength));
}

static VOID
TestUnicode(VOID)
{
    static const BYTE Unicode[] = { 0xFF, 0xFE, 'b', 0, '\r', 0, '\n', 0, 0xE9, 0, '\r', 0, '\n', 0, 'a', 0, '\r', 0, '\n', 0 };
    static const BYTE Sorted[] = { 'a', 0, '\r', 0, '\n', 0, 'b', 0, '\r', 0, '\n', 0, 0xE9, 0, '\r', 0, '\n', 0 };
    static const BYTE Repeated[] = { 'a', 0, '\r', 0, '\n', 0, 'b', 0, '\r', 0, '\n', 0, 'b', 0, '\r', 0, '\n', 0 };
    static const BYTE Accented[] = { 'b', 0, '\r', 0, '\n', 0, 0xE9, 0, '\r', 0, '\n', 0 };
    CHAR Bytes[256];
    DWORD Length;

    WriteBytes(L"unicode.txt", Unicode, sizeof(Unicode));
    CheckBytes(L"unicode.txt", NULL, "a\r\nb\r\n\x82\r\n", 9);
    CheckBytes(L"/U unicode.txt", NULL, Sorted, sizeof(Sorted));
    CheckBytes(L"/U", "b\r\na\r\nb\r\n", Repeated, sizeof(Repeated));
    CheckBytes(L"/UN", "b\r\na\r\nb\r\n", Repeated, sizeof(Repeated));
    CheckBytes(L"/UNI", "b\r\na\r\nb\r\n", Repeated, sizeof(Repeated));
    CheckBytes(L"/U", "b\r\n\x82\r\n", Accented, sizeof(Accented));

    CheckBytes(L"/U /O u.txt", "b\r\na\r\n", "", 0);
    Length = ReadBytes(L"u.txt", Bytes, sizeof(Bytes));
    ok(Length == 12 && !memcmp(Bytes, Repeated, 12), "u.txt holds %lu bytes '%s'\n", Length,
       Visible(0, Bytes, Length == MAXDWORD ? 0 : Length));
}

static VOID
CheckRecordResult(ULONG Index, PCWSTR Arguments, DWORD Result, DWORD ExpectedResult, const VOID *Expected,
                  DWORD Length, PCSTR ExpectedErrors)
{
    ok(Result == ExpectedResult, "record delimiters %lu: sort %ls returned %lu, expected %lu\n",
       Index, Arguments, Result, ExpectedResult);
    ok(OutputLength == Length && !memcmp(Output, Expected, Length),
       "record delimiters %lu: sort %ls wrote %lu bytes '%s', expected %lu\n",
       Index, Arguments, OutputLength, Visible(0, Output, OutputLength), Length);
    ok(!IsEnglish() || !strcmp(Errors, ExpectedErrors), "record delimiters %lu: sort %ls reported '%s'\n",
       Index, Arguments, Visible(0, Errors, (DWORD)strlen(Errors)));
}

#define RECORD_CASE(Input, Expected) { Input, sizeof(Input) - 1, Expected }

static VOID
TestRecordDelimiters(VOID)
{
    static const struct
    {
        PCSTR Input;
        DWORD Size;
        PCSTR Expected;
    } Cases[] =
    {
        RECORD_CASE("bravo\0alpha\r\ncharlie\0", "alpha\r\nbravo\r\ncharlie\r\n"),
        RECORD_CASE("bravo\0alpha", "alpha\r\nbravo\r\n"),
        RECORD_CASE("bravo\0\0alpha\r\ncharlie\0\0", "\r\n\r\nalpha\r\nbravo\r\ncharlie\r\n"),
        RECORD_CASE("\0bravo\r\nalpha\0charlie", "\r\nalpha\r\nbravo\r\ncharlie\r\n"),
        RECORD_CASE("bravo\r\nalpha\0charlie\0", "alpha\r\nbravo\r\ncharlie\r\n"),
        RECORD_CASE("bravo\0alpha\0z", "alpha\r\nbravo\r\nz\r\n"),
        RECORD_CASE("bravo\r\0alpha\r\n", "alpha\r\nbravo\r\n"),
        RECORD_CASE("bravo\0\r\nalpha\0", "\r\nalpha\r\nbravo\r\n"),
        RECORD_CASE("bravo\0alpha\x1a" "char lie\0", "alpha\r\nbravo\r\n"),
        RECORD_CASE("bravo\r\nalpha\r\n", "alpha\r\nbravo\r\n"),
    };
    static const BYTE BigEndian[] = { 0xFE, 0xFF, 0, 'b', 0, 'a', 0, '\r', 0, '\n' };
    static const CHAR BigEndianExpected[] = "\r\n\r\na\r\nb\r\n\xfe\xff\r\n";
    WCHAR Wide[64];
    CHAR Long[132], ExpectedLong[131];
    DWORD Index, Character, Length, Result;
    BOOL Completed;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        WriteBytes(L"nulrec.txt", Cases[Index].Input, Cases[Index].Size);
        Length = (DWORD)strlen(Cases[Index].Expected);
        Result = RunTool(L"sort", L"nulrec.txt", NULL);
        CheckRecordResult(Index, L"nulrec.txt", Result, 0, Cases[Index].Expected, Length, "");
        for (Character = 0; Character < Length; ++Character)
            Wide[Character] = (UCHAR)Cases[Index].Expected[Character];
        Result = RunTool(L"sort", L"/U nulrec.txt", NULL);
        CheckRecordResult(Index, L"/U nulrec.txt", Result, 0, Wide, Length * sizeof(WCHAR), "");
    }

    if (GetOEMCP() == 437)
    {
        WriteBytes(L"nulrec.txt", BigEndian, sizeof(BigEndian));
        Result = RunTool(L"sort", L"/L C nulrec.txt", NULL);
        CheckRecordResult(Index, L"/L C nulrec.txt", Result, 0, BigEndianExpected, sizeof(BigEndianExpected) - 1, "");
    }
    else
    {
        skip("OEM code page 437 is required for the big-endian record control\n");
    }

    Completed = RunToolBoundedBytes(L"sort", L"/U", Cases[0].Input, Cases[0].Size, &Result);
    ok(Completed, "sort /U did not capture redirected input and output\n");
    if (Completed)
    {
        static const WCHAR Expected[] = L"alpha\r\nbravo\r\ncharlie\r\n";
        CheckRecordResult(Index, L"/U (stdin)", Result, 0, Expected, sizeof(Expected) - sizeof(WCHAR), "");
    }

    memset(Long, 'x', 126);
    memcpy(Long + 126, "\r\0b\r\n", 5);
    memcpy(ExpectedLong, "b\r\n", 3);
    memset(ExpectedLong + 3, 'x', 126);
    memcpy(ExpectedLong + 129, "\r\n", 2);
    WriteBytes(L"nulrec.txt", Long, 131);
    Result = RunTool(L"sort", L"/REC 128 nulrec.txt", NULL);
    CheckRecordResult(Index, L"/REC 128 nulrec.txt (126)", Result, 0, ExpectedLong, sizeof(ExpectedLong), "");

    memset(Long, 'x', 127);
    memcpy(Long + 127, "\r\0b\r\n", 5);
    WriteBytes(L"nulrec.txt", Long, sizeof(Long));
    Result = RunTool(L"sort", L"/REC 128 nulrec.txt", NULL);
    CheckRecordResult(Index, L"/REC 128 nulrec.txt (127)", Result, 1, "", 0, LONG_RECORD);
}

#undef RECORD_CASE

static VOID
CheckRecordCount(ULONG Index, BOOL Unicode, DWORD Expected)
{
    static const CHAR NarrowEnd[] = { '\r', '\n' };
    static const WCHAR WideEnd[] = { '\r', '\n' };
    const VOID *End = Unicode ? (const VOID *)WideEnd : NarrowEnd;
    DWORD Unit = Unicode ? sizeof(WCHAR) : sizeof(CHAR);
    DWORD Position, Count = 0;

    for (Position = 0; Position + 2 * Unit <= OutputLength; Position += Unit)
    {
        if (!memcmp(Output + Position, End, 2 * Unit))
            ++Count;
    }
    ok(Count == Expected, "decoded delimiters %lu: %lu records, expected %lu\n", Index, Count, Expected);
}

static VOID
TestDecodedRecordDelimiters(VOID)
{
    static const BYTE Nulls[4] = { 0 };
    static const DWORD Sizes[] = { 1, 2, 4 };
    static const CHAR EmptyLines[] = "\r\n\r\n\r\n\r\n";
    static const WCHAR WideEmptyLines[] = L"\r\n\r\n\r\n\r\n";
    WCHAR Input[309], WideExpected[309];
    CHAR Expected[309];
    DWORD Index, Character, Result, Size;

    Input[0] = 0xFEFF;
    for (Character = 1; Character <= 300; ++Character)
        Input[Character] = L'z';
    Input[301] = UNICODE_NULL;
    memcpy(Input + 302, L"alpha\r\n", 7 * sizeof(WCHAR));
    memcpy(Expected, "alpha\r\n", 7);
    memset(Expected + 7, 'z', 300);
    memcpy(Expected + 307, "\r\n", 2);
    for (Character = 0; Character < ARRAYSIZE(Expected); ++Character)
        WideExpected[Character] = (UCHAR)Expected[Character];

    ok(IsTextUnicode(Input, sizeof(Input), NULL), "The decoded record fixture was not detected as UTF-16\n");
    WriteBytes(L"decoded.txt", Input, sizeof(Input));
    Result = RunTool(L"sort", L"decoded.txt", NULL);
    CheckRecordResult(0, L"decoded.txt", Result, 0, Expected, sizeof(Expected), "");
    CheckRecordCount(0, FALSE, 2);
    Result = RunTool(L"sort", L"/U decoded.txt", NULL);
    CheckRecordResult(0, L"/U decoded.txt", Result, 0, WideExpected, sizeof(WideExpected), "");
    CheckRecordCount(0, TRUE, 2);

    Size = 302 * sizeof(WCHAR);
    ok(IsTextUnicode(Input, Size, NULL), "The trailing delimiter fixture was not detected as UTF-16\n");
    WriteBytes(L"decoded.txt", Input, Size);
    Result = RunTool(L"sort", L"decoded.txt", NULL);
    CheckRecordResult(1, L"decoded.txt", Result, 0, Expected + 7, sizeof(Expected) - 7, "");
    CheckRecordCount(1, FALSE, 1);
    Result = RunTool(L"sort", L"/U decoded.txt", NULL);
    CheckRecordResult(1, L"/U decoded.txt", Result, 0, WideExpected + 7, sizeof(WideExpected) - 7 * sizeof(WCHAR), "");
    CheckRecordCount(1, TRUE, 1);

    for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
    {
        Size = Sizes[Index];
        WriteBytes(L"nullsonly.txt", Nulls, Size);
        Result = RunTool(L"sort", L"nullsonly.txt", NULL);
        CheckRecordResult(Size, L"nullsonly.txt", Result, 0, EmptyLines, Size * 2, "");
        CheckRecordCount(Size, FALSE, Size);
        Result = RunTool(L"sort", L"/U nullsonly.txt", NULL);
        CheckRecordResult(Size, L"/U nullsonly.txt", Result, 0, WideEmptyLines, Size * 2 * sizeof(WCHAR), "");
        CheckRecordCount(Size, TRUE, Size);
    }
}

START_TEST(sort)
{
    static const SORT_TEST Tests[] =
    {
        { L"in.txt", NULL, 0, "apple\r\nbanana\r\ncherry\r\n", "" },
        { L"\"in.txt\"", NULL, 0, "apple\r\nbanana\r\ncherry\r\n", "" },
        { L"", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"", "b\na\n", 0, "??\r\n", "" },
        { L"", "b\nab\n", 0, "ab\r\nb\r\n", "" },
        { L"", "bb\naa\n", 0, "aa\r\nbb\r\n", "" },
        { L"", "b\r\na", 0, "a\r\nb\r\n", "" },
        { L"", "abcd", 0, "abcd\r\n", "" },
        { L"", "b\ra\r\n", 0, "b\ra\r\n", "" },
        { L"", "b\r\r\na\r\n", 0, "a\r\nb\r\r\n", "" },
        { L"", "", 0, "", "" },
        { L"", "\r\n", 0, "\r\n", "" },
        { L"", "\r\n\r\n", 0, "\r\n\r\n", "" },
        { L"", "b\r\n\r\na\r\n", 0, "\r\na\r\nb\r\n", "" },
        { L"", "Banana\r\napple\r\nCherry\r\napple\r\n", 0, "apple\r\napple\r\nBanana\r\nCherry\r\n", "" },
        { L"", "Ab\r\naB\r\nAB\r\nab\r\n", 0, "AB\r\naB\r\nAb\r\nab\r\n", "" },
        { L"", "ab\r\nAB\r\nAb\r\naB\r\n", 0, "Ab\r\nAB\r\nab\r\naB\r\n", "" },
        { L"", "Ab\r\naB\r\n", 0, "Ab\r\naB\r\n", "" },
        { L"", "aB\r\nAb\r\n", 0, "aB\r\nAb\r\n", "" },
        { L"", "c\r\nB\r\nb\r\na\r\nC\r\nA\r\n", 0, "a\r\nA\r\nb\r\nB\r\nc\r\nC\r\n", "" },
        { L"/R", "Ab\r\naB\r\nAB\r\nab\r\n", 0, "AB\r\naB\r\nAb\r\nab\r\n", "" },
        { L"", "10\r\n9\r\n1\r\n", 0, "1\r\n10\r\n9\r\n", "" },
        { L"", "a\tb \r\na\r\n", 0, "a\r\na\tb \r\n", "" },
        { L"", "b \r\nb\r\nb  \r\n", 0, "b\r\nb \r\nb  \r\n", "" },
        { L"", "\tb\r\na\r\n b\r\n", 0, " b\r\n\tb\r\na\r\n", "" },
        { L"", "co-op\r\ncoop\r\ncop\r\n", 0, "co-op\r\ncoop\r\ncop\r\n", "" },
        { L"", "_\r\nb\r\nA\r\n1\r\n-\r\n", 0, "-\r\n_\r\n1\r\nA\r\nb\r\n", "" },
        { L"", "f\r\n\xe9\r\ne\r\n", 0, "e\r\nf\r\n\xe9\r\n", "" },
        { L"", "\x82\r\ne\r\nf\r\nE\r\n", 0, "e\r\nE\r\n\x82\r\nf\r\n", "" },
        { L"", "a\x01" "b\r\na\r\n", 0, "a\r\na\x01" "b\r\n", "" },
        { L"", "\xef\xbb\xbf" "b\r\na\r\n", 0, "\xef\xbb\xbf" "b\r\na\r\n", "" },
        { L"", "b\r\n\x1a\r\na\r\n", 0, "b\r\n", "" },
        { L"", "z\r\n\x1a", 0, "z\r\n", "" },
        { L"", "\x1a", 0, "", "" },
        { L"", "b\r\n\x1a" "a\r\n", 0, "b\r\n", "" },
        { L"", "b\x1a\r\na\r\n", 0, "b\r\n", "" },
        { L"/L C", "co-op\r\ncoop\r\ncop\r\n", 0, "co-op\r\ncoop\r\ncop\r\n", "" },
        { L"/L C", "_\r\nb\r\nA\r\n", 0, "_\r\nA\r\nb\r\n", "" },
        { L"/L C", "\x82\r\ne\r\nf\r\n", 0, "e\r\nf\r\n\x82\r\n", "" },
        { L"/LOCALE C", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/LO C", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/LOC C", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/L C /L C", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/l c", "b\r\na\r\n", 1, "", BAD_LOCALE },
        { L"/L xx", "b\r\na\r\n", 1, "", BAD_LOCALE },
        { L"/L", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/LOCALEX C", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/R", "a\r\nc\r\nb\r\n", 0, "c\r\nb\r\na\r\n", "" },
        { L"/r in.txt", NULL, 0, "cherry\r\nbanana\r\napple\r\n", "" },
        { L"/RE", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/REV", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/REVE", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/REVERS", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/REVERSE", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/R /R", "a\r\nb\r\n", 0, "b\r\na\r\n", "" },
        { L"/REVERSEX", "a\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"/Rx", "a\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"-r", "a\r\nb\r\n", 1, "", "-r" NOT_FOUND },
        { L"/+2", "xb\r\nya\r\nz\r\n", 0, "z\r\nya\r\nxb\r\n", "" },
        { L"/+2 /R", "xb\r\nya\r\nz\r\n", 0, "xb\r\nya\r\nz\r\n", "" },
        { L"/+10", "b\r\nc\r\na\r\n", 0, "a\r\nb\r\nc\r\n", "" },
        { L"/+3", "zz\r\nab\r\nxyz\r\nm\r\n", 0, "ab\r\nm\r\nzz\r\nxyz\r\n", "" },
        { L"/+3", "xxb\r\nyya\r\nzz\r\n", 0, "zz\r\nyya\r\nxxb\r\n", "" },
        { L"/+2", "ab\r\nb\r\naa\r\n", 0, "b\r\naa\r\nab\r\n", "" },
        { L"/+2", "B\r\na\r\n", 0, "a\r\nB\r\n", "" },
        { L"/+2 /R", "a\r\nb\r\nxa\r\nxb\r\n", 0, "xb\r\nxa\r\nb\r\na\r\n", "" },
        { L"/+2", "ya\r\nxa\r\n", 0, "xa\r\nya\r\n", "" },
        { L"/+2", "yA\r\nxa\r\n", 0, "xa\r\nyA\r\n", "" },
        { L"/+2", "\r\nb\r\nxa\r\n", 0, "\r\nb\r\nxa\r\n", "" },
        { L"/+2x", "xb\r\nya\r\n", 0, "ya\r\nxb\r\n", "" },
        { L"/+1 /+2", "xb\r\nya\r\n", 0, "ya\r\nxb\r\n", "" },
        { L"/+2 /+1", "ya\r\nxb\r\n", 0, "xb\r\nya\r\n", "" },
        { L"/+0", "b\r\na\r\n", 1, "", BAD_POSITION },
        { L"/+", "b\r\na\r\n", 1, "", BAD_POSITION },
        { L"/+x", "b\r\na\r\n", 1, "", BAD_POSITION },
        { L"/+-1", "b\r\na\r\n", 1, "", BAD_POSITION },
        { L"/+ 2", "xb\r\nya\r\n", 1, "", BAD_POSITION },
        { L"/RECORD_MAXIMUM 20", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD_MAX 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD_MA 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD_M 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD_ 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECO 300", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/RECORD", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/RECORD_MAXIMUMX 300", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/REC:10", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/REC5", "a\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"/REC", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/REC 70000", "b\r\na\r\n", 1, "", BAD_RECORD },
        { L"/REC 65536", "b\r\na\r\n", 1, "", BAD_RECORD },
        { L"/REC 65535", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/REC 0", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/REC -1", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/REC abc", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/REC 10x", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/REC 5", "0123456789\r\n", 0, "0123456789\r\n", "" },
        { L"/M 100", "b\r\na\r\n", 0, "a\r\nb\r\n", LOW_MEMORY },
        { L"/M 159", "b\r\na\r\n", 0, "a\r\nb\r\n", LOW_MEMORY },
        { L"/M 160", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/M 0", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/M abc", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/MEMORY 1000", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/ME 1000", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/MEM 1000", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/MEMO 1000", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/MEMORYX 1000", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/M", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/T .", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/TE .", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/TEMP .", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/TEMPORARY .", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/T missingdir", "b\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/TEMPX .", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/T", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/O", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/O out2.txt /O out3.txt", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/OUTPUTX o3.txt", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/O missingdir\\out.txt", "b\r\na\r\n", 1, "", "missingdir\\out.txtThe system cannot find the path specified.\r\r\n" },
        { L"/UNIQUE", "b\r\na\r\nb\r\nB\r\n", 0, "a\r\nb\r\n", "" },
        { L"/UNIQ", "b\r\na\r\nb\r\n", 0, "a\r\nb\r\n", "" },
        { L"/UNIQUE", "B\r\nb\r\na\r\n", 0, "a\r\nB\r\n", "" },
        { L"/UNIQUE", "b\r\nB\r\na\r\n", 0, "a\r\nb\r\n", "" },
        { L"/UNIQUE /C", "b\r\nB\r\nb\r\n", 0, "b\r\nB\r\n", "" },
        { L"/UNIQUE /R", "a\r\nb\r\na\r\n", 0, "b\r\na\r\n", "" },
        { L"/UNIQUE /+2", "xa\r\nya\r\nzb\r\n", 0, "xa\r\nya\r\nzb\r\n", "" },
        { L"/UNIQUE", "a\r\n\r\n\r\nb\r\n", 0, "\r\na\r\nb\r\n", "" },
        { L"/UNIQUEX", "b\r\na\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"/UNICODE", "b\r\na\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"/C", "b\r\nB\r\na\r\nA\r\n", 0, "a\r\nA\r\nb\r\nB\r\n", "" },
        { L"/CA", "b\r\nB\r\na\r\nA\r\n", 0, "a\r\nA\r\nb\r\nB\r\n", "" },
        { L"/CASE", "b\r\nB\r\na\r\nA\r\n", 0, "a\r\nA\r\nb\r\nB\r\n", "" },
        { L"/CASE_SENSITIVE", "b\r\nB\r\na\r\nA\r\n", 0, "a\r\nA\r\nb\r\nB\r\n", "" },
        { L"/CASE_SENSITIVEX", "b\r\nB\r\na\r\nA\r\n", 1, "", BAD_SWITCH },
        { L"/CS", "b\r\nB\r\na\r\nA\r\n", 1, "", BAD_SWITCH },
        { L"/C /L C", "b\r\nB\r\na\r\n_\r\n", 0, "B\r\n_\r\na\r\nb\r\n", "" },
        { L"/", "a\r\nb\r\n", 0, "a\r\nb\r\n", "" },
        { L"//R", "a\r\nb\r\n", 1, "", BAD_SWITCH },
        { L"/X", "b\r\na\r\n", 1, "", BAD_SWITCH },
        { L"/X /?", "", 1, "", BAD_SWITCH },
        { L"in.txt in.txt", NULL, 1, "", INPUT_TWICE },
        { L"missing.txt", NULL, 1, "", "missing.txt" NOT_FOUND },
        { L"folder", NULL, 1, "", "folderAccess is denied.\r\r\n" },
    };
    WCHAR Folder[MAX_PATH], Missing[MAX_PATH];
    CHAR Sentinel[16];
    ULONG Index;

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"in.txt", "banana\r\napple\r\ncherry\r\n");
    CreateTestFile(Folder, L"folder", NULL);

    ok(GetFileAttributesW(L"caller.txt") == INVALID_FILE_ATTRIBUTES,
       "caller.txt already exists in the caller folder\n");
    if (GetFileAttributesW(L"caller.txt") != INVALID_FILE_ATTRIBUTES)
    {
        DeleteTestFolder(Folder);
        return;
    }
    WriteBytes(L"caller.txt", "caller", 6);
    _snwprintf(Missing, ARRAYSIZE(Missing), L"%ls\\missing", Folder);
    ok(!TryEnterTestFolder(Missing), "entered nonexistent '%ls'\n", Missing);
    ok(ReadBytes(L"caller.txt", Sentinel, sizeof(Sentinel)) == 6 && !memcmp(Sentinel, "caller", 6),
       "failed folder entry changed caller caller.txt to '%s'\n", Visible(0, Sentinel, (DWORD)strlen(Sentinel)));
    if (!EnterTestFolder(Folder))
    {
        DeleteFileW(L"caller.txt");
        DeleteTestFolder(Folder);
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
        CheckSort(Index, &Tests[Index]);
    TestHelp();
    TestRecordLimits();
    TestOutputFile();
    TestReadFailure();
    TestUnicode();
    TestRecordDelimiters();
    TestDecodedRecordDelimiters();

    LeaveTestFolder();
    ok(ReadBytes(L"caller.txt", Sentinel, sizeof(Sentinel)) == 6 && !memcmp(Sentinel, "caller", 6),
       "test writes changed caller caller.txt to '%s'\n", Visible(0, Sentinel, (DWORD)strlen(Sentinel)));
    DeleteFileW(L"caller.txt");
    DeleteTestFolder(Folder);
}

START_TEST(sort_file_output)
{
    enum { Records = 8193, Size = Records * 8 };
    static CHAR Data[Size + 2], Expected[Size + 1];
    WCHAR Folder[MAX_PATH];
    DWORD Result, Read;
    size_t Offset;
    unsigned Index;

    if (!CreateTestFolder(Folder))
        return;
    if (!EnterTestFolder(Folder))
    {
        DeleteTestFolder(Folder);
        return;
    }
    for (Index = 0; Index < Records; ++Index)
    {
        Offset = (size_t)Index * 8;
        sprintf(Data + Offset, "%06u\r\n", Records - Index);
        sprintf(Expected + Offset, "%06u\r\n", Index + 1);
    }
    WriteBytes(L"input.txt", Data, Size);
    Result = RunTool(L"sort", L"/L C input.txt /O output.txt", NULL);
    ok(!Result, "sort returned %lu\n", Result);
    ok(!OutputLength, "sort wrote %lu bytes to stdout\n", OutputLength);
    ok(!Errors[0], "sort reported '%s'\n", Errors);
    Read = ReadBytes(L"output.txt", Data, sizeof(Data));
    ok(Read == Size, "sort wrote %lu bytes, expected %u\n", Read, Size);
    ok(Read == Size && !memcmp(Data, Expected, Size), "Output differs across the 64 KiB boundary\n");
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
