# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Ask for the path of a device interface with each size, and without memory
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define WINAPI
#define TRUE 1
#define FALSE 0
#define TRACE(...) ((void)0)
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define CP_ACP 0
#define INVALID_HANDLE_VALUE ((void *)-1)
#define SETUP_DEVICE_INFO_SET_MAGIC 0xd00ff056
enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, ERROR_INSUFFICIENT_BUFFER = 122, ERROR_INVALID_USER_BUFFER = 1784 };
typedef int32_t BOOL, LONG;
typedef uint32_t DWORD, *PDWORD;
typedef uintptr_t ULONG_PTR;
typedef uint16_t WCHAR;
typedef const WCHAR *LPCWSTR;
typedef char CHAR;
typedef void *HDEVINFO, *LPVOID;
typedef struct { int g[4]; } GUID;
typedef struct { DWORD cbSize; GUID InterfaceClassGuid; DWORD Flags; ULONG_PTR Reserved; } SP_DEVICE_INTERFACE_DATA, *PSP_DEVICE_INTERFACE_DATA;
#pragma pack(push, 1)
typedef struct { DWORD cbSize; CHAR DevicePath[1]; } SP_DEVICE_INTERFACE_DETAIL_DATA_A, *PSP_DEVICE_INTERFACE_DETAIL_DATA_A;
typedef struct { DWORD cbSize; WCHAR DevicePath[1]; } SP_DEVICE_INTERFACE_DETAIL_DATA_W, *PSP_DEVICE_INTERFACE_DETAIL_DATA_W;
#pragma pack(pop)
typedef struct { DWORD cbSize; GUID ClassGuid; DWORD DevInst; ULONG_PTR Reserved; } SP_DEVINFO_DATA, *PSP_DEVINFO_DATA;
struct DeviceInfo { GUID ClassGuid; DWORD dnDevInst; };
struct DeviceInfoSet { DWORD magic; };
struct DeviceInterface { struct DeviceInfo *DeviceInfo; WCHAR *SymbolicLink; };

static int Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static DWORD LastError;
#define SetLastError(e) (LastError = (e))
/* The block ends at a page that nobody can touch */
static int NoMemory, Live;
static char *Pages;
static LPVOID MyMalloc(DWORD n)
{
    size_t Page = getpagesize();
    if (NoMemory) return NULL;
    if (n > 0x10000) Fail("asks for far more memory than the path needs");
    Pages = mmap(NULL, 0x10000 + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (Pages == MAP_FAILED) _exit(4);
    mprotect(Pages + 0x10000, Page, PROT_NONE); memset(Pages, 0xA5, 0x10000); Live++;
    return Pages + 0x10000 - n;
}
static void MyFree(LPVOID p) { if (p) Live--; }
static int lstrlenW(LPCWSTR s) { int n = 0; while (s[n]) n++; return n; }
static void strcpyW(WCHAR *d, LPCWSTR s) { while ((*d++ = *s++)) ; }
static void CharLowerW(WCHAR *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }
static int WideCharToMultiByte(int c, int f, LPCWSTR s, int n, char *d, int l, void *x, void *y) { int i; for (i = 0; i <= lstrlenW(s); i++) { if (l >= 0 && i >= l) return 0; d[i] = s[i]; } return i; }
#define debugstr_w(s) ""
BOOL WINAPI SetupDiGetDeviceInterfaceDetailW(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_W, DWORD, PDWORD, PSP_DEVINFO_DATA);
'''

MAIN = r'''
static struct DeviceInfo Device = {{{1, 2, 3, 4}}, 77};
static struct DeviceInterface Interface = {&Device, u"\\\\?\\ROOT#Test#0000#{6A55B5A4}"};
static struct DeviceInfoSet Set = {SETUP_DEVICE_INFO_SET_MAGIC};
static const char Path[] = "\\\\?\\root#test#0000#{6a55b5a4}";
#define NEEDED ((DWORD)offsetof(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath) + (DWORD)sizeof(Path))
static struct { SP_DEVICE_INTERFACE_DETAIL_DATA_A Detail; char More[200]; } Buffer;
static DWORD Required;
static BOOL Ask(int WithBuffer, DWORD Size)
{
    SP_DEVICE_INTERFACE_DATA Data = {sizeof(Data), {{0}}, 0, (ULONG_PTR)&Interface};
    SP_DEVINFO_DATA Info = {sizeof(Info)};
    BOOL Ret;
    memset(&Buffer, 0x5A, sizeof(Buffer)); Buffer.Detail.cbSize = sizeof(Buffer.Detail); Required = 0xdeadbeef; LastError = 0xdeadbeef;
    Ret = SetupDiGetDeviceInterfaceDetailA(&Set, &Data, WithBuffer ? &Buffer.Detail : NULL, Size, &Required, &Info);
    if (Live) Fail("loses memory");
    if (Ret && Info.DevInst != 77) Fail("does not give the device");
    return Ret;
}
static int Gives(DWORD Size) { return Ask(1, Size) && !strcmp(Buffer.Detail.DevicePath, Path) && Required == NEEDED; }
static int Refuses(int WithBuffer, DWORD Size, DWORD Error) { return !Ask(WithBuffer, Size) && LastError == Error && Buffer.Detail.DevicePath[0] == 0x5A; }
static int Enough(void) { return Gives(NEEDED) && Gives(NEEDED + 1) && Gives(sizeof(Buffer)); }
static int Length(void) { return Refuses(0, 0, ERROR_INSUFFICIENT_BUFFER) && Required == NEEDED && Refuses(0, 100, ERROR_INVALID_USER_BUFFER); }
static int Short(void) { DWORD n; for (n = 5; n < NEEDED; n++) if (!Refuses(1, n, ERROR_INSUFFICIENT_BUFFER) || Required != NEEDED) return 0; return 1; }
static int TooShort(void) { DWORD n; for (n = 1; n < 5; n++) if (!Refuses(1, n, ERROR_INVALID_USER_BUFFER)) return 0; return 1; }
static int Nothing(void) { return Refuses(1, 0, ERROR_INVALID_USER_BUFFER); }
static int Large(void) { return Gives(0x10000000); }
static int Huge(void) { return Gives(0x7fffffff) && Gives(0x80000002) && Gives(0x80000010) && Gives(0xffffffff); }
static int WithoutMemory(void) { NoMemory = 1; return Refuses(1, sizeof(Buffer), ERROR_NOT_ENOUGH_MEMORY); }
static int LengthWithoutMemory(void) { NoMemory = 1; return Length(); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child || (WIFEXITED(Result) && WEXITSTATUS(Result) == 4)) { printf("a case could not run\n"); exit(2); }
    return Result;
}
static void Case(const char *Name, int (*Test)(void))
{
    pid_t Child;
    int Result;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(10); Result = !Test(); fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    if (WIFSIGNALED(Result)) printf("  ends with signal %d\n", WTERMSIG(Result));
    Cases++; if (Result) Failures++;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("a buffer that is large enough", Enough);
    Case("no buffer, to get the length", Length);
    Case("a buffer that is too short for the path", Short);
    Case("a buffer without room for a path", TooShort);
    Case("a buffer of no size", Nothing);
    Case("a buffer of 256 MB", Large);
    Case("a buffer of 2 GB and more", Huge);
    Case("no memory for the path", WithoutMemory);
    Case("no memory, to get the length", LengthWithoutMemory);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'dll/win32/setupapi/devinst.c').read_text(errors='replace').replace('\r\n', '\n')
code = [PREFIX] + [re.search(r'(?m)^BOOL WINAPI SetupDiGetDeviceInterfaceDetail' + name + r'\(.*?^\}\n', source, re.S).group(0) for name in 'AW'] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
