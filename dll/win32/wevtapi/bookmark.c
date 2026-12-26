/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bookmarks that remember an event of a query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "bookmark.h"
#include "tagreader.h"
#include "textwriter.h"

#define NDEBUG
#include <libernt/debug.h>

#define NO_RECORD_ID (-1)

typedef struct _BOOKMARK_ENTRY
{
    struct _BOOKMARK_ENTRY *Next;
    INT64 RecordId;
    BOOL Current;
    WCHAR Channel[ANYSIZE_ARRAY];
} BOOKMARK_ENTRY, *PBOOKMARK_ENTRY;

struct _BOOKMARK
{
    LONG References;
    BOOL Backward;
    PBOOKMARK_ENTRY Entries;
};

typedef struct _BOOKMARK_ATTRIBUTES
{
    BOOL HasDirection;
    BOOL Backward;
    PWSTR Channel;
    BOOL HasRecordId;
    INT64 RecordId;
    BOOL HasCurrent;
    BOOL Current;
} BOOKMARK_ATTRIBUTES, *PBOOKMARK_ATTRIBUTES;

DWORD
CreateBookmark(
    _In_ BOOL Backward,
    _Outptr_ PBOOKMARK *Bookmark)
{
    *Bookmark = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(**Bookmark));
    if (*Bookmark == NULL)
        return ERROR_OUTOFMEMORY;
    (*Bookmark)->References = 1;
    (*Bookmark)->Backward = Backward;
    return ERROR_SUCCESS;
}

PBOOKMARK
ReferenceBookmark(
    _In_ PBOOKMARK Bookmark)
{
    const LONG References = InterlockedIncrement(&Bookmark->References);

    ASSERT(References > 1);
    DBG_UNREFERENCED_LOCAL_VARIABLE(References);
    return Bookmark;
}

VOID
ReleaseBookmark(
    _In_opt_ PBOOKMARK Bookmark)
{
    PBOOKMARK_ENTRY Entry;
    LONG References;

    if (Bookmark == NULL)
        return;
    References = InterlockedDecrement(&Bookmark->References);
    ASSERT(References >= 0);
    if (References != 0)
        return;
    while ((Entry = Bookmark->Entries) != NULL)
    {
        Bookmark->Entries = Entry->Next;
        HeapFree(GetProcessHeap(), 0, Entry);
    }
    HeapFree(GetProcessHeap(), 0, Bookmark);
}

DWORD
AddBookmarkEntry(
    _Inout_ PBOOKMARK Bookmark,
    _In_ PCWSTR Channel,
    _In_ INT64 RecordId,
    _In_ BOOL Current)
{
    const SIZE_T Size = (wcslen(Channel) + 1) * sizeof(WCHAR);
    PBOOKMARK_ENTRY Entry, *Link;

    ASSERT(Bookmark->References == 1);

    for (Link = &Bookmark->Entries; *Link != NULL; Link = &(*Link)->Next)
    {
        if (Current && (*Link)->Current)
            return ERROR_INVALID_PARAMETER;
    }
    Entry = HeapAlloc(GetProcessHeap(), 0, FIELD_OFFSET(BOOKMARK_ENTRY, Channel) + Size);
    if (Entry == NULL)
        return ERROR_OUTOFMEMORY;
    Entry->Next = NULL;
    Entry->RecordId = RecordId;
    Entry->Current = Current;
    CopyMemory(Entry->Channel, Channel, Size);
    *Link = Entry;
    return ERROR_SUCCESS;
}

BOOL
BookmarkHasCurrent(
    _In_ const BOOKMARK *Bookmark)
{
    const BOOKMARK_ENTRY *Entry;

    for (Entry = Bookmark->Entries; Entry != NULL && !Entry->Current; Entry = Entry->Next)
        ;
    return Entry != NULL;
}

BOOL
FindBookmarkEntry(
    _In_ const BOOKMARK *Bookmark,
    _In_ PCWSTR Channel,
    _In_ BOOL Current,
    _Out_ PINT64 RecordId)
{
    const BOOKMARK_ENTRY *Entry;

    *RecordId = NO_RECORD_ID;
    for (Entry = Bookmark->Entries; Entry != NULL; Entry = Entry->Next)
    {
        if (Entry->Current == Current && _wcsicmp(Entry->Channel, Channel) == 0)
        {
            *RecordId = Entry->RecordId;
            return TRUE;
        }
    }
    return FALSE;
}

static DWORD
CheckValue(PCWSTR Value, ULONG Length)
{
    PWSTR Decoded;
    DWORD Error;
    ULONG i;

    for (i = 0; i < Length && Value[i] != L'&' && Value[i] != L'<'; i++)
        ;
    if (i == Length)
        return ERROR_SUCCESS;
    if (Value[i] == L'<')
        return ERROR_EVT_MALFORMED_XML_TEXT;
    Error = DecodeTagText(Value, Length, &Decoded);
    if (Decoded != NULL)
        HeapFree(GetProcessHeap(), 0, Decoded);
    return Error == ERROR_EVT_MALFORMED_XML_TEXT || Error == ERROR_OUTOFMEMORY ? Error : ERROR_INVALID_PARAMETER;
}

static BOOL
IsValue(PCWSTR Value, ULONG Length, PCWSTR Expected)
{
    return wcslen(Expected) == Length && _wcsnicmp(Value, Expected, Length) == 0;
}

static DWORD
ReadRecordId(PCWSTR Value, ULONG Length, PINT64 RecordId)
{
    ULONGLONG Limit = _I64_MAX, Number = 0;
    BOOL Negative = FALSE;
    ULONG i = 0, Start, Digit;

    while (i < Length && IsTagSpace(Value[i]))
        i++;
    if (i < Length && Value[i] == L'-')
    {
        Negative = TRUE;
        Limit++;
        i++;
    }
    for (Start = i; i < Length && Value[i] >= L'0' && Value[i] <= L'9'; i++)
    {
        Digit = Value[i] - L'0';
        if (Number > (Limit - Digit) / 10)
            return ERROR_INVALID_PARAMETER;
        Number = Number * 10 + Digit;
    }
    if (i == Start)
        return ERROR_INVALID_PARAMETER;
    *RecordId = (INT64)(Negative ? 0 - Number : Number);
    return ERROR_SUCCESS;
}

static DWORD
SetListAttribute(PBOOKMARK_ATTRIBUTES Attributes, PCWSTR Name, ULONG NameLength, PCWSTR Value, ULONG ValueLength)
{
    if (!IsTagName(Name, NameLength, L"Direction") || Attributes->HasDirection)
        return ERROR_INVALID_PARAMETER;
    Attributes->HasDirection = TRUE;
    Attributes->Backward = IsValue(Value, ValueLength, L"backward");
    return Attributes->Backward || IsValue(Value, ValueLength, L"forward") ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

static DWORD
SetEntryAttribute(PBOOKMARK_ATTRIBUTES Attributes, PCWSTR Name, ULONG NameLength, PCWSTR Value, ULONG ValueLength)
{
    if (IsTagName(Name, NameLength, L"Channel") && Attributes->Channel == NULL)
    {
        Attributes->Channel = CopyTagText(Value, ValueLength);
        return Attributes->Channel != NULL ? ERROR_SUCCESS : ERROR_OUTOFMEMORY;
    }
    if (IsTagName(Name, NameLength, L"RecordId") && !Attributes->HasRecordId)
    {
        Attributes->HasRecordId = TRUE;
        return ReadRecordId(Value, ValueLength, &Attributes->RecordId);
    }
    if (IsTagName(Name, NameLength, L"IsCurrent") && !Attributes->HasCurrent)
    {
        Attributes->HasCurrent = TRUE;
        Attributes->Current = IsValue(Value, ValueLength, L"true") || IsValue(Value, ValueLength, L"1");
        if (Attributes->Current || IsValue(Value, ValueLength, L"false") || IsValue(Value, ValueLength, L"0"))
            return ERROR_SUCCESS;
    }
    return ERROR_INVALID_PARAMETER;
}

static DWORD
SetBookmarkAttribute(
    _In_ const TAG *Tag,
    _Inout_opt_ PVOID Context,
    _In_reads_(NameLength) PCWSTR Name,
    _In_ ULONG NameLength,
    _In_reads_(ValueLength) PCWSTR Value,
    _In_ ULONG ValueLength)
{
    const DWORD Error = CheckValue(Value, ValueLength);

    ASSERT(Context != NULL);

    if (Error != ERROR_SUCCESS)
        return Error;
    if (IsTagName(Tag->Name, Tag->Length, L"BookmarkList"))
        return SetListAttribute(Context, Name, NameLength, Value, ValueLength);
    if (IsTagName(Tag->Name, Tag->Length, L"Bookmark"))
        return SetEntryAttribute(Context, Name, NameLength, Value, ValueLength);
    return ERROR_INVALID_PARAMETER;
}

static DWORD
ReadEntry(PTAG_READER Reader, PBOOKMARK Bookmark, PBOOL Closed)
{
    BOOKMARK_ATTRIBUTES Attributes = { 0 };
    DWORD Error;
    TAG Tag;

    Attributes.RecordId = NO_RECORD_ID;
    Error = ReadTag(Reader, &Tag, &Attributes);
    if (Error == ERROR_SUCCESS && Tag.Kind == TagClose)
    {
        *Closed = TRUE;
        Error = CheckCloseTag(&Tag, L"BookmarkList");
    }
    else if (Error == ERROR_SUCCESS)
    {
        if (Tag.Kind == TagEmpty && IsTagName(Tag.Name, Tag.Length, L"Bookmark"))
            Error = AddBookmarkEntry(Bookmark, Attributes.Channel != NULL ? Attributes.Channel : L"",
                                     Attributes.RecordId, Attributes.Current);
        else
            Error = ERROR_INVALID_PARAMETER;
    }
    if (Attributes.Channel != NULL)
        HeapFree(GetProcessHeap(), 0, Attributes.Channel);
    return Error;
}

DWORD
ParseBookmark(
    _In_ PCWSTR Text,
    _Outptr_ PBOOKMARK *Bookmark)
{
    TAG_READER Reader = { Text, ERROR_EVT_MALFORMED_XML_TEXT, SetBookmarkAttribute };
    BOOKMARK_ATTRIBUTES Attributes = { 0 };
    BOOL Closed = FALSE;
    PBOOKMARK New;
    DWORD Error;
    TAG Tag;

    *Bookmark = NULL;
    Error = ReadFirstTag(&Reader, &Tag, &Attributes);
    if (Attributes.Channel != NULL)
        HeapFree(GetProcessHeap(), 0, Attributes.Channel);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Tag.Kind != TagOpen || !IsTagName(Tag.Name, Tag.Length, L"BookmarkList"))
        return Tag.Kind == TagClose ? ERROR_EVT_MALFORMED_XML_TEXT : ERROR_INVALID_PARAMETER;
    Error = CreateBookmark(Attributes.Backward, &New);
    if (Error != ERROR_SUCCESS)
        return Error;
    Reader.Unexpected = ERROR_INVALID_PARAMETER;
    while (Error == ERROR_SUCCESS && !Closed)
        Error = ReadEntry(&Reader, New, &Closed);
    if (Error == ERROR_SUCCESS)
        Error = CheckLastTag(&Reader);
    if (Error != ERROR_SUCCESS)
    {
        ReleaseBookmark(New);
        return Error;
    }
    *Bookmark = New;
    return ERROR_SUCCESS;
}

DWORD
RenderBookmark(
    _In_ const BOOKMARK *Bookmark,
    _Outptr_ PWSTR *Text)
{
    TEXT_WRITER Writer = { 0 };
    const BOOKMARK_ENTRY *Entry;
    WCHAR Number[24];

    AppendText(&Writer, Bookmark->Backward ? L"<BookmarkList Direction='backward'>\r\n" : L"<BookmarkList>\r\n");
    for (Entry = Bookmark->Entries; Entry != NULL; Entry = Entry->Next)
    {
        AppendText(&Writer, L"  <Bookmark Channel='");
        AppendEscaped(&Writer, Entry->Channel, TRUE);
        swprintf(Number, ARRAYSIZE(Number), L"%I64d", Entry->RecordId);
        AppendText(&Writer, L"' RecordId='");
        AppendText(&Writer, Number);
        AppendText(&Writer, Entry->Current ? L"' IsCurrent='true'/>\r\n" : L"'/>\r\n");
    }
    AppendText(&Writer, L"</BookmarkList>");
    if (Writer.Error != ERROR_SUCCESS && Writer.Text != NULL)
        HeapFree(GetProcessHeap(), 0, Writer.Text);
    *Text = Writer.Error == ERROR_SUCCESS ? Writer.Text : NULL;
    return Writer.Error;
}
