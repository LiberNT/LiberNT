/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for FormatMessage and resources
 * PROGRAMMERS:     Pierre Schweitzer
 */

#include <apitest.h>
#include <winuser.h>
#include <FormatMessage.h>

WCHAR First[] = L"This is a test message.\r\n";
WCHAR Second[] = L"This is a second test message.\r\n";

static void TestSystemMessageBranding(void)
{
    static const DWORD Ids[] = { ERROR_NETWORK_UNREACHABLE, ERROR_HOST_UNREACHABLE, ERROR_PROTOCOL_UNREACHABLE, ERROR_HOST_DOWN };
    WCHAR Buffer[512];
    DWORD Written;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Ids); i++)
    {
        Written = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                 NULL, Ids[i], 0, Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Written != 0, "Message %lu: error %lu\n", Ids[i], GetLastError());
        if (Written)
            ok(wcsstr(Buffer, L"ReactOS") == NULL, "Message %lu names ReactOS: %S\n", Ids[i], Buffer);
    }
}

static void TestRegistryClassMessages(void)
{
    static const struct
    {
        HRESULT Code;
        PCWSTR Text;
    } Messages[] =
    {
        { REGDB_E_READREGDB, L"Could not read key from registry\r\n" },
        { REGDB_E_WRITEREGDB, L"Could not write key to registry\r\n" },
        { REGDB_E_KEYMISSING, L"Could not find the key in the registry\r\n" },
        { REGDB_E_INVALIDVALUE, L"Invalid value for registry\r\n" },
        { REGDB_E_CLASSNOTREG, L"Class not registered\r\n" },
        { REGDB_E_IIDNOTREG, L"Interface not registered\r\n" },
        { REGDB_E_BADTHREADINGMODEL, L"Threading model entry is not valid\r\n" },
        { REGDB_E_PACKAGEPOLICYVIOLATION, L"A registration in a package violates package-specific policies\r\n" },
        { E_UNEXPECTED, L"Catastrophic failure\r\n" },
        { CO_E_INIT_TLS, L"Thread local storage failure\r\n" },
        { RPC_E_CALL_REJECTED, L"Call was rejected by callee.\r\n" },
        { RPC_E_DISCONNECTED, L"The object invoked has disconnected from its clients.\r\n" },
        { RPC_E_CHANGED_MODE, L"Cannot change thread mode after it is set.\r\n" },
        { DISP_E_MEMBERNOTFOUND, L"Member not found.\r\n" },
        { DISP_E_TYPEMISMATCH, L"Type mismatch.\r\n" },
        { DISP_E_UNKNOWNNAME, L"Unknown name.\r\n" },
        { DISP_E_BADPARAMCOUNT, L"Invalid number of parameters.\r\n" },
        { TYPE_E_CANTLOADLIBRARY, L"Error loading type library/DLL.\r\n" },
        { STG_E_FILENOTFOUND, L"%1 could not be found.\r\n" },
        { CO_E_NOTINITIALIZED, L"CoInitialize has not been called.\r\n" },
        { MK_E_UNAVAILABLE, L"Operation unavailable\r\n" },
        { CO_E_SERVER_EXEC_FAILURE, L"Server execution failed\r\n" },
    };
    WCHAR Buffer[512];
    DWORD Written;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Messages); i++)
    {
        SetLastError(0xdeadbeef);
        Written = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Messages[i].Code,
                                 MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Written == wcslen(Messages[i].Text), "Message %#lx: %lu characters, error %lu\n",
           Messages[i].Code, Written, GetLastError());
        if (Written)
            ok(wcscmp(Buffer, Messages[i].Text) == 0, "Message %#lx: %S\n", Messages[i].Code, Buffer);
    }
}

static void TestSecurityMessages(void)
{
    static const struct
    {
        HRESULT First;
        HRESULT Last;
    } Ranges[] =
    {
        { NTE_BAD_UID, NTE_VBS_CANNOT_DECRYPT_KEY },
        { SEC_E_INSUFFICIENT_MEMORY, SEC_E_NO_AUTHENTICATING_AUTHORITY },
        { SEC_E_BAD_PKGID, SEC_E_INCOMPLETE_MESSAGE },
        { SEC_E_INCOMPLETE_CREDENTIALS, SEC_E_WRONG_PRINCIPAL },
        { SEC_E_TIME_SKEW, SEC_E_ENCRYPT_FAILURE },
        { SEC_E_DECRYPT_FAILURE, SEC_E_UNSUPPORTED_PREAUTH },
        { SEC_E_DELEGATION_REQUIRED, SEC_E_CERT_WRONG_USAGE },
        { SEC_E_DOWNGRADE_DETECTED, SEC_E_KDC_CERT_REVOKED },
        { SEC_E_INVALID_PARAMETER, SEC_E_POLICY_NLTM_ONLY },
        { SEC_E_NO_CONTEXT, SEC_E_MUTUAL_AUTH_FAILED },
        { SEC_E_ONLY_HTTPS_ALLOWED, SEC_E_ONLY_HTTPS_ALLOWED },
        { SEC_E_APPLICATION_PROTOCOL_MISMATCH, SEC_E_APPLICATION_PROTOCOL_MISMATCH },
        { SEC_E_INVALID_UPN_NAME, SEC_E_INSUFFICIENT_BUFFERS },
        { SEC_I_INVALID_SESSION_STATE, SEC_I_INVALID_SESSION_STATE },
        { CRYPT_E_MSG_ERROR, CRYPT_E_STREAM_INSUFFICIENT_DATA },
        { CRYPT_E_BAD_LEN, CRYPT_E_NOT_IN_REVOCATION_DATABASE },
        { CRYPT_E_INVALID_NUMERIC_STRING, CRYPT_E_OBJECT_LOCATOR_OBJECT_NOT_FOUND },
        { CRYPT_E_ASN1_ERROR, CRYPT_E_ASN1_UTF8 },
        { CRYPT_E_ASN1_PDU_TYPE, CRYPT_E_ASN1_NYI },
        { CRYPT_E_ASN1_EXTENDED, CRYPT_E_ASN1_NOEOD },
        { TRUST_E_SYSTEM_ERROR, TRUST_E_TIME_STAMP },
        { TRUST_E_BAD_DIGEST, TRUST_E_MALFORMED_SIGNATURE },
        { TRUST_E_BASIC_CONSTRAINTS, TRUST_E_BASIC_CONSTRAINTS },
        { TRUST_E_FINANCIAL_CRITERIA, TRUST_E_FINANCIAL_CRITERIA },
    };
    WCHAR Buffer[512];
    HRESULT Code;
    DWORD Written;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Ranges); i++)
    {
        for (Code = Ranges[i].First; Code <= Ranges[i].Last; Code++)
        {
            SetLastError(0xdeadbeef);
            Written = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM, NULL, Code,
                                     MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), Buffer, ARRAYSIZE(Buffer), NULL);
            ok(Written > 2 && !wcscmp(Buffer + Written - 2, L"\r\n"),
               "Message %#lx: %lu characters, error %lu\n", Code, Written, GetLastError());
        }
    }
}

static BOOL ContainsBytes(const BYTE *Data, DWORD Size, const void *Pattern, DWORD Length)
{
    DWORD i;

    for (i = 0; i + Length <= Size; i++)
    {
        if (!memcmp(Data + i, Pattern, Length))
            return TRUE;
    }
    return FALSE;
}

static BOOL CALLBACK CheckMessageTableLanguage(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Language, LONG_PTR Param)
{
    static const WCHAR WideName[] = L"ReactOS";
    static const CHAR AnsiName[] = "ReactOS";
    HRSRC Resource = FindResourceExW(Module, Type, Name, Language);
    HGLOBAL Handle = Resource ? LoadResource(Module, Resource) : NULL;
    const BYTE *Data = Handle ? LockResource(Handle) : NULL;
    DWORD Size = Resource ? SizeofResource(Module, Resource) : 0;

    ok(Data != NULL && Size != 0, "Language %04x: no message table, error %lu\n", Language, GetLastError());
    if (Data)
    {
        ok(!ContainsBytes(Data, Size, WideName, sizeof(WideName) - sizeof(WCHAR)) &&
           !ContainsBytes(Data, Size, AnsiName, sizeof(AnsiName) - sizeof(CHAR)),
           "%S: the messages of language %04x name ReactOS\n", (PCWSTR)Param, Language);
    }
    return TRUE;
}

static BOOL CALLBACK CheckMessageTableName(HMODULE Module, LPCWSTR Type, LPWSTR Name, LONG_PTR Param)
{
    return EnumResourceLanguagesW(Module, Type, Name, CheckMessageTableLanguage, Param);
}

static void TestMessageTableBranding(PCWSTR FileName)
{
    HMODULE Module = LoadLibraryExW(FileName, NULL, LOAD_LIBRARY_AS_DATAFILE);

    if (!Module && GetLastError() == ERROR_FILE_NOT_FOUND)
    {
        skip("%S is not installed\n", FileName);
        return;
    }
    ok(Module != NULL, "%S: error %lu\n", FileName, GetLastError());
    if (!Module)
        return;
    ok(EnumResourceNamesW(Module, (LPCWSTR)RT_MESSAGETABLE, CheckMessageTableName, (LONG_PTR)FileName),
       "%S: no message table, error %lu\n", FileName, GetLastError());
    FreeLibrary(Module);
}

START_TEST(FormatMessage)
{
    PWSTR Buffer;
    DWORD Written;

    Buffer = NULL;
    Written = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER,
                             NULL, MSG_FIRST_MESSAGE, 0, (LPWSTR)&Buffer, 0, NULL);
    ok(Written != 0, "Unexpected error: %lx\n", GetLastError());
    ok(Buffer != NULL, "No buffer allocated\n");
    ok(Written == (sizeof(First) - sizeof(UNICODE_NULL)) / sizeof(WCHAR),
       "Invalid size: %ld (expected: %Iu)\n",
       Written, (sizeof(First) - sizeof(UNICODE_NULL)) / sizeof(WCHAR));
    ok(RtlCompareMemory(Buffer, First, sizeof(First) - sizeof(UNICODE_NULL)) ==
                        sizeof(First) - sizeof(UNICODE_NULL),
       "Mismatching string: %S (expected : %S)\n", Buffer, First);
    LocalFree(Buffer);

    Buffer = NULL;
    Written = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER,
                             NULL, MSG_SECOND_MESSAGE, 0, (LPWSTR)&Buffer, 0, NULL);
    ok(Written != 0, "Unexpected error: %lx\n", GetLastError());
    ok(Buffer != NULL, "No buffer allocated\n");
    ok(Written == (sizeof(Second) - sizeof(UNICODE_NULL)) / sizeof(WCHAR),
       "Invalid size: %ld (expected: %Iu)\n",
       Written, (sizeof(Second) - sizeof(UNICODE_NULL)) / sizeof(WCHAR));
    ok(RtlCompareMemory(Buffer, Second, sizeof(Second) - sizeof(UNICODE_NULL)) ==
       sizeof(Second) - sizeof(UNICODE_NULL),
       "Mismatching string: %S (expected: %S)\n", Buffer, Second);
    LocalFree(Buffer);

    Buffer = NULL;
    Written = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER,
                             NULL, MSG_SECOND_MESSAGE + 1, 0, (LPWSTR)&Buffer, 0, NULL);
    ok(Written == 0, "Unexpected success: %ld\n", Written);
    ok(Buffer == NULL, "Unexpected success: %p\n", Buffer);
    ok(GetLastError() == 0x13d, "Unexpected error: %lx\n", GetLastError());

    TestSystemMessageBranding();
    TestMessageTableBranding(L"kernel32.dll");
    TestMessageTableBranding(L"netevent.dll");
    TestRegistryClassMessages();
    TestSecurityMessages();
}
