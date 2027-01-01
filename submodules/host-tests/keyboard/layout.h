/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Type on a keyboard layout and check what comes out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostcheck.h>

#define PLAIN 0
#define SHIFT KBDSHIFT
#define CONTROL KBDCTRL
#define ALTGR (KBDCTRL | KBDALT)
#define NO_CHARACTER WCH_NONE
#define DEAD 0x10000

static UINT ModifiersOf(const KBDTABLES *Layout, UINT Vk)
{
    const VK_TO_BIT *Key;

    for (Key = Layout->pCharModifiers->pVkToBit; Key->Vk; Key++)
    {
        if (Key->Vk == Vk)
            return Key->ModBits;
    }
    return 0;
}

static const VK_TO_WCHARS1 *FindKey(const KBDTABLES *Layout, UINT Vk, const VK_TO_WCHAR_TABLE **Table)
{
    const VK_TO_WCHARS1 *Key;

    for (*Table = Layout->pVkToWcharTable; (*Table)->pVkToWchars; (*Table)++)
    {
        for (Key = (*Table)->pVkToWchars; Key->VirtualKey;
             Key = (const VK_TO_WCHARS1 *)((const BYTE *)Key + (*Table)->cbSize))
        {
            if (Key->VirtualKey == Vk && Vk != 0xFF)
                return Key;
        }
    }
    return NULL;
}

static UINT TypeKey(const KBDTABLES *Layout, UINT ScanCode, UINT Modifiers)
{
    const VK_TO_WCHAR_TABLE *Table;
    const VK_TO_WCHARS1 *Key;
    UINT Column;
    WCHAR Character;

    if (ScanCode >= Layout->bMaxVSCtoVK || Modifiers > Layout->pCharModifiers->wMaxModBits)
        return NO_CHARACTER;
    Column = Layout->pCharModifiers->ModNumber[Modifiers];
    Key = FindKey(Layout, (BYTE)Layout->pusVSCtoVK[ScanCode], &Table);
    if (!Key || Column == SHFT_INVALID || Column >= Table->nModifications)
        return NO_CHARACTER;
    Character = Key->wch[Column];
    if (Character != WCH_DEAD)
        return Character;
    Key = (const VK_TO_WCHARS1 *)((const BYTE *)Key + Table->cbSize);
    return Key->VirtualKey == 0xFF ? DEAD | Key->wch[Column] : NO_CHARACTER;
}

static UINT ComposeKey(const KBDTABLES *Layout, WCHAR Accent, WCHAR Character)
{
    const DEADKEY *Entry;

    for (Entry = Layout->pDeadKey; Entry && Entry->dwBoth; Entry++)
    {
        if (Entry->dwBoth == (DWORD)MAKELONG(Character, Accent))
            return Entry->uFlags & DKF_DEAD ? DEAD | Entry->wchComposed : Entry->wchComposed;
    }
    return 0;
}

static VOID CheckRow(const KBDTABLES *Layout, const char *Name, UINT Modifiers, UINT FirstScanCode, const WCHAR *Wanted)
{
    UINT Index, Character;

    for (Index = 0; Wanted[Index]; Index++)
    {
        Character = TypeKey(Layout, FirstScanCode + Index, Modifiers);
        if (Wanted[Index] == L'\x01')
            HOST_CHECK_MSG((Character & DEAD) != 0, "%s: key %#x gives U+%04X, not an accent", Name, FirstScanCode + Index, Character);
        else
            HOST_CHECK_MSG(Character == (Wanted[Index] == L'\x02' ? NO_CHARACTER : Wanted[Index]),
                           "%s: key %#x gives U+%04X, not U+%04X", Name, FirstScanCode + Index, Character, Wanted[Index]);
    }
}

static VOID CheckKey(const KBDTABLES *Layout, const char *Name, UINT Modifiers, UINT ScanCode, UINT Wanted)
{
    UINT Character = TypeKey(Layout, ScanCode, Modifiers);

    HOST_CHECK_MSG(Character == Wanted, "%s: key %#x gives U+%04X, not U+%04X", Name, ScanCode, Character, Wanted);
}

static VOID CheckAccent(const KBDTABLES *Layout, WCHAR Accent, const WCHAR *Characters, const WCHAR *Composed)
{
    const DEADKEY *Entry;
    UINT Index, Result, Count = 0;

    for (Index = 0; Characters[Index]; Index++)
    {
        Result = ComposeKey(Layout, Accent, Characters[Index]);
        HOST_CHECK_MSG(Result == Composed[Index], "accent U+%04X with U+%04X gives U+%04X, not U+%04X", Accent,
                       Characters[Index], Result, Composed[Index]);
    }
    for (Entry = Layout->pDeadKey; Entry && Entry->dwBoth; Entry++)
        Count += HIWORD(Entry->dwBoth) == Accent;
    HOST_CHECK_MSG(Count == Index, "accent U+%04X has %u combinations, not %u", Accent, Count, Index);
}

static VOID CheckCapsLock(const KBDTABLES *Layout, const WCHAR *ScanCodes, BOOL Wanted)
{
    const VK_TO_WCHAR_TABLE *Table;
    const VK_TO_WCHARS1 *Key;

    for (; *ScanCodes; ScanCodes++)
    {
        Key = FindKey(Layout, (BYTE)Layout->pusVSCtoVK[*ScanCodes], &Table);
        HOST_CHECK_MSG(Key && !(Key->Attributes & CAPLOK) == !Wanted, "key %#x: Caps Lock is wrong", *ScanCodes);
    }
}

static VOID CheckCommonKeys(const KBDTABLES *Layout)
{
    static const WCHAR Digits[] = L"789-456+1230.";
    const VSC_LPWSTR *Name;
    UINT Index, Vk;

    HOST_CHECK(ModifiersOf(Layout, VK_SHIFT) == KBDSHIFT && ModifiersOf(Layout, VK_CONTROL) == KBDCTRL &&
               ModifiersOf(Layout, VK_MENU) == KBDALT);
    HOST_CHECK(HIWORD(Layout->fLocaleFlags) == KBD_VERSION && (Layout->fLocaleFlags & KLLF_ALTGR));
    CheckRow(Layout, "space", PLAIN, 0x39, L" ");
    CheckRow(Layout, "Ctrl space", CONTROL, 0x39, L" ");
    CheckRow(Layout, "Escape", CONTROL, 0x01, L"\x1b");
    CheckRow(Layout, "Backspace", SHIFT, 0x0E, L"\b\t");
    CheckRow(Layout, "Ctrl Backspace", CONTROL, 0x0E, L"\x7f");
    CheckRow(Layout, "Enter", PLAIN, 0x1C, L"\r");
    CheckRow(Layout, "Ctrl Enter", CONTROL, 0x1C, L"\n");
    for (Index = 0; Digits[Index]; Index++)
    {
        const VK_TO_WCHAR_TABLE *Table;
        const VK_TO_WCHARS1 *Key;

        Vk = Digits[Index] == L'-' ? VK_SUBTRACT : Digits[Index] == L'+' ? VK_ADD :
             Digits[Index] == L'.' ? VK_DECIMAL : VK_NUMPAD0 + Digits[Index] - L'0';
        Key = FindKey(Layout, Vk, &Table);
        HOST_CHECK_MSG(Key && Key->wch[0] == Digits[Index], "number pad key U+%04X is wrong", Digits[Index]);
    }
    for (Name = (const VSC_LPWSTR *)Layout->pKeyNamesExt; Name->vsc && Name->vsc != 0x5B; Name++);
    HOST_CHECK_MSG(Name->vsc && !wcscmp(Name->pwsz, L"WINDOWS GAUCHE"), "the left Windows key has another name");
    for (Name = (const VSC_LPWSTR *)Layout->pKeyNames; Name->vsc && Name->vsc != 0x0E; Name++);
    HOST_CHECK_MSG(Name->vsc && !wcscmp(Name->pwsz, L"RET.ARR"), "the Backspace key has another name");
}
