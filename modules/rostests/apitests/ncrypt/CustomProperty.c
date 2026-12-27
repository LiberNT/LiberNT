/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests custom key properties set with NCRYPT_PERSIST_ONLY_FLAG
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <bcrypt.h>
#include <ncrypt.h>

START_TEST(CustomProperty)
{
    static const WCHAR Name[] = L"CLR IsEphemeral";
    NCRYPT_PROV_HANDLE Provider = 0;
    NCRYPT_KEY_HANDLE Key = 0;
    SECURITY_STATUS Status;
    DWORD Length = 1024, Result = 0;
    BYTE Value = 1, Read = 0;

    Status = NCryptOpenStorageProvider(&Provider, MS_KEY_STORAGE_PROVIDER, 0);
    ok(Status == ERROR_SUCCESS, "NCryptOpenStorageProvider returned %#lx\n", Status);
    if (Status != ERROR_SUCCESS)
        return;

    Status = NCryptCreatePersistedKey(Provider, &Key, BCRYPT_RSA_ALGORITHM, NULL, 0, 0);
    ok(Status == ERROR_SUCCESS, "NCryptCreatePersistedKey returned %#lx\n", Status);
    if (Status != ERROR_SUCCESS)
    {
        NCryptFreeObject(Provider);
        return;
    }

    Status = NCryptSetProperty(Key, Name, &Value, sizeof(Value), NCRYPT_PERSIST_ONLY_FLAG);
    ok(Status == ERROR_SUCCESS, "Setting a custom property before finalizing returned %#lx\n", Status);

    Status = NCryptSetProperty(Key, NCRYPT_LENGTH_PROPERTY, (BYTE *)&Length, sizeof(Length), 0);
    ok(Status == ERROR_SUCCESS, "Setting the length returned %#lx\n", Status);
    Status = NCryptFinalizeKey(Key, 0);
    ok(Status == ERROR_SUCCESS, "NCryptFinalizeKey returned %#lx\n", Status);

    Status = NCryptSetProperty(Key, Name, &Value, sizeof(Value), NCRYPT_PERSIST_ONLY_FLAG);
    ok(Status == ERROR_SUCCESS, "Setting a custom property after finalizing returned %#lx\n", Status);

    Status = NCryptGetProperty(Key, Name, &Read, sizeof(Read), &Result, NCRYPT_PERSIST_ONLY_FLAG);
    ok(Status == ERROR_SUCCESS, "Reading the custom property returned %#lx\n", Status);
    ok(Result == sizeof(Value), "The custom property has %lu bytes\n", Result);
    ok(Read == Value, "The custom property reads %u\n", Read);

    Status = NCryptGetProperty(Key, Name, &Read, sizeof(Read), &Result, 0);
    ok(Status == NTE_NOT_SUPPORTED, "Reading the custom property without NCRYPT_PERSIST_ONLY_FLAG returned %#lx\n", Status);

    Status = NCryptSetProperty(Key, Name, &Value, sizeof(Value), 0);
    ok(Status == NTE_NOT_SUPPORTED, "Setting an unknown property without NCRYPT_PERSIST_ONLY_FLAG returned %#lx\n", Status);

    Status = NCryptGetProperty(Key, L"LiberNT Absent Property", &Read, sizeof(Read), &Result, 0);
    ok(Status == NTE_NOT_SUPPORTED, "Reading a property never set returned %#lx\n", Status);

    Status = NCryptGetProperty(Key, L"LiberNT Absent Property", &Read, sizeof(Read), &Result, NCRYPT_PERSIST_ONLY_FLAG);
    ok(Status == NTE_NOT_FOUND, "Reading a custom property never set returned %#lx\n", Status);

    NCryptFreeObject(Key);
    NCryptFreeObject(Provider);
}
