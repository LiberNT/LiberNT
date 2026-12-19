/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validation and formatting of package identity strings
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <appmodel.h>
#include "PackageNames.h"

#define NAME_MIN_LENGTH 3
#define NAME_MAX_LENGTH 50
#define RESOURCE_MAX_LENGTH 30
#define PUBLISHER_ID_LENGTH 13
#define APPLICATION_ID_MAX_LENGTH 64
#define VERSION_PARTS 4
#define VERSION_PART_DIGITS 5
#define FULL_NAME_FIELDS 5

static
WCHAR
LowerAscii(
    _In_ WCHAR Character)
{
    return Character >= L'A' && Character <= L'Z' ? Character + (L'a' - L'A') : Character;
}

static
BOOL
EqualsAsciiNoCase(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ PCWSTR Expected)
{
    SIZE_T Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (!Expected[Index] || LowerAscii(Text[Index]) != Expected[Index])
            return FALSE;
    }
    return !Expected[Length];
}

static
BOOL
IsAlphanumeric(
    _In_ WCHAR Character)
{
    Character = LowerAscii(Character);
    return (Character >= L'0' && Character <= L'9') || (Character >= L'a' && Character <= L'z');
}

static
BOOL
IsReservedName(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length)
{
    static const PCWSTR Devices[] = { L"con", L"prn", L"aux", L"nul" };
    SIZE_T Base, Index;

    for (Base = 0; Base < Length && Name[Base] != L'.'; Base++)
        ;
    for (Index = 0; Index < ARRAYSIZE(Devices); Index++)
    {
        if (EqualsAsciiNoCase(Name, Base, Devices[Index]))
            return TRUE;
    }
    if (Base == 4 && Name[3] >= L'1' && Name[3] <= L'9' &&
        (EqualsAsciiNoCase(Name, 3, L"com") || EqualsAsciiNoCase(Name, 3, L"lpt")))
    {
        return TRUE;
    }

    for (Index = 0; Index + 4 <= Length; Index++)
    {
        if ((Index == 0 || Name[Index - 1] == L'.') && EqualsAsciiNoCase(Name + Index, 4, L"xn--"))
            return TRUE;
    }
    return FALSE;
}

static
BOOL
IsValidNameField(
    _In_reads_(Length) PCWSTR Name,
    _In_ SIZE_T Length,
    _In_ SIZE_T MinimumLength,
    _In_ SIZE_T MaximumLength)
{
    SIZE_T Index;

    if (Length < MinimumLength || Length > MaximumLength)
        return FALSE;
    for (Index = 0; Index < Length; Index++)
    {
        if (!IsAlphanumeric(Name[Index]) && Name[Index] != L'.' && Name[Index] != L'-')
            return FALSE;
    }
    return Length == 0 || (Name[Length - 1] != L'.' && !IsReservedName(Name, Length));
}

static
BOOL
IsValidPublisherId(
    _In_reads_(Length) PCWSTR PublisherId,
    _In_ SIZE_T Length)
{
    SIZE_T Index;

    if (Length != PUBLISHER_ID_LENGTH)
        return FALSE;
    for (Index = 0; Index < Length; Index++)
    {
        WCHAR Character = LowerAscii(PublisherId[Index]);

        if (!IsAlphanumeric(Character) ||
            Character == L'i' || Character == L'l' || Character == L'o' || Character == L'u')
        {
            return FALSE;
        }
    }
    return TRUE;
}

static
BOOL
IsValidVersion(
    _In_reads_(Length) PCWSTR Version,
    _In_ SIZE_T Length)
{
    ULONG Parts = 1, Digits = 0, Value = 0;
    SIZE_T Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Version[Index] == L'.')
        {
            if (++Parts > VERSION_PARTS)
                return FALSE;
            Digits = 0;
            Value = 0;
            continue;
        }
        if (Version[Index] < L'0' || Version[Index] > L'9' || ++Digits > VERSION_PART_DIGITS)
            return FALSE;
        Value = Value * 10 + (Version[Index] - L'0');
        if (Value > 0xFFFF)
            return FALSE;
    }
    return Parts == VERSION_PARTS;
}

static
BOOL
IsValidArchitecture(
    _In_reads_(Length) PCWSTR Architecture,
    _In_ SIZE_T Length)
{
    static const PCWSTR Names[] = { L"x86", L"x64", L"arm", L"arm64", L"x86a64", L"neutral", L"unknown" };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        if (EqualsAsciiNoCase(Architecture, Length, Names[Index]))
            return TRUE;
    }
    return FALSE;
}

BOOL
IsValidPackageFamilyName(
    _In_reads_(Length) PCWSTR Family,
    _In_ SIZE_T Length)
{
    SIZE_T Separator;

    for (Separator = 0; Separator < Length && Family[Separator] != L'_'; Separator++)
        ;
    return Separator < Length &&
           IsValidNameField(Family, Separator, NAME_MIN_LENGTH, NAME_MAX_LENGTH) &&
           IsValidPublisherId(Family + Separator + 1, Length - Separator - 1);
}

BOOL
IsValidPackageFullName(
    _In_ PCWSTR FullName)
{
    PCWSTR Fields[FULL_NAME_FIELDS], Current;
    SIZE_T Lengths[FULL_NAME_FIELDS];
    ULONG Count = 0;

    Fields[0] = FullName;
    for (Current = FullName; ; Current++)
    {
        if (*Current && *Current != L'_')
            continue;
        Lengths[Count] = Current - Fields[Count];
        Count++;
        if (!*Current)
            break;
        if (Count == FULL_NAME_FIELDS)
            return FALSE;
        Fields[Count] = Current + 1;
    }

    if (Count != FULL_NAME_FIELDS ||
        !IsValidNameField(Fields[0], Lengths[0], NAME_MIN_LENGTH, NAME_MAX_LENGTH) ||
        !IsValidVersion(Fields[1], Lengths[1]) ||
        !IsValidArchitecture(Fields[2], Lengths[2]) ||
        !IsValidPublisherId(Fields[4], Lengths[4]))
    {
        return FALSE;
    }
    if (Lengths[3] == 1 && Fields[3][0] == L'~')
        return EqualsAsciiNoCase(Fields[2], Lengths[2], L"neutral");
    return IsValidNameField(Fields[3], Lengths[3], 0, RESOURCE_MAX_LENGTH);
}

BOOL
IsValidPackageRelativeApplicationId(
    _In_ PCWSTR ApplicationId)
{
    SIZE_T Length;

    for (Length = 0; ApplicationId[Length]; Length++)
    {
        if (Length == APPLICATION_ID_MAX_LENGTH ||
            (!IsAlphanumeric(ApplicationId[Length]) && ApplicationId[Length] != L'.'))
        {
            return FALSE;
        }
    }
    return Length != 0;
}

LONG
WINAPI
VerifyPackageFamilyName(
    _In_ PCWSTR PackageFamilyName)
{
    if (!PackageFamilyName || !IsValidPackageFamilyName(PackageFamilyName, lstrlenW(PackageFamilyName)))
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

LONG
WINAPI
VerifyPackageFullName(
    _In_ PCWSTR PackageFullName)
{
    if (!PackageFullName || !IsValidPackageFullName(PackageFullName))
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

LONG
WINAPI
VerifyPackageRelativeApplicationId(
    _In_ PCWSTR PackageRelativeApplicationId)
{
    if (!PackageRelativeApplicationId || !IsValidPackageRelativeApplicationId(PackageRelativeApplicationId))
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

LONG
WINAPI
VerifyApplicationUserModelId(
    _In_ PCWSTR ApplicationUserModelId)
{
    PCWSTR Separator;

    if (!ApplicationUserModelId)
        return ERROR_INVALID_PARAMETER;
    for (Separator = ApplicationUserModelId; *Separator && *Separator != L'!'; Separator++)
        ;
    if (!*Separator ||
        !IsValidPackageFamilyName(ApplicationUserModelId, Separator - ApplicationUserModelId) ||
        !IsValidPackageRelativeApplicationId(Separator + 1))
    {
        return ERROR_INVALID_PARAMETER;
    }
    return ERROR_SUCCESS;
}

LONG
WINAPI
FormatApplicationUserModelId(
    _In_ PCWSTR PackageFamilyName,
    _In_ PCWSTR PackageRelativeApplicationId,
    _Inout_ UINT32 *ApplicationUserModelIdLength,
    _Out_writes_opt_(*ApplicationUserModelIdLength) PWSTR ApplicationUserModelId)
{
    UINT32 FamilyLength, ApplicationLength, Required;

    if (!ApplicationUserModelIdLength || (!ApplicationUserModelId && *ApplicationUserModelIdLength) ||
        VerifyPackageFamilyName(PackageFamilyName) != ERROR_SUCCESS ||
        VerifyPackageRelativeApplicationId(PackageRelativeApplicationId) != ERROR_SUCCESS)
    {
        return ERROR_INVALID_PARAMETER;
    }

    FamilyLength = lstrlenW(PackageFamilyName);
    ApplicationLength = lstrlenW(PackageRelativeApplicationId);
    Required = FamilyLength + 1 + ApplicationLength + 1;
    if (*ApplicationUserModelIdLength < Required)
    {
        *ApplicationUserModelIdLength = Required;
        return ERROR_INSUFFICIENT_BUFFER;
    }

    CopyMemory(ApplicationUserModelId, PackageFamilyName, FamilyLength * sizeof(WCHAR));
    ApplicationUserModelId[FamilyLength] = L'!';
    CopyMemory(ApplicationUserModelId + FamilyLength + 1, PackageRelativeApplicationId,
               (ApplicationLength + 1) * sizeof(WCHAR));
    *ApplicationUserModelIdLength = Required;
    return ERROR_SUCCESS;
}

static
BOOL
QueryDevelopmentPolicy(
    _In_ PCWSTR Path,
    _Out_ PDWORD Value)
{
    DWORD Size = sizeof(*Value);

    return RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"AllowDevelopmentWithoutDevLicense",
                        RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, Value, &Size) == ERROR_SUCCESS;
}

HRESULT
WINAPI
IsDeveloperModeEnabled(
    _Out_ BOOL *Enabled)
{
    DWORD Value;

    if (!Enabled)
        return E_POINTER;

    if (QueryDevelopmentPolicy(L"SOFTWARE\\Policies\\Microsoft\\Windows\\Appx", &Value) && Value <= 1)
        *Enabled = Value;
    else
        *Enabled = QueryDevelopmentPolicy(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock", &Value) &&
                   Value == 1;
    return S_OK;
}
