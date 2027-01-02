/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for AuthzInstallSecurityEventSource and AuthzUninstallSecurityEventSource
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <authz.h>
#include <winreg.h>

#define SECURITY_LOG L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\Security"
#define SOURCE       L"LntAuthzTestSource"
#define SOURCE_KEY   SECURITY_LOG L"\\" SOURCE

typedef union _REGISTRATION
{
    AUTHZ_SOURCE_SCHEMA_REGISTRATION Schema;
    /* Room for a second object type */
    BYTE Buffer[sizeof(AUTHZ_SOURCE_SCHEMA_REGISTRATION) + sizeof(AUTHZ_REGISTRATION_OBJECT_TYPE_NAME_OFFSET)];
} REGISTRATION;

static void
InitRegistration(REGISTRATION *Registration)
{
    ZeroMemory(Registration, sizeof(*Registration));
    Registration->Schema.dwFlags = AUTHZ_ALLOW_MULTIPLE_SOURCE_INSTANCES;
    Registration->Schema.szEventSourceName = (PWSTR)SOURCE;
    Registration->Schema.szEventMessageFile = (PWSTR)L"C:\\messages.dll";
    Registration->Schema.szEventAccessStringsFile = (PWSTR)L"C:\\access.dll";
}

static void
DeleteSource(void)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SECURITY_LOG, 0, KEY_ALL_ACCESS, &Key) == ERROR_SUCCESS)
    {
        RegDeleteTreeW(Key, SOURCE);
        RegCloseKey(Key);
    }
}

static BOOL
SourceExists(void)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SOURCE_KEY, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;

    RegCloseKey(Key);
    return TRUE;
}

static void
CheckValue(int Line, PCWSTR SubKey, PCWSTR Name, DWORD ExpectedType, const void *Expected, DWORD ExpectedSize)
{
    BYTE Data[256];
    DWORD Size = sizeof(Data), Type = REG_NONE;
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, SubKey, 0, KEY_READ, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, Name, NULL, &Type, Data, &Size);
        RegCloseKey(Key);
    }

    if (!Expected)
    {
        ok_(__FILE__, Line)(Error == ERROR_FILE_NOT_FOUND, "%ls: got error %ld\n", Name, Error);
        return;
    }

    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && Type == ExpectedType && Size == ExpectedSize &&
                        !memcmp(Data, Expected, ExpectedSize),
                        "%ls: got error %ld, type %lu, size %lu\n", Name, Error, Type, Size);
}

#define CheckDword(Key, Name, Value) \
    do { DWORD Dword_ = (Value); CheckValue(__LINE__, Key, Name, REG_DWORD, &Dword_, sizeof(Dword_)); } while (0)
#define CheckString(Name, Type, Value) \
    CheckValue(__LINE__, SOURCE_KEY, Name, Type, Value, sizeof(Value))
#define CheckNoValue(Name) \
    CheckValue(__LINE__, SOURCE_KEY, Name, 0, NULL, 0)

static void
Install(int Line, REGISTRATION *Registration, DWORD ExpectedError)
{
    BOOL Result;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Result = AuthzInstallSecurityEventSource(0, Registration ? &Registration->Schema : NULL);
    Error = GetLastError();
    if (ExpectedError == ERROR_SUCCESS)
        ok_(__FILE__, Line)(Result == TRUE, "Install failed, error %lu\n", Error);
    else
        ok_(__FILE__, Line)(Result == FALSE && Error == ExpectedError, "Got %d, error %lu\n", Result, Error);
}

static void
Uninstall(int Line, PCWSTR Name, DWORD ExpectedError)
{
    BOOL Result;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Result = AuthzUninstallSecurityEventSource(0, (PWSTR)Name);
    Error = GetLastError();
    if (ExpectedError == ERROR_SUCCESS)
        ok_(__FILE__, Line)(Result == TRUE, "Uninstall failed, error %lu\n", Error);
    else
        ok_(__FILE__, Line)(Result == FALSE && Error == ExpectedError, "Got %d, error %lu\n", Result, Error);
}

#define ok_install(Registration, Error) Install(__LINE__, Registration, Error)
#define ok_uninstall(Name, Error) Uninstall(__LINE__, Name, Error)

static void
Test_Values(void)
{
    static GUID Guid = { 0x12345678, 0x1234, 0x5678, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    AUTHZ_REGISTRATION_OBJECT_TYPE_NAME_OFFSET *Types;
    REGISTRATION Registration;

    /* What SQL Server Setup asks for */
    InitRegistration(&Registration);
    ok_install(&Registration, ERROR_SUCCESS);
    CheckDword(SOURCE_KEY, L"EventSourceFlags", AUTHZ_ALLOW_MULTIPLE_SOURCE_INSTANCES);
    CheckString(L"EventMessageFile", REG_EXPAND_SZ, L"C:\\messages.dll");
    CheckString(L"ParameterMessageFile", REG_EXPAND_SZ, L"C:\\access.dll");
    CheckNoValue(L"XmlSchemaFile");
    CheckNoValue(L"ExecutableImagePath");
    CheckNoValue(L"ProviderGuid");

    /* A source is only installed once */
    ok_install(&Registration, ERROR_OBJECT_ALREADY_EXISTS);
    ok_uninstall(SOURCE, ERROR_SUCCESS);
    ok(!SourceExists(), "The source is still there\n");
    ok_uninstall(SOURCE, ERROR_FILE_NOT_FOUND);
    DeleteSource();

    /* The files are optional */
    InitRegistration(&Registration);
    Registration.Schema.dwFlags = 0;
    Registration.Schema.szEventMessageFile = NULL;
    Registration.Schema.szEventAccessStringsFile = NULL;
    Registration.Schema.szEventSourceXmlSchemaFile = (PWSTR)L"C:\\schema.xml";
    Registration.Schema.szExecutableImagePath = (PWSTR)L"C:\\program.exe";
    ok_install(&Registration, ERROR_SUCCESS);
    CheckDword(SOURCE_KEY, L"EventSourceFlags", 0);
    CheckNoValue(L"EventMessageFile");
    CheckNoValue(L"ParameterMessageFile");
    CheckString(L"XmlSchemaFile", REG_SZ, L"C:\\schema.xml");
    CheckString(L"ExecutableImagePath", REG_MULTI_SZ, L"C:\\program.exe");
    DeleteSource();

    /* The object types go to a subkey, which is removed with the source */
    InitRegistration(&Registration);
    Types = (PVOID)(Registration.Buffer + FIELD_OFFSET(AUTHZ_SOURCE_SCHEMA_REGISTRATION, ObjectTypeNames));
    Registration.Schema.dwObjectTypeNameCount = 2;
    Types[0].szObjectTypeName = (PWSTR)L"First";
    Types[0].dwOffset = 7;
    Types[1].szObjectTypeName = (PWSTR)L"Second";
    Types[1].dwOffset = 9;
    ok_install(&Registration, ERROR_SUCCESS);
    CheckDword(SOURCE_KEY L"\\ObjectNames", L"First", 7);
    CheckDword(SOURCE_KEY L"\\ObjectNames", L"Second", 9);
    ok_uninstall(SOURCE, ERROR_SUCCESS);
    ok(!SourceExists(), "The source is still there\n");
    DeleteSource();

    /* The provider of a migrated publisher is only read with the flag */
    InitRegistration(&Registration);
    Registration.Schema.pReserved = &Guid;
    ok_install(&Registration, ERROR_SUCCESS);
    CheckNoValue(L"ProviderGuid");
    DeleteSource();

    Registration.Schema.dwFlags = AUTHZ_MIGRATED_LEGACY_PUBLISHER;
    ok_install(&Registration, ERROR_SUCCESS);
    CheckDword(SOURCE_KEY, L"EventSourceFlags", AUTHZ_MIGRATED_LEGACY_PUBLISHER);
    CheckString(L"ProviderGuid", REG_EXPAND_SZ, L"{12345678-1234-5678-0102-030405060708}");
    CheckString(L"EventMessageFile", REG_EXPAND_SZ, L"C:\\messages.dll");
    DeleteSource();
}

static void
Test_Parameters(void)
{
    REGISTRATION Registration;
    WCHAR LongName[300];
    DWORD i;
    HKEY Key;

    ok_install(NULL, ERROR_INVALID_PARAMETER);

    InitRegistration(&Registration);
    Registration.Schema.szEventSourceName = NULL;
    ok_install(&Registration, ERROR_BADKEY);

    /* An empty name is the key of the log itself. Do not try to uninstall it: Windows 11 deletes the log. */
    Registration.Schema.szEventSourceName = (PWSTR)L"";
    ok_install(&Registration, ERROR_OBJECT_ALREADY_EXISTS);

    for (i = 0; i < _countof(LongName) - 1; i++)
        LongName[i] = L'a';
    LongName[i] = UNICODE_NULL;
    Registration.Schema.szEventSourceName = LongName;
    ok_install(&Registration, ERROR_INVALID_PARAMETER);

    InitRegistration(&Registration);
    Registration.Schema.dwFlags = AUTHZ_MIGRATED_LEGACY_PUBLISHER;
    ok_install(&Registration, ERROR_INVALID_PARAMETER);
    CheckDword(SOURCE_KEY, L"EventSourceFlags", AUTHZ_MIGRATED_LEGACY_PUBLISHER);
    DeleteSource();

    /* A key without values is a source too */
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, SOURCE_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) == ERROR_SUCCESS)
        RegCloseKey(Key);
    InitRegistration(&Registration);
    ok_install(&Registration, ERROR_OBJECT_ALREADY_EXISTS);
    CheckNoValue(L"EventSourceFlags");
    DeleteSource();

    Registration.Schema.szEventSourceName = (PWSTR)L"\\" SOURCE;
    ok_install(&Registration, ERROR_BAD_PATHNAME);
    ok_uninstall(L"\\" SOURCE, ERROR_BAD_PATHNAME);

    ok_uninstall(NULL, ERROR_INVALID_PARAMETER);
}

static void
Test_AccessDenied(void)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(SidBuffer);
    SID_AND_ATTRIBUTES Admins = { SidBuffer, 0 };
    REGISTRATION Registration;
    HANDLE Token = NULL, Restricted = NULL;
    BOOL Impersonating = FALSE;

    if (CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, SidBuffer, &Size) &&
        OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token) &&
        CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Admins, 0, NULL, 0, NULL, &Restricted))
    {
        Impersonating = ImpersonateLoggedOnUser(Restricted);
    }

    ok(Impersonating, "No restricted token, error %lu\n", GetLastError());
    if (Impersonating)
    {
        InitRegistration(&Registration);
        ok_install(&Registration, ERROR_ACCESS_DENIED);
        ok_uninstall(SOURCE, ERROR_ACCESS_DENIED);
        RevertToSelf();
        ok(!SourceExists(), "The source was installed\n");
        DeleteSource();
    }

    if (Restricted)
        CloseHandle(Restricted);
    if (Token)
        CloseHandle(Token);
}

START_TEST(SecurityEventSource)
{
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, SECURITY_LOG, 0, KEY_ALL_ACCESS, &Key);
    if (Error != ERROR_SUCCESS)
    {
        skip("No write access to the security log key, error %ld\n", Error);
        return;
    }
    RegCloseKey(Key);

    DeleteSource();
    Test_Values();
    Test_Parameters();
    Test_AccessDenied();
}
