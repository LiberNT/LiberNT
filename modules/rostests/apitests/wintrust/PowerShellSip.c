/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the signature block of PowerShell scripts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <mssip.h>
#include <strsafe.h>

#define BLOCK_BEGIN "\r\n# SIG # Begin signature block\r\n"
#define BLOCK_END "# SIG # End signature block\r\n"
#define BLOCK BLOCK_BEGIN "# AQIDBAUG\r\n" BLOCK_END
#define MESSAGE_LENGTH 50
#define MESSAGE_LINE1 "AQgPFh0kKzI5QEdOVVxjanF4f4aNlJuiqbC3vsXM09rh6O/2/QQLEhkgJy41PENK"
#define MESSAGE_LINE2 "UVg="

static GUID PsSubject = { 0x603BCC1F, 0x4B59, 0x4E08, { 0xB7, 0x24, 0xD2, 0xC6, 0x29, 0x7E, 0xF3, 0x51 } };
static SIP_DISPATCH_INFO Sip;
static HCRYPTPROV Provider;
static WCHAR TempDir[MAX_PATH];

static VOID
WriteBytes(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Success = WriteFile(File, Data, Size, &Written, NULL);
    ok(Success && Written == Size, "WriteFile(%ls) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static VOID
CheckBytes(int Line, PCWSTR Path, const void *Expected, DWORD ExpectedSize)
{
    static BYTE Data[8192];
    HANDLE File;
    DWORD Read = 0;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Data, sizeof(Data) - 1, &Read, NULL);
    CloseHandle(File);
    Data[Read] = 0;
    ok_(__FILE__, Line)(Read == ExpectedSize && !memcmp(Data, Expected, ExpectedSize),
                        "%ls has %lu bytes, expected %lu: '%s'\n", Path, Read, ExpectedSize, (PCSTR)Data);
}

static VOID
InitSubject(SIP_SUBJECTINFO *Subject, PCWSTR Path, HANDLE File, PCSTR Algorithm)
{
    ZeroMemory(Subject, sizeof(*Subject));
    Subject->cbSize = sizeof(*Subject);
    Subject->pgSubjectType = &PsSubject;
    Subject->hFile = File;
    Subject->pwsFileName = Path;
    Subject->pwsDisplayName = Path;
    Subject->hProv = Provider;
    Subject->DigestAlgorithm.pszObjId = (PSTR)Algorithm;
    Subject->dwEncodingType = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
}

static VOID
CheckDigest(int Line, SIP_SUBJECTINFO *Subject, ALG_ID Algorithm, PCWSTR Content, DWORD Length)
{
    static const BYTE SipInfo[] =
    {
        0x30, 0x26, 0x02, 0x03, 0x01, 0x00, 0x00, 0x04, 0x10, 0x1F, 0xCC, 0x3B, 0x60, 0x59, 0x4B, 0x08,
        0x4E, 0xB7, 0x24, 0xD2, 0xC6, 0x29, 0x7E, 0xF3, 0x51, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02,
        0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00
    };
    union { SIP_INDIRECT_DATA Data; BYTE Bytes[1024]; } Buffer;
    BYTE Expected[64];
    DWORD Size = 0, ExpectedSize = sizeof(Expected);
    HCRYPTHASH Hash;
    BOOL Success;

    Success = CryptCreateHash(Provider, Algorithm, 0, 0, &Hash);
    ok_(__FILE__, Line)(Success, "CryptCreateHash failed with %lx\n", GetLastError());
    if (!Success)
        return;
    CryptHashData(Hash, (const BYTE *)Content, Length * sizeof(WCHAR), 0);
    Success = CryptGetHashParam(Hash, HP_HASHVAL, Expected, &ExpectedSize, 0);
    ok_(__FILE__, Line)(Success, "CryptGetHashParam failed with %lx\n", GetLastError());
    CryptDestroyHash(Hash);

    Success = Sip.pfCreate(Subject, &Size, NULL);
    ok_(__FILE__, Line)(Success, "The size query failed with %lx\n", GetLastError());
    ok_(__FILE__, Line)(Size == sizeof(SIP_INDIRECT_DATA) + sizeof(SPC_SIPINFO_OBJID) + sizeof(SipInfo) +
                                strlen(Subject->DigestAlgorithm.pszObjId) + 1 + ExpectedSize, "Size is %lu\n", Size);
    Size = sizeof(Buffer);
    ZeroMemory(&Buffer, sizeof(Buffer));
    Success = Sip.pfCreate(Subject, &Size, &Buffer.Data);
    ok_(__FILE__, Line)(Success, "Creating the digest failed with %lx\n", GetLastError());
    if (!Success)
        return;
    ok_(__FILE__, Line)(!strcmp(Buffer.Data.Data.pszObjId, SPC_SIPINFO_OBJID), "The data is a %s\n", Buffer.Data.Data.pszObjId);
    ok_(__FILE__, Line)(Buffer.Data.Data.Value.cbData == sizeof(SipInfo) &&
                        !memcmp(Buffer.Data.Data.Value.pbData, SipInfo, sizeof(SipInfo)), "Wrong SIP information\n");
    ok_(__FILE__, Line)(!strcmp(Buffer.Data.DigestAlgorithm.pszObjId, Subject->DigestAlgorithm.pszObjId),
                        "The algorithm is %s\n", Buffer.Data.DigestAlgorithm.pszObjId);
    ok_(__FILE__, Line)(Buffer.Data.Digest.cbData == ExpectedSize &&
                        !memcmp(Buffer.Data.Digest.pbData, Expected, ExpectedSize), "Wrong digest\n");

    Success = Sip.pfVerify(Subject, &Buffer.Data);
    ok_(__FILE__, Line)(Success, "Verifying the digest failed with %lx\n", GetLastError());
    Buffer.Data.Digest.pbData[0] ^= 1;
    SetLastError(0xdeadbeef);
    Success = Sip.pfVerify(Subject, &Buffer.Data);
    ok_(__FILE__, Line)(!Success && GetLastError() == TRUST_E_BAD_DIGEST, "A wrong digest gave %d, error %lx\n", Success, GetLastError());
}

static VOID
CheckNoDigest(int Line, SIP_SUBJECTINFO *Subject, DWORD Error)
{
    BYTE Buffer[1024];
    DWORD Size = sizeof(Buffer);
    BOOL Success;

    SetLastError(0xdeadbeef);
    Success = Sip.pfCreate(Subject, &Size, (SIP_INDIRECT_DATA *)Buffer);
    ok_(__FILE__, Line)(!Success && GetLastError() == Error, "Creating the digest gave %d, error %lx, expected %lx\n",
                        Success, GetLastError(), Error);
}

static VOID
CheckMessage(int Line, SIP_SUBJECTINFO *Subject, const BYTE *Expected, DWORD ExpectedSize, DWORD Error)
{
    BYTE Message[256];
    DWORD Encoding = 0, Size = 0;
    BOOL Success;

    SetLastError(0xdeadbeef);
    Success = Sip.pfGet(Subject, &Encoding, 0, &Size, NULL);
    ok_(__FILE__, Line)(Success == !Error, "The size query gave %d, error %lx\n", Success, GetLastError());
    if (Error)
    {
        /* The 32-bit Windows 11 runs out of memory on a block without an end. */
        ok_(__FILE__, Line)(GetLastError() == Error ||
                            (sizeof(void *) == 4 && Error == ERROR_BAD_FORMAT && GetLastError() == ERROR_NOT_ENOUGH_MEMORY),
                            "Error is %lx, expected %lx\n", GetLastError(), Error);
        return;
    }
    ok_(__FILE__, Line)(Size == ExpectedSize, "Size is %lu, expected %lu\n", Size, ExpectedSize);
    if (!ExpectedSize || Size != ExpectedSize)
        return;
    ok_(__FILE__, Line)(Encoding == (X509_ASN_ENCODING | PKCS_7_ASN_ENCODING), "Encoding is %lx\n", Encoding);

    Size = ExpectedSize - 1;
    SetLastError(0xdeadbeef);
    Success = Sip.pfGet(Subject, &Encoding, 0, &Size, Message);
    ok_(__FILE__, Line)(!Success && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == ExpectedSize,
                        "A small buffer gave %d, error %lx, size %lu\n", Success, GetLastError(), Size);
    Size = sizeof(Message);
    Success = Sip.pfGet(Subject, &Encoding, 0, &Size, Message);
    ok_(__FILE__, Line)(Success && Size == ExpectedSize && !memcmp(Message, Expected, ExpectedSize),
                        "Reading the message gave %d, error %lx, size %lu\n", Success, GetLastError(), Size);
    Size = sizeof(Message);
    SetLastError(0xdeadbeef);
    Success = Sip.pfGet(Subject, &Encoding, 1, &Size, Message);
    ok_(__FILE__, Line)(!Success && GetLastError() == ERROR_INVALID_PARAMETER, "Message 1 gave %d, error %lx\n", Success, GetLastError());
}

static VOID
FillMessage(BYTE *Message)
{
    DWORD Index;

    for (Index = 0; Index < MESSAGE_LENGTH; Index++)
        Message[Index] = (BYTE)(Index * 7 + 1);
}

static VOID
TestRoundTrip(int Line, PCWSTR Name, const void *Input, DWORD InputSize, PCWSTR Text, DWORD TextLength, PCSTR Block, BOOL Wide)
{
    WCHAR Path[MAX_PATH];
    BYTE Message[MESSAGE_LENGTH], Expected[2048];
    SIP_SUBJECTINFO Subject;
    DWORD Index = 0xdeadbeef, Size, Position;
    HANDLE File;
    BOOL Success;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", TempDir, Name);
    WriteBytes(Path, Input, InputSize);
    InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    CheckDigest(Line, &Subject, CALG_SHA_256, Text, TextLength);
    CheckMessage(Line, &Subject, NULL, 0, 0);

    FillMessage(Message);
    Success = Sip.pfPut(&Subject, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, &Index, sizeof(Message), Message);
    ok_(__FILE__, Line)(Success && !Index, "Storing the message gave %d, error %lx, index %lu\n", Success, GetLastError(), Index);
    memcpy(Expected, Input, InputSize);
    Size = InputSize;
    for (Position = 0; Block[Position]; Position++)
    {
        Expected[Size++] = Block[Position];
        if (Wide)
            Expected[Size++] = 0;
    }
    CheckBytes(Line, Path, Expected, Size);
    CheckDigest(Line, &Subject, CALG_SHA_256, Text, TextLength);
    CheckMessage(Line, &Subject, Message, sizeof(Message), 0);

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    InitSubject(&Subject, Path, File, szOID_OIWSEC_sha1);
    CheckDigest(Line, &Subject, CALG_SHA1, Text, TextLength);
    CheckMessage(Line, &Subject, Message, sizeof(Message), 0);
    CloseHandle(File);

    InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    SetLastError(0xdeadbeef);
    Success = Sip.pfRemove(&Subject, 1);
    ok_(__FILE__, Line)(!Success && GetLastError() == ERROR_INVALID_PARAMETER, "Removing message 1 gave %d, error %lx\n", Success, GetLastError());
    Success = Sip.pfRemove(&Subject, 0);
    ok_(__FILE__, Line)(Success, "Removing the message failed with %lx\n", GetLastError());
    CheckBytes(Line, Path, Input, InputSize);
    Success = Sip.pfRemove(&Subject, 0);
    ok_(__FILE__, Line)(Success, "Removing no message failed with %lx\n", GetLastError());
    CheckBytes(Line, Path, Input, InputSize);
    DeleteFileW(Path);
}

#define ROUNDTRIP(Name, Input, Text, Block, Wide) \
    TestRoundTrip(__LINE__, Name, Input, sizeof(Input) - 1, Text, ARRAYSIZE(Text) - 1, Block, Wide)
#define HASH_BLOCK BLOCK_BEGIN "# " MESSAGE_LINE1 "\r\n# " MESSAGE_LINE2 "\r\n" BLOCK_END
#define XML_BLOCK "\r\n<!-- SIG # Begin signature block -->\r\n<!-- " MESSAGE_LINE1 " -->\r\n<!-- " MESSAGE_LINE2 \
                  " -->\r\n<!-- SIG # End signature block -->\r\n"
#define MOF_BLOCK "\r\n/* SIG # Begin signature block */\r\n/* " MESSAGE_LINE1 " */\r\n/* " MESSAGE_LINE2 \
                  " */\r\n/* SIG # End signature block */\r\n"

static VOID
TestDamaged(int Line, PCSTR Input, PCSTR Text, DWORD DigestError, DWORD MessageSize, DWORD MessageError, PCSTR Removed)
{
    static const BYTE Message[] = { 1, 2, 3, 4, 5, 6 };
    WCHAR Path[MAX_PATH], Wide[256];
    SIP_SUBJECTINFO Subject;
    BOOL Success;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\damaged.ps1", TempDir);
    WriteBytes(Path, Input, (DWORD)strlen(Input));
    InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    if (DigestError)
        CheckNoDigest(Line, &Subject, DigestError);
    else
        CheckDigest(Line, &Subject, CALG_SHA_256, Wide, MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, ARRAYSIZE(Wide)) - 1);
    CheckMessage(Line, &Subject, Message, MessageSize, MessageError);
    Success = Sip.pfRemove(&Subject, 0);
    ok_(__FILE__, Line)(Success, "Removing the message failed with %lx\n", GetLastError());
    CheckBytes(Line, Path, Removed, (DWORD)strlen(Removed));
    DeleteFileW(Path);
}

#define DAMAGED(...) TestDamaged(__LINE__, __VA_ARGS__)

static VOID
TestSubjects(VOID)
{
    static const struct { PCWSTR Name; BOOL Script; } Names[] =
    {
        { L"a.ps1", TRUE }, { L"a.PS1", TRUE }, { L"a.psm1", TRUE }, { L"a.psd1", TRUE }, { L"a.ps1xml", TRUE },
        { L"a.psc1", TRUE }, { L"a.cdxml", TRUE }, { L"a.mof", TRUE }, { L"a.txt", FALSE }, { L"a.pssc", FALSE },
        { L"a.psrc", FALSE }, { L"a.xaml", FALSE },
    };
    WCHAR Path[MAX_PATH];
    SIP_SUBJECTINFO Subject;
    MS_ADDINFO_BLOB Blob = { sizeof(Blob) };
    GUID Guid;
    BOOL Success;
    DWORD Index;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", TempDir, Names[Index].Name);
        WriteBytes(Path, "abcd", 4);
        ZeroMemory(&Guid, sizeof(Guid));
        SetLastError(0xdeadbeef);
        Success = CryptSIPRetrieveSubjectGuid(Path, NULL, &Guid);
        ok(Success == Names[Index].Script, "%ls: %d, error %lx\n", Names[Index].Name, Success, GetLastError());
        if (Names[Index].Script)
            ok(IsEqualGUID(&Guid, &PsSubject), "%ls: wrong subject\n", Names[Index].Name);
        else
            ok(GetLastError() == TRUST_E_SUBJECT_FORM_UNKNOWN, "%ls: error %lx\n", Names[Index].Name, GetLastError());
        InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
        if (Names[Index].Script)
            CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"abcd", 4);
        else
            CheckNoDigest(__LINE__, &Subject, ERROR_INVALID_PARAMETER);
        DeleteFileW(Path);
    }

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\be.ps1", TempDir);
    WriteBytes(Path, "\xFE\xFF\0a\0b", 6);
    InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    CheckNoDigest(__LINE__, &Subject, ERROR_INVALID_DATA);
    CheckMessage(__LINE__, &Subject, NULL, 0, ERROR_INVALID_DATA);
    DeleteFileW(Path);

    InitSubject(&Subject, L"C:\\none\\memory.ps1", INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    Subject.dwUnionChoice = MSSIP_ADDINFO_BLOB;
    Subject.psBlob = &Blob;
    Blob.pbMemObject = (BYTE *)"abcdef";
    Blob.cbMemObject = 6;
    CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"abcdef", 6);
    CheckMessage(__LINE__, &Subject, NULL, 0, 0);
    Blob.pbMemObject = (BYTE *)"\xEF\xBB\xBF" "abc";
    CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"\xFEFF" L"abc", 4);
    Blob.pbMemObject = (BYTE *)L"abc";
    CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"abc", 3);
    Blob.pbMemObject = (BYTE *)L"\xFEFF" L"ab";
    CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"\xFEFF" L"ab", 3);
    Blob.pbMemObject = (BYTE *)"abcd" BLOCK;
    Blob.cbMemObject = sizeof("abcd" BLOCK) - 1;
    CheckDigest(__LINE__, &Subject, CALG_SHA_256, L"abcd", 4);
    CheckMessage(__LINE__, &Subject, (const BYTE *)"\1\2\3\4\5\6", 6, 0);
    Subject.pwsFileName = Subject.pwsDisplayName = NULL;
    CheckNoDigest(__LINE__, &Subject, ERROR_INVALID_PARAMETER);
}

static VOID
TestSecondSignature(VOID)
{
    static const CHAR Expected[] = "abcd" HASH_BLOCK HASH_BLOCK;
    WCHAR Path[MAX_PATH];
    BYTE Message[MESSAGE_LENGTH];
    SIP_SUBJECTINFO Subject;
    DWORD Index;
    BOOL Success;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\twice.ps1", TempDir);
    WriteBytes(Path, "abcd", 4);
    InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
    FillMessage(Message);
    for (Index = 0; Index < 2; Index++)
    {
        DWORD Stored = 0xdeadbeef;

        Success = Sip.pfPut(&Subject, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, &Stored, sizeof(Message), Message);
        ok(Success && !Stored, "Storing message %lu gave %d, error %lx, index %lu\n", Index, Success, GetLastError(), Stored);
    }
    CheckBytes(__LINE__, Path, Expected, sizeof(Expected) - 1);
    CheckNoDigest(__LINE__, &Subject, TRUST_E_BAD_DIGEST);
    Success = Sip.pfRemove(&Subject, 0);
    ok(Success, "Removing the messages failed with %lx\n", GetLastError());
    CheckBytes(__LINE__, Path, "abcd", 4);
    DeleteFileW(Path);
}

static VOID
TestDefaultProvider(VOID)
{
    static const struct { PCSTR Oid; ALG_ID Algorithm; } Algorithms[] =
    {
        { szOID_RSA_MD5, CALG_MD5 }, { szOID_OIWSEC_sha1, CALG_SHA1 }, { szOID_NIST_sha256, CALG_SHA_256 },
        { szOID_NIST_sha384, CALG_SHA_384 }, { szOID_NIST_sha512, CALG_SHA_512 },
    };
    WCHAR Path[MAX_PATH];
    SIP_SUBJECTINFO Subject;
    DWORD Index;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\default.ps1", TempDir);
    WriteBytes(Path, "abcd", 4);
    for (Index = 0; Index < ARRAYSIZE(Algorithms); Index++)
    {
        winetest_push_context("%s", Algorithms[Index].Oid);
        InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, Algorithms[Index].Oid);
        CheckDigest(__LINE__, &Subject, Algorithms[Index].Algorithm, L"abcd", 4);
        Subject.hProv = 0;
        if (Algorithms[Index].Algorithm == CALG_MD5 || Algorithms[Index].Algorithm == CALG_SHA1)
            CheckDigest(__LINE__, &Subject, Algorithms[Index].Algorithm, L"abcd", 4);
        else
            CheckNoDigest(__LINE__, &Subject, NTE_BAD_ALGID);
        winetest_pop_context();
    }
    DeleteFileW(Path);
}

#define TEXT_ANSI CP_ACP
#define TEXT_UTF8 CP_UTF8
#define TEXT_UTF16 1200

/* B, E and D are the first, last and data line of a signature, S is a whole one, R is CR LF, N is LF and C is CR. */
static DWORD
ExpandLayout(PSTR Output, PCSTR Layout, PCSTR Prefix, PCSTR Suffix)
{
    PSTR Position = Output;

    for (; *Layout; Layout++)
    {
        switch (*Layout)
        {
            case 'B': Position += sprintf(Position, "%sSIG # Begin signature block%s", Prefix, Suffix); break;
            case 'E': Position += sprintf(Position, "%sSIG # End signature block%s", Prefix, Suffix); break;
            case 'D': Position += sprintf(Position, "%sAQIDBAUG%s", Prefix, Suffix); break;
            case 'S': Position += ExpandLayout(Position, "RBRDRER", Prefix, Suffix); break;
            case 'R': *Position++ = '\r'; *Position++ = '\n'; break;
            case 'N': *Position++ = '\n'; break;
            case 'C': *Position++ = '\r'; break;
            default: *Position++ = *Layout; break;
        }
    }
    *Position = ANSI_NULL;
    return (DWORD)(Position - Output);
}

static VOID
TestLayout(PCSTR Input, PCSTR Content, DWORD DigestError, DWORD MessageSize, DWORD MessageError)
{
    static const struct
    {
        PCWSTR Name;
        PCSTR Prefix;
        PCSTR Suffix;
        BOOL Wide;
    } Forms[] =
    {
        { L"layout.ps1", "# ", "", FALSE },
        { L"layoutw.ps1", "# ", "", TRUE },
        { L"layout.ps1xml", "<!-- ", " -->", FALSE },
        { L"layout.mof", "/* ", " */", FALSE },
    };
    static const BYTE Message[] = { 1, 2, 3, 4, 5, 6 };
    static CHAR Text[1024], Kept[1024];
    static WCHAR WideText[1024], WideKept[1024];
    WCHAR Path[MAX_PATH];
    SIP_SUBJECTINFO Subject;
    DWORD Form, Index, Size, KeptSize;
    BOOL Success;

    for (Form = 0; Form < ARRAYSIZE(Forms); Form++)
    {
        /* The byte order mark counts as a character in front of the line break. */
        if (Forms[Form].Wide && *Input == 'N')
            continue;
        Size = ExpandLayout(Text, Input, Forms[Form].Prefix, Forms[Form].Suffix);
        KeptSize = ExpandLayout(Kept, Content, Forms[Form].Prefix, Forms[Form].Suffix);
        WideText[0] = WideKept[0] = 0xFEFF;
        for (Index = 0; Index < Size; Index++)
            WideText[Index + 1] = (UCHAR)Text[Index];
        for (Index = 0; Index < KeptSize; Index++)
            WideKept[Index + 1] = (UCHAR)Kept[Index];

        winetest_push_context("%s in %ls", Input, Forms[Form].Name);
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", TempDir, Forms[Form].Name);
        if (Forms[Form].Wide)
            WriteBytes(Path, WideText, (Size + 1) * sizeof(WCHAR));
        else
            WriteBytes(Path, Text, Size);
        InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
        if (DigestError)
            CheckNoDigest(__LINE__, &Subject, DigestError);
        else if (Forms[Form].Wide)
            CheckDigest(__LINE__, &Subject, CALG_SHA_256, WideKept, KeptSize + 1);
        else
            CheckDigest(__LINE__, &Subject, CALG_SHA_256, WideKept + 1, KeptSize);
        CheckMessage(__LINE__, &Subject, Message, MessageSize, MessageError);
        /* Windows 11 crashes when it removes a signature from the start of a file. */
        if (KeptSize > 2 || is_reactos())
        {
            Success = Sip.pfRemove(&Subject, 0);
            ok(Success, "Removing the message failed with %lx\n", GetLastError());
            if (Forms[Form].Wide)
                CheckBytes(__LINE__, Path, (const BYTE *)WideKept, (KeptSize + 1) * sizeof(WCHAR));
            else
                CheckBytes(__LINE__, Path, (const BYTE *)Kept, KeptSize);
        }
        DeleteFileW(Path);
        winetest_pop_context();
    }
}

static VOID
TestLayouts(VOID)
{
    TestLayout("abcdS", "abcd", 0, 6, 0);
    TestLayout("RBRDRER", "", 0, 6, 0);
    TestLayout("NBRDRER", "N", 0, 0, 0);
    TestLayout("abcdRBNxyS", "abcd", TRUST_E_BAD_DIGEST, 6, 0);
    TestLayout("abcdRBCxyS", "abcd", TRUST_E_BAD_DIGEST, 6, 0);
    TestLayout("abcdNBRxyS", "abc", TRUST_E_BAD_DIGEST, 6, 0);
    TestLayout("abcdCBRxyS", "abc", TRUST_E_BAD_DIGEST, 6, 0);
    TestLayout("abcdRBRxyS", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRxyRER", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRxyER", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRxyBRDRER", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRExyRDRER", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRERDRER", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRER ", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRERS", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdSS", "abcd", TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT);
    TestLayout("abcd BRxyS", "abcd BRxy", 0, 6, 0);
    TestLayout("abcdBS", "abcdB", 0, 6, 0);
    TestLayout("abcd B tail", "abcd B tail", 0, 0, 0);
    TestLayout("abcdBRDRER", "abcdBRDRER", 0, 0, 0);
    TestLayout("abcdRERxyS", "abcdRERxy", 0, 6, 0);
    TestLayout("abcdRERS", "abcdRER", 0, 6, 0);
    TestLayout("abcd DS", "abcd D", 0, 6, 0);
    TestLayout("abcdE", "abcdE", 0, 0, 0);
    TestLayout("abcdRBRDREN", "abcd", 0, 6, 0);
    TestLayout("abcdRBRDRE", "abcd", 0, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDRERR", "abcd", 0, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRRDRER", "abcd", 0, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRDNER", "abcd", 0, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBRS", "abcd", 0, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRBS", "abcd", 0, 0, ERROR_INVALID_DATA);
    TestLayout("abcdRBRDRBRDRER", "abcd", 0, 0, ERROR_INVALID_DATA);
    TestLayout("abcdRB RDRER", "abcd", 0, 0, 0);
    TestLayout("abcdRBNDRER", "abcd", 0, 0, 0);
    TestLayout("abcdNBRDRER", "abc", 0, 0, 0);
    TestLayout("abcdNBNDNEN", "abc", 0, 0, 0);
    TestLayout("abcdRBRD ER", "abcd", ERROR_BAD_FORMAT, 0, ERROR_BAD_FORMAT);
    TestLayout("abcdRB", "abcd", ERROR_BAD_FORMAT, 0, 0);
    TestLayout("abcdRBR", "abcd", ERROR_BAD_FORMAT, 0, ERROR_BAD_FORMAT);
    /* LiberNT refuses text in the first line of the signature that is not part of it. */
    if (is_reactos())
        TestLayout("abcdRBxyS", "abcd", TRUST_E_BAD_DIGEST, 6, 0);
}

static VOID
CheckEncoding(int Line, const BYTE *Data, DWORD Size, UINT FileText, UINT MemoryText)
{
    static WCHAR Text[4096];
    WCHAR Path[MAX_PATH];
    SIP_SUBJECTINFO Subject;
    MS_ADDINFO_BLOB Blob = { sizeof(Blob), Size, (BYTE *)Data };
    UINT Memory, CodePage;
    DWORD Length;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\encoding.ps1", TempDir);
    WriteBytes(Path, Data, Size);
    for (Memory = 0; Memory < 2; Memory++)
    {
        CodePage = Memory ? MemoryText : FileText;
        if (CodePage == TEXT_UTF16)
        {
            memcpy(Text, Data, Size);
            Length = Size / sizeof(WCHAR);
        }
        else
        {
            Length = MultiByteToWideChar(CodePage, 0, (PCSTR)Data, Size, Text, ARRAYSIZE(Text));
        }
        InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
        if (Memory)
        {
            Subject.dwUnionChoice = MSSIP_ADDINFO_BLOB;
            Subject.psBlob = &Blob;
        }
        winetest_push_context("%s", Memory ? "memory" : "file");
        CheckDigest(Line, &Subject, CALG_SHA_256, Text, Length);
        winetest_pop_context();
    }
    DeleteFileW(Path);
}

static VOID
CheckUtf8At(int Line, PCSTR Start, DWORD Offset, PCSTR Bytes, UINT FileText, UINT MemoryText)
{
    BYTE Data[1000];

    memset(Data, 'a', sizeof(Data));
    memcpy(Data, Start, strlen(Start));
    memcpy(Data + Offset, Bytes, strlen(Bytes));
    CheckEncoding(Line, Data, sizeof(Data), FileText, MemoryText);
}

static VOID
CheckUtf16After(int Line, DWORD Count, WCHAR Special, UINT FileText, UINT MemoryText)
{
    WCHAR Text[600];
    DWORD Index;

    for (Index = 0; Index < ARRAYSIZE(Text); Index++)
        Text[Index] = Index < Count ? 0x5D0 + Index % 20 : L'a';
    if (Special)
        Text[ARRAYSIZE(Text) / 2 + Count] = Special;
    CheckEncoding(Line, (BYTE *)Text, sizeof(Text), FileText, MemoryText);
}

#define ENCODING(Text, FileText, MemoryText) \
    CheckEncoding(__LINE__, (const BYTE *)(Text), sizeof(Text) - sizeof((Text)[0]), FileText, MemoryText)

static VOID
TestEncodings(VOID)
{
    CheckUtf8At(__LINE__, "", 0, "\xC3\xA9", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 30, "\xC3\xA9", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 31, "\xC3\xA9", TEXT_ANSI, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 32, "\xC3\xA9", TEXT_ANSI, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 900, "\xC3\xA9", TEXT_ANSI, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 29, "\xE2\x82\xAC", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "", 30, "\xE2\x82\xAC", TEXT_ANSI, TEXT_UTF8);
    CheckUtf8At(__LINE__, "\xC3\xA9", 31, "\xC3\xA9", TEXT_ANSI, TEXT_UTF8);
    CheckUtf8At(__LINE__, "\xC3\xA9", 900, "\xC3\xA9", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "\xC3\xA9", 900, "\xE9", TEXT_UTF8, TEXT_ANSI);
    CheckUtf8At(__LINE__, "\xC3\xA9", 20, "\xE9", TEXT_ANSI, TEXT_ANSI);
    CheckUtf8At(__LINE__, "\xEF\xBB\xBF", 900, "\xC3\xA9", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "\xEF\xBB\xBF", 31, "\xC3\xA9", TEXT_UTF8, TEXT_UTF8);
    CheckUtf8At(__LINE__, "\xEF\xBB\xBF", 900, "\xE9", TEXT_UTF8, TEXT_UTF8);

    ENCODING(L"ab", TEXT_UTF16, TEXT_UTF16);
    ENCODING(L"a\r\nb", TEXT_UTF16, TEXT_UTF16);
    ENCODING(L"a\x05D0\x05D1", TEXT_UTF16, TEXT_UTF16);
    ENCODING(L"\x4E00\x4E01\x4E02\x4E03", TEXT_UTF16, TEXT_UTF16);
    ENCODING(L"\x05D0\x05D1\x05D2\x05D3", TEXT_ANSI, TEXT_ANSI);
    ENCODING(L"a\0b\0", TEXT_ANSI, TEXT_ANSI);
    ENCODING(L"abc\xFFFF", TEXT_ANSI, TEXT_ANSI);
    ENCODING(L"abc\xFFFE", TEXT_ANSI, TEXT_ANSI);
    ENCODING(L"abc\x0A0D", TEXT_ANSI, TEXT_ANSI);
    ENCODING("a\0bcdefg", TEXT_UTF16, TEXT_UTF16);
    ENCODING("a\0b\0c", TEXT_ANSI, TEXT_ANSI);
    ENCODING("\0a\0b\0c\0d", TEXT_ANSI, TEXT_ANSI);
    CheckUtf16After(__LINE__, 13, 0, TEXT_UTF16, TEXT_UTF16);
    CheckUtf16After(__LINE__, 14, 0, TEXT_ANSI, TEXT_UTF16);
    CheckUtf16After(__LINE__, 254, 0, TEXT_ANSI, TEXT_UTF16);
    CheckUtf16After(__LINE__, 255, 0, TEXT_ANSI, TEXT_ANSI);
    CheckUtf16After(__LINE__, 0, 0xFFFF, TEXT_UTF16, TEXT_UTF16);
}

static LONG
VerifyTrust(PCWSTR Path, const void *Memory, DWORD Size)
{
    GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO File = { sizeof(File), Path };
    WINTRUST_BLOB_INFO Blob = { sizeof(Blob) };
    WINTRUST_DATA Data = { sizeof(Data) };
    LONG Status;

    Data.dwUIChoice = WTD_UI_NONE;
    Data.dwStateAction = WTD_STATEACTION_VERIFY;
    Data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    if (Memory)
    {
        Blob.gSubject = PsSubject;
        Blob.pcwszDisplayName = Path;
        Blob.cbMemObject = Size;
        Blob.pbMemObject = (BYTE *)Memory;
        Data.dwUnionChoice = WTD_CHOICE_BLOB;
        Data.pBlob = &Blob;
    }
    else
    {
        Data.dwUnionChoice = WTD_CHOICE_FILE;
        Data.pFile = &File;
    }
    Status = WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    Data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    return Status;
}

static BOOL
SignDigest(const SIP_INDIRECT_DATA *Digest, HCRYPTPROV KeyProvider, PCCERT_CONTEXT Cert, BYTE *Message, DWORD *Size)
{
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO SignedInfo = { sizeof(SignedInfo) };
    static const BYTE OpusInfo[] = { 0x30, 0x00 };
    CRYPT_ATTR_BLOB OpusBlob = { sizeof(OpusInfo), (BYTE *)OpusInfo };
    CRYPT_ATTRIBUTE Attribute = { (PSTR)SPC_SP_OPUS_INFO_OBJID, 1, &OpusBlob };
    CERT_BLOB CertBlob = { Cert->cbCertEncoded, Cert->pbCertEncoded };
    BYTE Content[512];
    DWORD ContentSize = sizeof(Content);
    HCRYPTMSG Msg;
    BOOL Success;

    if (!CryptEncodeObject(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, SPC_INDIRECT_DATA_OBJID, Digest, Content, &ContentSize))
        return FALSE;
    Signer.pCertInfo = Cert->pCertInfo;
    Signer.hCryptProv = KeyProvider;
    Signer.dwKeySpec = AT_SIGNATURE;
    Signer.HashAlgorithm.pszObjId = (PSTR)szOID_NIST_sha256;
    Signer.cAuthAttr = 1;
    Signer.rgAuthAttr = &Attribute;
    SignedInfo.cSigners = 1;
    SignedInfo.rgSigners = &Signer;
    SignedInfo.cCertEncoded = 1;
    SignedInfo.rgCertEncoded = &CertBlob;
    Msg = CryptMsgOpenToEncode(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CMSG_SIGNED, &SignedInfo,
                               (PSTR)SPC_INDIRECT_DATA_OBJID, NULL);
    if (!Msg)
        return FALSE;
    Success = CryptMsgUpdate(Msg, Content, ContentSize, TRUE) &&
              CryptMsgGetParam(Msg, CMSG_CONTENT_PARAM, 0, Message, Size);
    CryptMsgClose(Msg);
    return Success;
}

static VOID
TestTrust(VOID)
{
    static const WCHAR Container[] = L"LiberNT PowerShellSip test";
    CRYPT_KEY_PROV_INFO KeyInfo = { (PWSTR)Container, (PWSTR)MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, 0, 0, NULL, AT_SIGNATURE };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { (PSTR)szOID_RSA_SHA256RSA };
    BYTE NameData[128], DigestBuffer[1024], Message[4096], Script[8192];
    CERT_NAME_BLOB Name = { sizeof(NameData), NameData };
    PCCERT_CONTEXT Cert = NULL;
    HCRYPTPROV KeyProvider = 0;
    HCRYPTKEY Key = 0;
    SIP_SUBJECTINFO Subject;
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Size, Index, ScriptSize = 0;
    LONG Status;
    BOOL Success;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\trust.ps1", TempDir);
    WriteBytes(Path, "exit 1\r\n", 8);
    Status = VerifyTrust(Path, NULL, 0);
    ok(Status == TRUST_E_NOSIGNATURE, "An unsigned file gave %lx\n", Status);
    Status = VerifyTrust(Path, "exit 1\r\n", 8);
    ok(Status == TRUST_E_NOSIGNATURE, "Unsigned memory gave %lx\n", Status);

    CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    Success = CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET);
    ok(Success, "CryptAcquireContextW failed with %lx\n", GetLastError());
    if (!Success)
        return;
    Success = CryptGenKey(KeyProvider, AT_SIGNATURE, 2048 << 16, &Key);
    ok(Success, "CryptGenKey failed with %lx\n", GetLastError());
    Success = CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT PowerShellSip", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL);
    ok(Success, "CertStrToNameW failed with %lx\n", GetLastError());
    Cert = CertCreateSelfSignCertificate(KeyProvider, &Name, 0, &KeyInfo, &Algorithm, NULL, NULL, NULL);
    ok(Cert != NULL, "CertCreateSelfSignCertificate failed with %lx\n", GetLastError());
    if (Cert)
    {
        InitSubject(&Subject, Path, INVALID_HANDLE_VALUE, szOID_NIST_sha256);
        Size = sizeof(DigestBuffer);
        Success = Sip.pfCreate(&Subject, &Size, (SIP_INDIRECT_DATA *)DigestBuffer);
        ok(Success, "Creating the digest failed with %lx\n", GetLastError());
        Size = sizeof(Message);
        Success = Success && SignDigest((SIP_INDIRECT_DATA *)DigestBuffer, KeyProvider, Cert, Message, &Size);
        ok(Success, "Signing failed with %lx\n", GetLastError());
        if (Success)
        {
            Success = Sip.pfPut(&Subject, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, &Index, Size, Message);
            ok(Success, "Storing the signature failed with %lx\n", GetLastError());
            File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(ReadFile(File, Script, sizeof(Script), &ScriptSize, NULL), "ReadFile failed with %lu\n", GetLastError());
            CloseHandle(File);

            Status = VerifyTrust(Path, NULL, 0);
            ok(Status == CERT_E_UNTRUSTEDROOT, "A signed file gave %lx\n", Status);
            Status = VerifyTrust(Path, Script, ScriptSize);
            ok(Status == CERT_E_UNTRUSTEDROOT, "Signed memory gave %lx\n", Status);

            Script[5] = '2';
            Status = VerifyTrust(Path, Script, ScriptSize);
            ok(Status == TRUST_E_BAD_DIGEST, "Changed memory gave %lx\n", Status);
            WriteBytes(Path, Script, ScriptSize);
            Status = VerifyTrust(Path, NULL, 0);
            ok(Status == TRUST_E_BAD_DIGEST, "A changed file gave %lx\n", Status);
            Script[5] = '1';
            Status = VerifyTrust(Path, Script, ScriptSize);
            ok(Status == CERT_E_UNTRUSTEDROOT, "Signed memory over a changed file gave %lx\n", Status);
            DeleteFileW(Path);
            Status = VerifyTrust(Path, Script, ScriptSize);
            ok(Status == CERT_E_UNTRUSTEDROOT, "Signed memory without a file gave %lx\n", Status);
        }
        CertFreeCertificateContext(Cert);
    }
    DeleteFileW(Path);
    if (Key)
        CryptDestroyKey(Key);
    CryptReleaseContext(KeyProvider, 0);
    CryptAcquireContextW(&KeyProvider, Container, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
}

START_TEST(PowerShellSip)
{
    BOOL Success;
    DWORD Length;

    Success = CryptAcquireContextW(&Provider, NULL, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_VERIFYCONTEXT);
    ok(Success, "CryptAcquireContextW failed with %lx\n", GetLastError());
    Length = GetTempPathW(ARRAYSIZE(TempDir), TempDir);
    ok(Length && Length < ARRAYSIZE(TempDir), "GetTempPathW returned %lu\n", Length);
    StringCchPrintfW(TempDir + Length, ARRAYSIZE(TempDir) - Length, L"PowerShellSip_%lu", GetCurrentProcessId());
    ok(CreateDirectoryW(TempDir, NULL), "CreateDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());

    Sip.cbSize = sizeof(Sip);
    Success = CryptSIPLoad(&PsSubject, 0, &Sip);
    ok(Success, "CryptSIPLoad failed with %lx\n", GetLastError());
    if (Success)
    {
        ROUNDTRIP(L"a.ps1", "a\r\nb", L"a\r\nb", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"a.psm1", "a\r\nb\r\n", L"a\r\nb\r\n", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"a.psd1", "a\nb\n", L"a\nb\n", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"short.ps1", "ab", L"ab", HASH_BLOCK, FALSE);
        /* Windows 11 corrupts its heap when it signs an empty file. */
        if (is_reactos())
            ROUNDTRIP(L"empty.ps1", "", L"", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"one.ps1", "a", L"a", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"mark.ps1", "\xEF\xBB\xBF", L"\xFEFF", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"utf16mark.ps1", "\xFF\xFE", L"\xFEFF", HASH_BLOCK, TRUE);
        ROUNDTRIP(L"utf8bom.ps1", "\xEF\xBB\xBF" "a \xC3\xA9\r\n", L"\xFEFF" L"a \x00E9\r\n", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"utf8.ps1", "a \xC3\xA9 b\r\n", L"a \x00E9 b\r\n", HASH_BLOCK, FALSE);
        if (GetACP() == 1252)
            ROUNDTRIP(L"ansi.ps1", "a \xE9 b\r\n", L"a \x00E9 b\r\n", HASH_BLOCK, FALSE);
        ROUNDTRIP(L"utf16.ps1", "\xFF\xFE" "a\0 \0\xE9\0\r\0\n\0" "b\0", L"\xFEFF" L"a \x00E9\r\nb", HASH_BLOCK, TRUE);
        ROUNDTRIP(L"a.ps1xml", "<a/>\r\n", L"<a/>\r\n", XML_BLOCK, FALSE);
        ROUNDTRIP(L"a.psc1", "abcd", L"abcd", XML_BLOCK, FALSE);
        ROUNDTRIP(L"a.cdxml", "abcd", L"abcd", XML_BLOCK, FALSE);
        ROUNDTRIP(L"a.mof", "abcd\r\n", L"abcd\r\n", MOF_BLOCK, FALSE);

        DAMAGED("abcd" BLOCK, "abcd", 0, 6, 0, "abcd");
        DAMAGED("abcd" BLOCK_BEGIN "# AQID\r\n", NULL, ERROR_BAD_FORMAT, 0, ERROR_BAD_FORMAT, "abcd");
        DAMAGED("abcd" BLOCK "more\r\n", NULL, TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT, "abcd");
        DAMAGED("abcd" BLOCK "\r\n", "abcd", 0, 0, ERROR_BAD_FORMAT, "abcd");
        DAMAGED("abcd" BLOCK_BEGIN "# AQIDBAUG\r\n# SIG # End signature block", "abcd", 0, 0, ERROR_BAD_FORMAT, "abcd");
        DAMAGED("abcd" BLOCK_BEGIN "# !!!!\r\n" BLOCK_END, "abcd", 0, 0, ERROR_INVALID_DATA, "abcd");
        DAMAGED("abcd" BLOCK "xy" BLOCK, NULL, TRUST_E_BAD_DIGEST, 0, ERROR_BAD_FORMAT, "abcd");
        DAMAGED("abcd\n# SIG # Begin signature block\n# AQIDBAUG\n# SIG # End signature block\n", "abc", 0, 0, 0, "abc");
        DAMAGED("abcd\r\n# sig # begin signature block\r\n# AQIDBAUG\r\n# sig # end signature block\r\n",
                "abcd\r\n# sig # begin signature block\r\n# AQIDBAUG\r\n# sig # end signature block\r\n", 0, 0, 0,
                "abcd\r\n# sig # begin signature block\r\n# AQIDBAUG\r\n# sig # end signature block\r\n");

        TestLayouts();
        TestSecondSignature();
        TestDefaultProvider();
        TestSubjects();
        TestEncodings();
        TestTrust();
    }

    ok(RemoveDirectoryW(TempDir), "RemoveDirectoryW(%ls) failed with %lu\n", TempDir, GetLastError());
    CryptReleaseContext(Provider, 0);
}
