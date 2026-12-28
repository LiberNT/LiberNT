/*
 * PROJECT:     LiberNT Registry
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The keys with a 32-bit view of their own ("Registry Keys Affected by WOW64" documentation)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The keys below the classes that are redirected, the others are shared */
static __inline BOOLEAN
RegViewIsRedirectedClass(
    _In_ PCUNICODE_STRING Path)
{
    static const UNICODE_STRING Redirected[] =
    {
        RTL_CONSTANT_STRING(L"CLSID"),
        RTL_CONSTANT_STRING(L"DirectShow"),
        RTL_CONSTANT_STRING(L"Interface"),
        RTL_CONSTANT_STRING(L"Media Type"),
        RTL_CONSTANT_STRING(L"MediaFoundation"),
    };
    UNICODE_STRING Element = *Path;
    ULONG Index;

    Element.Length = 0;
    while (Element.Length < Path->Length && Path->Buffer[Element.Length / sizeof(WCHAR)] != L'\\')
        Element.Length += sizeof(WCHAR);

    for (Index = 0; Index < RTL_NUMBER_OF(Redirected); Index++)
    {
        if (RtlEqualUnicodeString(&Element, &Redirected[Index], TRUE)) return TRUE;
    }
    return FALSE;
}

/* The classes of a user: a hive of their own, or a key in the hive of the user */
static __inline BOOLEAN
RegViewIsUserClasses(
    _In_ PCUNICODE_STRING KeyName)
{
    static const UNICODE_STRING User = RTL_CONSTANT_STRING(L"\\REGISTRY\\USER\\");
    static const UNICODE_STRING Classes = RTL_CONSTANT_STRING(L"\\SOFTWARE\\Classes");
    static const UNICODE_STRING Suffix = RTL_CONSTANT_STRING(L"_Classes");
    const UNICODE_STRING *End = &Suffix;
    UNICODE_STRING Part;
    USHORT Offset;

    if (KeyName->Length <= User.Length) return FALSE;
    Part.Buffer = KeyName->Buffer;
    Part.Length = Part.MaximumLength = User.Length;
    if (!RtlEqualUnicodeString(&Part, &User, TRUE)) return FALSE;

    for (Offset = User.Length; Offset < KeyName->Length; Offset += sizeof(WCHAR))
    {
        if (KeyName->Buffer[Offset / sizeof(WCHAR)] != L'\\') continue;
        if (KeyName->Length - Offset != Classes.Length) return FALSE;
        End = &Classes;
        break;
    }
    if (KeyName->Length <= User.Length + End->Length) return FALSE;
    Part.Buffer = &KeyName->Buffer[(KeyName->Length - End->Length) / sizeof(WCHAR)];
    Part.Length = Part.MaximumLength = End->Length;
    return RtlEqualUnicodeString(&Part, End, TRUE);
}

/* Whether the 32-bit view looks Rest up in the Wow6432Node of the key with this full name. A key
   with that name below any other key is a key like every other */
static __inline BOOLEAN
RegViewEntersNode(
    _In_ PCUNICODE_STRING KeyName,
    _In_ PCUNICODE_STRING Rest)
{
    static const UNICODE_STRING Software = RTL_CONSTANT_STRING(L"\\REGISTRY\\MACHINE\\SOFTWARE");
    static const UNICODE_STRING Classes = RTL_CONSTANT_STRING(L"\\REGISTRY\\MACHINE\\SOFTWARE\\Classes");

    if (RtlEqualUnicodeString(KeyName, &Software, TRUE) || RtlEqualUnicodeString(KeyName, &Classes, TRUE)) return TRUE;
    return RegViewIsRedirectedClass(Rest) && RegViewIsUserClasses(KeyName);
}
