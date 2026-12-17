/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SystemFunction004 with an empty input and SystemFunction005 with a short input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>

struct ustring
{
    DWORD Length;
    DWORD MaximumLength;
    unsigned char *Buffer;
};

typedef LONG (WINAPI *SYSFUNC)(const struct ustring *, const struct ustring *, struct ustring *);

START_TEST(SystemFunction004)
{
    static unsigned char KeyBytes[7] = "1234567", Data[32] = "abcdefghijklmnopqrstuvwxyz";
    static const DWORD Lengths[] = { 0, 1, 8, 9 };
    SYSFUNC pEncrypt = (SYSFUNC)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "SystemFunction004");
    SYSFUNC pDecrypt = (SYSFUNC)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "SystemFunction005");
    struct ustring Plain, Key = { sizeof(KeyBytes), sizeof(KeyBytes), KeyBytes }, Cipher, Recovered;
    unsigned char Output[64 + 16], Decrypted[64];
    ULONG i, j;
    LONG Result;

    if (!pEncrypt || !pDecrypt)
    {
        skip("SystemFunction004 or SystemFunction005 is missing\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Lengths); i++)
    {
        DWORD Expected = ((Lengths[i] + 7) & ~7) + 8;

        memset(Output, 0xcc, sizeof(Output));
        Plain.Length = Plain.MaximumLength = Lengths[i];
        Plain.Buffer = Data;
        Cipher.Length = 0;
        Cipher.MaximumLength = 64;
        Cipher.Buffer = Output;
        Result = pEncrypt(&Plain, &Key, &Cipher);
        ok(Result == 0, "length %lu: SystemFunction004 returned 0x%lx\n", Lengths[i], Result);
        ok(Cipher.Length == Expected, "length %lu: output length %lu, expected %lu\n", Lengths[i], Cipher.Length, Expected);
        for (j = Expected; j < sizeof(Output); j++)
            if (Output[j] != 0xcc)
                break;
        ok(j == sizeof(Output), "length %lu: byte %lu after the output was written\n", Lengths[i], j);

        memset(Decrypted, 0, sizeof(Decrypted));
        Recovered.Length = 0;
        Recovered.MaximumLength = sizeof(Decrypted);
        Recovered.Buffer = Decrypted;
        Result = pDecrypt(&Cipher, &Key, &Recovered);
        ok(Result == 0, "length %lu: SystemFunction005 returned 0x%lx\n", Lengths[i], Result);
        ok(Recovered.Length == Lengths[i], "length %lu: decrypted length %lu\n", Lengths[i], Recovered.Length);
        ok(!memcmp(Decrypted, Data, Lengths[i]), "length %lu: decrypted data differs\n", Lengths[i]);
    }

}

START_TEST(SystemFunction005)
{
    static unsigned char KeyBytes[7] = "1234567", Data[32] = "abcdefghijklmnopqrstuvwxyz";
    SYSFUNC pEncrypt = (SYSFUNC)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "SystemFunction004");
    SYSFUNC pDecrypt = (SYSFUNC)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "SystemFunction005");
    struct ustring Plain, Key = { sizeof(KeyBytes), sizeof(KeyBytes), KeyBytes }, Cipher, Recovered;
    unsigned char Output[64 + 16], Decrypted[64];
    ULONG i;
    LONG Result;

    if (!pEncrypt || !pDecrypt)
    {
        skip("SystemFunction004 or SystemFunction005 is missing\n");
        return;
    }

    {
        static const DWORD Cut[] = { 0, 4, 8, 16, 24 };
        unsigned char *Page = VirtualAlloc(NULL, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        DWORD Old;

        Plain.Length = Plain.MaximumLength = 32;
        Plain.Buffer = Data;
        Cipher.Length = 0;
        Cipher.MaximumLength = 64;
        Cipher.Buffer = Output;
        Result = pEncrypt(&Plain, &Key, &Cipher);
        ok(Result == 0 && Cipher.Length == 40, "SystemFunction004(32) returned 0x%lx, length %lu\n", Result, Cipher.Length);
        VirtualProtect(Page + 0x1000, 0x1000, PAGE_NOACCESS, &Old);
        for (i = 0; i < ARRAYSIZE(Cut); i++)
        {
            struct ustring Short;

            Short.Length = Short.MaximumLength = Cut[i];
            Short.Buffer = Page + 0x1000 - Cut[i];
            memcpy(Short.Buffer, Output, Cut[i]);
            Recovered.Length = 0;
            Recovered.MaximumLength = sizeof(Decrypted);
            Recovered.Buffer = Decrypted;
            Result = pDecrypt(&Short, &Key, &Recovered);
            ok(Result == (LONG)0xC00000EF, "cut %lu: SystemFunction005 returned 0x%lx\n", Cut[i], Result);
            ok(Recovered.Length == 0, "cut %lu: decrypted length %lu\n", Cut[i], Recovered.Length);
        }
        memcpy(Page + 0x1000 - 40, Output, 40);
        Cipher.Length = Cipher.MaximumLength = 40;
        Cipher.Buffer = Page + 0x1000 - 40;
        Recovered.Length = 0;
        Recovered.MaximumLength = sizeof(Decrypted);
        Recovered.Buffer = Decrypted;
        Result = pDecrypt(&Cipher, &Key, &Recovered);
        ok(Result == 0 && Recovered.Length == 32 && !memcmp(Decrypted, Data, 32),
           "full: SystemFunction005 returned 0x%lx, length %lu\n", Result, Recovered.Length);
        VirtualFree(Page, 0, MEM_RELEASE);
    }
}
