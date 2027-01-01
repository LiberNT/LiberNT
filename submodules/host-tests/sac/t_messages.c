/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver keeps every message of its table and expands the escapes in them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/message.c"
#include "sacstubs.h"

typedef struct _TEXT
{
    ULONG Id;
    PCWSTR Text;
    PCWSTR Expected;
} TEXT_CASE;

static const TEXT_CASE Texts[] =
{
    { 1, L"plain\r\n", L"plain\r\n" },
    { 2, L"50%%", L"50%" },
    { 3, L"one%\\two%\\", L"one\r\ntwo\r\n" },
    { 4, L"%rback", L"\rback" },
    { 5, L"a%bb", L"a b" },
    { 6, L"end%.%!", L"end.!" },
    { 7, L"cut%0 here\r\n", L"cut" },
    { 8, L"%0", L"" },
    { 9, L"%q%", L"q" },
    { 40, L"%%ws %%0", L"%ws %0" },
    { 199, L"%%%%%\\", L"%%\r\n" },
    { SAC_MAX_MESSAGES, L"last", L"last" },
};

static const TEXT_CASE *Table;
static ULONG TableLength;
static BOOLEAN HasNul;
static UCHAR *Resource;

NTSTATUS NTAPI RtlFindMessage(PVOID BaseAddress, ULONG Type, ULONG Language, ULONG MessageId,
                              PMESSAGE_RESOURCE_ENTRY *MessageResourceEntry)
{
    PMESSAGE_RESOURCE_ENTRY Entry;
    SIZE_T Length;
    ULONG i;

    HOST_CHECK(BaseAddress == &Table && Type == 11 && Language == 0);
    for (i = 0; i < TableLength; i++)
    {
        if (Table[i].Id != MessageId)
            continue;
        Length = (wcslen(Table[i].Text) + (HasNul ? 1 : 0)) * sizeof(WCHAR);
        free(Resource);
        Resource = malloc(FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text) + Length);
        Entry = (PMESSAGE_RESOURCE_ENTRY)Resource;
        Entry->Length = (USHORT)(FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text) + Length);
        Entry->Flags = MESSAGE_RESOURCE_UNICODE;
        memcpy(Entry->Text, Table[i].Text, Length);
        *MessageResourceEntry = Entry;
        return STATUS_SUCCESS;
    }
    return STATUS_MESSAGE_NOT_FOUND;
}

static NTSTATUS Load(const TEXT_CASE *Cases, ULONG Count, BOOLEAN WithTerminator, ULONG Fail)
{
    ResetStubs(Fail);
    Table = Cases;
    TableLength = Count;
    HasNul = WithTerminator;
    return PreloadGlobalMessageTable(&Table);
}

static VOID CheckTexts(BOOLEAN WithTerminator)
{
    ULONG i;

    HOST_CHECK(Load(Texts, RTL_NUMBER_OF(Texts), WithTerminator, 0) == STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Texts); i++)
    {
        PWCHAR Text = GetMessage(Texts[i].Id);

        HOST_CHECK_MSG(Text && !wcscmp(Text, Texts[i].Expected), "message %u has the wrong text", Texts[i].Id);
    }
    HOST_CHECK(Load(Texts, 0, TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Allocations == 0, "the loaded table was loaded again");
    Blocks = 1;
    HOST_CHECK(TearDownGlobalMessageTable() == STATUS_SUCCESS);
    HOST_CHECK(Blocks == 0 && GlobalMessageTable == NULL);
}

static VOID TerminatedTexts(VOID)
{
    CheckTexts(TRUE);
}

static VOID UnterminatedTexts(VOID)
{
    CheckTexts(FALSE);
}

static VOID LineCounts(VOID)
{
    HOST_CHECK(Load(Texts, RTL_NUMBER_OF(Texts), TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK(GetMessageLineCount(1) == 1);
    HOST_CHECK(GetMessageLineCount(2) == 0);
    HOST_CHECK(GetMessageLineCount(3) == 2);
    HOST_CHECK(GetMessageLineCount(8) == 0);
    TearDownGlobalMessageTable();
}

static VOID NoMessages(VOID)
{
    HOST_CHECK(Load(Texts, 0, TRUE, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Blocks == 0 && Allocations == 0);
}

static VOID MissingMessage(VOID)
{
    HOST_CHECK(Load(Texts, 3, TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK(GetMessage(4) == NULL);
    HOST_CHECK(GetMessageLineCount(4) == 0);
    TearDownGlobalMessageTable();
}

static VOID NoMemory(VOID)
{
    HOST_CHECK(Load(Texts, 3, TRUE, 1) == STATUS_NO_MEMORY);
    HOST_CHECK_MSG(GetMessage(1) == NULL, "a message without a table");
    HOST_CHECK(Load(Texts, 3, TRUE, 0) == STATUS_SUCCESS);
    HOST_CHECK(GetMessage(3) && !wcscmp(GetMessage(3), Texts[2].Expected));
    TearDownGlobalMessageTable();
}

static VOID AfterTearDown(VOID)
{
    HOST_CHECK(Load(Texts, 3, TRUE, 0) == STATUS_SUCCESS);
    TearDownGlobalMessageTable();
    HOST_CHECK_MSG(GetMessage(1) == NULL, "a message after the table was freed");
    HOST_CHECK(TearDownGlobalMessageTable() == STATUS_SUCCESS);
}

int main(void)
{
    TerminatedTexts();
    UnterminatedTexts();
    LineCounts();
    NoMessages();
    MissingMessage();
    NoMemory();
    AfterTearDown();
    free(Resource);
    return HOST_CHECK_DONE();
}
