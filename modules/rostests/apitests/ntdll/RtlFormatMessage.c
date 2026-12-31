/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the layout of formatted messages and their continuation in a larger buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CONTEXT_CONTINUE 0x1
#define CONTEXT_NEW_LINE 0x2
#define NO_SPACE ((SIZE_T)-1)

typedef struct _MESSAGE_CONTEXT
{
    ULONG Flags;
    ULONG Column;
    SIZE_T SourceIndex;
    SIZE_T OutputIndex;
    SIZE_T SpaceIndex;
    va_list Arguments;
} MESSAGE_CONTEXT;

typedef NTSTATUS (NTAPI *PFN_FORMAT_MESSAGE_EX)(PCWSTR, ULONG, BOOLEAN, BOOLEAN, BOOLEAN, va_list *, PWSTR, ULONG, PULONG, MESSAGE_CONTEXT *);

NTSYSAPI NTSTATUS NTAPI RtlFormatMessage(PCWSTR, ULONG, BOOLEAN, BOOLEAN, BOOLEAN, va_list *, PWSTR, ULONG, PULONG);

static PFN_FORMAT_MESSAGE_EX pRtlFormatMessageEx;

static ULONG_PTR Inserts[] = { 3, 4, (ULONG_PTR)L"str", (ULONG_PTR)"ansi", 7, 6 };

static const struct
{
    PCWSTR Message;
    ULONG Width;
    BOOLEAN IgnoreInserts;
    NTSTATUS Status;
    PCWSTR Expected;
} Texts[] =
{
    { L"", 0, FALSE, STATUS_SUCCESS, L"" },
    { L"a%", 0, FALSE, STATUS_INVALID_PARAMETER },
    { L"x%0y", 0, FALSE, STATUS_SUCCESS, L"x" },

    /* Both orders of a pair are one line end, and a space when lines are wrapped */
    { L"a\nb\rc\r\nd\n\re", 0, FALSE, STATUS_SUCCESS, L"a\r\nb\r\nc\r\nd\r\ne" },
    { L"\r\n\r\n\n\r\r", 0, FALSE, STATUS_SUCCESS, L"\r\n\r\n\r\n\r\n" },
    { L"a\nb\rc\r\nd\n\re", 40, FALSE, STATUS_SUCCESS, L"a b c d e" },

    /* Escapes */
    { L"a%tb%nc%rd%!%.%%", 0, FALSE, STATUS_SUCCESS, L"a\tb\r\nc\rd!.%" },
    { L"a%bb% c", 0, FALSE, STATUS_SUCCESS, L"a b c" },
    { L"%\r\n", 0, FALSE, STATUS_SUCCESS, L"\r\r\n" },

    /* Wrapping */
    { L"hello world foo", 8, FALSE, STATUS_SUCCESS, L"hello\r\nworld\r\nfoo" },
    { L"hello world foo", MAXULONG, FALSE, STATUS_SUCCESS, L"hello world foo" },
    { L"abcdefgh", 3, FALSE, STATUS_SUCCESS, L"abc\r\ndef\r\ngh" },
    { L"aa   bb", 4, FALSE, STATUS_SUCCESS, L"aa\r\n bb" },

    /* A soft space can be broken, a hard one cannot */
    { L"aa%bbb", 5, FALSE, STATUS_SUCCESS, L"aa\r\nbb" },
    { L"aa% bb", 5, FALSE, STATUS_SUCCESS, L"aa bb\r\n" },

    /* A tab ends one column behind the next multiple of eight */
    { L"a%tbc", 9, FALSE, STATUS_SUCCESS, L"a\r\nbc" },
    { L"a%tbc", 10, FALSE, STATUS_SUCCESS, L"a\r\nbc" },
    { L"a%tbc", 12, FALSE, STATUS_SUCCESS, L"a\tbc" },

    /* Inserts */
    { L"%1!d!%2!04x!|%3|%3!-5.2s!|", 0, FALSE, STATUS_SUCCESS, L"30004|str|st   |" },
    { L"%4!hs!|%4!S!|%3!ls!|%3!ws!", 0, FALSE, STATUS_SUCCESS, L"ansi|ansi|str|str" },
    { L"%1!d!!", 0, FALSE, STATUS_SUCCESS, L"3!" },
    { L"%1!d", 0, FALSE, STATUS_INVALID_PARAMETER },
    { L"%1!***d!", 0, FALSE, STATUS_INVALID_PARAMETER },
    { L"%1!00000000000000000000000000000d!", 0, FALSE, STATUS_SUCCESS, L"3" },
    { L"%1!000000000000000000000000000000d!", 0, FALSE, STATUS_INVALID_PARAMETER },

    /* Ignored inserts stay in one piece and lose the default format */
    { L"%3!s!|%1!d!|%2|%t%n%%", 0, TRUE, STATUS_SUCCESS, L"%3|%1!d!|%2|\t\r\n%%" },
    { L"%!%.% ", 0, TRUE, STATUS_SUCCESS, L"%!%.% " },
    { L"ab%1!-6d!cd", 4, TRUE, STATUS_SUCCESS, L"ab%1!-6d!\r\ncd" },
    { L"%1!d", 0, TRUE, STATUS_INVALID_PARAMETER },
};

static
NTSTATUS
CDECL
FormatList(
    _In_ PCWSTR Message,
    _Out_writes_bytes_(Size) PWSTR Buffer,
    _In_ ULONG Size,
    _Out_opt_ PULONG ReturnLength,
    ...)
{
    NTSTATUS Status;
    va_list Arguments;

    va_start(Arguments, ReturnLength);
    Status = RtlFormatMessage(Message, 0, FALSE, FALSE, FALSE, &Arguments, Buffer, Size, ReturnLength);
    va_end(Arguments);
    return Status;
}

static
VOID
TestTexts(VOID)
{
    WCHAR Buffer[100];
    NTSTATUS Status;
    ULONG Length;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Texts); i++)
    {
        RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
        Length = 0x1234;
        Status = RtlFormatMessage(Texts[i].Message, Texts[i].Width, Texts[i].IgnoreInserts, FALSE, TRUE,
                                  (va_list *)Inserts, Buffer, sizeof(Buffer), &Length);
        ok(Status == Texts[i].Status, "%lu: Status 0x%lx\n", i, Status);
        if (!NT_SUCCESS(Texts[i].Status))
        {
            ok(Length == 0x1234, "%lu: Length 0x%lx\n", i, Length);
            continue;
        }

        if (!NT_SUCCESS(Status))
            continue;

        ok(!wcscmp(Buffer, Texts[i].Expected), "%lu: got '%ls'\n", i, Buffer);
        ok(Length == (wcslen(Texts[i].Expected) + 1) * sizeof(WCHAR), "%lu: Length %lu\n", i, Length);
    }
}

static
VOID
TestArguments(VOID)
{
    WCHAR Buffer[100];
    NTSTATUS Status;
    ULONG Length;

    /* The value a star reads takes the place of the next argument */
    Status = RtlFormatMessage(L"%1!*d!|", 0, FALSE, FALSE, TRUE, (va_list *)Inserts, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, L"  4|"), "got '%ls'\n", Buffer);

    Status = FormatList(L"%2!d! %1!d! %3!s!", Buffer, sizeof(Buffer), &Length, 3, 4, L"str");
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, L"4 3 str"), "got '%ls'\n", Buffer);

    Status = RtlFormatMessage(L"%4 %3!S!", 0, FALSE, TRUE, TRUE, (va_list *)Inserts, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, L"ansi str"), "got '%ls'\n", Buffer);

    Status = RtlFormatMessage(L"%1", 0, FALSE, FALSE, TRUE, NULL, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = RtlFormatMessage(L"%1!d!", 0, TRUE, FALSE, TRUE, NULL, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, L"%1!d!"), "got '%ls'\n", Buffer);
}

static
VOID
TestSizes(VOID)
{
    WCHAR Buffer[20];
    NTSTATUS Status;
    ULONG Length;
    ULONG Size;

    for (Size = 0; Size < 16; Size++)
    {
        RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
        Length = 0x1234;
        Status = RtlFormatMessage(L"abc%n%1!d!", 0, FALSE, FALSE, TRUE, (va_list *)Inserts, Buffer, Size, &Length);
        ok(Status == (Size < 14 ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS), "%lu: Status 0x%lx\n", Size, Status);
        ok(Length == (Size < 14 ? 0x1234 : 14), "%lu: Length 0x%lx\n", Size, Length);
        ok(Buffer[Size / sizeof(WCHAR)] == 0x5555, "%lu: written past the end\n", Size);

        /* What fits is there, a line end is never split */
        if (Size >= 6)
            ok(!wcsncmp(Buffer, L"abc", 3), "%lu: wrong text\n", Size);
        if (Size == 8)
            ok(Buffer[3] == 0x5555, "%lu: Buffer[3] 0x%x\n", Size, Buffer[3]);
        if (Size >= 10)
            ok(Buffer[3] == L'\r' && Buffer[4] == L'\n', "%lu: no line end\n", Size);
    }

    Status = RtlFormatMessage(L"abc", 0, FALSE, FALSE, TRUE, NULL, Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, L"abc"), "got '%ls'\n", Buffer);
}

static
VOID
TestContinuation(
    _In_ ULONG Width)
{
    static const PCWSTR Expected[] = { L"hello 3 world 4 end", L"hello 3\r\nworld 4\r\nend" };
    static const WCHAR Message[] = L"hello %1!d! world %2!d! end";
    PCWSTR Text = Expected[Width != 0];
    MESSAGE_CONTEXT Context;
    WCHAR Buffer[40];
    NTSTATUS Status;
    ULONG Length;
    ULONG Calls;
    ULONG Size;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
    Length = 0x1234;

    /* The buffer grows by one character for each call, the text goes on where it stopped */
    Status = STATUS_BUFFER_OVERFLOW;
    for (Size = 0, Calls = 0; Status == STATUS_BUFFER_OVERFLOW && Size < sizeof(Buffer); Size += sizeof(WCHAR), Calls++)
    {
        Status = pRtlFormatMessageEx(Message, Width, FALSE, FALSE, TRUE, (va_list *)Inserts, Buffer, Size, &Length, &Context);
        if (Status != STATUS_BUFFER_OVERFLOW)
            break;

        ok((Context.Flags & CONTEXT_CONTINUE) != 0, "%lu %lu: Flags 0x%lx\n", Width, Size, Context.Flags);
        ok(Context.OutputIndex <= Size / sizeof(WCHAR), "%lu %lu: OutputIndex %Iu\n", Width, Size,
           (size_t)Context.OutputIndex);
        ok(Context.SourceIndex <= wcslen(Message), "%lu %lu: SourceIndex %Iu\n", Width, Size,
           (size_t)Context.SourceIndex);
        ok(Length == 0x1234, "%lu %lu: Length 0x%lx\n", Width, Size, Length);
    }

    ok(Status == STATUS_SUCCESS, "%lu: Status 0x%lx\n", Width, Status);
    ok(Calls == wcslen(Text) + 1, "%lu: %lu calls\n", Width, Calls);
    ok(Context.Flags == 0, "%lu: Flags 0x%lx\n", Width, Context.Flags);
    ok(Length == (wcslen(Text) + 1) * sizeof(WCHAR), "%lu: Length %lu\n", Width, Length);
    Buffer[RTL_NUMBER_OF(Buffer) - 1] = UNICODE_NULL;
    ok(!wcscmp(Buffer, Text), "%lu: got '%ls'\n", Width, Buffer);
}

static
VOID
TestContext(VOID)
{
    MESSAGE_CONTEXT Context;
    WCHAR Buffer[40];
    NTSTATUS Status;
    ULONG Length;

    RtlZeroMemory(&Context, sizeof(Context));
    Status = pRtlFormatMessageEx(L"hello %1!d! world", 0, FALSE, FALSE, TRUE, (va_list *)Inserts, Buffer, 9 * sizeof(WCHAR), &Length, &Context);
    ok(Status == STATUS_BUFFER_OVERFLOW, "Status 0x%lx\n", Status);
    ok(Context.Flags == CONTEXT_CONTINUE, "Flags 0x%lx\n", Context.Flags);
    ok(Context.Column == 9, "Column %lu\n", Context.Column);
    ok(Context.SourceIndex == 13, "SourceIndex %Iu\n", (size_t)Context.SourceIndex);
    ok(Context.OutputIndex == 9, "OutputIndex %Iu\n", (size_t)Context.OutputIndex);
    ok(Context.SpaceIndex == 7, "SpaceIndex %Iu\n", (size_t)Context.SpaceIndex);

    /* The line break that did not fit is still to be done */
    RtlZeroMemory(&Context, sizeof(Context));
    Status = pRtlFormatMessageEx(L"abcdef", 3, FALSE, FALSE, TRUE, NULL, Buffer, 4 * sizeof(WCHAR), &Length, &Context);
    ok(Status == STATUS_BUFFER_OVERFLOW, "Status 0x%lx\n", Status);
    ok(Context.Flags == (CONTEXT_CONTINUE | CONTEXT_NEW_LINE), "Flags 0x%lx\n", Context.Flags);
    ok(Context.Column == 3, "Column %lu\n", Context.Column);
    ok(Context.SourceIndex == 3, "SourceIndex %Iu\n", (size_t)Context.SourceIndex);
    ok(Context.OutputIndex == 3, "OutputIndex %Iu\n", (size_t)Context.OutputIndex);
    ok(Context.SpaceIndex == NO_SPACE, "SpaceIndex %Iu\n", (size_t)Context.SpaceIndex);

    /* Nothing is kept for a message that is wrong or complete */
    RtlZeroMemory(&Context, sizeof(Context));
    Status = pRtlFormatMessageEx(L"abc%", 0, FALSE, FALSE, TRUE, NULL, Buffer, sizeof(Buffer), &Length, &Context);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    ok(Context.Flags == 0 && Context.SourceIndex == 0 && Context.OutputIndex == 0, "Flags 0x%lx\n", Context.Flags);
}

static
VOID
TestInsertNumbers(VOID)
{
    static const struct
    {
        PCWSTR Message;
        PCWSTR Expected;
        PCWSTR Ignored;
    } Tests[] =
    {
        { L"%99!d!", L"99", L"%99!d!" },
        { L"%100!d!", L"100", L"%100!d!" },
        { L"%1!d!%200!d!0", L"12000", L"%1!d!%200!d!0" },
        { L"%200!d!%1!d!", L"2001", L"%200!d!%1!d!" },
        { L"%201!d!", NULL, L"%201!d!" },
        { L"%999!d!", NULL, L"%999!d!" },
        { L"%1000!d!", NULL, NULL },
        { L"%1234", NULL, NULL },
        { L"%200!*d!", NULL, L"%200!*d!" },
        { L"%199!*.*d!", NULL, L"%199!*.*d!" },
        { L"%199!d!%1!*d!", L"199200", L"%199!d!%1!*d!" },
    };
    static WCHAR Message[1300];
    static WCHAR Buffer[1300];
    static WCHAR Expected[1300];
    ULONG_PTR Values[210];
    va_list List;
    NTSTATUS Status;
    ULONG Length;
    ULONG Mode;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
        Values[i] = i + 1;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        for (Mode = 0; Mode < 3; Mode++)
        {
            PCWSTR Text = (Mode == 2) ? Tests[i].Ignored : Tests[i].Expected;

            RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
            Length = 0x1234;
            List = (va_list)Values;
            Status = RtlFormatMessage(Tests[i].Message, 0, Mode == 2, FALSE, Mode != 1,
                                      (Mode == 1) ? &List : (va_list *)Values, Buffer, sizeof(Buffer), &Length);
            ok(Status == (Text ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "%lu %lu: Status 0x%lx\n", i, Mode, Status);
            if (Text && NT_SUCCESS(Status))
                ok(!wcscmp(Buffer, Text), "%lu %lu: got '%ls'\n", i, Mode, Buffer);
            else if (!Text)
                ok(Length == 0x1234, "%lu %lu: Length %lu\n", i, Mode, Length);
        }
    }

    /* Every width takes one more value of the list, also after the last insert that has a number */
    for (i = 0; i < 206; i++)
    {
        wcscat(Message, L"%1!*d!");
        _snwprintf(Expected + wcslen(Expected), 5, L"%lu", i + 2);
    }
    List = (va_list)Values;
    Status = RtlFormatMessage(Message, 0, FALSE, FALSE, FALSE, &List, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(!wcscmp(Buffer, Expected), "got '%ls'\n", Buffer);
    ok(Length == (wcslen(Expected) + 1) * sizeof(WCHAR), "Length %lu\n", Length);
}

static
VOID
TestFindMessage(VOID)
{
    PVOID Ntdll = GetModuleHandleW(L"ntdll.dll");
    PMESSAGE_RESOURCE_ENTRY Kept = (PMESSAGE_RESOURCE_ENTRY)(ULONG_PTR)0x55;
    PMESSAGE_RESOURCE_ENTRY First;
    PMESSAGE_RESOURCE_ENTRY Entry;
    NTSTATUS Status;

    First = Kept;
    Status = RtlFindMessage(Ntdll, 11, 0, STATUS_WAIT_0, &First);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    Entry = Kept;
    Status = RtlFindMessage(Ntdll, 11, 0, STATUS_WAIT_1, &Entry);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    if (First != Kept && Entry != Kept)
    {
        ok(First->Flags == MESSAGE_RESOURCE_UNICODE, "Flags 0x%x\n", First->Flags);
        ok(!wcsncmp((PWSTR)First->Text, L"STATUS_SUCCESS", 14), "got '%ls'\n", (PWSTR)First->Text);
        ok((PUCHAR)Entry == (PUCHAR)First + First->Length, "First %p, Entry %p\n", First, Entry);
    }

    Entry = Kept;
    Status = RtlFindMessage(Ntdll, 11, 0, 5, &Entry);
    ok(Status == STATUS_MESSAGE_NOT_FOUND, "Status 0x%lx\n", Status);
    Status = RtlFindMessage(Ntdll, 11, 0, MAXULONG, &Entry);
    ok(Status == STATUS_MESSAGE_NOT_FOUND, "Status 0x%lx\n", Status);
    Status = RtlFindMessage(Ntdll, 11, 0x40c, STATUS_WAIT_0, &Entry);
    ok(Status == STATUS_RESOURCE_LANG_NOT_FOUND, "Status 0x%lx\n", Status);
    Status = RtlFindMessage(Ntdll, 12, 0, STATUS_WAIT_0, &Entry);
    ok(Status == STATUS_RESOURCE_TYPE_NOT_FOUND, "Status 0x%lx\n", Status);
    Status = RtlFindMessage(NULL, 11, 0, STATUS_WAIT_0, &Entry);
    ok(Status == STATUS_RESOURCE_DATA_NOT_FOUND, "Status 0x%lx\n", Status);
    ok(Entry == Kept, "Entry %p\n", Entry);
}

START_TEST(RtlFormatMessage)
{
    pRtlFormatMessageEx = (PFN_FORMAT_MESSAGE_EX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlFormatMessageEx");

    TestTexts();
    TestArguments();
    TestSizes();
    TestInsertNumbers();
    TestFindMessage();

    if (pRtlFormatMessageEx == NULL)
    {
        skip("No RtlFormatMessageEx\n");
        return;
    }

    TestContinuation(0);
    TestContinuation(10);
    TestContext();
}
