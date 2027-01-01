/*
 * PROJECT:     LiberNT Smart Card API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Smart card database: card types, their interfaces and providers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define WINSCARDAPI
#define WINSCARDDATA

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "winnls.h"
#include "winscard.h"
#include "rpc.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(winscard);

#define CARD_MODULE_PROVIDER 0x80000001

static const WCHAR CardsKey[] = L"SOFTWARE\\Microsoft\\Cryptography\\Calais\\SmartCards";

static
LONG
CheckContext(
    _In_ SCARDCONTEXT Context)
{
    return Context ? SCardIsValidContext(Context) : SCARD_S_SUCCESS;
}

static
BOOL
ValidCardName(
    _In_opt_ const WCHAR *Name)
{
    return Name && *Name && !wcschr(Name, L'\\');
}

static
DWORD
AtrLength(
    _In_reads_(Available) const BYTE *Atr,
    _In_ DWORD Available)
{
    DWORD Position = 2;
    BOOL Checksum = FALSE;
    BYTE Indicator;

    if (Available < 2 || (Atr[0] != 0x3b && Atr[0] != 0x3f))
        return 0;
    Indicator = Atr[1] >> 4;
    while (Indicator)
    {
        Position += !!(Indicator & 1) + !!(Indicator & 2) + !!(Indicator & 4);
        if (!(Indicator & 8))
            break;
        if (Position >= Available)
            return 0;
        if (Atr[Position] & 0x0f)
            Checksum = TRUE;
        Indicator = Atr[Position++] >> 4;
    }
    Position += (Atr[1] & 0x0f) + (Checksum ? 1 : 0);
    return Position <= Available ? Position : 0;
}

static
LONG
OpenCard(
    _In_opt_ const WCHAR *Name,
    _In_ REGSAM Access,
    _Out_ HKEY *Key)
{
    WCHAR *Path;
    SIZE_T Length;
    LONG Error;

    if (!Name)
        return RegOpenKeyExW(HKEY_LOCAL_MACHINE, CardsKey, 0, Access, Key);
    Length = ARRAYSIZE(CardsKey) + 1 + wcslen(Name);
    if (!(Path = malloc(Length * sizeof(WCHAR))))
        return SCARD_E_NO_MEMORY;
    wcscpy(Path, CardsKey);
    wcscat(Path, L"\\");
    wcscat(Path, Name);
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, Key);
    free(Path);
    return Error;
}

static
LONG
ReadBinary(
    _In_ HKEY Key,
    _In_ const WCHAR *Value,
    _Out_ BYTE **Data,
    _Out_ DWORD *Size)
{
    DWORD Type;
    LONG Error;

    *Data = NULL;
    *Size = 0;
    Error = RegQueryValueExW(Key, Value, NULL, &Type, NULL, Size);
    if (Error)
        return Error;
    if (Type != REG_BINARY)
        return ERROR_INVALID_DATA;
    if (!(*Data = malloc(max(*Size, 1))))
        return SCARD_E_NO_MEMORY;
    Error = RegQueryValueExW(Key, Value, NULL, NULL, *Data, Size);
    if (Error)
    {
        free(*Data);
        *Data = NULL;
    }
    return Error;
}

static
LONG
ReturnBuffer(
    _In_reads_(Count) const void *Data,
    _In_ DWORD Count,
    _In_ SIZE_T ElementSize,
    _Inout_opt_ void *Buffer,
    _Inout_ DWORD *BufferCount,
    _In_ BOOL ShrinkOnShortBuffer)
{
    void *Copy;

    if (!Buffer)
    {
        *BufferCount = Count;
        return SCARD_S_SUCCESS;
    }
    if (*BufferCount == SCARD_AUTOALLOCATE)
    {
        if (!(Copy = malloc(max(Count, 1) * ElementSize)))
            return SCARD_E_NO_MEMORY;
        memcpy(Copy, Data, Count * ElementSize);
        *(void **)Buffer = Copy;
        *BufferCount = Count;
        return SCARD_S_SUCCESS;
    }
    if (*BufferCount < Count)
    {
        if (ShrinkOnShortBuffer)
            *BufferCount = Count;
        return SCARD_E_INSUFFICIENT_BUFFER;
    }
    memcpy(Buffer, Data, Count * ElementSize);
    *BufferCount = Count;
    return SCARD_S_SUCCESS;
}

static
const WCHAR *
ProviderValue(
    _In_ DWORD Provider)
{
    switch (Provider)
    {
        case SCARD_PROVIDER_CSP:
            return L"Crypto Provider";
        case SCARD_PROVIDER_KSP:
            return L"Smart Card Key Storage Provider";
        case CARD_MODULE_PROVIDER:
            return L"80000001";
        default:
            return NULL;
    }
}

static
BOOL
CardMatches(
    _In_ HKEY Card,
    _In_opt_ const BYTE *Atr,
    _In_ DWORD AtrSize,
    _In_reads_opt_(InterfaceCount) const GUID *Interfaces,
    _In_ DWORD InterfaceCount)
{
    BYTE *Stored, *Mask;
    DWORD StoredSize, MaskSize, Index, Found;
    BOOL Match = TRUE;

    if (Atr)
    {
        if (!AtrSize)
            return FALSE;
        if (ReadBinary(Card, L"ATR", &Stored, &StoredSize))
            return FALSE;
        if (ReadBinary(Card, L"ATRMask", &Mask, &MaskSize) || MaskSize != StoredSize)
        {
            free(Mask);
            Mask = NULL;
        }
        Match = StoredSize == AtrSize;
        for (Index = 0; Match && Index < AtrSize; Index++)
            Match = (Atr[Index] & (Mask ? Mask[Index] : 0xff)) == Stored[Index];
        free(Mask);
        free(Stored);
        if (!Match)
            return FALSE;
    }
    if (InterfaceCount)
    {
        if (ReadBinary(Card, L"Supported Interfaces", &Stored, &StoredSize))
            return FALSE;
        for (Index = 0; Match && Index < InterfaceCount; Index++)
        {
            for (Found = 0; Found < StoredSize / sizeof(GUID); Found++)
            {
                if (!memcmp(&Interfaces[Index], Stored + Found * sizeof(GUID), sizeof(GUID)))
                    break;
            }
            Match = Found < StoredSize / sizeof(GUID);
        }
        free(Stored);
    }
    return Match;
}

static
LONG
ListCards(
    _In_opt_ const BYTE *Atr,
    _In_reads_opt_(InterfaceCount) const GUID *Interfaces,
    _In_ DWORD InterfaceCount,
    _Out_ WCHAR **Cards,
    _Out_ DWORD *Length)
{
    WCHAR Name[256], *List = NULL, *Grown;
    DWORD AtrSize = 0, Used = 0, Index, NameLength, Total = 0;
    HKEY Root, Card;
    LONG Error;

    *Cards = NULL;
    *Length = 0;
    if (Atr)
        AtrSize = AtrLength(Atr, SCARD_ATR_LENGTH);
    if (!Interfaces)
        InterfaceCount = 0;
    if (OpenCard(NULL, KEY_READ, &Root))
        return Atr ? SCARD_E_NO_SERVICE : SCARD_E_UNEXPECTED;
    for (Index = 0;; Index++)
    {
        NameLength = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(Root, Index, Name, &NameLength, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            break;
        if (Error)
            continue;
        Total++;
        if (RegOpenKeyExW(Root, Name, 0, KEY_READ, &Card))
            continue;
        if (CardMatches(Card, Atr, AtrSize, Interfaces, InterfaceCount))
        {
            if (!(Grown = realloc(List, (Used + NameLength + 2) * sizeof(WCHAR))))
            {
                RegCloseKey(Card);
                RegCloseKey(Root);
                free(List);
                return SCARD_E_NO_MEMORY;
            }
            List = Grown;
            memcpy(List + Used, Name, (NameLength + 1) * sizeof(WCHAR));
            Used += NameLength + 1;
        }
        RegCloseKey(Card);
    }
    RegCloseKey(Root);
    if (!Used)
    {
        free(List);
        /* FIXME: an ATR that no registered card matches is not looked up through the smart card service */
        if (Atr)
            return SCARD_E_NO_SERVICE;
        if (!Total)
            return SCARD_E_UNEXPECTED;
        List = NULL;
    }
    if (!(Grown = realloc(List, (Used + 1) * sizeof(WCHAR))))
    {
        free(List);
        return SCARD_E_NO_MEMORY;
    }
    Grown[Used++] = 0;
    *Cards = Grown;
    *Length = Used;
    return SCARD_S_SUCCESS;
}

LONG WINAPI SCardListCardsW(SCARDCONTEXT Context, const BYTE *Atr, const GUID *Interfaces, DWORD InterfaceCount,
                            WCHAR *Cards, DWORD *CardsLength)
{
    WCHAR *List;
    DWORD Length;
    LONG Error;

    TRACE("%Ix, %p, %p, %lu, %p, %p\n", Context, Atr, Interfaces, InterfaceCount, Cards, CardsLength);

    if (!CardsLength)
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = ListCards(Atr, Interfaces, InterfaceCount, &List, &Length)))
        return Error;
    Error = ReturnBuffer(List, Length, sizeof(WCHAR), Cards, CardsLength, TRUE);
    free(List);
    return Error;
}

LONG WINAPI SCardListCardsA(SCARDCONTEXT Context, const BYTE *Atr, const GUID *Interfaces, DWORD InterfaceCount,
                            char *Cards, DWORD *CardsLength)
{
    WCHAR *List;
    char *Ansi;
    DWORD Length;
    int AnsiLength;
    LONG Error;

    TRACE("%Ix, %p, %p, %lu, %p, %p\n", Context, Atr, Interfaces, InterfaceCount, Cards, CardsLength);

    if (!CardsLength)
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = ListCards(Atr, Interfaces, InterfaceCount, &List, &Length)))
        return Error;
    AnsiLength = WideCharToMultiByte(CP_ACP, 0, List, Length, NULL, 0, NULL, NULL);
    if (!(Ansi = malloc(max(AnsiLength, 1))))
    {
        free(List);
        return SCARD_E_NO_MEMORY;
    }
    WideCharToMultiByte(CP_ACP, 0, List, Length, Ansi, AnsiLength, NULL, NULL);
    free(List);
    Error = ReturnBuffer(Ansi, AnsiLength, sizeof(char), Cards, CardsLength, TRUE);
    free(Ansi);
    return Error;
}

LONG WINAPI SCardIntroduceCardTypeW(SCARDCONTEXT Context, const WCHAR *CardName, const GUID *PrimaryProvider,
                                    const GUID *Interfaces, DWORD InterfaceCount, const BYTE *Atr,
                                    const BYTE *AtrMask, DWORD AtrLengthBytes)
{
    DWORD Index, Disposition;
    HKEY Root, Card;
    LONG Error;

    TRACE("%Ix, %s, %s, %p, %lu, %p, %p, %lu\n", Context, debugstr_w(CardName), debugstr_guid(PrimaryProvider),
          Interfaces, InterfaceCount, Atr, AtrMask, AtrLengthBytes);

    if (!ValidCardName(CardName))
        return SCARD_E_INVALID_VALUE;
    if (!Atr)
        return SCARD_E_INVALID_PARAMETER;
    if (AtrMask)
    {
        if (AtrLengthBytes < 2 || AtrLengthBytes > SCARD_ATR_LENGTH)
            return SCARD_E_INVALID_PARAMETER;
        for (Index = 0; Index < AtrLengthBytes; Index++)
        {
            if ((Atr[Index] & AtrMask[Index]) != Atr[Index])
                return SCARD_E_INVALID_PARAMETER;
        }
    }
    else
    {
        if (!AtrLengthBytes)
            AtrLengthBytes = AtrLength(Atr, SCARD_ATR_LENGTH);
        if (AtrLengthBytes < 2 || AtrLengthBytes > SCARD_ATR_LENGTH ||
            AtrLength(Atr, AtrLengthBytes) != AtrLengthBytes)
            return SCARD_E_INVALID_PARAMETER;
    }
    if ((Error = CheckContext(Context)))
        return Error;

    /* FIXME: a user scope context should introduce the card type in the current user's database */
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, CardsKey, 0, NULL, 0, KEY_CREATE_SUB_KEY, NULL, &Root, NULL);
    if (Error)
        return Error;
    Error = RegCreateKeyExW(Root, CardName, 0, NULL, 0, KEY_SET_VALUE, NULL, &Card, &Disposition);
    if (Error)
    {
        RegCloseKey(Root);
        return Error;
    }
    if (Disposition == REG_OPENED_EXISTING_KEY)
    {
        RegCloseKey(Card);
        RegCloseKey(Root);
        return ERROR_ALREADY_EXISTS;
    }
    Error = RegSetValueExW(Card, L"ATR", 0, REG_BINARY, Atr, AtrLengthBytes);
    if (!Error && AtrMask)
        Error = RegSetValueExW(Card, L"ATRMask", 0, REG_BINARY, AtrMask, AtrLengthBytes);
    if (!Error && PrimaryProvider)
        Error = RegSetValueExW(Card, L"Primary Provider", 0, REG_BINARY, (const BYTE *)PrimaryProvider, sizeof(GUID));
    if (!Error && Interfaces && InterfaceCount)
    {
        Error = RegSetValueExW(Card, L"Supported Interfaces", 0, REG_BINARY, (const BYTE *)Interfaces,
                               InterfaceCount * sizeof(GUID));
    }
    RegCloseKey(Card);
    if (Error)
        RegDeleteKeyW(Root, CardName);
    RegCloseKey(Root);
    return Error;
}

static
LONG
AnsiToWide(
    _In_opt_ const char *Ansi,
    _Out_ WCHAR **Wide)
{
    int Length;

    *Wide = NULL;
    if (!Ansi)
        return SCARD_S_SUCCESS;
    Length = MultiByteToWideChar(CP_ACP, 0, Ansi, -1, NULL, 0);
    if (!(*Wide = malloc(Length * sizeof(WCHAR))))
        return SCARD_E_NO_MEMORY;
    MultiByteToWideChar(CP_ACP, 0, Ansi, -1, *Wide, Length);
    return SCARD_S_SUCCESS;
}

LONG WINAPI SCardIntroduceCardTypeA(SCARDCONTEXT Context, const char *CardName, const GUID *PrimaryProvider,
                                    const GUID *Interfaces, DWORD InterfaceCount, const BYTE *Atr,
                                    const BYTE *AtrMask, DWORD AtrLengthBytes)
{
    WCHAR *Name;
    LONG Error;

    if ((Error = AnsiToWide(CardName, &Name)))
        return Error;
    Error = SCardIntroduceCardTypeW(Context, Name, PrimaryProvider, Interfaces, InterfaceCount, Atr, AtrMask,
                                    AtrLengthBytes);
    free(Name);
    return Error;
}

LONG WINAPI SCardForgetCardTypeW(SCARDCONTEXT Context, const WCHAR *CardName)
{
    HKEY Root;
    LONG Error;

    TRACE("%Ix, %s\n", Context, debugstr_w(CardName));

    if (!ValidCardName(CardName))
        return SCARD_E_INVALID_VALUE;
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = OpenCard(NULL, DELETE | KEY_ENUMERATE_SUB_KEYS, &Root)))
        return Error;
    Error = RegDeleteKeyW(Root, CardName);
    RegCloseKey(Root);
    return Error;
}

LONG WINAPI SCardForgetCardTypeA(SCARDCONTEXT Context, const char *CardName)
{
    WCHAR *Name;
    LONG Error;

    if ((Error = AnsiToWide(CardName, &Name)))
        return Error;
    Error = SCardForgetCardTypeW(Context, Name);
    free(Name);
    return Error;
}

LONG WINAPI SCardListInterfacesW(SCARDCONTEXT Context, const WCHAR *CardName, GUID *Interfaces,
                                 DWORD *InterfaceCount)
{
    BYTE *Stored = NULL;
    DWORD Size = 0;
    HKEY Card;
    LONG Error;

    TRACE("%Ix, %s, %p, %p\n", Context, debugstr_w(CardName), Interfaces, InterfaceCount);

    if (!InterfaceCount)
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if (OpenCard(CardName, KEY_QUERY_VALUE, &Card))
        return SCARD_E_UNKNOWN_CARD;
    Error = ReadBinary(Card, L"Supported Interfaces", &Stored, &Size);
    RegCloseKey(Card);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = SCARD_S_SUCCESS;
    else if (Error)
        return Error;
    Error = ReturnBuffer(Stored, Size / sizeof(GUID), sizeof(GUID), Interfaces, InterfaceCount, FALSE);
    free(Stored);
    return Error;
}

LONG WINAPI SCardListInterfacesA(SCARDCONTEXT Context, const char *CardName, GUID *Interfaces,
                                 DWORD *InterfaceCount)
{
    WCHAR *Name;
    LONG Error;

    if ((Error = AnsiToWide(CardName, &Name)))
        return Error;
    Error = SCardListInterfacesW(Context, Name, Interfaces, InterfaceCount);
    free(Name);
    return Error;
}

LONG WINAPI SCardGetProviderIdW(SCARDCONTEXT Context, const WCHAR *CardName, GUID *ProviderId)
{
    DWORD Size = sizeof(GUID), Type;
    HKEY Card;
    LONG Error;

    TRACE("%Ix, %s, %p\n", Context, debugstr_w(CardName), ProviderId);

    if (!ProviderId)
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if (OpenCard(CardName, KEY_QUERY_VALUE, &Card))
        return SCARD_E_UNKNOWN_CARD;
    Error = RegQueryValueExW(Card, L"Primary Provider", NULL, &Type, (BYTE *)ProviderId, &Size);
    RegCloseKey(Card);
    if (Error || Type != REG_BINARY || Size != sizeof(GUID))
        return SCARD_E_INVALID_TARGET;
    return SCARD_S_SUCCESS;
}

LONG WINAPI SCardGetProviderIdA(SCARDCONTEXT Context, const char *CardName, GUID *ProviderId)
{
    WCHAR *Name;
    LONG Error;

    if ((Error = AnsiToWide(CardName, &Name)))
        return Error;
    Error = SCardGetProviderIdW(Context, Name, ProviderId);
    free(Name);
    return Error;
}

static
LONG
GetProviderName(
    _In_opt_ const WCHAR *CardName,
    _In_ DWORD Provider,
    _Out_ WCHAR **Name,
    _Out_ DWORD *Length)
{
    const WCHAR *Value = ProviderValue(Provider);
    GUID Primary;
    DWORD Size, Type;
    HKEY Card;
    LONG Error;

    *Name = NULL;
    *Length = 0;
    if ((Error = OpenCard(CardName, KEY_QUERY_VALUE, &Card)))
        return Error;
    if (Provider == SCARD_PROVIDER_PRIMARY)
    {
        Size = sizeof(Primary);
        Error = RegQueryValueExW(Card, L"Primary Provider", NULL, &Type, (BYTE *)&Primary, &Size);
        if (!Error && (Type != REG_BINARY || Size != sizeof(Primary)))
            Error = ERROR_FILE_NOT_FOUND;
        if (!Error && !(*Name = malloc(39 * sizeof(WCHAR))))
            Error = SCARD_E_NO_MEMORY;
        if (!Error)
        {
            _snwprintf(*Name, 39, L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", Primary.Data1,
                     Primary.Data2, Primary.Data3, Primary.Data4[0], Primary.Data4[1], Primary.Data4[2],
                     Primary.Data4[3], Primary.Data4[4], Primary.Data4[5], Primary.Data4[6], Primary.Data4[7]);
            *Length = 39;
        }
        RegCloseKey(Card);
        return Error;
    }
    Error = RegQueryValueExW(Card, Value, NULL, &Type, NULL, &Size);
    if (!Error && Type != REG_SZ)
        Error = ERROR_FILE_NOT_FOUND;
    if (!Error && !(*Name = malloc(Size + sizeof(WCHAR))))
        Error = SCARD_E_NO_MEMORY;
    if (!Error)
        Error = RegQueryValueExW(Card, Value, NULL, NULL, (BYTE *)*Name, &Size);
    RegCloseKey(Card);
    if (Error)
    {
        free(*Name);
        *Name = NULL;
        return Error;
    }
    (*Name)[Size / sizeof(WCHAR)] = 0;
    *Length = wcslen(*Name) + 1;
    return SCARD_S_SUCCESS;
}

LONG WINAPI SCardGetCardTypeProviderNameW(SCARDCONTEXT Context, const WCHAR *CardName, DWORD Provider,
                                          WCHAR *ProviderName, DWORD *ProviderNameLength)
{
    WCHAR *Name;
    DWORD Length;
    LONG Error;

    TRACE("%Ix, %s, %#lx, %p, %p\n", Context, debugstr_w(CardName), Provider, ProviderName, ProviderNameLength);

    if (Provider != SCARD_PROVIDER_PRIMARY && !ProviderValue(Provider))
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = GetProviderName(CardName, Provider, &Name, &Length)))
        return Error;
    if (!ProviderNameLength)
        Error = SCARD_E_INVALID_PARAMETER;
    else
        Error = ReturnBuffer(Name, Length, sizeof(WCHAR), ProviderName, ProviderNameLength, TRUE);
    free(Name);
    return Error;
}

LONG WINAPI SCardGetCardTypeProviderNameA(SCARDCONTEXT Context, const char *CardName, DWORD Provider,
                                          char *ProviderName, DWORD *ProviderNameLength)
{
    WCHAR *Card, *Name;
    char *Ansi;
    DWORD Length;
    int AnsiLength;
    LONG Error;

    if (Provider != SCARD_PROVIDER_PRIMARY && !ProviderValue(Provider))
        return SCARD_E_INVALID_PARAMETER;
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = AnsiToWide(CardName, &Card)))
        return Error;
    Error = GetProviderName(Card, Provider, &Name, &Length);
    free(Card);
    if (Error)
        return Error;
    if (!ProviderNameLength)
    {
        free(Name);
        return SCARD_E_INVALID_PARAMETER;
    }
    AnsiLength = WideCharToMultiByte(CP_ACP, 0, Name, Length, NULL, 0, NULL, NULL);
    if (!(Ansi = malloc(max(AnsiLength, 1))))
    {
        free(Name);
        return SCARD_E_NO_MEMORY;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, Length, Ansi, AnsiLength, NULL, NULL);
    free(Name);
    Error = ReturnBuffer(Ansi, AnsiLength, sizeof(char), ProviderName, ProviderNameLength, TRUE);
    free(Ansi);
    return Error;
}

LONG WINAPI SCardSetCardTypeProviderNameW(SCARDCONTEXT Context, const WCHAR *CardName, DWORD Provider,
                                          const WCHAR *ProviderName)
{
    WCHAR Text[37];
    SIZE_T Length;
    GUID Primary;
    HKEY Card;
    LONG Error;

    TRACE("%Ix, %s, %#lx, %s\n", Context, debugstr_w(CardName), Provider, debugstr_w(ProviderName));

    if (!CardName || !ProviderName || !*ProviderName)
        return SCARD_E_INVALID_VALUE;
    if (Provider != SCARD_PROVIDER_PRIMARY && !ProviderValue(Provider))
        return SCARD_E_INVALID_PARAMETER;
    if (Provider == SCARD_PROVIDER_PRIMARY)
    {
        Length = wcslen(ProviderName);
        if (Length == 38 && ProviderName[0] == L'{' && ProviderName[37] == L'}')
        {
            memcpy(Text, ProviderName + 1, 36 * sizeof(WCHAR));
            Text[36] = 0;
        }
        else if (Length == 36)
        {
            wcscpy(Text, ProviderName);
        }
        else
        {
            return SCARD_E_INVALID_VALUE;
        }
        if (UuidFromStringW((RPC_WSTR)Text, &Primary) != RPC_S_OK)
            return SCARD_E_INVALID_VALUE;
    }
    if ((Error = CheckContext(Context)))
        return Error;
    if ((Error = OpenCard(CardName, KEY_SET_VALUE, &Card)))
        return Error;
    if (Provider == SCARD_PROVIDER_PRIMARY)
    {
        Error = RegSetValueExW(Card, L"Primary Provider", 0, REG_BINARY, (const BYTE *)&Primary, sizeof(Primary));
    }
    else
    {
        Error = RegSetValueExW(Card, ProviderValue(Provider), 0, REG_SZ, (const BYTE *)ProviderName,
                               (DWORD)((wcslen(ProviderName) + 1) * sizeof(WCHAR)));
    }
    RegCloseKey(Card);
    return Error;
}

LONG WINAPI SCardSetCardTypeProviderNameA(SCARDCONTEXT Context, const char *CardName, DWORD Provider,
                                          const char *ProviderName)
{
    WCHAR *Card, *Name;
    LONG Error;

    if ((Error = AnsiToWide(CardName, &Card)))
        return Error;
    if ((Error = AnsiToWide(ProviderName, &Name)))
    {
        free(Card);
        return Error;
    }
    Error = SCardSetCardTypeProviderNameW(Context, Card, Provider, Name);
    free(Name);
    free(Card);
    return Error;
}
