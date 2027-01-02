/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PnP device text references and legacy property reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include <libernt/devtext.h>
#define NDEBUG
#include <debug.h>

static PWSTR
PiBuildTextReference(PCWSTR Image, PCUNICODE_STRING Message, PCWSTR Digits, PCWSTR Arguments)
{
    UNICODE_STRING Number;
    ULONG Size;
    NTSTATUS Status;
    PWSTR Text;

    ASSERT(Image != NULL);
    ASSERT(Message->Length % sizeof(WCHAR) == 0);
    ASSERT(Message->Length <= Message->MaximumLength);
    ASSERT(Digits != NULL);
    Number.Buffer = (PWSTR)Digits;
    Number.MaximumLength = Number.Length = (USHORT)((Arguments ? (SIZE_T)(Arguments - Digits - 1) : wcslen(Digits)) * sizeof(WCHAR));
    Size = LntTextBytes(4 + wcslen(Image) + (Message->Length + Number.Length) / sizeof(WCHAR) +
                        (Arguments ? wcslen(Arguments) + 3 : 0), MAXUSHORT);
    if (!Size)
        return NULL;
    Text = ExAllocatePoolWithTag(PagedPool, Size, TAG_IO_NAME);
    if (!Text)
        return NULL;
    Status = RtlStringCbPrintfW(Text, Size, L"@%ls,#%wZ;%wZ%ls%ls%ls", Image, &Number, Message,
                                Arguments ? L";(" : L"", Arguments ? Arguments : L"", Arguments ? L")" : L"");
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Text, TAG_IO_NAME);
        return NULL;
    }
    ASSERT(Text[Size / sizeof(WCHAR) - 1] == UNICODE_NULL);
    return Text;
}

static PWSTR
PiReadDriverMessage(PDRIVER_OBJECT Driver, PCWSTR Image, ULONG Id, PCWSTR Digits, PCWSTR Arguments)
{
    PMESSAGE_RESOURCE_ENTRY Entry;
    UNICODE_STRING Message;
    ANSI_STRING Ansi;
    NTSTATUS Status;
    PWSTR Text;
    ULONG Size;

    PAGED_CODE();
    ASSERT(Driver != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Driver->DriverStart)
        return NULL;
    Status = RtlFindMessage(Driver->DriverStart, (ULONG)(ULONG_PTR)RT_MESSAGETABLE, LANG_NEUTRAL, Id, &Entry);
    if (!NT_SUCCESS(Status) || Entry->Length <= FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text))
        return NULL;
    Size = Entry->Length - FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text);
    if (Entry->Flags & MESSAGE_RESOURCE_UNICODE)
    {
        Message.Buffer = (PWSTR)Entry->Text;
        Message.MaximumLength = (USHORT)(Size & ~1u);
        Message.Length = 0;
        while (Message.Length < Message.MaximumLength && Message.Buffer[Message.Length / sizeof(WCHAR)])
            Message.Length += sizeof(WCHAR);
    }
    else
    {
        Ansi.Buffer = (PCHAR)Entry->Text;
        Ansi.MaximumLength = (USHORT)Size;
        Ansi.Length = 0;
        while (Ansi.Length < Ansi.MaximumLength && Ansi.Buffer[Ansi.Length])
            ++Ansi.Length;
        if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(&Message, &Ansi, TRUE)))
            return NULL;
    }
    while (Message.Length && (Message.Buffer[Message.Length / sizeof(WCHAR) - 1] == L'\r' ||
                              Message.Buffer[Message.Length / sizeof(WCHAR) - 1] == L'\n'))
        Message.Length -= sizeof(WCHAR);
    Text = PiBuildTextReference(Image, &Message, Digits, Arguments);
    if (!(Entry->Flags & MESSAGE_RESOURCE_UNICODE))
        RtlFreeUnicodeString(&Message);
    return Text;
}

static PWSTR
PiServiceMessage(HANDLE Key, ULONG Id, PCWSTR Digits, PCWSTR Arguments)
{
    PKEY_VALUE_FULL_INFORMATION Information;
    UNICODE_STRING DriverName;
    PDRIVER_OBJECT Driver;
    PWSTR Image, Text = NULL;
    NTSTATUS Status;
    ULONG Length;

    ASSERT(Key != NULL);
    Status = IopGetRegistryValue(Key, L"ImagePath", &Information);
    if (!NT_SUCCESS(Status))
        return NULL;
    Image = (PWSTR)((PUCHAR)Information + Information->DataOffset);
    Length = Information->DataLength;
    if ((Information->Type == REG_SZ || Information->Type == REG_EXPAND_SZ) &&
        Length >= 2 * sizeof(WCHAR) && Length <= MAXUSHORT && !(Length % sizeof(WCHAR)) &&
        Image[0] && !Image[Length / sizeof(WCHAR) - 1] &&
        NT_SUCCESS(IopGetDriverNames(Key, &DriverName, NULL)))
    {
        Status = IopReferenceDriverObject(&DriverName, &Driver);
        ExFreePoolWithTag(DriverName.Buffer, TAG_IO_DRIVER_NAME);
        if (NT_SUCCESS(Status))
        {
            Text = PiReadDriverMessage(Driver, Image, Id, Digits, Arguments);
            ObDereferenceObject(Driver);
        }
    }
    ExFreePool(Information);
    return Text;
}

static PWSTR
PiReferenceText(PWSTR Text)
{
    static const WCHAR Root[] = L"\\Registry\\Machine\\System\\";
    static const WCHAR Services[] = L"\\Services\\";
    UNICODE_STRING KeyName;
    PCWSTR Set, Service, Comma, Digits, Arguments;
    ULONG Id = 0, Count;
    PWSTR Result;
    HANDLE Key;

    if (_wcsnicmp(Text, Root, RTL_NUMBER_OF(Root) - 1))
        return NULL;
    Set = Text + RTL_NUMBER_OF(Root) - 1;
    if (!_wcsnicmp(Set, L"CurrentControlSet", 17))
        Service = Set + 17;
    else if (!_wcsnicmp(Set, L"ControlSet", 10) && LntTextNumber(Set + 10, 3, &Count) == 3)
        Service = Set + 13;
    else
        return NULL;
    if (_wcsnicmp(Service, Services, RTL_NUMBER_OF(Services) - 1))
        return NULL;
    Service += RTL_NUMBER_OF(Services) - 1;
    Comma = wcschr(Service, L',');
    if (!Comma || Comma == Service || wcschr(Service, L'\\'))
        return NULL;
    Digits = Comma + 1;
    Arguments = wcschr(Digits, L',');
    Count = Arguments ? (ULONG)(Arguments - Digits) : (ULONG)wcslen(Digits);
    if (LntTextNumber(Digits, Count, &Id) != Count)
        return NULL;
    KeyName.Buffer = Text;
    KeyName.MaximumLength = KeyName.Length = (USHORT)((Comma - Text) * sizeof(WCHAR));
    if (!NT_SUCCESS(IopOpenRegistryKeyEx(&Key, NULL, &KeyName, KEY_QUERY_VALUE)))
        return NULL;
    Result = PiServiceMessage(Key, Id, Digits, Arguments ? Arguments + 1 : NULL);
    ZwClose(Key);
    return Result;
}

DEVPROPTYPE
PiPrepareDeviceText(PWSTR *Text, PULONG Size)
{
    LNT_DEVICE_TEXT Ref;
    PWSTR Replacement;
    SIZE_T Count;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Text != NULL);
    ASSERT(*Text != NULL);
    ASSERT(Size != NULL);
    Count = wcslen(*Text);
    *Size = LntTextBytes(Count, MAXUSHORT);
    if (!*Size)
        return DEVPROP_TYPE_EMPTY;
    Replacement = PiReferenceText(*Text);
    if (Replacement)
    {
        ExFreePool(*Text);
        *Text = Replacement;
        *Size = LntTextBytes(wcslen(Replacement), MAXUSHORT);
        ASSERT(*Size != 0);
        return DEVPROP_TYPE_STRING_INDIRECT;
    }
    LntParseText(*Text, (ULONG)Count, &Ref);
    return Ref.Fallback ? DEVPROP_TYPE_STRING_INDIRECT : DEVPROP_TYPE_STRING;
}

DEVPROPTYPE
PiDeviceTextType(PCWSTR Text, ULONG Count)
{
    LNT_DEVICE_TEXT Ref;

    ASSERT(Text != NULL);
    return LntParseText(Text, Count, &Ref) ? DEVPROP_TYPE_STRING_INDIRECT : DEVPROP_TYPE_STRING;
}

NTSTATUS
PiReadDeviceText(PKEY_VALUE_FULL_INFORMATION Information, PVOID Buffer, PULONG Length)
{
    PCWSTR Text = (PCWSTR)((PUCHAR)Information + Information->DataOffset);
    ULONG Count = 0, Capacity = *Length, Size;
    LNT_DEVICE_TEXT Ref;

    PAGED_CODE();
    ASSERT(Information->Type == REG_SZ);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    while (Count < Information->DataLength / sizeof(WCHAR) && Text[Count])
        ++Count;
    LntParseText(Text, Count, &Ref);
    if (!Ref.Fallback)
    {
        *Length = Information->DataLength;
        if (Capacity < *Length)
            return STATUS_BUFFER_TOO_SMALL;
        if (Buffer && *Length)
            RtlCopyMemory(Buffer, Text, *Length);
        return STATUS_SUCCESS;
    }
    *Length = LntTextBytes(Count - (Ref.Fallback - Text), MAXULONG);
    Size = LntFormatText(&Ref, FALSE, NULL, 0);
    if (!Size || !*Length)
        return STATUS_INTEGER_OVERFLOW;
    if (Capacity < *Length)
        return STATUS_BUFFER_TOO_SMALL;
    if (Capacity < Size)
    {
        *Length = Size;
        return STATUS_BUFFER_TOO_SMALL;
    }
    if (Buffer && !LntFormatText(&Ref, FALSE, Buffer, Capacity))
        return STATUS_BUFFER_TOO_SMALL;
    return STATUS_SUCCESS;
}
