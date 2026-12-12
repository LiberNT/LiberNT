/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise production component installer cleanup and error reporting
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

typedef int BOOL, INT;
typedef int32_t HRESULT;
typedef uint32_t DWORD;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef void *PPKGQ_QUEUE;
typedef size_t SIZE_T;
typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef struct {
    PCWSTR Name, Url, File, Sha256, Signer;
    DWORD SpaceMb, Result;
} OOBE_APP, *POOBE_APP;
typedef struct {
    void *hwndActivity, *hwndItem, *hwndProgress;
} OOBE_PROGRESS, *POOBE_PROGRESS;

#define _In_
#define _Inout_
#define _Out_writes_(n)
#define VOID void
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define UNICODE_NULL L'\0'
#define FAILED(hr) ((hr) < 0)
#define ERROR_SUCCESS 0
#define ERROR_SUCCESS_REBOOT_REQUIRED 3010
#define ERROR_SUCCESS_REBOOT_INITIATED 1641
#define ERROR_PRODUCT_VERSION 1638
#define ERROR_DISK_FULL 112
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_NETWORK_UNREACHABLE 1231
#define TRUST_E_NOSIGNATURE ((HRESULT)0x800b0100)
#define FORMAT_MESSAGE_FROM_SYSTEM 0x1000
#define FORMAT_MESSAGE_FROM_HMODULE 0x800
#define FORMAT_MESSAGE_IGNORE_INSERTS 0x200
#define FORMAT_MESSAGE_MAX_WIDTH_MASK 0xff
#define IDS_OOBE_UNKNOWN_ERROR 1
#define IDS_OOBE_DOWNLOADING 2
#define IDS_OOBE_INSTALLING 3
#define GWL_STYLE 0
#define PBS_MARQUEE 1
#define PBM_SETMARQUEE 1
#define GetModuleHandleW(name) ((void)(name), (void *)1)
#define DPRINT1(...) ((void)0)
#define GetWindowLongPtrW(hwnd, index) ((void)(hwnd), (void)(index), 0)
#define SetWindowLongPtrW(hwnd, index, value) ((void)(hwnd), (void)(index), (void)(value))
#define SendMessageW(hwnd, message, value, extra) ((void)(hwnd), (void)(message), (void)(value), (void)(extra))
#define SetProgressText(hwnd, id, name) ((void)(hwnd), (void)(id), (void)(name))
#define SetWindowTextW(hwnd, text) ((void)(hwnd), (void)(text))
#define PkgqReportProgress(queue, index, value) ((void)(queue), (void)(index), (void)(value))
#define PkgqCacheReady(path) ((void)(path), FALSE)
#define PkgqCacheCommit(path) ((void)(path), ERROR_SUCCESS)

static BOOL Trusted, Downloaded, Installed, Deleted;
static HRESULT DownloadResult;
static DWORD PackageResult;
static unsigned NativeLookups;

static BOOL GetSystemDriveSpace(void *Total, ULONGLONG *Free)
{
    (void)Total;
    *Free = 1024;
    return TRUE;
}

static DWORD PkgqCachePath(PCWSTR Url, PCWSTR File, PWSTR Path, SIZE_T Count)
{
    (void)Url;
    assert(wcscmp(File, L"vc_redist.arm64.exe") == 0);
    assert(Count > wcslen(L"C:\\Temp\\LiberNT Components\\vc_redist.arm64.exe"));
    wcscpy(Path, L"C:\\Temp\\LiberNT Components\\vc_redist.arm64.exe");
    return ERROR_SUCCESS;
}

static HRESULT StringCchPrintfW(PWSTR Text, SIZE_T Count, PCWSTR Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    if (wcscmp(Format, L"%s\\%s") == 0)
    {
        PCWSTR Folder = va_arg(Args, PCWSTR);
        PCWSTR File = va_arg(Args, PCWSTR);
        assert(swprintf(Text, Count, L"%ls\\%ls", Folder, File) > 0);
    }
    else
    {
        DWORD Code = va_arg(Args, DWORD);
        assert(swprintf(Text, Count,
                        Format[0] == L'0' ? L"0x%08x" : L"%u", Code) > 0);
    }
    va_end(Args);
    return 0;
}

static BOOL PkgqCacheDiscard(PCWSTR Path)
{
    assert(wcscmp(Path, L"C:\\Temp\\LiberNT Components\\vc_redist.arm64.exe") == 0);
    if (Downloaded)
        Deleted = TRUE;
    return TRUE;
}

static BOOL WaitForInternet(void) { return TRUE; }
static HRESULT DownloadFile(POOBE_APP App, PCWSTR Path, PPKGQ_QUEUE Queue, ULONG Index)
{
    (void)App; (void)Path; (void)Queue; (void)Index;
    Downloaded = !FAILED(DownloadResult);
    return DownloadResult;
}

static BOOL FileHashMatches(PCWSTR Path, PCWSTR Hash)
{
    (void)Path; (void)Hash;
    return Trusted;
}

static BOOL FileSignedBy(PCWSTR Path, PCWSTR Signer)
{
    return FileHashMatches(Path, Signer);
}

static DWORD RunPackage(POOBE_APP App, PCWSTR Path)
{
    (void)App; (void)Path;
    assert(Downloaded && Trusted && !Deleted);
    Installed = TRUE;
    return PackageResult;
}

static DWORD FormatMessageW(DWORD Flags, const void *Source, DWORD Result,
                            DWORD Language, PWSTR Text, DWORD Count, void *Args)
{
    (void)Language; (void)Count; (void)Args;
    if (Flags & FORMAT_MESSAGE_FROM_HMODULE)
    {
        assert(Source != NULL);
        ++NativeLookups;
        if (Result == 0xc0000135u)
        {
            wcscpy(Text, L"A required DLL was not found.\r\n");
            return (DWORD)wcslen(Text);
        }
    }
    if (Result == 5 && (Flags & FORMAT_MESSAGE_FROM_SYSTEM))
    {
        wcscpy(Text, L"Access is denied.\r\n");
        return (DWORD)wcslen(Text);
    }
    return 0;
}

static INT LoadStringW(void *Module, unsigned Id, PWSTR Text, INT Count)
{
    (void)Module; (void)Id; (void)Count;
    wcscpy(Text, L"Unknown error");
    return (INT)wcslen(Text);
}

#include "download-under-test.inc"

int main(void)
{
    const DWORD Results[] = {0, 3010, 1641, 1638, 5, 0xc0000135u};
    OOBE_APP App = {L"VC redist", L"https://example.invalid/redist",
                   L"vc_redist.arm64.exe", L"", L"Microsoft Corporation", 41, 0};
    OOBE_PROGRESS Progress = {0};
    WCHAR Message[256], Code[16];
    unsigned Index, Failures = 0;

    for (Index = 0; Index < ARRAYSIZE(Results) + 2; ++Index)
    {
        DWORD Result;
        Downloaded = Installed = Deleted = FALSE;
        Trusted = Index != ARRAYSIZE(Results);
        DownloadResult = Index == ARRAYSIZE(Results) + 1 ? (HRESULT)0x800706ba : 0;
        PackageResult = Index < ARRAYSIZE(Results) ? Results[Index] : 0;
        Result = DownloadOobeApp(&App, &Progress, 0);
        if (Result == ERROR_SUCCESS)
            Result = InstallDownloadedOobeApp(&App);
        if (FAILED(DownloadResult))
            assert(Result == (DWORD)DownloadResult && !Installed);
        else if (!Trusted)
            assert(Result == (DWORD)TRUST_E_NOSIGNATURE && Deleted && !Installed);
        else
        {
            BOOL Success = Index < 4;
            assert(Installed && Result == (Success ? 0 : PackageResult));
            if (Deleted != Success)
            {
                fprintf(stderr, "Installer cleanup incorrect for exit code %08x\n", PackageResult);
                ++Failures;
            }
        }
    }
    OobeResultText(0xc0000135u, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
    if (!NativeLookups || wcscmp(Message, L"A required DLL was not found.") != 0)
    {
        fprintf(stderr, "Missing NTSTATUS message lookup for c0000135\n");
        ++Failures;
    }
    assert(wcscmp(Code, L"0xc0000135") == 0);
    OobeResultText(5, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
    assert(wcscmp(Message, L"Access is denied.") == 0 && wcscmp(Code, L"5") == 0);
    OobeResultText(0x81234567u, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
    assert(wcscmp(Message, L"Unknown error") == 0);
    return Failures != 0;
}
