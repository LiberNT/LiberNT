/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     certutil -encode and -decode output, files and exit codes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>

#define OUTPUT_SIZE 16384

static WCHAR CertUtil[MAX_PATH];
static WCHAR WorkDir[MAX_PATH];
static char Output[OUTPUT_SIZE];

static DWORD RunCertUtil(LPCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup = {0};
    WCHAR Command[1024];
    HANDLE Read, Write;
    DWORD Length = 0, Chunk, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" %s", CertUtil, Arguments);
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, WorkDir, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Length < OUTPUT_SIZE - 1 && ReadFile(Read, Output + Length, OUTPUT_SIZE - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = 0;
    CloseHandle(Read);
    WaitForSingleObject(Process.hProcess, 30000);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return ExitCode;
}

static void WorkPath(LPCWSTR Name, LPWSTR Path)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", WorkDir, Name);
}

static void PutFile(LPCWSTR Name, const void *Data, DWORD Length)
{
    WCHAR Path[MAX_PATH];
    DWORD Written = 0;
    HANDLE File;

    WorkPath(Name, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Data, Length, &Written, NULL);
    CloseHandle(File);
}

static DWORD GetFile(LPCWSTR Name, BYTE *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    DWORD Read = 0;
    HANDLE File;

    WorkPath(Name, Path);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return MAXDWORD;
    ReadFile(File, Data, Size, &Read, NULL);
    CloseHandle(File);
    return Read;
}

static BOOL FileExists(LPCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    WorkPath(Name, Path);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static void DeleteWork(LPCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    WorkPath(Name, Path);
    DeleteFileW(Path);
}

#define ok_output(Text) ok(strstr(Output, Text) != NULL, "output lacks \"%s\":\n%s\n", Text, Output)

static void CheckEncodedLayout(const BYTE *Text, DWORD Length)
{
    static const char Header[] = "-----BEGIN CERTIFICATE-----\r\n";
    static const char Trailer[] = "-----END CERTIFICATE-----\r\n";
    DWORD Start, Line, Lines = 0, Short = 0;

    ok(Length > sizeof(Header) + sizeof(Trailer) && !memcmp(Text, Header, sizeof(Header) - 1),
       "encoded file does not start with the certificate header\n");
    ok(Length > sizeof(Trailer) && !memcmp(Text + Length - (sizeof(Trailer) - 1), Trailer, sizeof(Trailer) - 1),
       "encoded file does not end with the certificate trailer\n");
    if (Length <= sizeof(Header) + sizeof(Trailer))
        return;
    for (Start = sizeof(Header) - 1; Start < Length - (sizeof(Trailer) - 1); Start = Line + 2)
    {
        for (Line = Start; Line + 1 < Length && !(Text[Line] == '\r' && Text[Line + 1] == '\n'); Line++)
            ;
        Lines++;
        if (Line - Start != 64)
            Short++;
    }
    ok(Lines == 11, "encoded file has %lu base64 lines\n", Lines);
    ok(Short == 1, "encoded file has %lu lines that are not 64 characters\n", Short);
}

START_TEST(EncodeDecode)
{
    static const char Plain[] = "AAECAwQFBgcICQ==";
    static const char Spaced[] = "\r\nAAEC\r\nAwQF  BgcI\r\nCQ==\r\n";
    static const char Bad[] = "not base64 !!!";
    static const char Crl[] = "-----BEGIN X509 CRL-----\r\nAAECAw==\r\n-----END X509 CRL-----\r\n";
    static const BYTE Ten[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    static const LPCWSTR Files[] =
    {
        L"bin.bin", L"enc.txt", L"enc2.txt", L"dec.bin", L"plain.txt", L"plain.bin", L"spaced.txt", L"spaced.bin",
        L"bad.txt", L"bad.bin", L"crl.txt", L"crl.bin", L"empty.bin", L"empty.txt", L"x.txt", L"y.txt"
    };
    BYTE Binary[515], Encoded[2048], Decoded[1024];
    DWORD Length, ExitCode, i;
    WCHAR Temp[MAX_PATH];

    GetSystemDirectoryW(CertUtil, ARRAYSIZE(CertUtil));
    StringCchCatW(CertUtil, ARRAYSIZE(CertUtil), L"\\certutil.exe");
    if (GetFileAttributesW(CertUtil) == INVALID_FILE_ATTRIBUTES)
    {
        skip("certutil.exe is missing\n");
        return;
    }
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(WorkDir, ARRAYSIZE(WorkDir), L"%scertutil_apitest_%lu", Temp, GetCurrentProcessId());
    CreateDirectoryW(WorkDir, NULL);

    for (i = 0; i < sizeof(Binary); i++)
        Binary[i] = (BYTE)i;
    Binary[512] = 'x';
    Binary[513] = 'y';
    Binary[514] = 'z';
    PutFile(L"bin.bin", Binary, sizeof(Binary));
    PutFile(L"plain.txt", Plain, sizeof(Plain) - 1);
    PutFile(L"spaced.txt", Spaced, sizeof(Spaced) - 1);
    PutFile(L"bad.txt", Bad, sizeof(Bad) - 1);
    PutFile(L"crl.txt", Crl, sizeof(Crl) - 1);
    PutFile(L"empty.bin", NULL, 0);

    ExitCode = RunCertUtil(L"-encode bin.bin enc.txt");
    ok(ExitCode == 0, "encode exit code %#lx\n", ExitCode);
    ok_output("Input Length = 515");
    ok_output("Output Length = 766");
    ok_output("CertUtil: -encode command completed successfully.");
    Length = GetFile(L"enc.txt", Encoded, sizeof(Encoded));
    ok(Length == 766, "encoded file is %lu bytes\n", Length);
    if (Length == 766)
        CheckEncodedLayout(Encoded, Length);

    ExitCode = RunCertUtil(L"-encode bin.bin enc.txt");
    ok(ExitCode == 0x80070050, "encode over an existing file exit code %#lx\n", ExitCode);
    ok_output("Input Length = 515");
    ok_output("EncodeToFile returned ");
    ok_output("0x80070050 (WIN32: 80 ERROR_FILE_EXISTS)");
    ok_output("CertUtil: -encode command FAILED: 0x80070050 (WIN32: 80 ERROR_FILE_EXISTS)");

    ExitCode = RunCertUtil(L"-f -encode bin.bin enc.txt");
    ok(ExitCode == 0, "forced encode exit code %#lx\n", ExitCode);
    ExitCode = RunCertUtil(L"-encode -f bin.bin enc2.txt");
    ok(ExitCode == 0, "encode with -f after the verb exit code %#lx\n", ExitCode);
    Length = GetFile(L"enc2.txt", Decoded, sizeof(Decoded));
    ok(Length == 766 && !memcmp(Decoded, Encoded, 766), "second encoding differs, %lu bytes\n", Length);

    ExitCode = RunCertUtil(L"-decode enc.txt dec.bin");
    ok(ExitCode == 0, "decode exit code %#lx\n", ExitCode);
    ok_output("Input Length = 766");
    ok_output("Output Length = 515");
    ok_output("CertUtil: -decode command completed successfully.");
    Length = GetFile(L"dec.bin", Decoded, sizeof(Decoded));
    ok(Length == sizeof(Binary) && !memcmp(Decoded, Binary, sizeof(Binary)), "round trip differs, %lu bytes\n", Length);

    ExitCode = RunCertUtil(L"-decode plain.txt plain.bin");
    ok(ExitCode == 0, "plain decode exit code %#lx\n", ExitCode);
    ok_output("Input Length = 16");
    ok_output("Output Length = 10");
    Length = GetFile(L"plain.bin", Decoded, sizeof(Decoded));
    ok(Length == 10 && !memcmp(Decoded, Ten, 10), "plain decode gave %lu bytes\n", Length);

    ExitCode = RunCertUtil(L"-decode spaced.txt spaced.bin");
    ok(ExitCode == 0, "spaced decode exit code %#lx\n", ExitCode);
    ok_output("Input Length = 26");
    Length = GetFile(L"spaced.bin", Decoded, sizeof(Decoded));
    ok(Length == 10 && !memcmp(Decoded, Ten, 10), "spaced decode gave %lu bytes\n", Length);

    ExitCode = RunCertUtil(L"-decode crl.txt crl.bin");
    ok(ExitCode == 0, "decode of another PEM label exit code %#lx\n", ExitCode);
    Length = GetFile(L"crl.bin", Decoded, sizeof(Decoded));
    ok(Length == 4 && !memcmp(Decoded, Ten, 4), "decode of another PEM label gave %lu bytes\n", Length);

    ExitCode = RunCertUtil(L"-decode bad.txt bad.bin");
    ok(ExitCode == 0x8007000d, "invalid decode exit code %#lx\n", ExitCode);
    ok_output("DecodeFile returned ");
    ok_output("CertUtil: -decode command FAILED: 0x8007000d (WIN32: 13 ERROR_INVALID_DATA)");
    ok(strstr(Output, "Input Length") == NULL, "invalid input printed its length:\n%s\n", Output);
    ok(!FileExists(L"bad.bin"), "invalid decode created its output\n");

    ExitCode = RunCertUtil(L"-decode missing.txt m.bin");
    ok(ExitCode == 0x80070002, "missing input exit code %#lx\n", ExitCode);
    ok_output("CertUtil: -decode command FAILED: 0x80070002 (WIN32: 2 ERROR_FILE_NOT_FOUND)");

    ExitCode = RunCertUtil(L"-encode empty.bin empty.txt");
    ok(ExitCode == 0x8007000d, "empty input exit code %#lx\n", ExitCode);
    ok_output("CertUtil: -encode command FAILED: 0x8007000d (WIN32: 13 ERROR_INVALID_DATA)");
    ok(!FileExists(L"empty.txt"), "empty input created its output\n");

    ExitCode = RunCertUtil(L"-decode plain.txt plain.bin");
    ok(ExitCode == 0x80070050, "decode over an existing file exit code %#lx\n", ExitCode);
    ok_output("Input Length = 16");
    ok_output("CertUtil: -decode command FAILED: 0x80070050 (WIN32: 80 ERROR_FILE_EXISTS)");
    ExitCode = RunCertUtil(L"-f -decode plain.txt plain.bin");
    ok(ExitCode == 0, "forced decode exit code %#lx\n", ExitCode);

    ExitCode = RunCertUtil(L"-encode bin.bin Z:\\certutil_apitest_nodir\\x.txt");
    ok(ExitCode == 0x80070003, "encode into a missing directory exit code %#lx\n", ExitCode);
    ok_output("CertUtil: -encode command FAILED: 0x80070003 (WIN32: 3 ERROR_PATH_NOT_FOUND)");

    ExitCode = RunCertUtil(L"-encode bin.bin");
    ok(ExitCode == 1, "missing argument exit code %#lx\n", ExitCode);
    ok_output("Expected at least 2 args, received 1");
    ok_output("CertUtil: Missing argument");
    ok_output("CertUtil [Options] -encode InFile OutFile");

    ExitCode = RunCertUtil(L"-encode bin.bin x.txt y.txt");
    ok(ExitCode == 1, "extra argument exit code %#lx\n", ExitCode);
    ok_output("Expected no more than 2 args, received 3");
    ok_output("CertUtil: Too many arguments");
    ok(!FileExists(L"x.txt"), "extra argument run created an output\n");

    ExitCode = RunCertUtil(L"-decode -?");
    ok(ExitCode == 1, "verb help exit code %#lx\n", ExitCode);
    ok_output("CertUtil [Options] -decode InFile OutFile");
    ok_output("Decode Base64-encoded file");

    ExitCode = RunCertUtil(L"-nosuchverb");
    ok(ExitCode == 1, "unknown verb exit code %#lx\n", ExitCode);
    ok_output("CertUtil: Unknown arg: -nosuchverb");

    for (i = 0; i < ARRAYSIZE(Files); i++)
        DeleteWork(Files[i]);
    DeleteWork(L"m.bin");
    RemoveDirectoryW(WorkDir);
}
