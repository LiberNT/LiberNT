/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test CredPackAuthenticationBuffer and CredUnPackAuthenticationBuffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wincred.h>

#define CHARS   1000

static WCHAR User[CHARS], Domain[CHARS], Password[CHARS];
static DWORD UserChars, DomainChars, PasswordChars;

static BOOL UnPack(DWORD Flags, void *Buffer, DWORD Size, DWORD UserRoom, DWORD PasswordRoom)
{
    wcscpy(User, L"-");
    wcscpy(Domain, L"-");
    wcscpy(Password, L"-");
    UserChars = UserRoom;
    DomainChars = CHARS;
    PasswordChars = PasswordRoom;
    SetLastError(0xDEAD);
    return CredUnPackAuthenticationBufferW(Flags, Buffer, Size, User, &UserChars, Domain, &DomainChars, Password, &PasswordChars);
}

static void Check(int Line, DWORD Flags, PCWSTR Name, PCWSTR Secret, const void *Bytes, DWORD BytesSize)
{
    BYTE Buffer[4096];
    WCHAR NameCopy[CHARS], SecretCopy[CHARS];
    PCWSTR Shown = Name[0] == L'\\' ? Name + 1 : Name;
    BOOL Generic = (Flags & CRED_PACK_GENERIC_CREDENTIALS) != 0, Result;
    DWORD Size = 0, Needed, NameChars, SecretChars = wcslen(Secret) + 1, Unpack = Flags & 3;

    NameChars = wcslen(Name) + 1 + (!Generic && wcschr(Name, L'\\') == NULL);
    wcscpy(NameCopy, Name);
    wcscpy(SecretCopy, Secret);
    SetLastError(0xDEAD);
    Result = CredPackAuthenticationBufferW(Flags, NameCopy, SecretCopy, NULL, &Size);
    ok_(__FILE__, Line)(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "size query: %d, error %lu\n", Result, GetLastError());
    ok_(__FILE__, Line)(Size > 36 && Size <= sizeof(Buffer), "%lu bytes\n", Size);
    if (BytesSize != 0)
        ok_(__FILE__, Line)(Size == BytesSize, "%lu bytes, expected %lu\n", Size, BytesSize);
    if (Size <= 36 || Size > sizeof(Buffer))
        return;
    Needed = Size--;
    memset(Buffer, 0, sizeof(Buffer));
    SetLastError(0xDEAD);
    Result = CredPackAuthenticationBufferW(Flags, NameCopy, SecretCopy, Buffer, &Size);
    ok_(__FILE__, Line)(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "one byte short: %d, error %lu\n", Result, GetLastError());
    ok_(__FILE__, Line)(Size == Needed, "%lu bytes, expected %lu\n", Size, Needed);
    ok_(__FILE__, Line)(CredPackAuthenticationBufferW(Flags, NameCopy, SecretCopy, Buffer, &Size), "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Size == Needed, "%lu bytes, expected %lu\n", Size, Needed);
    if (Bytes != NULL)
        ok_(__FILE__, Line)(!memcmp(Buffer, Bytes, BytesSize), "the bytes differ\n");
    if (Flags & CRED_PACK_PROTECTED_CREDENTIALS && !Generic)
    {
        ok_(__FILE__, Line)(UnPack(Flags & 2, Buffer, Needed, CHARS, CHARS), "error %lu\n", GetLastError());
        ok_(__FILE__, Line)(!wcsncmp(Password, L"@@D", 3), "the password is not protected: %ls\n", Password);
    }

    ok_(__FILE__, Line)(UnPack(Unpack, Buffer, Needed, CHARS, CHARS), "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(!wcscmp(User, Shown) && !wcscmp(Password, Secret), "%ls %ls\n", User, Password);
    ok_(__FILE__, Line)(UserChars == NameChars && PasswordChars == SecretChars, "%lu %lu\n", UserChars, PasswordChars);
    ok_(__FILE__, Line)(!wcscmp(Domain, Generic ? L"" : L"-") && DomainChars == (Generic ? 0 : CHARS), "%ls %lu\n", Domain, DomainChars);

    ok_(__FILE__, Line)(!UnPack(Unpack, Buffer, Needed, CHARS, SecretChars - 1), "the password has no room\n");
    ok_(__FILE__, Line)(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(UserChars == NameChars && PasswordChars == SecretChars && DomainChars == 0, "%lu %lu %lu\n", UserChars, PasswordChars, DomainChars);
    ok_(__FILE__, Line)(User[0] == 0 && Domain[0] == 0, "%ls %ls\n", User, Domain);
    ok_(__FILE__, Line)(!UnPack(Unpack, Buffer, Needed, 2, CHARS), "the name has no room\n");
    ok_(__FILE__, Line)(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(UserChars == NameChars && PasswordChars == SecretChars, "%lu %lu\n", UserChars, PasswordChars);
    ok_(__FILE__, Line)(UnPack(Unpack, Buffer, Needed, NameChars, SecretChars), "the room is enough: %lu\n", GetLastError());

    UserChars = CHARS;
    PasswordChars = CHARS;
    ok_(__FILE__, Line)(CredUnPackAuthenticationBufferW(Unpack, Buffer, Needed, User, &UserChars, NULL, NULL, Password, &PasswordChars),
                        "no domain asked for: error %lu\n", GetLastError());
    ok_(__FILE__, Line)(!wcscmp(User, Shown) && !wcscmp(Password, Secret), "%ls %ls\n", User, Password);
}

START_TEST(CredPack)
{
    static const BYTE Narrow[] =
    {
        2, 0, 0, 0, 6, 0, 8, 0, 36, 0, 0, 0, 10, 0, 12, 0, 44, 0, 0, 0, 14, 0, 16, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        'S', 0, 'R', 0, 'V', 0, 0, 0, 'a', 0, 'l', 0, 'i', 0, 'c', 0, 'e', 0, 0, 0,
        'S', 0, 'e', 0, 'c', 0, 'r', 0, 'e', 0, 't', 0, '1', 0, 0, 0
    };
#ifdef _WIN64
    static const BYTE Wide[] =
    {
        2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 12, 0, 0, 0, 0, 0,
        64, 0, 0, 0, 0, 0, 0, 0, 14, 0, 16, 0, 0, 0, 0, 0, 76, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        'a', 0, 'l', 0, 'i', 0, 'c', 0, 'e', 0, 0, 0, 'S', 0, 'e', 0, 'c', 0, 'r', 0, 'e', 0, 't', 0, '1', 0, 0, 0
    };
#endif
    static const PCWSTR Names[] = { L"alice", L"SRV\\alice", L"SRV\\", L"\\alice", L"alice@example.org", L"A\\B\\c", L"\x05D0\x05D1" };
    static const DWORD Flags[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    BYTE Zero[64] = { 0 };
    unsigned i, j;

    Check(__LINE__, CRED_PACK_WOW_BUFFER, L"SRV\\alice", L"Secret1", Narrow, sizeof(Narrow));
#ifdef _WIN64
    Check(__LINE__, 0, L"alice", L"Secret1", Wide, sizeof(Wide));
    Check(__LINE__, CRED_PACK_GENERIC_CREDENTIALS, L"alice", L"Secret1", NULL, 80);
#endif
    for (i = 0; i < _countof(Flags); i++)
    {
        for (j = 0; j < _countof(Names); j++)
        {
            if (!(Flags[i] & CRED_PACK_GENERIC_CREDENTIALS) || Names[j][0] != L'\\')
                Check(__LINE__, Flags[i], Names[j], L"Secret1", NULL, 0);
        }
    }

    ok(!UnPack(0, Zero, 3, CHARS, CHARS), "three bytes are no buffer\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    Zero[0] = 99;
    ok(!UnPack(0, Zero, sizeof(Zero), CHARS, CHARS), "an unknown kind of buffer\n");
    ok(GetLastError() == ERROR_NOT_SUPPORTED, "error %lu\n", GetLastError());
}
