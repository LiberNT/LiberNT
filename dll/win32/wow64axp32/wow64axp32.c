/*
 * PROJECT:     LiberNT Native AXP32-on-AXP64 WoW64 Layer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Zero-emulation native Alpha AXP32 (IMAGE_FILE_MACHINE_ALPHA)
 *              loader and Win32/CRT ABI thunk layer for LiberNT Alpha64.
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <winnls.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <winnt.h>
#include <ndk/ntndk.h>
#include <reactos/alpha/pseh.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>

#ifndef GWL_WNDPROC
#define GWL_WNDPROC GWLP_WNDPROC
#endif
#ifndef GWL_HINSTANCE
#define GWL_HINSTANCE GWLP_HINSTANCE
#endif
#ifndef GWL_HWNDPARENT
#define GWL_HWNDPARENT GWLP_HWNDPARENT
#endif
#ifndef GWL_USERDATA
#define GWL_USERDATA GWLP_USERDATA
#endif

/* -------------------------------------------------------------------------
 * Low-2 GB pools (all addresses < 0x7FFF0000 so 32-bit ldl/stl never truncates)
 * ------------------------------------------------------------------------- */
static ULONG_PTR g_ImageBase = 0;
static ULONG_PTR g_TrampBase = 0;
static ULONG_PTR g_TrampCursor = 0;
static ULONG_PTR g_TrampLimit = 0;

static ULONG_PTR g_DataBase = 0;
static ULONG_PTR g_DataCursor = 0;
static ULONG_PTR g_DataLimit = 0;

static ULONG axp32_LowAlloc(ULONG Size, BOOL Zero);
static ULONG g_Teb32Addr = 0;
static ULONG *g_TlsArray32 = NULL;
static ULONG g_TlsNextIndex = 0;
static DWORD g_Axp32TebTlsSlot = TLS_OUT_OF_INDEXES;

typedef struct _AXP32_TLS_TEMPLATE
{
    ULONG StartRaw;
    ULONG RawSize;
    ULONG TotalSize;
    ULONG Idx;
} AXP32_TLS_TEMPLATE;

static AXP32_TLS_TEMPLATE g_TlsTemplates[16];
static ULONG g_TlsTemplateCount = 0;

static ULONG g_Peb32Addr = 0;
static ULONG g_ProcParams32Addr = 0;

static ULONG AllocAxp32TebForCurrentThread(void)
{
    ULONG teb32 = axp32_LowAlloc(4096, TRUE);
    ULONG arr32 = axp32_LowAlloc(64 * sizeof(ULONG), TRUE);
    ULONG *arr = (ULONG *)(ULONG_PTR)arr32;
    if (!teb32 || !arr) return g_Teb32Addr;
    if (!g_Peb32Addr)
    {
        g_Peb32Addr = axp32_LowAlloc(4096, TRUE);
        g_ProcParams32Addr = axp32_LowAlloc(4096, TRUE);
        if (g_Peb32Addr && g_ProcParams32Addr)
        {
            *(ULONG *)(ULONG_PTR)(g_Peb32Addr + 0x08) = (ULONG)g_ImageBase;
            *(ULONG *)(ULONG_PTR)(g_Peb32Addr + 0x10) = g_ProcParams32Addr;
            *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x00) = 4096;
            *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x04) = 4096;
            *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x10) = 0x100; /* ConsoleHandle */
        }
    }
    *(ULONG *)(ULONG_PTR)(teb32 + 0x18) = teb32;
    *(ULONG *)(ULONG_PTR)(teb32 + 0x20) = GetCurrentProcessId();
    *(ULONG *)(ULONG_PTR)(teb32 + 0x24) = GetCurrentThreadId();
    *(ULONG *)(ULONG_PTR)(teb32 + 0x2C) = arr32;
    *(ULONG *)(ULONG_PTR)(teb32 + 0x30) = g_Peb32Addr;
    /* TEB32->StaticUnicodeString (+0xBF8) -> StaticUnicodeBuffer (+0xC00, 261 WCHARs) */
    *(USHORT *)(ULONG_PTR)(teb32 + 0xBF8) = 0;
    *(USHORT *)(ULONG_PTR)(teb32 + 0xBFA) = 261 * sizeof(WCHAR);
    *(ULONG *)(ULONG_PTR)(teb32 + 0xBFC) = teb32 + 0xC00;
    for (ULONG i = 0; i < g_TlsTemplateCount; i++)
    {
        ULONG blk = axp32_LowAlloc(g_TlsTemplates[i].TotalSize, TRUE);
        if (blk && g_TlsTemplates[i].RawSize && g_TlsTemplates[i].StartRaw >= 0x10000)
            RtlCopyMemory((PVOID)(ULONG_PTR)blk, (LPCVOID)(ULONG_PTR)g_TlsTemplates[i].StartRaw, g_TlsTemplates[i].RawSize);
        arr[g_TlsTemplates[i].Idx] = blk;
    }
    if (g_Axp32TebTlsSlot != TLS_OUT_OF_INDEXES)
        TlsSetValue(g_Axp32TebTlsSlot, (LPVOID)(ULONG_PTR)teb32);
    return teb32;
}

static ULONG GetCurrentAxp32Teb(void)
{
    if (g_Axp32TebTlsSlot != TLS_OUT_OF_INDEXES)
    {
        ULONG t = (ULONG)(ULONG_PTR)TlsGetValue(g_Axp32TebTlsSlot);
        if (t) return t;
        return AllocAxp32TebForCurrentThread();
    }
    return g_Teb32Addr;
}

static void InitAxp32TlsForImage(ULONG_PTR Base)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS32 Nt32 = (PIMAGE_NT_HEADERS32)(Base + Dos->e_lfanew);
    PIMAGE_NT_HEADERS64 Nt64 = (PIMAGE_NT_HEADERS64)(Base + Dos->e_lfanew);
    IMAGE_DATA_DIRECTORY TlsDir =
        (Nt32->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
            ? Nt64->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS]
            : Nt32->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    PIMAGE_TLS_DIRECTORY32 Tls;
    ULONG RawSize, TotalSize, Block32, Idx;

    if (!g_TlsArray32 || !TlsDir.VirtualAddress || !TlsDir.Size || g_TlsNextIndex >= 64)
        return;

    Tls = (PIMAGE_TLS_DIRECTORY32)(Base + TlsDir.VirtualAddress);
    RawSize = (Tls->EndAddressOfRawData > Tls->StartAddressOfRawData)
        ? (Tls->EndAddressOfRawData - Tls->StartAddressOfRawData) : 0;
    TotalSize = RawSize + Tls->SizeOfZeroFill;
    if (TotalSize < 4096) TotalSize = 4096;

    Block32 = axp32_LowAlloc(TotalSize, TRUE);
    if (!Block32) return;
    if (RawSize && Tls->StartAddressOfRawData >= 0x10000)
        RtlCopyMemory((PVOID)(ULONG_PTR)Block32, (LPCVOID)(ULONG_PTR)Tls->StartAddressOfRawData, RawSize);

    Idx = g_TlsNextIndex++;
    g_TlsArray32[Idx] = Block32;
    if (Tls->AddressOfIndex >= 0x10000)
        *(ULONG *)(ULONG_PTR)Tls->AddressOfIndex = Idx;
    if (g_TlsTemplateCount < 16)
    {
        g_TlsTemplates[g_TlsTemplateCount].StartRaw = Tls->StartAddressOfRawData;
        g_TlsTemplates[g_TlsTemplateCount].RawSize = RawSize;
        g_TlsTemplates[g_TlsTemplateCount].TotalSize = TotalSize;
        g_TlsTemplates[g_TlsTemplateCount].Idx = Idx;
        g_TlsTemplateCount++;
    }
}

static HANDLE g_LowHeap = NULL;
static ULONG g_LowHeapBase = 0;
static ULONG g_LowHeapEnd = 0;
static ULONG g_CmdLineA32 = 0;
static ULONG g_CmdLineW32 = 0;

/* MSVCRT 32-bit data cells */
static ULONG g_FmodeAddr = 0;
static ULONG g_CommodeAddr = 0;
static ULONG g_AcmdlnAddr = 0;
static ULONG g_WcmdlnAddr = 0;
static ULONG g_InitenvAddr = 0;
static ULONG g_ArgcAddr = 0;
static ULONG g_WargvAddr = 0;
static ULONG g_MbCurMaxAddr = 0;
static ULONG g_Iob32Addr = 0;

static FILE *Axp32MapFile(FILE *f)
{
    ULONG_PTR p = (ULONG_PTR)f;
    if (g_Iob32Addr)
    {
        if (p == g_Iob32Addr) return stdin;
        if (p == g_Iob32Addr + 32) return stdout;
        if (p == g_Iob32Addr + 64) return stderr;
    }
    return f;
}

static int axp32_fflush(FILE *f)
{
    return fflush(Axp32MapFile(f));
}

static int axp32_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfprintf(Axp32MapFile(f), fmt, ap);
    va_end(ap);
    return r;
}

static int axp32_fwprintf(FILE *f, const wchar_t *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfwprintf(Axp32MapFile(f), fmt, ap);
    va_end(ap);
    return r;
}

static int axp32_fputs(const char *s, FILE *f) { return fputs(s, Axp32MapFile(f)); }
static int axp32_fputws(const wchar_t *s, FILE *f) { return fputws(s, Axp32MapFile(f)); }
static int axp32_fputc(int c, FILE *f) { return fputc(c, Axp32MapFile(f)); }
static wint_t axp32_fputwc(wint_t c, FILE *f) { return fputwc(c, Axp32MapFile(f)); }
static SIZE_T axp32_fwrite(const void *p, ULONG sz, ULONG n, FILE *f) { return fwrite(p, sz, n, Axp32MapFile(f)); }
static int axp32_vfprintf(FILE *f, const char *fmt, ULONG64 va32_bits)
{
    va_list va64;
    struct { char *a0; int offset; } v;
    v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_bits & 0xFFFFFFFFULL);
    v.offset = (int)(ULONG)(va32_bits >> 32);
    memcpy(&va64, &v, sizeof(v));
    return vfprintf(Axp32MapFile(f), fmt, va64);
}
static int axp32_vfwprintf(FILE *f, const wchar_t *fmt, ULONG64 va32_bits)
{
    va_list va64;
    struct { char *a0; int offset; } v;
    v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_bits & 0xFFFFFFFFULL);
    v.offset = (int)(ULONG)(va32_bits >> 32);
    memcpy(&va64, &v, sizeof(v));
    return vfwprintf(Axp32MapFile(f), fmt, va64);
}

static PVOID AllocLowRegion(ULONG_PTR Preferred, SIZE_T Size, ULONG Protect)
{
    ULONG_PTR TryAddrs[] = { Preferred, 0x12000000, 0x18000000, 0x24000000, 0x30000000, 0x40000000 };
    UINT i;

    for (i = 0; i < sizeof(TryAddrs) / sizeof(TryAddrs[0]); i++)
    {
        PVOID Base = (PVOID)TryAddrs[i];
        SIZE_T RegSize = Size;
        NTSTATUS Status = NtAllocateVirtualMemory(
            NtCurrentProcess(), &Base, 0, &RegSize,
            MEM_RESERVE | MEM_COMMIT, Protect);
        if (NT_SUCCESS(Status) && (ULONG_PTR)Base + Size < 0x7FFF0000ULL)
            return Base;
    }
    return NULL;
}

static ULONG AllocLowData(SIZE_T Size, SIZE_T Align)
{
    ULONG_PTR Cur = (g_DataCursor + Align - 1) & ~(Align - 1);
    if (Cur + Size > g_DataLimit)
        return 0;
    g_DataCursor = Cur + Size;
    RtlZeroMemory((PVOID)Cur, Size);
    return (ULONG)Cur;
}

static ULONG DupLowStringA(LPCSTR Str)
{
    SIZE_T Len;
    ULONG Addr;
    if (!Str) return 0;
    Len = strlen(Str) + 1;
    Addr = AllocLowData(Len, 4);
    if (Addr) RtlCopyMemory((PVOID)(ULONG_PTR)Addr, Str, Len);
    return Addr;
}

static ULONG DupLowStringW(LPCWSTR Str)
{
    SIZE_T Len = 0;
    ULONG Addr;
    if (!Str) return 0;
    while (Str[Len]) Len++;
    Len = (Len + 1) * sizeof(WCHAR);
    Addr = AllocLowData(Len, 4);
    if (Addr) RtlCopyMemory((PVOID)(ULONG_PTR)Addr, Str, Len);
    return Addr;
}

/*
 * Emit a 24-byte native Alpha EV6 trampoline in low-2 GB memory:
 *   +0 : bsr $27, +0        (0xD3600000) -> $27 = addr + 4
 *   +4 : ldq $27, 12($27)   (0xA77B000C) -> $27 = Target64 (also PV for GCC PIC!)
 *   +8 : jmp $31, ($27), 0  (0x6BFB0000) -> tail jump to Target64
 *   +12: nop                (0x47FF041F)
 *   +16: .quad Target64
 */
static ULONG EmitTrampoline(PVOID Target64)
{
    ULONG_PTR Addr = (g_TrampCursor + 7) & ~7ULL;
    ULONG *Code;

    if (Addr + 24 > g_TrampLimit)
        return 0;
    g_TrampCursor = Addr + 24;
    Code = (ULONG *)Addr;
    Code[0] = 0xD3600000u;
    Code[1] = 0xA77B000Cu;
    Code[2] = 0x6BFB0000u;
    Code[3] = 0x47FF041Fu;
    *(ULONG64 *)(Addr + 16) = (ULONG64)(ULONG_PTR)Target64;
    return (ULONG)Addr;
}

/* -------------------------------------------------------------------------
 * 32-bit Struct Definitions (AXP32 ABI)
 * ------------------------------------------------------------------------- */
typedef struct _STARTUPINFOA32
{
    DWORD cb;
    ULONG lpReserved;
    ULONG lpDesktop;
    ULONG lpTitle;
    DWORD dwX;
    DWORD dwY;
    DWORD dwXSize;
    DWORD dwYSize;
    DWORD dwXCountChars;
    DWORD dwYCountChars;
    DWORD dwFillAttribute;
    DWORD dwFlags;
    WORD wShowWindow;
    WORD cbReserved2;
    ULONG lpReserved2;
    ULONG hStdInput;
    ULONG hStdOutput;
    ULONG hStdError;
} STARTUPINFOA32;

typedef struct _SYSTEM_INFO32
{
    WORD wProcessorArchitecture;
    WORD wReserved;
    DWORD dwPageSize;
    ULONG lpMinimumApplicationAddress;
    ULONG lpMaximumApplicationAddress;
    ULONG dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
} SYSTEM_INFO32;

typedef struct _WNDCLASSW32
{
    UINT style;
    ULONG lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    ULONG hInstance;
    ULONG hIcon;
    ULONG hCursor;
    ULONG hbrBackground;
    ULONG lpszMenuName;
    ULONG lpszClassName;
} WNDCLASSW32;

typedef struct _WNDCLASSEXW32
{
    UINT cbSize;
    UINT style;
    ULONG lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    ULONG hInstance;
    ULONG hIcon;
    ULONG hCursor;
    ULONG hbrBackground;
    ULONG lpszMenuName;
    ULONG lpszClassName;
    ULONG hIconSm;
} WNDCLASSEXW32;

typedef struct _MSG32
{
    ULONG hwnd;
    UINT message;
    ULONG wParam;
    LONG lParam;
    DWORD time;
    POINT pt;
} MSG32;

typedef struct _PAINTSTRUCT32
{
    ULONG hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
} PAINTSTRUCT32;

/* -------------------------------------------------------------------------
 * Low-2 GB Memory / Heap / CRT Thunks
 * ------------------------------------------------------------------------- */
static ULONG axp32_VirtualAlloc(ULONG Addr, ULONG Size, DWORD Type, DWORD Protect);

static ULONG axp32_LowAlloc(ULONG Size, BOOL Zero)
{
    if (Size >= 0x40000)
        return axp32_VirtualAlloc(0, Size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    PVOID p = RtlAllocateHeap(g_LowHeap, Zero ? HEAP_ZERO_MEMORY : 0, Size ? (SIZE_T)Size : 1);
    if (!p)
        return axp32_VirtualAlloc(0, Size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    return (ULONG)(ULONG_PTR)p;
}

static ULONG axp32_LowReAlloc(ULONG Ptr, ULONG Size, BOOL Zero)
{
    PVOID p;
    if (!Ptr) return axp32_LowAlloc(Size, Zero);
    if (Ptr < g_LowHeapBase || Ptr >= g_LowHeapEnd)
        return axp32_LowAlloc(Size, Zero);
    p = RtlReAllocateHeap(g_LowHeap, Zero ? HEAP_ZERO_MEMORY : 0, (PVOID)(ULONG_PTR)Ptr, Size ? (SIZE_T)Size : 1);
    return (ULONG)(ULONG_PTR)p;
}

static BOOL axp32_LowFree(ULONG Ptr)
{
    if (!Ptr) return TRUE;
    if (Ptr < g_LowHeapBase || Ptr >= g_LowHeapEnd)
        return TRUE;
    return RtlFreeHeap(g_LowHeap, 0, (PVOID)(ULONG_PTR)Ptr);
}

static ULONG axp32_malloc(ULONG Size) { return axp32_LowAlloc(Size, FALSE); }
static ULONG axp32_calloc(ULONG N, ULONG S) { return axp32_LowAlloc(N * S, TRUE); }
static ULONG axp32_realloc(ULONG P, ULONG S) { return axp32_LowReAlloc(P, S, FALSE); }
static void axp32_free(ULONG P) { axp32_LowFree(P); }

static ULONG axp32_LocalAlloc(UINT Flags, ULONG Bytes)
{
    return axp32_LowAlloc(Bytes, (Flags & LMEM_ZEROINIT) != 0);
}
static ULONG axp32_LocalReAlloc(ULONG Mem, ULONG Bytes, UINT Flags)
{
    return axp32_LowReAlloc(Mem, Bytes, (Flags & LMEM_ZEROINIT) != 0);
}
static ULONG axp32_LocalFree(ULONG Mem)
{
    axp32_LowFree(Mem);
    return 0;
}
static ULONG axp32_LocalLock(ULONG Mem) { return Mem; }
static BOOL axp32_LocalUnlock(ULONG Mem) { (void)Mem; return TRUE; }

static ULONG axp32_GlobalAlloc(UINT Flags, ULONG Bytes)
{
    return axp32_LowAlloc(Bytes, (Flags & GMEM_ZEROINIT) != 0);
}
static ULONG axp32_GlobalReAlloc(ULONG Mem, ULONG Bytes, UINT Flags)
{
    return axp32_LowReAlloc(Mem, Bytes, (Flags & GMEM_ZEROINIT) != 0);
}
static ULONG axp32_GlobalFree(ULONG Mem)
{
    axp32_LowFree(Mem);
    return 0;
}
static ULONG axp32_GlobalLock(ULONG Mem) { return Mem; }
static BOOL axp32_GlobalUnlock(ULONG Mem) { (void)Mem; return TRUE; }
static SIZE_T axp32_GlobalSize(ULONG Mem)
{
    if (!Mem || Mem < g_LowHeapBase || Mem >= g_LowHeapEnd) return 0;
    return RtlSizeHeap(g_LowHeap, 0, (PVOID)(ULONG_PTR)Mem);
}

static HANDLE axp32_HeapCreate(DWORD flOptions, ULONG dwInitialSize, ULONG dwMaximumSize)
{
    (void)flOptions; (void)dwInitialSize; (void)dwMaximumSize;
    return g_LowHeap;
}
static BOOL axp32_HeapDestroy(HANDLE hHeap)
{
    (void)hHeap;
    return TRUE;
}
static ULONG axp32_HeapAlloc(HANDLE hHeap, DWORD Flags, ULONG Bytes)
{
    (void)hHeap;
    return axp32_LowAlloc(Bytes, (Flags & HEAP_ZERO_MEMORY) != 0);
}
static ULONG axp32_HeapReAlloc(HANDLE hHeap, DWORD Flags, ULONG Mem, ULONG Bytes)
{
    (void)hHeap;
    return axp32_LowReAlloc(Mem, Bytes, (Flags & HEAP_ZERO_MEMORY) != 0);
}
static ULONG axp32_HeapFree(HANDLE hHeap, DWORD Flags, ULONG Mem)
{
    (void)hHeap; (void)Flags;
    return axp32_LowFree(Mem);
}
static SIZE_T axp32_HeapSize(HANDLE hHeap, DWORD Flags, ULONG Mem)
{
    (void)hHeap; (void)Flags;
    if (!Mem || Mem < g_LowHeapBase || Mem >= g_LowHeapEnd) return 0;
    return RtlSizeHeap(g_LowHeap, 0, (PVOID)(ULONG_PTR)Mem);
}
static SIZE_T axp32_msize(ULONG Mem)
{
    if (!Mem || Mem < g_LowHeapBase || Mem >= g_LowHeapEnd) return 0;
    return RtlSizeHeap(g_LowHeap, 0, (PVOID)(ULONG_PTR)Mem);
}
static ULONG axp32_expand(ULONG Mem, ULONG Size)
{
    return axp32_LowReAlloc(Mem, Size, FALSE);
}
static ULONG axp32_GlobalHandle(ULONG Mem) { return Mem; }
static ULONG axp32_wcsdup(LPCWSTR s)
{
    if (!s) return 0;
    SIZE_T n = (wcslen(s) + 1) * sizeof(WCHAR);
    ULONG p = axp32_LowAlloc(n, FALSE);
    if (p) RtlCopyMemory((PVOID)(ULONG_PTR)p, s, n);
    return p;
}
static ULONG axp32_strdup(LPCSTR s)
{
    if (!s) return 0;
    SIZE_T n = strlen(s) + 1;
    ULONG p = axp32_LowAlloc(n, FALSE);
    if (p) RtlCopyMemory((PVOID)(ULONG_PTR)p, s, n);
    return p;
}
static ULONG axp32_dllonexit(ULONG fn, ULONG *pbegin32, ULONG *pend32)
{
    if (!pbegin32 || !pend32) return fn;
    ULONG begin = *pbegin32;
    ULONG end = *pend32;
    if (!begin || !end || end < begin)
    {
        ULONG buf = axp32_LowAlloc(32 * sizeof(ULONG), TRUE);
        if (!buf) return 0;
        *(ULONG *)(ULONG_PTR)buf = fn;
        *pbegin32 = buf;
        *pend32 = buf + sizeof(ULONG);
        return fn;
    }
    SIZE_T used = end - begin;
    SIZE_T cap = RtlSizeHeap(g_LowHeap, 0, (PVOID)(ULONG_PTR)begin);
    if (used + sizeof(ULONG) > cap)
    {
        SIZE_T newcap = (cap ? cap * 2 : 64 * sizeof(ULONG));
        ULONG nb = axp32_LowReAlloc(begin, newcap, TRUE);
        if (!nb) return 0;
        begin = nb;
        end = begin + (ULONG)used;
        *pbegin32 = begin;
    }
    *(ULONG *)(ULONG_PTR)end = fn;
    *pend32 = end + sizeof(ULONG);
    return fn;
}
static ULONG axp32_onexit(ULONG fn) { return fn; }

static DWORD axp32_GetFullPathNameA(LPCSTR lpFileName, DWORD nBufferLength, LPSTR lpBuffer, ULONG *lpFilePart32)
{
    LPSTR fp64 = NULL;
    DWORD r = GetFullPathNameA(lpFileName, nBufferLength, lpBuffer, lpFilePart32 ? &fp64 : NULL);
    if (lpFilePart32) *lpFilePart32 = (ULONG)(ULONG_PTR)fp64;
    return r;
}

static DWORD axp32_GetFullPathNameW(LPCWSTR lpFileName, DWORD nBufferLength, LPWSTR lpBuffer, ULONG *lpFilePart32)
{
    LPWSTR fp64 = NULL;
    DWORD r = GetFullPathNameW(lpFileName, nBufferLength, lpBuffer, lpFilePart32 ? &fp64 : NULL);
    if (lpFilePart32) *lpFilePart32 = (ULONG)(ULONG_PTR)fp64;
    return r;
}

static DWORD axp32_SearchPathA(LPCSTR lpPath, LPCSTR lpFileName, LPCSTR lpExt, DWORD nBufLen, LPSTR lpBuf, ULONG *lpFilePart32)
{
    LPSTR fp64 = NULL;
    DWORD r = SearchPathA(lpPath, lpFileName, lpExt, nBufLen, lpBuf, lpFilePart32 ? &fp64 : NULL);
    if (lpFilePart32) *lpFilePart32 = (ULONG)(ULONG_PTR)fp64;
    return r;
}

static DWORD axp32_SearchPathW(LPCWSTR lpPath, LPCWSTR lpFileName, LPCWSTR lpExt, DWORD nBufLen, LPWSTR lpBuf, ULONG *lpFilePart32)
{
    LPWSTR fp64 = NULL;
    DWORD r = SearchPathW(lpPath, lpFileName, lpExt, nBufLen, lpBuf, lpFilePart32 ? &fp64 : NULL);
    if (lpFilePart32) *lpFilePart32 = (ULONG)(ULONG_PTR)fp64;
    return r;
}

static ULONG axp32_MapViewOfFileEx(HANDLE hMap, DWORD Access, DWORD OffHi, DWORD OffLo, SIZE_T Bytes, ULONG BaseAddr)
{
    LARGE_INTEGER Off;
    PVOID Base = (PVOID)(ULONG_PTR)BaseAddr;
    SIZE_T ViewSize = Bytes;
    ULONG Protect = PAGE_READONLY;
    NTSTATUS St;

    if (Access & FILE_MAP_WRITE) Protect = PAGE_READWRITE;
    else if (Access & FILE_MAP_COPY) Protect = PAGE_WRITECOPY;

    Off.HighPart = (LONG)OffHi;
    Off.LowPart = OffLo;

    /* Force mapping below 2 GB (ZeroBits = 33 -> top 33 bits zero -> < 2 GB!) */
    St = NtMapViewOfSection(hMap, NtCurrentProcess(), &Base, Base ? 0 : 33, 0, &Off, &ViewSize, ViewShare, 0, Protect);
    if (!NT_SUCCESS(St))
    {
        /* Fallback: try explicit low-2 GB address */
        ULONG_PTR Try[] = { 0x48000000, 0x50000000, 0x58000000, 0x60000000 };
        for (UINT i = 0; i < 4; i++)
        {
            Base = (PVOID)Try[i];
            ViewSize = Bytes;
            St = NtMapViewOfSection(hMap, NtCurrentProcess(), &Base, 0, 0, &Off, &ViewSize, ViewShare, 0, Protect);
            if (NT_SUCCESS(St)) break;
        }
    }
    return NT_SUCCESS(St) ? (ULONG)(ULONG_PTR)Base : 0;
}

static ULONG axp32_MapViewOfFile(HANDLE hMap, DWORD Access, DWORD OffHi, DWORD OffLo, SIZE_T Bytes)
{
    return axp32_MapViewOfFileEx(hMap, Access, OffHi, OffLo, Bytes, 0);
}
static ULONG axp32_VirtualAlloc(ULONG Addr, ULONG Size, DWORD Type, DWORD Protect)
{
    PVOID Base = (PVOID)(ULONG_PTR)Addr;
    SIZE_T RegSize = Size ? (SIZE_T)Size : 0x2000;
    NTSTATUS Status;
    if (!Base)
    {
        /* Win32 VirtualAlloc(NULL, size, MEM_COMMIT, ...) ALWAYS reserves a new region! */
        DWORD AllocType = (Type & (MEM_RESERVE | MEM_COMMIT)) | MEM_RESERVE;
        ULONG_PTR Hint;
        ULONG_PTR Step;
        if (RegSize > 0x20000000ULL)
            return 0;
        /* Fast path for large allocations (e.g. SQL Server buffer pool): try 0x44000000..0x64000000 first */
        if (RegSize >= 0x1000000ULL)
        {
            for (Hint = 0x44000000ULL; Hint + RegSize <= 0x65000000ULL; Hint += 0x1000000ULL)
            {
                Base = (PVOID)Hint;
                RegSize = Size ? (SIZE_T)Size : 0x2000;
                Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegSize, AllocType, Protect);
                if (NT_SUCCESS(Status) && (ULONG_PTR)Base + RegSize < 0x7FFF0000ULL)
                    return (ULONG)(ULONG_PTR)Base;
            }
            return 0;
        }
        Step = (RegSize >= 0x400000ULL) ? 0x400000ULL : 0x100000ULL;
        for (Hint = 0x34000000ULL; Hint + RegSize <= 0x70000000ULL; Hint += Step)
        {
            Base = (PVOID)Hint;
            RegSize = Size ? (SIZE_T)Size : 0x2000;
            Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegSize, AllocType, Protect);
            if (NT_SUCCESS(Status) && (ULONG_PTR)Base + RegSize < 0x7FFF0000ULL)
                return (ULONG)(ULONG_PTR)Base;
        }
        return 0;
    }
    if (Addr != 0 && (Type & MEM_COMMIT))
    {
        ULONG_PTR Cur = (ULONG_PTR)Base & ~0x1FFFULL;
        ULONG_PTR End = ((ULONG_PTR)Base + RegSize + 0x1FFFULL) & ~0x1FFFULL;
        MEMORY_BASIC_INFORMATION mbi;
        ULONG_PTR ZeroStarts[8], ZeroLens[8];
        int ZeroCnt = 0;
        while (Cur < End && ZeroCnt < 8 && VirtualQuery((LPCVOID)Cur, &mbi, sizeof(mbi)) != 0)
        {
            ULONG_PTR Next = (ULONG_PTR)mbi.BaseAddress + mbi.RegionSize;
            if (Next <= Cur) break;
            if (mbi.State == MEM_RESERVE)
            {
                ULONG_PTR SegEnd = (Next < End) ? Next : End;
                ZeroStarts[ZeroCnt] = Cur;
                ZeroLens[ZeroCnt] = SegEnd - Cur;
                ZeroCnt++;
            }
            Cur = Next;
        }
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegSize, Type, Protect);
        if (!NT_SUCCESS(Status)) return 0;
        if (Protect == PAGE_READWRITE || Protect == PAGE_EXECUTE_READWRITE || Protect == PAGE_WRITECOPY)
        {
            for (int i = 0; i < ZeroCnt; i++)
                RtlZeroMemory((PVOID)ZeroStarts[i], ZeroLens[i]);
        }
        return (ULONG)(ULONG_PTR)Base;
    }
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &RegSize, Type, Protect);
    return NT_SUCCESS(Status) ? (ULONG)(ULONG_PTR)Base : 0;
}

typedef struct _AXP32_MOD
{
    char Name[64];
    char Path[MAX_PATH];
    ULONG_PTR Base;
} AXP32_MOD;

static AXP32_MOD g_Axp32Mods[32];
static UINT g_Axp32ModCount = 0;

static ULONG_PTR FindLoadedAxp32Mod(LPCSTR Name);
static LPCSTR FindLoadedAxp32ModPath(ULONG_PTR Base);

/* -------------------------------------------------------------------------
 * Kernel32 / MSVCRT / WSOCK32 Thunks
 * ------------------------------------------------------------------------- */
static ULONG axp32_GetModuleHandleA(LPCSTR Name)
{
    if (!Name) return (ULONG)g_ImageBase;
    ULONG_PTR m32 = FindLoadedAxp32Mod(Name);
    if (m32) return (ULONG)m32;
    return (ULONG)(ULONG_PTR)GetModuleHandleA(Name);
}

static ULONG axp32_GetModuleHandleW(LPCWSTR Name)
{
    if (!Name) return (ULONG)g_ImageBase;
    char NameA[MAX_PATH];
    WideCharToMultiByte(CP_ACP, 0, Name, -1, NameA, MAX_PATH, NULL, NULL);
    ULONG_PTR m32 = FindLoadedAxp32Mod(NameA);
    if (m32) return (ULONG)m32;
    return (ULONG)(ULONG_PTR)GetModuleHandleW(Name);
}

static DWORD axp32_GetModuleFileNameA(ULONG hMod, LPSTR Buf, DWORD Size)
{
    LPCSTR p = FindLoadedAxp32ModPath((ULONG_PTR)hMod);
    if (p && Buf && Size)
    {
        DWORD n = (DWORD)strlen(p);
        if (n >= Size) n = Size - 1;
        RtlCopyMemory(Buf, p, n);
        Buf[n] = '\0';
        return n;
    }
    return GetModuleFileNameA(hMod == (ULONG)g_ImageBase ? NULL : (HMODULE)(ULONG_PTR)hMod, Buf, Size);
}

static DWORD axp32_GetModuleFileNameW(ULONG hMod, LPWSTR Buf, DWORD Size)
{
    LPCSTR p = FindLoadedAxp32ModPath((ULONG_PTR)hMod);
    if (p && Buf && Size)
    {
        int n = MultiByteToWideChar(CP_ACP, 0, p, -1, Buf, (int)Size);
        return (n > 0) ? (DWORD)(n - 1) : 0;
    }
    return GetModuleFileNameW(hMod == (ULONG)g_ImageBase ? NULL : (HMODULE)(ULONG_PTR)hMod, Buf, Size);
}

typedef struct _OVERLAPPED32
{
    ULONG Internal;
    ULONG InternalHigh;
    ULONG Offset;
    ULONG OffsetHigh;
    ULONG hEvent;
} OVERLAPPED32;

typedef struct _AXP32_OVERLAPPED_CTX
{
    OVERLAPPED Ov64;
    ULONG Magic;
    OVERLAPPED32 *Ov32;
} AXP32_OVERLAPPED_CTX;

#define AXP32_OV_MAGIC 0x324F564Cu
#define AXP32_OV_SLOTS 512
static CRITICAL_SECTION g_OvCs;
static LONG g_OvCsInit = 0;
static AXP32_OVERLAPPED_CTX g_OvSlots[AXP32_OV_SLOTS];
static ULONG g_OvNextSlot = 0;

static void EnsureOvCs(void)
{
    if (InterlockedCompareExchange(&g_OvCsInit, 1, 0) == 0)
        InitializeCriticalSection(&g_OvCs);
}

static AXP32_OVERLAPPED_CTX *Axp32MapOverlapped(OVERLAPPED32 *ov32, BOOL create)
{
    AXP32_OVERLAPPED_CTX *ctx = NULL;
    if (!ov32) return NULL;
    EnsureOvCs();
    EnterCriticalSection(&g_OvCs);
    for (ULONG i = 0; i < AXP32_OV_SLOTS; i++)
    {
        if (g_OvSlots[i].Magic == AXP32_OV_MAGIC && g_OvSlots[i].Ov32 == ov32)
        {
            ctx = &g_OvSlots[i];
            break;
        }
    }
    if (!ctx && create)
    {
        ULONG idx = g_OvNextSlot++ % AXP32_OV_SLOTS;
        ctx = &g_OvSlots[idx];
        RtlZeroMemory(ctx, sizeof(*ctx));
        ctx->Magic = AXP32_OV_MAGIC;
        ctx->Ov32 = ov32;
    }
    if (ctx && create)
    {
        ctx->Ov64.Internal = 0;
        ctx->Ov64.InternalHigh = 0;
        ctx->Ov64.Offset = ov32->Offset;
        ctx->Ov64.OffsetHigh = ov32->OffsetHigh;
        ctx->Ov64.hEvent = (HANDLE)(ULONG_PTR)ov32->hEvent;
    }
    LeaveCriticalSection(&g_OvCs);
    return ctx;
}

static void Axp32SyncOverlappedOut(AXP32_OVERLAPPED_CTX *ctx)
{
    if (!ctx || !ctx->Ov32) return;
    ctx->Ov32->Internal = (ULONG)ctx->Ov64.Internal;
    ctx->Ov32->InternalHigh = (ULONG)ctx->Ov64.InternalHigh;
}

typedef struct _SECURITY_ATTRIBUTES32
{
    DWORD nLength;
    ULONG lpSecurityDescriptor;
    BOOL bInheritHandle;
} SECURITY_ATTRIBUTES32;

static HANDLE g_FakeConIn = NULL;
static HANDLE g_FakeConOut = NULL;

static HANDLE Axp32GetFakeConIn(void)
{
    if (!g_FakeConIn) g_FakeConIn = CreateEventA(NULL, TRUE, FALSE, NULL);
    return g_FakeConIn;
}

static HANDLE Axp32GetFakeConOut(void)
{
    if (!g_FakeConOut) g_FakeConOut = CreateEventA(NULL, TRUE, FALSE, NULL);
    return g_FakeConOut;
}

static HANDLE axp32_CreateFileA(LPCSTR fn, DWORD acc, DWORD share, const SECURITY_ATTRIBUTES32 *sa32, DWORD disp, DWORD flags, HANDLE tmpl)
{
    SECURITY_ATTRIBUTES sa64;
    LPSECURITY_ATTRIBUTES psa = NULL;
    if (sa32)
    {
        sa64.nLength = sizeof(sa64);
        sa64.lpSecurityDescriptor = NULL;
        sa64.bInheritHandle = sa32->bInheritHandle;
        psa = &sa64;
    }
    HANDLE h = CreateFileA(fn, acc, share, psa, disp, flags, tmpl);
    if (h != INVALID_HANDLE_VALUE && fn && (strstr(fn, ".rom") || strstr(fn, ".ROM") || strstr(fn, ".sys") || strstr(fn, ".SYS") || strstr(fn, ".nt") || strstr(fn, ".NT") || strstr(fn, ".ram") || strstr(fn, ".RAM")))
        DbgPrint("WOW64AXP32[FILE]: CreateFileA('%s') OK h=%p\n", fn, h);
    if (h == INVALID_HANDLE_VALUE && fn)
    {
        if (!_stricmp(fn, "CONIN$"))
        {
            DbgPrint("WOW64AXP32[CON]: CreateFileA('CONIN$') -> synthetic handle %p\n", Axp32GetFakeConIn());
            return Axp32GetFakeConIn();
        }
        if (!_stricmp(fn, "CONOUT$"))
        {
            DbgPrint("WOW64AXP32[CON]: CreateFileA('CONOUT$') -> synthetic handle %p\n", Axp32GetFakeConOut());
            return Axp32GetFakeConOut();
        }
        DbgPrint("WOW64AXP32[FILE]: CreateFileA('%s') FAILED err=%lu\n", fn, GetLastError());
    }
    return h;
}

static HANDLE axp32_CreateFileW(LPCWSTR fn, DWORD acc, DWORD share, const SECURITY_ATTRIBUTES32 *sa32, DWORD disp, DWORD flags, HANDLE tmpl)
{
    SECURITY_ATTRIBUTES sa64;
    LPSECURITY_ATTRIBUTES psa = NULL;
    if (sa32)
    {
        sa64.nLength = sizeof(sa64);
        sa64.lpSecurityDescriptor = NULL;
        sa64.bInheritHandle = sa32->bInheritHandle;
        psa = &sa64;
    }
    HANDLE h = CreateFileW(fn, acc, share, psa, disp, flags, tmpl);
    if (h == INVALID_HANDLE_VALUE && fn)
        DbgPrint("WOW64AXP32[FILE]: CreateFileW('%S') FAILED err=%lu\n", fn, GetLastError());
    return h;
}

static HANDLE axp32_CreateIoCompletionPort(HANDLE hFile, HANDLE hExisting, ULONG key32, DWORD nThreads)
{
    return CreateIoCompletionPort(hFile, hExisting, (ULONG_PTR)key32, nThreads);
}

static BOOL axp32_ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nBytes, LPDWORD lpRead, OVERLAPPED32 *lpOv32)
{
    if (!lpOv32)
        return ReadFile(hFile, lpBuffer, nBytes, lpRead, NULL);
    AXP32_OVERLAPPED_CTX *ctx = Axp32MapOverlapped(lpOv32, TRUE);
    BOOL ok = ReadFile(hFile, lpBuffer, nBytes, lpRead, &ctx->Ov64);
    Axp32SyncOverlappedOut(ctx);
    return ok;
}

static BOOL axp32_WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nBytes, LPDWORD lpWritten, OVERLAPPED32 *lpOv32)
{
    if (g_FakeConOut && hFile == g_FakeConOut)
    {
        if (lpBuffer && nBytes > 0)
        {
            char tmp[256];
            DWORD n = nBytes < sizeof(tmp) - 1 ? nBytes : (DWORD)(sizeof(tmp) - 1);
            RtlCopyMemory(tmp, lpBuffer, n);
            tmp[n] = 0;
            DbgPrint("WOW64AXP32[DOS]: %s", tmp);
        }
        if (lpWritten) *lpWritten = nBytes;
        return TRUE;
    }
    if (!lpOv32)
        return WriteFile(hFile, lpBuffer, nBytes, lpWritten, NULL);
    AXP32_OVERLAPPED_CTX *ctx = Axp32MapOverlapped(lpOv32, TRUE);
    BOOL ok = WriteFile(hFile, lpBuffer, nBytes, lpWritten, &ctx->Ov64);
    Axp32SyncOverlappedOut(ctx);
    return ok;
}

static HANDLE axp32_CreateNamedPipeA(
    LPCSTR lpName, DWORD dwOpenMode, DWORD dwPipeMode, DWORD nMaxInstances,
    DWORD nOutBufSize, DWORD nInBufSize, DWORD nDefaultTimeOut, const SECURITY_ATTRIBUTES32 *sa32)
{
    SECURITY_ATTRIBUTES sa64;
    LPSECURITY_ATTRIBUTES psa = NULL;
    if (sa32)
    {
        sa64.nLength = sizeof(sa64);
        /* 32-bit SECURITY_DESCRIPTOR layout differs from 64-bit; use default DACL */
        sa64.lpSecurityDescriptor = NULL;
        sa64.bInheritHandle = sa32->bInheritHandle;
        psa = &sa64;
    }
    return CreateNamedPipeA(lpName, dwOpenMode, dwPipeMode, nMaxInstances, nOutBufSize, nInBufSize, nDefaultTimeOut, psa);
}

static BOOL axp32_ConnectNamedPipe(HANDLE hPipe, OVERLAPPED32 *lpOv32)
{
    if (!lpOv32)
        return ConnectNamedPipe(hPipe, NULL);
    AXP32_OVERLAPPED_CTX *ctx = Axp32MapOverlapped(lpOv32, TRUE);
    BOOL ok = ConnectNamedPipe(hPipe, &ctx->Ov64);
    Axp32SyncOverlappedOut(ctx);
    return ok;
}

static BOOL axp32_TransactNamedPipe(
    HANDLE hPipe, LPVOID lpInBuf, DWORD nInSize, LPVOID lpOutBuf, DWORD nOutSize,
    LPDWORD lpBytesRead, OVERLAPPED32 *lpOv32)
{
    if (!lpOv32)
        return TransactNamedPipe(hPipe, lpInBuf, nInSize, lpOutBuf, nOutSize, lpBytesRead, NULL);
    AXP32_OVERLAPPED_CTX *ctx = Axp32MapOverlapped(lpOv32, TRUE);
    BOOL ok = TransactNamedPipe(hPipe, lpInBuf, nInSize, lpOutBuf, nOutSize, lpBytesRead, &ctx->Ov64);
    Axp32SyncOverlappedOut(ctx);
    return ok;
}

static BOOL axp32_GetOverlappedResult(HANDLE hFile, OVERLAPPED32 *lpOv32, LPDWORD lpBytes, BOOL bWait)
{
    AXP32_OVERLAPPED_CTX *ctx = Axp32MapOverlapped(lpOv32, FALSE);
    if (!ctx) return FALSE;
    BOOL ok = GetOverlappedResult(hFile, &ctx->Ov64, lpBytes, bWait);
    Axp32SyncOverlappedOut(ctx);
    return ok;
}

static BOOL axp32_PostQueuedCompletionStatus(HANDLE hPort, DWORD nBytes, ULONG key32, OVERLAPPED32 *lpOv32)
{
    AXP32_OVERLAPPED_CTX *ctx = lpOv32 ? Axp32MapOverlapped(lpOv32, TRUE) : NULL;
    return PostQueuedCompletionStatus(hPort, nBytes, (ULONG_PTR)key32, ctx ? &ctx->Ov64 : NULL);
}

static BOOL axp32_GetQueuedCompletionStatus(HANDLE hPort, LPDWORD lpBytes, ULONG *lpKey32, ULONG *lpOv32Out, DWORD dwTimeout)
{
    ULONG_PTR key64 = 0;
    LPOVERLAPPED ov64 = NULL;
    BOOL ok = GetQueuedCompletionStatus(hPort, lpBytes, &key64, &ov64, dwTimeout);
    if (lpKey32) *lpKey32 = (ULONG)key64;
    if (lpOv32Out)
    {
        if (ov64 && ((AXP32_OVERLAPPED_CTX *)ov64)->Magic == AXP32_OV_MAGIC)
        {
            AXP32_OVERLAPPED_CTX *ctx = (AXP32_OVERLAPPED_CTX *)ov64;
            Axp32SyncOverlappedOut(ctx);
            *lpOv32Out = (ULONG)(ULONG_PTR)ctx->Ov32;
        }
        else
        {
            *lpOv32Out = (ULONG)(ULONG_PTR)ov64;
        }
    }
    return ok;
}

typedef BOOL (WINAPI *PFN_READFILESCATTER)(HANDLE, FILE_SEGMENT_ELEMENT *, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *PFN_WRITEFILEGATHER)(HANDLE, FILE_SEGMENT_ELEMENT *, DWORD, LPDWORD, LPOVERLAPPED);

static BOOL axp32_ReadFileScatter(HANDLE hFile, FILE_SEGMENT_ELEMENT *segs, DWORD nBytes, LPDWORD lpRes, OVERLAPPED32 *lpOv32)
{
    static PFN_READFILESCATTER pfn = NULL;
    if (!pfn) pfn = (PFN_READFILESCATTER)GetProcAddress(GetModuleHandleA("kernel32.dll"), "ReadFileScatter");
    if (!pfn) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; }
    AXP32_OVERLAPPED_CTX *ctx = lpOv32 ? Axp32MapOverlapped(lpOv32, TRUE) : NULL;
    BOOL ok = pfn(hFile, segs, nBytes, lpRes, ctx ? &ctx->Ov64 : NULL);
    if (ctx) Axp32SyncOverlappedOut(ctx);
    return ok;
}

static BOOL axp32_WriteFileGather(HANDLE hFile, FILE_SEGMENT_ELEMENT *segs, DWORD nBytes, LPDWORD lpRes, OVERLAPPED32 *lpOv32)
{
    static PFN_WRITEFILEGATHER pfn = NULL;
    if (!pfn) pfn = (PFN_WRITEFILEGATHER)GetProcAddress(GetModuleHandleA("kernel32.dll"), "WriteFileGather");
    if (!pfn) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; }
    AXP32_OVERLAPPED_CTX *ctx = lpOv32 ? Axp32MapOverlapped(lpOv32, TRUE) : NULL;
    BOOL ok = pfn(hFile, segs, nBytes, lpRes, ctx ? &ctx->Ov64 : NULL);
    if (ctx) Axp32SyncOverlappedOut(ctx);
    return ok;
}

static DWORD axp32_WaitForMultipleObjects(DWORD nCount, const ULONG *lpHandles32, BOOL bWaitAll, DWORD dwTimeout)
{
    HANDLE h64[64];
    if (!lpHandles32 || nCount > 64) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    for (DWORD i = 0; i < nCount; i++) h64[i] = (HANDLE)(ULONG_PTR)lpHandles32[i];
    return WaitForMultipleObjects(nCount, h64, bWaitAll, dwTimeout);
}

static DWORD axp32_WaitForMultipleObjectsEx(DWORD nCount, const ULONG *lpHandles32, BOOL bWaitAll, DWORD dwTimeout, BOOL bAlertable)
{
    HANDLE h64[64];
    if (!lpHandles32 || nCount > 64) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    for (DWORD i = 0; i < nCount; i++) h64[i] = (HANDLE)(ULONG_PTR)lpHandles32[i];
    return WaitForMultipleObjectsEx(nCount, h64, bWaitAll, dwTimeout, bAlertable);
}

static DWORD axp32_MsgWaitForMultipleObjects(DWORD nCount, const ULONG *lpHandles32, BOOL bWaitAll, DWORD dwTimeout, DWORD dwWakeMask)
{
    HANDLE h64[64];
    if (nCount > 64) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    if (lpHandles32)
        for (DWORD i = 0; i < nCount; i++) h64[i] = (HANDLE)(ULONG_PTR)lpHandles32[i];
    return MsgWaitForMultipleObjects(nCount, lpHandles32 ? h64 : NULL, bWaitAll, dwTimeout, dwWakeMask);
}

static ULONG axp32_GetCommandLineA(void) { return g_CmdLineA32; }
static ULONG axp32_GetCommandLineW(void) { return g_CmdLineW32; }

static void axp32_GetStartupInfoA(STARTUPINFOA32 *si32)
{
    STARTUPINFOA si64;
    if (!si32) return;
    RtlZeroMemory(&si64, sizeof(si64));
    si64.cb = sizeof(si64);
    GetStartupInfoA(&si64);
    RtlZeroMemory(si32, sizeof(*si32));
    si32->cb = sizeof(*si32);
    si32->dwX = si64.dwX;
    si32->dwY = si64.dwY;
    si32->dwXSize = si64.dwXSize;
    si32->dwYSize = si64.dwYSize;
    si32->dwXCountChars = si64.dwXCountChars;
    si32->dwYCountChars = si64.dwYCountChars;
    si32->dwFillAttribute = si64.dwFillAttribute;
    si32->dwFlags = si64.dwFlags;
    si32->wShowWindow = si64.wShowWindow;
    si32->hStdInput = HandleToUlong(si64.hStdInput);
    si32->hStdOutput = HandleToUlong(si64.hStdOutput);
    si32->hStdError = HandleToUlong(si64.hStdError);
}

static void axp32_GetStartupInfoW(STARTUPINFOA32 *si32)
{
    axp32_GetStartupInfoA(si32);
}

static void axp32_GetSystemInfo(SYSTEM_INFO32 *si32)
{
    SYSTEM_INFO si64;
    if (!si32) return;
    GetSystemInfo(&si64);
    RtlZeroMemory(si32, sizeof(*si32));
    si32->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_ALPHA;
    si32->dwPageSize = si64.dwPageSize;
    si32->lpMinimumApplicationAddress = 0x00010000;
    si32->lpMaximumApplicationAddress = 0x7FFEFFFF;
    si32->dwActiveProcessorMask = (ULONG)si64.dwActiveProcessorMask;
    si32->dwNumberOfProcessors = si64.dwNumberOfProcessors;
    si32->dwProcessorType = 21064;
    si32->dwAllocationGranularity = si64.dwAllocationGranularity;
    si32->wProcessorLevel = si64.wProcessorLevel;
    si32->wProcessorRevision = si64.wProcessorRevision;
}

typedef struct { ULONG a0; int offset; } AXP32_VA_LIST;
typedef struct { char *a0; int offset; } AXP64_VA_LIST;

static int axp32__vsnprintf(char *buf, ULONG count, const char *fmt, ULONGLONG va32_packed)
{
    union { AXP64_VA_LIST v; va_list ap; } u;
    u.v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_packed & 0xFFFFFFFFULL);
    u.v.offset = (int)(va32_packed >> 32);
    return _vsnprintf(buf, count, fmt, u.ap);
}

static int axp32__vsnwprintf(wchar_t *buf, ULONG count, const wchar_t *fmt, ULONGLONG va32_packed)
{
    union { AXP64_VA_LIST v; va_list ap; } u;
    u.v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_packed & 0xFFFFFFFFULL);
    u.v.offset = (int)(va32_packed >> 32);
    return _vsnwprintf(buf, count, fmt, u.ap);
}

static int axp32_vsprintf(char *buf, const char *fmt, ULONGLONG va32_packed)
{
    union { AXP64_VA_LIST v; va_list ap; } u;
    u.v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_packed & 0xFFFFFFFFULL);
    u.v.offset = (int)(va32_packed >> 32);
    return vsprintf(buf, fmt, u.ap);
}

static int axp32_vswprintf(wchar_t *buf, const wchar_t *fmt, ULONGLONG va32_packed)
{
    union { AXP64_VA_LIST v; va_list ap; } u;
    u.v.a0 = (char *)(ULONG_PTR)(ULONG)(va32_packed & 0xFFFFFFFFULL);
    u.v.offset = (int)(va32_packed >> 32);
    return _vsnwprintf(buf, 0x7FFFFFFF, fmt, u.ap);
}

static DWORD axp32_FormatMessageA(
    DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId,
    LPSTR lpBuffer, DWORD nSize, va_list *Arguments)
{
    ULONG_PTR Args64[16];
    AXP64_VA_LIST Va64;
    va_list *UseArgs = Arguments;
    if (Arguments && !(dwFlags & FORMAT_MESSAGE_IGNORE_INSERTS))
    {
        if (dwFlags & FORMAT_MESSAGE_ARGUMENT_ARRAY)
        {
            const ULONG *a32 = (const ULONG *)Arguments;
            for (int i = 0; i < 16; i++) Args64[i] = (ULONG_PTR)a32[i];
            UseArgs = (va_list *)Args64;
        }
        else
        {
            const AXP32_VA_LIST *v32 = (const AXP32_VA_LIST *)Arguments;
            Va64.a0 = (char *)(ULONG_PTR)v32->a0;
            Va64.offset = v32->offset;
            UseArgs = (va_list *)&Va64;
        }
    }
    if (dwFlags & FORMAT_MESSAGE_ALLOCATE_BUFFER)
    {
        LPSTR tmp = NULL;
        DWORD ret = FormatMessageA(dwFlags, lpSource, dwMessageId, dwLanguageId, (LPSTR)&tmp, nSize, UseArgs);
        if (ret && tmp)
        {
            ULONG low = axp32_LowAlloc(ret + 1, TRUE);
            if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, tmp, ret + 1);
            LocalFree(tmp);
            *(ULONG *)lpBuffer = low;
        }
        return ret;
    }
    return FormatMessageA(dwFlags, lpSource, dwMessageId, dwLanguageId, lpBuffer, nSize, UseArgs);
}

static DWORD axp32_FormatMessageW(
    DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId,
    LPWSTR lpBuffer, DWORD nSize, va_list *Arguments)
{
    ULONG_PTR Args64[16];
    AXP64_VA_LIST Va64;
    va_list *UseArgs = Arguments;
    if (Arguments && !(dwFlags & FORMAT_MESSAGE_IGNORE_INSERTS))
    {
        if (dwFlags & FORMAT_MESSAGE_ARGUMENT_ARRAY)
        {
            const ULONG *a32 = (const ULONG *)Arguments;
            for (int i = 0; i < 16; i++) Args64[i] = (ULONG_PTR)a32[i];
            UseArgs = (va_list *)Args64;
        }
        else
        {
            const AXP32_VA_LIST *v32 = (const AXP32_VA_LIST *)Arguments;
            Va64.a0 = (char *)(ULONG_PTR)v32->a0;
            Va64.offset = v32->offset;
            UseArgs = (va_list *)&Va64;
        }
    }
    if (dwFlags & FORMAT_MESSAGE_ALLOCATE_BUFFER)
    {
        LPWSTR tmp = NULL;
        DWORD ret = FormatMessageW(dwFlags, lpSource, dwMessageId, dwLanguageId, (LPWSTR)&tmp, nSize, UseArgs);
        if (ret && tmp)
        {
            ULONG low = axp32_LowAlloc((ret + 1) * sizeof(WCHAR), TRUE);
            if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, tmp, (ret + 1) * sizeof(WCHAR));
            LocalFree(tmp);
            *(ULONG *)lpBuffer = low;
        }
        return ret;
    }
    return FormatMessageW(dwFlags, lpSource, dwMessageId, dwLanguageId, lpBuffer, nSize, UseArgs);
}

static void axp32__initterm(ULONG *pfbegin, ULONG *pfend)
{
    while (pfbegin < pfend)
    {
        if (*pfbegin)
        {
            void (*fn)(void) = (void (*)(void))(ULONG_PTR)(*pfbegin);
            fn();
        }
        pfbegin++;
    }
}

static int axp32___getmainargs(int *pargc, ULONG *pargv32, ULONG *penvp32, int dowildcard, void *startinfo)
{
    LPCSTR cmd = (LPCSTR)(ULONG_PTR)g_CmdLineA32;
    ULONG *argv;
    ULONG *envp;
    int argc = 0;
    char *copy;
    char *p;
    (void)dowildcard;
    (void)startinfo;

    argv = (ULONG *)(ULONG_PTR)AllocLowData(64 * sizeof(ULONG), 4);
    envp = (ULONG *)(ULONG_PTR)AllocLowData(4 * sizeof(ULONG), 4);
    copy = (char *)(ULONG_PTR)DupLowStringA(cmd ? cmd : "");
    p = copy;
    while (p && *p && argc < 63)
    {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"')
        {
            p++;
            argv[argc++] = (ULONG)(ULONG_PTR)p;
            while (*p && *p != '"') p++;
            if (*p) *p++ = '\0';
        }
        else
        {
            argv[argc++] = (ULONG)(ULONG_PTR)p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = '\0';
        }
    }
    argv[argc] = 0;
    envp[0] = 0;
    if (pargc) *pargc = argc;
    if (pargv32) *pargv32 = (ULONG)(ULONG_PTR)argv;
    if (penvp32) *penvp32 = (ULONG)(ULONG_PTR)envp;
    if (g_InitenvAddr) *(ULONG *)(ULONG_PTR)g_InitenvAddr = (ULONG)(ULONG_PTR)envp;
    return 0;
}

static int axp32___wgetmainargs(int *pargc, ULONG *pargv32, ULONG *penvp32, int dowildcard, void *startinfo)
{
    ULONG *argv = (ULONG *)(ULONG_PTR)AllocLowData(16 * sizeof(ULONG), 4);
    ULONG *envp = (ULONG *)(ULONG_PTR)AllocLowData(4 * sizeof(ULONG), 4);
    (void)dowildcard;
    (void)startinfo;
    argv[0] = g_CmdLineW32;
    argv[1] = 0;
    envp[0] = 0;
    if (pargc) *pargc = 1;
    if (pargv32) *pargv32 = (ULONG)(ULONG_PTR)argv;
    if (penvp32) *penvp32 = (ULONG)(ULONG_PTR)envp;
    if (g_ArgcAddr) *(int *)(ULONG_PTR)g_ArgcAddr = 1;
    if (g_WargvAddr) *(ULONG *)(ULONG_PTR)g_WargvAddr = (ULONG)(ULONG_PTR)argv;
    return 0;
}

static int axp32_noop0(void) { return 0; }
static int axp32_OtsCSpecificHandler(void) { return ExceptionContinueSearch; }

/* DEC Alpha OTS (Object Time System) compiler intrinsics.
 * GEM/VC++ Alpha assumes OTS routines preserve ALL temp/caller-saved registers
 * ($1-$8, $16-$25, $28-$29, and for void OTS ops even $0/v0!).
 * Wrap every OTS C helper in a register-preserving assembly thunk. */
LONG axp32_OtsDivide32_c(LONG a, LONG b) { return b ? (a / b) : 0; }
ULONG axp32_OtsDivide32Unsigned_c(ULONG a, ULONG b) { return b ? (a / b) : 0; }
LONG axp32_OtsRemainder32_c(LONG a, LONG b) { return b ? (a % b) : 0; }
ULONG axp32_OtsRemainder32Unsigned_c(ULONG a, ULONG b) { return b ? (a % b) : 0; }
LONGLONG axp32_OtsDivide64_c(LONGLONG a, LONGLONG b) { return b ? (a / b) : 0; }
ULONGLONG axp32_OtsDivide64Unsigned_c(ULONGLONG a, ULONGLONG b) { return b ? (a / b) : 0; }
LONGLONG axp32_OtsRemainder64_c(LONGLONG a, LONGLONG b) { return b ? (a % b) : 0; }
ULONGLONG axp32_OtsRemainder64Unsigned_c(ULONGLONG a, ULONGLONG b) { return b ? (a % b) : 0; }
/* DEC Alpha OTS _OtsMove / _OtsMoveMinimum takes (dst, len, src) in (a0, a1, a2) */
void axp32_OtsMove_c(PVOID dst, ULONG len, LPCVOID src)
{
    if ((ULONG_PTR)dst < 0x10000 || (ULONG_PTR)src < 0x10000 || !len)
        return;
    RtlMoveMemory(dst, src, len);
}
void axp32_OtsZero_c(PVOID dst, ULONG len) { if (dst && len) RtlZeroMemory(dst, len); }
void axp32_OtsFill_c(PVOID dst, ULONG len, UCHAR val) { if (dst && len) RtlFillMemory(dst, len, val); }
int axp32_OtsStringCompareEqlSameLen_c(LPCVOID a, LPCVOID b, ULONG len) { return memcmp(a, b, len) == 0; }
SIZE_T axp32_Otsstrlen_c(LPCSTR s) { return s ? strlen(s) : 0; }
int axp32_Otsstrcmp_c(LPCSTR a, LPCSTR b) { return strcmp(a, b); }
LPSTR axp32_Otsstrcpy_c(LPSTR d, LPCSTR s) { return strcpy(d, s); }
void axp32_OtsFieldInsert_c(PVOID base, LONG bitoff, ULONG bitlen, ULONGLONG val)
{
    PUCHAR p;
    ULONG i;
    if (!base || bitlen == 0 || bitlen > 64) return;
    p = (PUCHAR)base;
    for (i = 0; i < bitlen; i++)
    {
        LONG b = bitoff + (LONG)i;
        LONG byte_idx = (b >= 0) ? (b >> 3) : -(((-b) + 7) >> 3);
        ULONG bit_in_byte = (ULONG)(b - (byte_idx << 3));
        if ((val >> i) & 1ULL)
            p[byte_idx] |= (UCHAR)(1u << bit_in_byte);
        else
            p[byte_idx] &= (UCHAR)~(1u << bit_in_byte);
    }
}

/* Macro to emit a register-preserving Alpha assembly wrapper around a C OTS helper.
 * Preserves $1-$8, $16-$26, $28-$29 (and $0 when SAVE_V0=1). */
#define DEFINE_OTS_WRAP(wname, cname, save_v0) \
    extern void wname(void); \
    __asm__( \
        ".text\n\t" \
        ".align 3\n\t" \
        ".globl " #wname "\n" \
        #wname ":\n\t" \
        "lda $30, -192($30)\n\t" \
        "stq $0,   0($30)\n\t" \
        "stq $1,   8($30)\n\t" \
        "stq $2,  16($30)\n\t" \
        "stq $3,  24($30)\n\t" \
        "stq $4,  32($30)\n\t" \
        "stq $5,  40($30)\n\t" \
        "stq $6,  48($30)\n\t" \
        "stq $7,  56($30)\n\t" \
        "stq $8,  64($30)\n\t" \
        "stq $16, 72($30)\n\t" \
        "stq $17, 80($30)\n\t" \
        "stq $18, 88($30)\n\t" \
        "stq $19, 96($30)\n\t" \
        "stq $20,104($30)\n\t" \
        "stq $21,112($30)\n\t" \
        "stq $22,120($30)\n\t" \
        "stq $23,128($30)\n\t" \
        "stq $24,136($30)\n\t" \
        "stq $25,144($30)\n\t" \
        "stq $26,152($30)\n\t" \
        "stq $28,160($30)\n\t" \
        "stq $29,168($30)\n\t" \
        "br $27, .L_gp_" #wname "\n" \
        ".L_gp_" #wname ":\n\t" \
        "ldgp $29, 0($27)\n\t" \
        "bsr $26, " cname "\n\t" \
        save_v0 \
        "ldq $1,   8($30)\n\t" \
        "ldq $2,  16($30)\n\t" \
        "ldq $3,  24($30)\n\t" \
        "ldq $4,  32($30)\n\t" \
        "ldq $5,  40($30)\n\t" \
        "ldq $6,  48($30)\n\t" \
        "ldq $7,  56($30)\n\t" \
        "ldq $8,  64($30)\n\t" \
        "ldq $16, 72($30)\n\t" \
        "ldq $17, 80($30)\n\t" \
        "ldq $18, 88($30)\n\t" \
        "ldq $19, 96($30)\n\t" \
        "ldq $20,104($30)\n\t" \
        "ldq $21,112($30)\n\t" \
        "ldq $22,120($30)\n\t" \
        "ldq $23,128($30)\n\t" \
        "ldq $24,136($30)\n\t" \
        "ldq $25,144($30)\n\t" \
        "ldq $26,152($30)\n\t" \
        "ldq $28,160($30)\n\t" \
        "ldq $29,168($30)\n\t" \
        "lda $30, 192($30)\n\t" \
        "ret $31, ($26), 1\n" \
    );

DEFINE_OTS_WRAP(axp32_OtsDivide32, "$axp32_OtsDivide32_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsDivide32Unsigned, "$axp32_OtsDivide32Unsigned_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsRemainder32, "$axp32_OtsRemainder32_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsRemainder32Unsigned, "$axp32_OtsRemainder32Unsigned_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsDivide64, "$axp32_OtsDivide64_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsDivide64Unsigned, "$axp32_OtsDivide64Unsigned_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsRemainder64, "$axp32_OtsRemainder64_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsRemainder64Unsigned, "$axp32_OtsRemainder64Unsigned_c..ng", "")
DEFINE_OTS_WRAP(axp32_OtsMove, "$axp32_OtsMove_c..ng", "ldq $0, 0($30)\n\t")
DEFINE_OTS_WRAP(axp32_OtsZero, "$axp32_OtsZero_c..ng", "ldq $0, 0($30)\n\t")
DEFINE_OTS_WRAP(axp32_OtsFill, "$axp32_OtsFill_c..ng", "ldq $0, 0($30)\n\t")
DEFINE_OTS_WRAP(axp32_OtsFieldInsert, "axp32_OtsFieldInsert_c", "ldq $0, 0($30)\n\t")
DEFINE_OTS_WRAP(axp32_OtsStringCompareEqlSameLen, "$axp32_OtsStringCompareEqlSameLen_c..ng", "")
DEFINE_OTS_WRAP(axp32_Otsstrlen, "$axp32_Otsstrlen_c..ng", "")
DEFINE_OTS_WRAP(axp32_Otsstrcmp, "$axp32_Otsstrcmp_c..ng", "")
DEFINE_OTS_WRAP(axp32_Otsstrcpy, "$axp32_Otsstrcpy_c..ng", "")

/* 32-bit CRITICAL_SECTION (24 bytes) vs 64-bit CRITICAL_SECTION (40 bytes) thunk */
#define AXP32_CS_MAGIC 0x43533332u
#define AXP32_MAX_CS   2048
static CRITICAL_SECTION g_Axp32CritSecs[AXP32_MAX_CS];
static LONG g_Axp32CritSecCount = 0;

static void axp32_InitializeCriticalSection(ULONG *cs32)
{
    LONG idx;
    if (!cs32) return;
    idx = InterlockedIncrement(&g_Axp32CritSecCount) - 1;
    if (idx < 0 || idx >= AXP32_MAX_CS) return;
    InitializeCriticalSection(&g_Axp32CritSecs[idx]);
    cs32[0] = AXP32_CS_MAGIC;
    cs32[1] = (ULONG)idx;
}

static BOOL axp32_InitializeCriticalSectionAndSpinCount(ULONG *cs32, DWORD dwSpinCount)
{
    axp32_InitializeCriticalSection(cs32);
    if (cs32 && cs32[0] == AXP32_CS_MAGIC && cs32[1] < AXP32_MAX_CS)
        SetCriticalSectionSpinCount(&g_Axp32CritSecs[cs32[1]], dwSpinCount);
    return TRUE;
}

static void axp32_EnterCriticalSection(ULONG *cs32)
{
    if (!cs32) return;
    if (cs32[0] != AXP32_CS_MAGIC) axp32_InitializeCriticalSection(cs32);
    if (cs32[0] == AXP32_CS_MAGIC && cs32[1] < AXP32_MAX_CS)
        EnterCriticalSection(&g_Axp32CritSecs[cs32[1]]);
}

static void axp32_LeaveCriticalSection(ULONG *cs32)
{
    if (cs32 && cs32[0] == AXP32_CS_MAGIC && cs32[1] < AXP32_MAX_CS)
        LeaveCriticalSection(&g_Axp32CritSecs[cs32[1]]);
}

static BOOL axp32_TryEnterCriticalSection(ULONG *cs32)
{
    if (!cs32) return FALSE;
    if (cs32[0] != AXP32_CS_MAGIC) axp32_InitializeCriticalSection(cs32);
    if (cs32[0] == AXP32_CS_MAGIC && cs32[1] < AXP32_MAX_CS)
        return TryEnterCriticalSection(&g_Axp32CritSecs[cs32[1]]);
    return FALSE;
}

static void axp32_DeleteCriticalSection(ULONG *cs32)
{
    if (cs32 && cs32[0] == AXP32_CS_MAGIC && cs32[1] < AXP32_MAX_CS)
    {
        DeleteCriticalSection(&g_Axp32CritSecs[cs32[1]]);
        cs32[0] = 0;
    }
}

/* 32-bit MEMORYSTATUS (32 bytes) vs 64-bit MEMORYSTATUS (56 bytes) */
typedef struct _MEMORYSTATUS32
{
    DWORD dwLength;
    DWORD dwMemoryLoad;
    DWORD dwTotalPhys;
    DWORD dwAvailPhys;
    DWORD dwTotalPageFile;
    DWORD dwAvailPageFile;
    DWORD dwTotalVirtual;
    DWORD dwAvailVirtual;
} MEMORYSTATUS32;

static void axp32_GlobalMemoryStatus(MEMORYSTATUS32 *ms32)
{
    MEMORYSTATUS ms64;
    if (!ms32) return;
    ms64.dwLength = sizeof(ms64);
    GlobalMemoryStatus(&ms64);
    ms32->dwLength = sizeof(MEMORYSTATUS32);
    ms32->dwMemoryLoad = ms64.dwMemoryLoad;
    ms32->dwTotalPhys = (ms64.dwTotalPhys > 0x10000000ULL) ? 0x10000000u : (DWORD)ms64.dwTotalPhys;
    ms32->dwAvailPhys = (ms64.dwAvailPhys > 0x0C000000ULL) ? 0x0C000000u : (DWORD)ms64.dwAvailPhys;
    ms32->dwTotalPageFile = (ms64.dwTotalPageFile > 0x20000000ULL) ? 0x20000000u : (DWORD)ms64.dwTotalPageFile;
    ms32->dwAvailPageFile = (ms64.dwAvailPageFile > 0x18000000ULL) ? 0x18000000u : (DWORD)ms64.dwAvailPageFile;
    ms32->dwTotalVirtual = 0x7FFF0000u;
    ms32->dwAvailVirtual = 0x18000000u;
}

typedef int (WINAPI *PFN_WSASTARTUP)(WORD, PVOID);
static PFN_WSASTARTUP g_RealWSAStartup = NULL;
static int axp32_WSAStartup(WORD wVer, PVOID lpWSAData32)
{
    BYTE wsa64[512];
    int r;
    if (!g_RealWSAStartup) return 10091;
    RtlZeroMemory(wsa64, sizeof(wsa64));
    r = g_RealWSAStartup(wVer, wsa64);
    if (r == 0 && lpWSAData32)
        RtlCopyMemory(lpWSAData32, wsa64, 394);
    return r;
}

/* -------------------------------------------------------------------------
 * User32 GUI Thunks (WNDCLASS32, WNDCLASSEX32, MSG32, PAINTSTRUCT32)
 * ------------------------------------------------------------------------- */
static WNDPROC Axp32WrapWndProc(ULONG GuestProc);

static ATOM axp32_RegisterClassW(const WNDCLASSW32 *wc32)
{
    WNDCLASSW wc64;
    if (!wc32 || !wc32->lpszClassName) return 0;
    if (wc32->lpszClassName >= 0x10000 && !*(LPCWSTR)(ULONG_PTR)wc32->lpszClassName) return 0;
    RtlZeroMemory(&wc64, sizeof(wc64));
    wc64.style = wc32->style;
    wc64.lpfnWndProc = Axp32WrapWndProc(wc32->lpfnWndProc);
    wc64.cbClsExtra = wc32->cbClsExtra;
    wc64.cbWndExtra = wc32->cbWndExtra;
    wc64.hInstance = (HINSTANCE)(ULONG_PTR)wc32->hInstance;
    wc64.hIcon = (HICON)(ULONG_PTR)wc32->hIcon;
    wc64.hCursor = (HCURSOR)(ULONG_PTR)wc32->hCursor;
    wc64.hbrBackground = (HBRUSH)(ULONG_PTR)wc32->hbrBackground;
    wc64.lpszMenuName = (LPCWSTR)(ULONG_PTR)wc32->lpszMenuName;
    wc64.lpszClassName = (LPCWSTR)(ULONG_PTR)wc32->lpszClassName;
    return RegisterClassW(&wc64);
}

typedef struct _CREATESTRUCT32
{
    ULONG lpCreateParams;
    ULONG hInstance;
    ULONG hMenu;
    ULONG hwndParent;
    int cy;
    int cx;
    int y;
    int x;
    LONG style;
    ULONG lpszName;
    ULONG lpszClass;
    DWORD dwExStyle;
} CREATESTRUCT32;

static WNDPROC g_GuestWndProcs[32];
static UINT g_GuestWndProcCount = 0;
static LPARAM g_ActiveCs32 = 0;
static LPARAM g_ActiveCs64 = 0;

static LRESULT CALLBACK Axp32WndProcDispatch(UINT Slot, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    WNDPROC Guest = g_GuestWndProcs[Slot];
    if (!Guest) return DefWindowProcW(hWnd, Msg, wParam, lParam);

    if ((Msg == WM_CREATE || Msg == WM_NCCREATE) && lParam)
    {
        const CREATESTRUCTW *cs64 = (const CREATESTRUCTW *)lParam;
        CREATESTRUCT32 *cs32 = (CREATESTRUCT32 *)(ULONG_PTR)axp32_LowAlloc(sizeof(CREATESTRUCT32), TRUE);
        LPARAM prev32 = g_ActiveCs32, prev64 = g_ActiveCs64;
        LRESULT res;
        if (cs32)
        {
            cs32->lpCreateParams = (ULONG)(ULONG_PTR)cs64->lpCreateParams;
            cs32->hInstance = HandleToUlong(cs64->hInstance);
            cs32->hMenu = HandleToUlong(cs64->hMenu);
            cs32->hwndParent = HandleToUlong(cs64->hwndParent);
            cs32->cy = cs64->cy;
            cs32->cx = cs64->cx;
            cs32->y = cs64->y;
            cs32->x = cs64->x;
            cs32->style = cs64->style;
            cs32->lpszName = (ULONG)(ULONG_PTR)cs64->lpszName;
            cs32->lpszClass = (ULONG)(ULONG_PTR)cs64->lpszClass;
            cs32->dwExStyle = cs64->dwExStyle;
            g_ActiveCs32 = (LPARAM)(ULONG_PTR)cs32;
            g_ActiveCs64 = lParam;
            res = Guest(hWnd, Msg, wParam, (LPARAM)(ULONG_PTR)cs32);
            g_ActiveCs32 = prev32;
            g_ActiveCs64 = prev64;
            axp32_LowFree((ULONG)(ULONG_PTR)cs32);
            return res;
        }
    }
    return Guest(hWnd, Msg, wParam, lParam);
}

#define DEF_WNDPROC_SLOT(N) \
    static LRESULT CALLBACK Axp32WndProcSlot_##N(HWND h, UINT m, WPARAM w, LPARAM l) \
    { return Axp32WndProcDispatch(N, h, m, w, l); }
DEF_WNDPROC_SLOT(0)  DEF_WNDPROC_SLOT(1)  DEF_WNDPROC_SLOT(2)  DEF_WNDPROC_SLOT(3)
DEF_WNDPROC_SLOT(4)  DEF_WNDPROC_SLOT(5)  DEF_WNDPROC_SLOT(6)  DEF_WNDPROC_SLOT(7)
DEF_WNDPROC_SLOT(8)  DEF_WNDPROC_SLOT(9)  DEF_WNDPROC_SLOT(10) DEF_WNDPROC_SLOT(11)
DEF_WNDPROC_SLOT(12) DEF_WNDPROC_SLOT(13) DEF_WNDPROC_SLOT(14) DEF_WNDPROC_SLOT(15)

static WNDPROC g_SlotTramps[16] = {
    Axp32WndProcSlot_0,  Axp32WndProcSlot_1,  Axp32WndProcSlot_2,  Axp32WndProcSlot_3,
    Axp32WndProcSlot_4,  Axp32WndProcSlot_5,  Axp32WndProcSlot_6,  Axp32WndProcSlot_7,
    Axp32WndProcSlot_8,  Axp32WndProcSlot_9,  Axp32WndProcSlot_10, Axp32WndProcSlot_11,
    Axp32WndProcSlot_12, Axp32WndProcSlot_13, Axp32WndProcSlot_14, Axp32WndProcSlot_15,
};

static WNDPROC Axp32WrapWndProc(ULONG GuestProc)
{
    WNDPROC p = (WNDPROC)(ULONG_PTR)GuestProc;
    if (!GuestProc) return NULL;
    /* Do not wrap native 64-bit trampolines (in g_TrampBase) */
    if ((ULONG_PTR)GuestProc >= g_TrampBase && (ULONG_PTR)GuestProc < g_TrampLimit)
        return p;
    for (UINT i = 0; i < g_GuestWndProcCount; i++)
        if (g_GuestWndProcs[i] == p)
            return g_SlotTramps[i];
    if (g_GuestWndProcCount < 16)
    {
        UINT s = g_GuestWndProcCount++;
        g_GuestWndProcs[s] = p;
        return g_SlotTramps[s];
    }
    return p;
}

static LRESULT axp32_DefWindowProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_CREATE || Msg == WM_NCCREATE) && lParam && lParam == g_ActiveCs32)
        lParam = g_ActiveCs64;
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

static LRESULT axp32_DefWindowProcW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if ((Msg == WM_CREATE || Msg == WM_NCCREATE) && lParam && lParam == g_ActiveCs32)
        lParam = g_ActiveCs64;
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

typedef struct _SYSTEM_BASIC_INFORMATION32
{
    ULONG Reserved;
    ULONG TimerResolution;
    ULONG PageSize;
    ULONG NumberOfPhysicalPages;
    ULONG LowestPhysicalPageNumber;
    ULONG HighestPhysicalPageNumber;
    ULONG AllocationGranularity;
    ULONG MinimumUserModeAddress;
    ULONG MaximumUserModeAddress;
    ULONG ActiveProcessorsAffinityMask;
    CCHAR NumberOfProcessors;
} SYSTEM_BASIC_INFORMATION32;

static NTSTATUS axp32_NtQuerySystemInformation(
    SYSTEM_INFORMATION_CLASS InfoClass, PVOID Info, ULONG Len, PULONG RetLen)
{
    if (InfoClass == SystemBasicInformation)
    {
        SYSTEM_BASIC_INFORMATION sbi64;
        NTSTATUS st;
        if (Len < sizeof(SYSTEM_BASIC_INFORMATION32))
        {
            if (RetLen) *RetLen = sizeof(SYSTEM_BASIC_INFORMATION32);
            return STATUS_INFO_LENGTH_MISMATCH;
        }
        st = NtQuerySystemInformation(SystemBasicInformation, &sbi64, sizeof(sbi64), NULL);
        if (NT_SUCCESS(st) && Info)
        {
            SYSTEM_BASIC_INFORMATION32 *sbi32 = (SYSTEM_BASIC_INFORMATION32 *)Info;
            sbi32->Reserved = sbi64.Reserved;
            sbi32->TimerResolution = sbi64.TimerResolution;
            sbi32->PageSize = sbi64.PageSize;
            sbi32->NumberOfPhysicalPages = sbi64.NumberOfPhysicalPages;
            sbi32->LowestPhysicalPageNumber = sbi64.LowestPhysicalPageNumber;
            sbi32->HighestPhysicalPageNumber = sbi64.HighestPhysicalPageNumber;
            sbi32->AllocationGranularity = sbi64.AllocationGranularity;
            sbi32->MinimumUserModeAddress = 0x00010000;
            sbi32->MaximumUserModeAddress = 0x7FFEFFFF;
            sbi32->ActiveProcessorsAffinityMask = (ULONG)sbi64.ActiveProcessorsAffinityMask;
            sbi32->NumberOfProcessors = sbi64.NumberOfProcessors;
        }
        if (RetLen) *RetLen = sizeof(SYSTEM_BASIC_INFORMATION32);
        return st;
    }
    return NtQuerySystemInformation(InfoClass, Info, Len, RetLen);
}

static ATOM axp32_RegisterClassExW(const WNDCLASSEXW32 *wc32)
{
    WNDCLASSEXW wc64;
    if (!wc32 || !wc32->lpszClassName) return 0;
    if (wc32->lpszClassName >= 0x10000 && !*(LPCWSTR)(ULONG_PTR)wc32->lpszClassName) return 0;
    RtlZeroMemory(&wc64, sizeof(wc64));
    wc64.cbSize = sizeof(wc64);
    wc64.style = wc32->style;
    wc64.lpfnWndProc = Axp32WrapWndProc(wc32->lpfnWndProc);
    wc64.cbClsExtra = wc32->cbClsExtra;
    wc64.cbWndExtra = wc32->cbWndExtra;
    wc64.hInstance = (HINSTANCE)(ULONG_PTR)wc32->hInstance;
    wc64.hIcon = (HICON)(ULONG_PTR)wc32->hIcon;
    wc64.hCursor = (HCURSOR)(ULONG_PTR)wc32->hCursor;
    wc64.hbrBackground = (HBRUSH)(ULONG_PTR)wc32->hbrBackground;
    wc64.lpszMenuName = (LPCWSTR)(ULONG_PTR)wc32->lpszMenuName;
    wc64.lpszClassName = (LPCWSTR)(ULONG_PTR)wc32->lpszClassName;
    wc64.hIconSm = (HICON)(ULONG_PTR)wc32->hIconSm;
    return RegisterClassExW(&wc64);
}

static void Msg64To32(const MSG *m64, MSG32 *m32)
{
    m32->hwnd = HandleToUlong(m64->hwnd);
    m32->message = m64->message;
    m32->wParam = (ULONG)m64->wParam;
    m32->lParam = (LONG)m64->lParam;
    m32->time = m64->time;
    m32->pt = m64->pt;
}

static void Msg32To64(const MSG32 *m32, MSG *m64)
{
    m64->hwnd = (HWND)(ULONG_PTR)m32->hwnd;
    m64->message = m32->message;
    m64->wParam = (WPARAM)m32->wParam;
    m64->lParam = (LPARAM)(LONG_PTR)m32->lParam;
    m64->time = m32->time;
    m64->pt = m32->pt;
}

static BOOL axp32_GetMessageW(MSG32 *m32, HWND hWnd, UINT minM, UINT maxM)
{
    MSG m64;
    BOOL ret = GetMessageW(&m64, hWnd, minM, maxM);
    if (m32) Msg64To32(&m64, m32);
    return ret;
}

static BOOL axp32_PeekMessageW(MSG32 *m32, HWND hWnd, UINT minM, UINT maxM, UINT flags)
{
    MSG m64;
    BOOL ret = PeekMessageW(&m64, hWnd, minM, maxM, flags);
    if (ret && m32) Msg64To32(&m64, m32);
    return ret;
}

static BOOL axp32_TranslateMessage(const MSG32 *m32)
{
    MSG m64;
    if (!m32) return FALSE;
    Msg32To64(m32, &m64);
    return TranslateMessage(&m64);
}

static LONG axp32_DispatchMessageW(const MSG32 *m32)
{
    MSG m64;
    if (!m32) return 0;
    Msg32To64(m32, &m64);
    return (LONG)DispatchMessageW(&m64);
}

static BOOL axp32_IsDialogMessageW(HWND hDlg, MSG32 *m32)
{
    MSG m64;
    if (!m32) return FALSE;
    Msg32To64(m32, &m64);
    return IsDialogMessageW(hDlg, &m64);
}

static int axp32_TranslateAcceleratorW(HWND hWnd, HACCEL hAcc, MSG32 *m32)
{
    MSG m64;
    if (!m32) return 0;
    Msg32To64(m32, &m64);
    return TranslateAcceleratorW(hWnd, hAcc, &m64);
}

static ATOM axp32_RegisterClassA(const WNDCLASSW32 *wc32)
{
    WNDCLASSA wc64;
    if (!wc32 || !wc32->lpszClassName) return 0;
    if (wc32->lpszClassName >= 0x10000 && !*(LPCSTR)(ULONG_PTR)wc32->lpszClassName) return 0;
    RtlZeroMemory(&wc64, sizeof(wc64));
    wc64.style = wc32->style;
    wc64.lpfnWndProc = Axp32WrapWndProc(wc32->lpfnWndProc);
    wc64.cbClsExtra = wc32->cbClsExtra;
    wc64.cbWndExtra = wc32->cbWndExtra;
    wc64.hInstance = (HINSTANCE)(ULONG_PTR)wc32->hInstance;
    wc64.hIcon = (HICON)(ULONG_PTR)wc32->hIcon;
    wc64.hCursor = (HCURSOR)(ULONG_PTR)wc32->hCursor;
    wc64.hbrBackground = (HBRUSH)(ULONG_PTR)wc32->hbrBackground;
    wc64.lpszMenuName = (LPCSTR)(ULONG_PTR)wc32->lpszMenuName;
    wc64.lpszClassName = (LPCSTR)(ULONG_PTR)wc32->lpszClassName;
    return RegisterClassA(&wc64);
}

static ATOM axp32_RegisterClassExA(const WNDCLASSEXW32 *wc32)
{
    WNDCLASSEXA wc64;
    if (!wc32 || !wc32->lpszClassName) return 0;
    if (wc32->lpszClassName >= 0x10000 && !*(LPCSTR)(ULONG_PTR)wc32->lpszClassName) return 0;
    RtlZeroMemory(&wc64, sizeof(wc64));
    wc64.cbSize = sizeof(wc64);
    wc64.style = wc32->style;
    wc64.lpfnWndProc = Axp32WrapWndProc(wc32->lpfnWndProc);
    wc64.cbClsExtra = wc32->cbClsExtra;
    wc64.cbWndExtra = wc32->cbWndExtra;
    wc64.hInstance = (HINSTANCE)(ULONG_PTR)wc32->hInstance;
    wc64.hIcon = (HICON)(ULONG_PTR)wc32->hIcon;
    wc64.hCursor = (HCURSOR)(ULONG_PTR)wc32->hCursor;
    wc64.hbrBackground = (HBRUSH)(ULONG_PTR)wc32->hbrBackground;
    wc64.lpszMenuName = (LPCSTR)(ULONG_PTR)wc32->lpszMenuName;
    wc64.lpszClassName = (LPCSTR)(ULONG_PTR)wc32->lpszClassName;
    wc64.hIconSm = (HICON)(ULONG_PTR)wc32->hIconSm;
    return RegisterClassExA(&wc64);
}

static BOOL axp32_GetMessageA(MSG32 *m32, HWND hWnd, UINT minM, UINT maxM)
{
    MSG m64;
    BOOL ret = GetMessageA(&m64, hWnd, minM, maxM);
    if (m32) Msg64To32(&m64, m32);
    return ret;
}

static BOOL axp32_PeekMessageA(MSG32 *m32, HWND hWnd, UINT minM, UINT maxM, UINT flags)
{
    MSG m64;
    BOOL ret = PeekMessageA(&m64, hWnd, minM, maxM, flags);
    if (ret && m32) Msg64To32(&m64, m32);
    return ret;
}

static LONG axp32_DispatchMessageA(const MSG32 *m32)
{
    MSG m64;
    if (!m32) return 0;
    Msg32To64(m32, &m64);
    return (LONG)DispatchMessageA(&m64);
}

static BOOL axp32_IsDialogMessageA(HWND hDlg, MSG32 *m32)
{
    MSG m64;
    if (!m32) return FALSE;
    Msg32To64(m32, &m64);
    return IsDialogMessageA(hDlg, &m64);
}

static int axp32_TranslateAcceleratorA(HWND hWnd, HACCEL hAcc, MSG32 *m32)
{
    MSG m64;
    if (!m32) return 0;
    Msg32To64(m32, &m64);
    return TranslateAcceleratorA(hWnd, hAcc, &m64);
}

static ULONG axp32_GetEnvironmentStringsA(void)
{
    LPCH env = GetEnvironmentStringsA();
    SIZE_T len = 0;
    ULONG low;
    if (!env) return 0;
    while (env[len] || env[len + 1]) len++;
    len += 2;
    low = axp32_LowAlloc(len, TRUE);
    if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, env, len);
    FreeEnvironmentStringsA(env);
    return low;
}

static ULONG axp32_GetEnvironmentStringsW(void)
{
    LPWCH env = GetEnvironmentStringsW();
    SIZE_T len = 0;
    ULONG low;
    if (!env) return 0;
    while (env[len] || env[len + 1]) len++;
    len = (len + 2) * sizeof(WCHAR);
    low = axp32_LowAlloc(len, TRUE);
    if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, env, len);
    FreeEnvironmentStringsW(env);
    return low;
}

static BOOL axp32_FreeEnvironmentStrings(ULONG Ptr)
{
    return axp32_LowFree(Ptr);
}

typedef LONG (WINAPI *PFN_REGCREATEKEYW)(HKEY, LPCWSTR, PHKEY);
typedef LONG (WINAPI *PFN_REGOPENKEYW)(HKEY, LPCWSTR, PHKEY);
static PFN_REGCREATEKEYW g_RealRegCreateKeyW = NULL;
static PFN_REGOPENKEYW g_RealRegOpenKeyW = NULL;

static LONG axp32_RegCreateKeyW(HKEY hKey, LPCWSTR lpSubKey, ULONG *phkResult32)
{
    HKEY hk64 = NULL;
    LONG r;
    if (!g_RealRegCreateKeyW) return ERROR_CALL_NOT_IMPLEMENTED;
    r = g_RealRegCreateKeyW(hKey, lpSubKey, &hk64);
    if (r == ERROR_SUCCESS && phkResult32) *phkResult32 = HandleToUlong(hk64);
    return r;
}

static LONG axp32_RegOpenKeyW(HKEY hKey, LPCWSTR lpSubKey, ULONG *phkResult32)
{
    HKEY hk64 = NULL;
    LONG r;
    if (!g_RealRegOpenKeyW) return ERROR_CALL_NOT_IMPLEMENTED;
    r = g_RealRegOpenKeyW(hKey, lpSubKey, &hk64);
    if (r == ERROR_SUCCESS && phkResult32) *phkResult32 = HandleToUlong(hk64);
    return r;
}

static BOOL axp32_GetClassInfoW(HINSTANCE hInst, LPCWSTR ClassName, WNDCLASSW32 *wc32)
{
    WNDCLASSW wc64;
    BOOL ret = GetClassInfoW(hInst, ClassName, &wc64);
    if (ret && wc32)
    {
        wc32->style = wc64.style;
        wc32->lpfnWndProc = wc64.lpfnWndProc ? EmitTrampoline((PVOID)wc64.lpfnWndProc) : 0;
        wc32->cbClsExtra = wc64.cbClsExtra;
        wc32->cbWndExtra = wc64.cbWndExtra;
        wc32->hInstance = HandleToUlong(wc64.hInstance);
        wc32->hIcon = HandleToUlong(wc64.hIcon);
        wc32->hCursor = HandleToUlong(wc64.hCursor);
        wc32->hbrBackground = HandleToUlong(wc64.hbrBackground);
        wc32->lpszMenuName = (ULONG)(ULONG_PTR)wc64.lpszMenuName;
        wc32->lpszClassName = (ULONG)(ULONG_PTR)wc64.lpszClassName;
        __asm__ __volatile__("call_pal 0x86" ::: "memory");
    }
    return ret;
}

static BOOL axp32_GetClassInfoA(HINSTANCE hInst, LPCSTR ClassName, WNDCLASSW32 *wc32)
{
    WNDCLASSA wc64;
    BOOL ret = GetClassInfoA(hInst, ClassName, &wc64);
    if (ret && wc32)
    {
        wc32->style = wc64.style;
        wc32->lpfnWndProc = wc64.lpfnWndProc ? EmitTrampoline((PVOID)wc64.lpfnWndProc) : 0;
        wc32->cbClsExtra = wc64.cbClsExtra;
        wc32->cbWndExtra = wc64.cbWndExtra;
        wc32->hInstance = HandleToUlong(wc64.hInstance);
        wc32->hIcon = HandleToUlong(wc64.hIcon);
        wc32->hCursor = HandleToUlong(wc64.hCursor);
        wc32->hbrBackground = HandleToUlong(wc64.hbrBackground);
        wc32->lpszMenuName = (ULONG)(ULONG_PTR)wc64.lpszMenuName;
        wc32->lpszClassName = (ULONG)(ULONG_PTR)wc64.lpszClassName;
        __asm__ __volatile__("call_pal 0x86" ::: "memory");
    }
    return ret;
}

typedef LONG (WINAPI *PFN_REGOPENKEYA)(HKEY, LPCSTR, PHKEY);
typedef LONG (WINAPI *PFN_REGOPENKEYEXA)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *PFN_REGOPENKEYEXW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *PFN_REGCREATEKEYEXA)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
typedef LONG (WINAPI *PFN_REGCREATEKEYEXW)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
static PFN_REGOPENKEYA g_RealRegOpenKeyA = NULL;
static PFN_REGOPENKEYEXA g_RealRegOpenKeyExA = NULL;
static PFN_REGOPENKEYEXW g_RealRegOpenKeyExW = NULL;
static PFN_REGCREATEKEYEXA g_RealRegCreateKeyExA = NULL;
static PFN_REGCREATEKEYEXW g_RealRegCreateKeyExW = NULL;

static LONG axp32_RegOpenKeyA(HKEY hKey, LPCSTR lpSubKey, ULONG *phk32)
{
    HKEY hk64 = NULL;
    LONG r = g_RealRegOpenKeyA ? g_RealRegOpenKeyA(hKey, lpSubKey, &hk64) : ERROR_CALL_NOT_IMPLEMENTED;
    if (r == ERROR_SUCCESS && phk32) *phk32 = HandleToUlong(hk64);
    return r;
}

static LONG axp32_RegOpenKeyExA(HKEY hKey, LPCSTR lpSubKey, DWORD opt, REGSAM sam, ULONG *phk32)
{
    HKEY hk64 = NULL;
    if (lpSubKey && strstr(lpSubKey, "VirtualDeviceDrivers"))
    {
        DbgPrint("WOW64AXP32[VDM]: RegOpenKeyExA('%s') -> synthetic VDD key\n", lpSubKey);
        if (phk32) *phk32 = 0x55551234u;
        return ERROR_SUCCESS;
    }
    LONG r = g_RealRegOpenKeyExA ? g_RealRegOpenKeyExA(hKey, lpSubKey, opt, sam, &hk64) : ERROR_CALL_NOT_IMPLEMENTED;
    if (r == ERROR_SUCCESS && phk32) *phk32 = HandleToUlong(hk64);
    return r;
}

typedef LONG (WINAPI *PFN_REGQUERYVALUEEXA)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
static PFN_REGQUERYVALUEEXA g_RealRegQueryValueExA = NULL;
typedef LONG (WINAPI *PFN_REGQUERYINFOKEYA)(HKEY, LPSTR, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, PFILETIME);
static PFN_REGQUERYINFOKEYA g_RealRegQueryInfoKeyA = NULL;
typedef LONG (WINAPI *PFN_REGCLOSEKEY)(HKEY);
static PFN_REGCLOSEKEY g_RealRegCloseKey = NULL;

static LONG axp32_RegQueryInfoKeyA(HKEY hKey, LPSTR lpClass, LPDWORD lpcClass, LPDWORD lpReserved,
                                   LPDWORD lpcSubKeys, LPDWORD lpcMaxSubKeyLen, LPDWORD lpcMaxClassLen,
                                   LPDWORD lpcValues, LPDWORD lpcMaxValueNameLen, LPDWORD lpcMaxValueLen,
                                   LPDWORD lpcbSecurityDescriptor, PFILETIME lpftLastWriteTime)
{
    if ((ULONG_PTR)hKey == 0x55551234u)
    {
        if (lpcClass) *lpcClass = 0;
        if (lpcSubKeys) *lpcSubKeys = 0;
        if (lpcMaxSubKeyLen) *lpcMaxSubKeyLen = 0;
        if (lpcMaxClassLen) *lpcMaxClassLen = 0;
        if (lpcValues) *lpcValues = 1;
        if (lpcMaxValueNameLen) *lpcMaxValueNameLen = 4;
        if (lpcMaxValueLen) *lpcMaxValueLen = 2;
        if (lpcbSecurityDescriptor) *lpcbSecurityDescriptor = 0;
        if (lpftLastWriteTime) RtlZeroMemory(lpftLastWriteTime, sizeof(*lpftLastWriteTime));
        return ERROR_SUCCESS;
    }
    return g_RealRegQueryInfoKeyA ? g_RealRegQueryInfoKeyA(hKey, lpClass, lpcClass, lpReserved,
        lpcSubKeys, lpcMaxSubKeyLen, lpcMaxClassLen, lpcValues, lpcMaxValueNameLen, lpcMaxValueLen,
        lpcbSecurityDescriptor, lpftLastWriteTime) : ERROR_CALL_NOT_IMPLEMENTED;
}

static LONG axp32_RegCloseKey(HKEY hKey)
{
    if ((ULONG_PTR)hKey == 0x55551234u) return ERROR_SUCCESS;
    return g_RealRegCloseKey ? g_RealRegCloseKey(hKey) : ERROR_SUCCESS;
}

static LONG axp32_RegQueryValueExA(HKEY hKey, LPCSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData)
{
    if ((ULONG_PTR)hKey == 0x55551234u && lpValueName && !_stricmp(lpValueName, "VDD"))
    {
        if (lpType) *lpType = REG_MULTI_SZ;
        if (lpData && lpcbData && *lpcbData >= 2)
        {
            lpData[0] = 0;
            lpData[1] = 0;
        }
        if (lpcbData) *lpcbData = 2;
        DbgPrint("WOW64AXP32[VDM]: RegQueryValueExA('VDD') -> empty REG_MULTI_SZ\n");
        return ERROR_SUCCESS;
    }
    return g_RealRegQueryValueExA ? g_RealRegQueryValueExA(hKey, lpValueName, lpReserved, lpType, lpData, lpcbData) : ERROR_CALL_NOT_IMPLEMENTED;
}

static LONG axp32_RegOpenKeyExW(HKEY hKey, LPCWSTR lpSubKey, DWORD opt, REGSAM sam, ULONG *phk32)
{
    HKEY hk64 = NULL;
    LONG r = g_RealRegOpenKeyExW ? g_RealRegOpenKeyExW(hKey, lpSubKey, opt, sam, &hk64) : ERROR_CALL_NOT_IMPLEMENTED;
    if (r == ERROR_SUCCESS && phk32) *phk32 = HandleToUlong(hk64);
    return r;
}

static LONG axp32_RegCreateKeyExA(HKEY hKey, LPCSTR lpSubKey, DWORD res, LPSTR cls, DWORD opt, REGSAM sam, LPSECURITY_ATTRIBUTES sa, ULONG *phk32, LPDWORD disp)
{
    HKEY hk64 = NULL;
    LONG r = g_RealRegCreateKeyExA ? g_RealRegCreateKeyExA(hKey, lpSubKey, res, cls, opt, sam, sa, &hk64, disp) : ERROR_CALL_NOT_IMPLEMENTED;
    if (r == ERROR_SUCCESS && phk32) *phk32 = HandleToUlong(hk64);
    return r;
}

static LONG axp32_RegCreateKeyExW(HKEY hKey, LPCWSTR lpSubKey, DWORD res, LPWSTR cls, DWORD opt, REGSAM sam, LPSECURITY_ATTRIBUTES sa, ULONG *phk32, LPDWORD disp)
{
    HKEY hk64 = NULL;
    LONG r = g_RealRegCreateKeyExW ? g_RealRegCreateKeyExW(hKey, lpSubKey, res, cls, opt, sam, sa, &hk64, disp) : ERROR_CALL_NOT_IMPLEMENTED;
    if (r == ERROR_SUCCESS && phk32) *phk32 = HandleToUlong(hk64);
    return r;
}

static ULONG axp32_BeginPaint(HWND hWnd, PAINTSTRUCT32 *ps32)
{
    PAINTSTRUCT ps64;
    HDC hdc = BeginPaint(hWnd, &ps64);
    if (ps32)
    {
        RtlZeroMemory(ps32, sizeof(*ps32));
        ps32->hdc = HandleToUlong(ps64.hdc);
        ps32->fErase = ps64.fErase;
        ps32->rcPaint = ps64.rcPaint;
        ps32->fRestore = ps64.fRestore;
        ps32->fIncUpdate = ps64.fIncUpdate;
        RtlCopyMemory(ps32->rgbReserved, ps64.rgbReserved, 32);
    }
    return HandleToUlong(hdc);
}

static BOOL axp32_EndPaint(HWND hWnd, const PAINTSTRUCT32 *ps32)
{
    PAINTSTRUCT ps64;
    if (!ps32) return FALSE;
    RtlZeroMemory(&ps64, sizeof(ps64));
    ps64.hdc = (HDC)(ULONG_PTR)ps32->hdc;
    ps64.fErase = ps32->fErase;
    ps64.rcPaint = ps32->rcPaint;
    ps64.fRestore = ps32->fRestore;
    ps64.fIncUpdate = ps32->fIncUpdate;
    RtlCopyMemory(ps64.rgbReserved, ps32->rgbReserved, 32);
    return EndPaint(hWnd, &ps64);
}

/* -------------------------------------------------------------------------
 * Recursive PE32 AXP32 DLL Loader (for CARDS.DLL, MFC42U.DLL, MSPDB40.DLL, GUTILS.DLL)
 * ------------------------------------------------------------------------- */
static BOOL BindPe32Imports(ULONG_PTR Base);

static ULONG_PTR FindLoadedAxp32Mod(LPCSTR Name)
{
    for (UINT i = 0; i < g_Axp32ModCount; i++)
        if (!_stricmp(g_Axp32Mods[i].Name, Name))
            return g_Axp32Mods[i].Base;
    return 0;
}

static LPCSTR FindLoadedAxp32ModPath(ULONG_PTR Base)
{
    for (UINT i = 0; i < g_Axp32ModCount; i++)
        if (g_Axp32Mods[i].Base == Base)
            return g_Axp32Mods[i].Path;
    return NULL;
}

static BOOL IsAxp32ModBase(ULONG_PTR Base)
{
    for (UINT i = 0; i < g_Axp32ModCount; i++)
        if (g_Axp32Mods[i].Base == Base)
            return TRUE;
    return FALSE;
}

static ULONG FindAxp32Export(ULONG_PTR Base, LPCSTR FuncName, WORD Ordinal)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS32 Nt = (PIMAGE_NT_HEADERS32)(Base + Dos->e_lfanew);
    IMAGE_DATA_DIRECTORY ExpDir = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    PIMAGE_EXPORT_DIRECTORY Exp;
    ULONG *Funcs, *Names;
    WORD *Ords;

    if (!ExpDir.VirtualAddress || !ExpDir.Size)
        return 0;

    Exp = (PIMAGE_EXPORT_DIRECTORY)(Base + ExpDir.VirtualAddress);
    Funcs = (ULONG *)(Base + Exp->AddressOfFunctions);
    Names = (ULONG *)(Base + Exp->AddressOfNames);
    Ords = (WORD *)(Base + Exp->AddressOfNameOrdinals);

    if (FuncName)
    {
        for (ULONG i = 0; i < Exp->NumberOfNames; i++)
        {
            LPCSTR n = (LPCSTR)(Base + Names[i]);
            if (!strcmp(n, FuncName))
                return (ULONG)(Base + Funcs[Ords[i]]);
        }
    }
    else if (Ordinal >= Exp->Base && (ULONG)(Ordinal - Exp->Base) < Exp->NumberOfFunctions)
    {
        return (ULONG)(Base + Funcs[Ordinal - Exp->Base]);
    }
    return 0;
}

static void ApplyAxp32Relocs(ULONG_PTR Base, PIMAGE_NT_HEADERS32 Nt, LONG Delta)
{
    IMAGE_DATA_DIRECTORY RelDir = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    PUCHAR Cur, End;

    if (!Delta || !RelDir.VirtualAddress || !RelDir.Size)
        return;

    Cur = (PUCHAR)(Base + RelDir.VirtualAddress);
    End = Cur + RelDir.Size;
    while (Cur + sizeof(IMAGE_BASE_RELOCATION) <= End)
    {
        PIMAGE_BASE_RELOCATION Blk = (PIMAGE_BASE_RELOCATION)Cur;
        if (!Blk->SizeOfBlock) break;
        UINT Count = (Blk->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
        WORD *Items = (WORD *)(Cur + sizeof(IMAGE_BASE_RELOCATION));
        for (UINT i = 0; i < Count; i++)
        {
            UINT Type = Items[i] >> 12;
            UINT Off = Items[i] & 0x0FFF;
            PUCHAR Loc = (PUCHAR)(Base + Blk->VirtualAddress + Off);
            if (Type == IMAGE_REL_BASED_HIGHLOW)
            {
                *(ULONG *)Loc += (ULONG)Delta;
            }
            else if (Type == IMAGE_REL_BASED_HIGH)
            {
                *(SHORT *)Loc += (SHORT)(Delta >> 16);
            }
            else if (Type == IMAGE_REL_BASED_LOW)
            {
                *(SHORT *)Loc += (SHORT)(Delta & 0xFFFF);
            }
            else if (Type == IMAGE_REL_BASED_HIGHADJ && i + 1 < Count)
            {
                LONG Full = ((LONG)(*(SHORT *)Loc) << 16) + (LONG)(SHORT)Items[++i] + Delta;
                *(SHORT *)Loc = (SHORT)((Full + 0x8000) >> 16);
            }
        }
        Cur += Blk->SizeOfBlock;
    }
}

static ULONG_PTR LoadAxp32Dll(LPCSTR DllName)
{
    char ExePath[MAX_PATH], TryPath[MAX_PATH];
    char *Slash;
    HANDLE hFile = INVALID_HANDLE_VALUE;
    DWORD FileSize, ReadBytes = 0;
    PUCHAR Raw = NULL;
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS32 Nt;
    PIMAGE_SECTION_HEADER Sec;
    ULONG_PTR Base = 0;
    SIZE_T ImgSize;
    PVOID Req;
    NTSTATUS St;
    ULONG_PTR Already;

    if (!DllName || !*DllName) return 0;
    Already = FindLoadedAxp32Mod(DllName);
    if (Already) return Already;

    /* 1. Try directory of running executable (and with .dll suffix if omitted) */
    ExePath[0] = '\0';
    GetModuleFileNameA(NULL, ExePath, MAX_PATH);
    Slash = strrchr(ExePath, '\\');
    {
        char WithExt[MAX_PATH];
        const char *Dot = strrchr(DllName, '.');
        const char *Name2 = NULL;
        if (!Dot)
        {
            lstrcpynA(WithExt, DllName, MAX_PATH - 5);
            lstrcatA(WithExt, ".dll");
            Name2 = WithExt;
        }
        const char *BaseName = strrchr(DllName, '\\');
        BaseName = BaseName ? (BaseName + 1) : DllName;
        if ((DllName[0] && DllName[1] == ':') || DllName[0] == '\\')
        {
            lstrcpynA(TryPath, DllName, MAX_PATH);
            hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (hFile == INVALID_HANDLE_VALUE)
                DllName = BaseName;
        }
        if (hFile == INVALID_HANDLE_VALUE && Slash)
        {
            *(Slash + 1) = '\0';
            lstrcpynA(TryPath, ExePath, MAX_PATH);
            lstrcatA(TryPath, DllName);
            hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (hFile == INVALID_HANDLE_VALUE && Name2)
            {
                lstrcpynA(TryPath, ExePath, MAX_PATH);
                lstrcatA(TryPath, Name2);
                hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            }
        }
        /* 2. Try C:\ReactOS\SysAXP32\<DllName> */
        if (hFile == INVALID_HANDLE_VALUE)
        {
            lstrcpyA(TryPath, "C:\\ReactOS\\SysAXP32\\");
            lstrcatA(TryPath, DllName);
            hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        }
        if (hFile == INVALID_HANDLE_VALUE && Name2)
        {
            lstrcpyA(TryPath, "C:\\ReactOS\\SysAXP32\\");
            lstrcatA(TryPath, Name2);
            hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        }
        /* 3. Try C:\<DllName> and current directory */
        if (hFile == INVALID_HANDLE_VALUE)
        {
            lstrcpyA(TryPath, "C:\\");
            lstrcatA(TryPath, DllName);
            hFile = CreateFileA(TryPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        }
        if (hFile == INVALID_HANDLE_VALUE)
            hFile = CreateFileA(DllName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (hFile == INVALID_HANDLE_VALUE && Name2)
            hFile = CreateFileA(Name2, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (hFile == INVALID_HANDLE_VALUE)
        return 0;

    FileSize = GetFileSize(hFile, NULL);
    if (FileSize < 0x100 || FileSize > 16 * 1024 * 1024)
    {
        CloseHandle(hFile);
        return 0;
    }
    Raw = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, FileSize);
    if (!Raw || !ReadFile(hFile, Raw, FileSize, &ReadBytes, NULL) || ReadBytes != FileSize)
    {
        if (Raw) HeapFree(GetProcessHeap(), 0, Raw);
        CloseHandle(hFile);
        return 0;
    }
    CloseHandle(hFile);

    Dos = (PIMAGE_DOS_HEADER)Raw;
    if (Dos->e_magic != IMAGE_DOS_SIGNATURE)
    {
        HeapFree(GetProcessHeap(), 0, Raw);
        return 0;
    }
    Nt = (PIMAGE_NT_HEADERS32)(Raw + Dos->e_lfanew);
    if (Nt->Signature != IMAGE_NT_SIGNATURE || Nt->FileHeader.Machine != IMAGE_FILE_MACHINE_ALPHA)
    {
        HeapFree(GetProcessHeap(), 0, Raw);
        return 0;
    }

    ImgSize = Nt->OptionalHeader.SizeOfImage;
    Req = (PVOID)(ULONG_PTR)Nt->OptionalHeader.ImageBase;
    St = NtAllocateVirtualMemory(NtCurrentProcess(), &Req, 0, &ImgSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!NT_SUCCESS(St) || (ULONG_PTR)Req + ImgSize >= 0x7FFF0000ULL)
        Req = AllocLowRegion(0x32000000, Nt->OptionalHeader.SizeOfImage, PAGE_EXECUTE_READWRITE);
    if (!Req)
    {
        HeapFree(GetProcessHeap(), 0, Raw);
        return 0;
    }

    Base = (ULONG_PTR)Req;
    RtlZeroMemory(Req, Nt->OptionalHeader.SizeOfImage);
    RtlCopyMemory(Req, Raw, Nt->OptionalHeader.SizeOfHeaders);
    Sec = IMAGE_FIRST_SECTION(Nt);
    for (USHORT i = 0; i < Nt->FileHeader.NumberOfSections; i++)
    {
        if (Sec[i].SizeOfRawData && Sec[i].PointerToRawData + Sec[i].SizeOfRawData <= FileSize)
            RtlCopyMemory((PUCHAR)Base + Sec[i].VirtualAddress, Raw + Sec[i].PointerToRawData, Sec[i].SizeOfRawData);
    }

    if (g_Axp32ModCount < 32)
    {
        lstrcpynA(g_Axp32Mods[g_Axp32ModCount].Name, DllName, 64);
        lstrcpynA(g_Axp32Mods[g_Axp32ModCount].Path, TryPath, MAX_PATH);
        g_Axp32Mods[g_Axp32ModCount].Base = Base;
        g_Axp32ModCount++;
    }

    ApplyAxp32Relocs(Base, (PIMAGE_NT_HEADERS32)(Base + Dos->e_lfanew), (LONG)(Base - Nt->OptionalHeader.ImageBase));
    InitAxp32TlsForImage(Base);
    BindPe32Imports(Base);

    if (Nt->OptionalHeader.AddressOfEntryPoint)
    {
        typedef BOOL (WINAPI *PFN_DLLMAIN)(HINSTANCE, DWORD, LPVOID);
        PFN_DLLMAIN Entry = (PFN_DLLMAIN)(Base + Nt->OptionalHeader.AddressOfEntryPoint);
        Entry((HINSTANCE)Base, DLL_PROCESS_ATTACH, NULL);
    }

    HeapFree(GetProcessHeap(), 0, Raw);
    return Base;
}

static ULONG axp32_LoadLibraryA(LPCSTR Name)
{
    ULONG_PTR Mod32 = LoadAxp32Dll(Name);
    if (Mod32) return (ULONG)Mod32;
    return (ULONG)(ULONG_PTR)LoadLibraryA(Name);
}

static ULONG axp32_LoadLibraryW(LPCWSTR NameW)
{
    char NameA[MAX_PATH];
    if (NameW)
    {
        WideCharToMultiByte(CP_ACP, 0, NameW, -1, NameA, MAX_PATH, NULL, NULL);
        ULONG_PTR Mod32 = LoadAxp32Dll(NameA);
        if (Mod32) return (ULONG)Mod32;
    }
    return (ULONG)(ULONG_PTR)LoadLibraryW(NameW);
}

static ULONG axp32_LoadLibraryExA(LPCSTR Name, HANDLE hFile, DWORD Flags)
{
    ULONG_PTR Mod32 = LoadAxp32Dll(Name);
    if (Mod32) return (ULONG)Mod32;
    return (ULONG)(ULONG_PTR)LoadLibraryExA(Name, hFile, Flags);
}

static ULONG axp32_LoadLibraryExW(LPCWSTR NameW, HANDLE hFile, DWORD Flags)
{
    char NameA[MAX_PATH];
    if (NameW)
    {
        WideCharToMultiByte(CP_ACP, 0, NameW, -1, NameA, MAX_PATH, NULL, NULL);
        ULONG_PTR Mod32 = LoadAxp32Dll(NameA);
        if (Mod32) return (ULONG)Mod32;
    }
    return (ULONG)(ULONG_PTR)LoadLibraryExW(NameW, hFile, Flags);
}

/* 32-bit SetWindowLong/GetWindowLong -> 64-bit SetWindowLongPtr/GetWindowLongPtr
 * Also translates 32-bit dialog indices DWL_DLGPROC(4)/DWL_USER(8) -> 64-bit DWLP_DLGPROC(8)/DWLP_USER(16). */
static BOOL Axp32IsDialogWindow(HWND hWnd)
{
    WCHAR cls[16];
    if (!hWnd) return FALSE;
    if (GetClassWord(hWnd, GCW_ATOM) == 0x8002) return TRUE;
    if (GetClassNameW(hWnd, cls, 16) == 6 && !wcscmp(cls, L"#32770")) return TRUE;
    return FALSE;
}

static LONG axp32_SetWindowLongA(HWND hWnd, int nIndex, LONG dwNewLong)
{
    if (nIndex == GWL_WNDPROC)
    {
        WNDPROC wrapped = Axp32WrapWndProc((ULONG)dwNewLong);
        return (LONG)(ULONG_PTR)SetWindowLongPtrA(hWnd, GWLP_WNDPROC, (LONG_PTR)wrapped);
    }
    if (nIndex == GWL_HINSTANCE || nIndex == GWL_HWNDPARENT || nIndex == GWL_USERDATA)
        return (LONG)(ULONG_PTR)SetWindowLongPtrA(hWnd, nIndex, (LONG_PTR)(ULONG)dwNewLong);
    if (nIndex == 4 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)SetWindowLongPtrA(hWnd, DWLP_DLGPROC, (LONG_PTR)(ULONG)dwNewLong);
    if (nIndex == 8 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)SetWindowLongPtrA(hWnd, DWLP_USER, (LONG_PTR)(ULONG)dwNewLong);
    return SetWindowLongA(hWnd, nIndex, dwNewLong);
}

static LONG axp32_SetWindowLongW(HWND hWnd, int nIndex, LONG dwNewLong)
{
    if (nIndex == GWL_WNDPROC)
    {
        WNDPROC wrapped = Axp32WrapWndProc((ULONG)dwNewLong);
        return (LONG)(ULONG_PTR)SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)wrapped);
    }
    if (nIndex == GWL_HINSTANCE || nIndex == GWL_HWNDPARENT || nIndex == GWL_USERDATA)
        return (LONG)(ULONG_PTR)SetWindowLongPtrW(hWnd, nIndex, (LONG_PTR)(ULONG)dwNewLong);
    if (nIndex == 4 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)SetWindowLongPtrW(hWnd, DWLP_DLGPROC, (LONG_PTR)(ULONG)dwNewLong);
    if (nIndex == 8 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)SetWindowLongPtrW(hWnd, DWLP_USER, (LONG_PTR)(ULONG)dwNewLong);
    return SetWindowLongW(hWnd, nIndex, dwNewLong);
}

static LONG axp32_GetWindowLongA(HWND hWnd, int nIndex)
{
    if (nIndex == GWL_WNDPROC || nIndex == GWL_HINSTANCE || nIndex == GWL_HWNDPARENT || nIndex == GWL_USERDATA)
        return (LONG)(ULONG_PTR)GetWindowLongPtrA(hWnd, nIndex);
    if (nIndex == 4 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)GetWindowLongPtrA(hWnd, DWLP_DLGPROC);
    if (nIndex == 8 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)GetWindowLongPtrA(hWnd, DWLP_USER);
    return GetWindowLongA(hWnd, nIndex);
}

static LONG axp32_GetWindowLongW(HWND hWnd, int nIndex)
{
    if (nIndex == GWL_WNDPROC || nIndex == GWL_HINSTANCE || nIndex == GWL_HWNDPARENT || nIndex == GWL_USERDATA)
        return (LONG)(ULONG_PTR)GetWindowLongPtrW(hWnd, nIndex);
    if (nIndex == 4 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)GetWindowLongPtrW(hWnd, DWLP_DLGPROC);
    if (nIndex == 8 && Axp32IsDialogWindow(hWnd))
        return (LONG)(ULONG_PTR)GetWindowLongPtrW(hWnd, DWLP_USER);
    return GetWindowLongW(hWnd, nIndex);
}

/* VERSION.dll VerQueryValueA/W: writes 4-byte pointer instead of 8-byte pointer to *lplpBuffer */
typedef BOOL (WINAPI *PFN_VERQUERYVALUEA)(LPCVOID, LPCSTR, LPVOID *, PUINT);
typedef BOOL (WINAPI *PFN_VERQUERYVALUEW)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
static PFN_VERQUERYVALUEA g_RealVerQueryValueA = NULL;
static PFN_VERQUERYVALUEW g_RealVerQueryValueW = NULL;

static BOOL axp32_VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, ULONG *lplpBuffer32, PUINT puLen)
{
    LPVOID buf64 = NULL;
    BOOL ok = g_RealVerQueryValueA ? g_RealVerQueryValueA(pBlock, lpSubBlock, &buf64, puLen) : FALSE;
    if (ok && lplpBuffer32) *lplpBuffer32 = (ULONG)(ULONG_PTR)buf64;
    return ok;
}

static BOOL axp32_VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, ULONG *lplpBuffer32, PUINT puLen)
{
    LPVOID buf64 = NULL;
    BOOL ok = g_RealVerQueryValueW ? g_RealVerQueryValueW(pBlock, lpSubBlock, &buf64, puLen) : FALSE;
    if (ok && lplpBuffer32) *lplpBuffer32 = (ULONG)(ULONG_PTR)buf64;
    return ok;
}

static ULONG ResolveAxp32ImportEx(LPCSTR DllName, HMODULE NativeMod, LPCSTR FuncName, WORD Ordinal, BOOL AllowMissing);

static ULONG axp32_GetProcAddress(ULONG hMod, LPCSTR ProcName)
{
    if (IsAxp32ModBase((ULONG_PTR)hMod))
    {
        if ((ULONG_PTR)ProcName < 0x10000)
            return FindAxp32Export((ULONG_PTR)hMod, NULL, (WORD)(ULONG_PTR)ProcName);
        return FindAxp32Export((ULONG_PTR)hMod, ProcName, 0);
    }
    if ((ULONG_PTR)ProcName >= 0x10000)
        return ResolveAxp32ImportEx("", (HMODULE)(ULONG_PTR)hMod, ProcName, 0, TRUE);
    {
        PVOID Target64 = (PVOID)GetProcAddress((HMODULE)(ULONG_PTR)hMod, ProcName);
        return Target64 ? EmitTrampoline(Target64) : 0;
    }
}

typedef struct _PROCESS_INFORMATION32
{
    ULONG hProcess;
    ULONG hThread;
    DWORD dwProcessId;
    DWORD dwThreadId;
} PROCESS_INFORMATION32;

static BOOL axp32_CreateProcessA(
    LPCSTR App, LPSTR Cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta,
    BOOL Inherit, DWORD Flags, LPVOID Env, LPCSTR Dir,
    STARTUPINFOA32 *si32, PROCESS_INFORMATION32 *pi32)
{
    STARTUPINFOA si64;
    PROCESS_INFORMATION pi64;
    BOOL ret;

    RtlZeroMemory(&si64, sizeof(si64));
    si64.cb = sizeof(si64);
    if (si32)
    {
        si64.lpDesktop = (LPSTR)(ULONG_PTR)si32->lpDesktop;
        si64.lpTitle = (LPSTR)(ULONG_PTR)si32->lpTitle;
        si64.dwX = si32->dwX;
        si64.dwY = si32->dwY;
        si64.dwXSize = si32->dwXSize;
        si64.dwYSize = si32->dwYSize;
        si64.dwFlags = si32->dwFlags;
        si64.wShowWindow = si32->wShowWindow;
        si64.hStdInput = (HANDLE)(LONG_PTR)(LONG)si32->hStdInput;
        si64.hStdOutput = (HANDLE)(LONG_PTR)(LONG)si32->hStdOutput;
        si64.hStdError = (HANDLE)(LONG_PTR)(LONG)si32->hStdError;
    }
    RtlZeroMemory(&pi64, sizeof(pi64));
    ret = CreateProcessA(App, Cmd, pa, ta, Inherit, Flags, Env, Dir, &si64, &pi64);
    if (ret && pi32)
    {
        pi32->hProcess = HandleToUlong(pi64.hProcess);
        pi32->hThread = HandleToUlong(pi64.hThread);
        pi32->dwProcessId = pi64.dwProcessId;
        pi32->dwThreadId = pi64.dwThreadId;
    }
    return ret;
}

/* -------------------------------------------------------------------------
 * NTDLL 32<->64 thunks & VDM subsystem thunks (for NT 4.0 Alpha NTVDM/WOW32)
 * ------------------------------------------------------------------------- */
typedef struct _AXP32_STRING {
    USHORT Length;
    USHORT MaximumLength;
    ULONG  Buffer;
} AXP32_STRING;

typedef struct _AXP32_OBJECT_ATTRIBUTES {
    ULONG Length;
    ULONG RootDirectory;
    ULONG ObjectName;
    ULONG Attributes;
    ULONG SecurityDescriptor;
    ULONG SecurityQualityOfService;
} AXP32_OBJECT_ATTRIBUTES;

typedef struct _AXP32_IO_STATUS_BLOCK {
    union {
        NTSTATUS Status;
        ULONG Pointer;
    };
    ULONG Information;
} AXP32_IO_STATUS_BLOCK;

typedef struct _AXP32_RTL_RELATIVE_NAME {
    AXP32_STRING RelativeName;
    ULONG ContainingDirectory;
} AXP32_RTL_RELATIVE_NAME;

typedef struct _AXP32_PROCESS_BASIC_INFORMATION {
    NTSTATUS ExitStatus;
    ULONG PebBaseAddress;
    ULONG AffinityMask;
    KPRIORITY BasePriority;
    ULONG UniqueProcessId;
    ULONG InheritedFromUniqueProcessId;
} AXP32_PROCESS_BASIC_INFORMATION;

typedef struct _AXP32_STARTUPINFOA {
    DWORD cb;
    ULONG lpReserved;
    ULONG lpDesktop;
    ULONG lpTitle;
    DWORD dwX;
    DWORD dwY;
    DWORD dwXSize;
    DWORD dwYSize;
    DWORD dwXCountChars;
    DWORD dwYCountChars;
    DWORD dwFillAttribute;
    DWORD dwFlags;
    WORD  wShowWindow;
    WORD  cbReserved2;
    ULONG lpReserved2;
    ULONG hStdInput;
    ULONG hStdOutput;
    ULONG hStdError;
} AXP32_STARTUPINFOA;

typedef struct _AXP32_VDM_COMMAND_INFO {
    ULONG TaskId;
    ULONG CreationFlags;
    ULONG ExitCode;
    ULONG CodePage;
    ULONG StdIn;
    ULONG StdOut;
    ULONG StdErr;
    ULONG CmdLine;
    ULONG AppName;
    ULONG PifFile;
    ULONG CurDirectory;
    ULONG Env;
    ULONG EnvLen;
    AXP32_STARTUPINFOA StartupInfo;
    ULONG Desktop;
    ULONG DesktopLen;
    ULONG Title;
    ULONG TitleLen;
    ULONG Reserved;
    ULONG ReservedLen;
    USHORT CmdLen;
    USHORT AppLen;
    USHORT PifLen;
    USHORT CurDirectoryLen;
    USHORT VDMState;
    USHORT CurrentDrive;
    BOOLEAN ComingFromBat;
} AXP32_VDM_COMMAND_INFO;

static void Axp32ToUstr(const AXP32_STRING *s32, UNICODE_STRING *s64)
{
    if (!s32) { s64->Length = s64->MaximumLength = 0; s64->Buffer = NULL; return; }
    s64->Length = s32->Length;
    s64->MaximumLength = s32->MaximumLength;
    s64->Buffer = (PWSTR)(ULONG_PTR)s32->Buffer;
}

static void Axp32ToAstr(const AXP32_STRING *s32, ANSI_STRING *s64)
{
    if (!s32) { s64->Length = s64->MaximumLength = 0; s64->Buffer = NULL; return; }
    s64->Length = s32->Length;
    s64->MaximumLength = s32->MaximumLength;
    s64->Buffer = (PCHAR)(ULONG_PTR)s32->Buffer;
}

static void Axp32ToObjAttr(const AXP32_OBJECT_ATTRIBUTES *oa32, OBJECT_ATTRIBUTES *oa64, UNICODE_STRING *name64)
{
    RtlZeroMemory(oa64, sizeof(*oa64));
    oa64->Length = sizeof(*oa64);
    if (!oa32) return;
    oa64->RootDirectory = (HANDLE)(LONG_PTR)(LONG)oa32->RootDirectory;
    oa64->Attributes = oa32->Attributes;
    oa64->SecurityDescriptor = (PVOID)(ULONG_PTR)oa32->SecurityDescriptor;
    oa64->SecurityQualityOfService = (PVOID)(ULONG_PTR)oa32->SecurityQualityOfService;
    if (oa32->ObjectName)
    {
        Axp32ToUstr((const AXP32_STRING *)(ULONG_PTR)oa32->ObjectName, name64);
        oa64->ObjectName = name64;
    }
}

static void Axp32CopyIosb(AXP32_IO_STATUS_BLOCK *iosb32, const IO_STATUS_BLOCK *iosb64)
{
    if (!iosb32) return;
    iosb32->Status = iosb64->Status;
    iosb32->Information = (ULONG)iosb64->Information;
}

static ULONGLONG axp32_RtlExtendedLargeIntegerDivide(ULONGLONG Dividend, ULONG Divisor, PULONG Remainder)
{
    if (Divisor == 0)
    {
        if (Remainder) *Remainder = 0;
        return 0;
    }
    if (Remainder) *Remainder = (ULONG)(Dividend % (ULONGLONG)Divisor);
    return Dividend / (ULONGLONG)Divisor;
}

static LONGLONG axp32_RtlExtendedIntegerMultiply(LONGLONG Multiplicand, LONG Multiplier)
{
    return Multiplicand * (LONGLONG)Multiplier;
}

static VOID axp32_RtlInitUnicodeString(AXP32_STRING *Dest, PCWSTR Src)
{
    if (!Dest) return;
    if (Src)
    {
        SIZE_T len = wcslen(Src) * sizeof(WCHAR);
        if (len > 0xFFFC) len = 0xFFFC;
        Dest->Length = (USHORT)len;
        Dest->MaximumLength = (USHORT)(len + sizeof(WCHAR));
        Dest->Buffer = (ULONG)(ULONG_PTR)Src;
    }
    else
    {
        Dest->Length = 0;
        Dest->MaximumLength = 0;
        Dest->Buffer = 0;
    }
}

static VOID axp32_RtlInitString(AXP32_STRING *Dest, PCSZ Src)
{
    if (!Dest) return;
    if (Src)
    {
        SIZE_T len = strlen(Src);
        if (len > 0xFFFE) len = 0xFFFE;
        Dest->Length = (USHORT)len;
        Dest->MaximumLength = (USHORT)(len + 1);
        Dest->Buffer = (ULONG)(ULONG_PTR)Src;
    }
    else
    {
        Dest->Length = 0;
        Dest->MaximumLength = 0;
        Dest->Buffer = 0;
    }
}

static VOID axp32_RtlFreeString(AXP32_STRING *Str)
{
    if (!Str) return;
    if (Str->Buffer) axp32_LowFree(Str->Buffer);
    Str->Buffer = 0;
    Str->Length = 0;
    Str->MaximumLength = 0;
}

static NTSTATUS axp32_RtlUnicodeStringToAnsiString(AXP32_STRING *Dest32, const AXP32_STRING *Src32, BOOLEAN AllocDest)
{
    UNICODE_STRING src64;
    ANSI_STRING dst64;
    NTSTATUS st;
    Axp32ToUstr(Src32, &src64);
    if (AllocDest)
    {
        RtlZeroMemory(&dst64, sizeof(dst64));
        st = RtlUnicodeStringToAnsiString(&dst64, &src64, TRUE);
        if (NT_SUCCESS(st) && Dest32)
        {
            ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 1, TRUE);
            if (buf && dst64.Buffer && dst64.Length)
                RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
            Dest32->Length = dst64.Length;
            Dest32->MaximumLength = dst64.MaximumLength;
            Dest32->Buffer = buf;
            RtlFreeAnsiString(&dst64);
        }
        return st;
    }
    Axp32ToAstr(Dest32, &dst64);
    st = RtlUnicodeStringToAnsiString(&dst64, &src64, FALSE);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static NTSTATUS axp32_RtlAnsiStringToUnicodeString(AXP32_STRING *Dest32, const AXP32_STRING *Src32, BOOLEAN AllocDest)
{
    ANSI_STRING src64;
    UNICODE_STRING dst64;
    NTSTATUS st;
    Axp32ToAstr(Src32, &src64);
    if (AllocDest)
    {
        RtlZeroMemory(&dst64, sizeof(dst64));
        st = RtlAnsiStringToUnicodeString(&dst64, &src64, TRUE);
        if (NT_SUCCESS(st) && Dest32)
        {
            ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 2, TRUE);
            if (buf && dst64.Buffer && dst64.Length)
                RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
            Dest32->Length = dst64.Length;
            Dest32->MaximumLength = dst64.MaximumLength;
            Dest32->Buffer = buf;
            RtlFreeUnicodeString(&dst64);
        }
        return st;
    }
    Axp32ToUstr(Dest32, &dst64);
    st = RtlAnsiStringToUnicodeString(&dst64, &src64, FALSE);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static NTSTATUS axp32_RtlUnicodeStringToOemString(AXP32_STRING *Dest32, const AXP32_STRING *Src32, BOOLEAN AllocDest)
{
    UNICODE_STRING src64;
    OEM_STRING dst64;
    NTSTATUS st;
    Axp32ToUstr(Src32, &src64);
    if (AllocDest)
    {
        RtlZeroMemory(&dst64, sizeof(dst64));
        st = RtlUnicodeStringToOemString(&dst64, &src64, TRUE);
        if (NT_SUCCESS(st) && Dest32)
        {
            ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 1, TRUE);
            if (buf && dst64.Buffer && dst64.Length)
                RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
            Dest32->Length = dst64.Length;
            Dest32->MaximumLength = dst64.MaximumLength;
            Dest32->Buffer = buf;
            RtlFreeOemString(&dst64);
        }
        return st;
    }
    Axp32ToAstr(Dest32, &dst64);
    st = RtlUnicodeStringToOemString(&dst64, &src64, FALSE);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static NTSTATUS axp32_RtlOemStringToUnicodeString(AXP32_STRING *Dest32, const AXP32_STRING *Src32, BOOLEAN AllocDest)
{
    OEM_STRING src64;
    UNICODE_STRING dst64;
    NTSTATUS st;
    Axp32ToAstr(Src32, &src64);
    if (AllocDest)
    {
        RtlZeroMemory(&dst64, sizeof(dst64));
        st = RtlOemStringToUnicodeString(&dst64, &src64, TRUE);
        if (NT_SUCCESS(st) && Dest32)
        {
            ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 2, TRUE);
            if (buf && dst64.Buffer && dst64.Length)
                RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
            Dest32->Length = dst64.Length;
            Dest32->MaximumLength = dst64.MaximumLength;
            Dest32->Buffer = buf;
            RtlFreeUnicodeString(&dst64);
        }
        return st;
    }
    Axp32ToUstr(Dest32, &dst64);
    st = RtlOemStringToUnicodeString(&dst64, &src64, FALSE);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static NTSTATUS axp32_RtlUpcaseUnicodeStringToCountedOemString(AXP32_STRING *Dest32, const AXP32_STRING *Src32, BOOLEAN AllocDest)
{
    UNICODE_STRING src64;
    OEM_STRING dst64;
    NTSTATUS st;
    Axp32ToUstr(Src32, &src64);
    if (AllocDest)
    {
        RtlZeroMemory(&dst64, sizeof(dst64));
        st = RtlUpcaseUnicodeStringToCountedOemString(&dst64, &src64, TRUE);
        if (NT_SUCCESS(st) && Dest32)
        {
            ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 1, TRUE);
            if (buf && dst64.Buffer && dst64.Length)
                RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
            Dest32->Length = dst64.Length;
            Dest32->MaximumLength = dst64.MaximumLength;
            Dest32->Buffer = buf;
            RtlFreeOemString(&dst64);
        }
        return st;
    }
    Axp32ToAstr(Dest32, &dst64);
    st = RtlUpcaseUnicodeStringToCountedOemString(&dst64, &src64, FALSE);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static NTSTATUS axp32_RtlAppendUnicodeToString(AXP32_STRING *Dest32, PCWSTR Src)
{
    UNICODE_STRING dst64;
    NTSTATUS st;
    Axp32ToUstr(Dest32, &dst64);
    st = RtlAppendUnicodeToString(&dst64, Src);
    if (Dest32) Dest32->Length = dst64.Length;
    return st;
}

static BOOLEAN axp32_RtlEqualUnicodeString(const AXP32_STRING *S1, const AXP32_STRING *S2, BOOLEAN CaseInsensitive)
{
    UNICODE_STRING u1, u2;
    Axp32ToUstr(S1, &u1);
    Axp32ToUstr(S2, &u2);
    return RtlEqualUnicodeString(&u1, &u2, CaseInsensitive);
}

static LONG axp32_RtlCompareUnicodeString(const AXP32_STRING *S1, const AXP32_STRING *S2, BOOLEAN CaseInsensitive)
{
    UNICODE_STRING u1, u2;
    Axp32ToUstr(S1, &u1);
    Axp32ToUstr(S2, &u2);
    return RtlCompareUnicodeString(&u1, &u2, CaseInsensitive);
}

static BOOLEAN axp32_RtlCreateUnicodeString(AXP32_STRING *Dest32, PCWSTR Src)
{
    UNICODE_STRING dst64;
    if (!Dest32) return FALSE;
    RtlZeroMemory(&dst64, sizeof(dst64));
    if (!RtlCreateUnicodeString(&dst64, Src)) return FALSE;
    ULONG buf = axp32_LowAlloc(dst64.MaximumLength ? dst64.MaximumLength : 2, TRUE);
    if (buf && dst64.Buffer && dst64.Length)
        RtlCopyMemory((PVOID)(ULONG_PTR)buf, dst64.Buffer, dst64.Length);
    Dest32->Length = dst64.Length;
    Dest32->MaximumLength = dst64.MaximumLength;
    Dest32->Buffer = buf;
    RtlFreeUnicodeString(&dst64);
    return buf != 0;
}

static BOOLEAN axp32_RtlDosPathNameToNtPathName_U(PCWSTR DosName, AXP32_STRING *NtName32, PULONG FilePart32, AXP32_RTL_RELATIVE_NAME *Rel32)
{
    UNICODE_STRING nt64;
    PCWSTR fp64 = NULL;
    RTL_RELATIVE_NAME_U rel64;
    BOOLEAN ok;
    RtlZeroMemory(&nt64, sizeof(nt64));
    RtlZeroMemory(&rel64, sizeof(rel64));
    ok = RtlDosPathNameToNtPathName_U(DosName, &nt64, FilePart32 ? &fp64 : NULL, Rel32 ? &rel64 : NULL);
    if (!ok) return FALSE;
    if (NtName32)
    {
        ULONG buf = axp32_LowAlloc(nt64.MaximumLength ? nt64.MaximumLength : 2, TRUE);
        if (buf && nt64.Buffer && nt64.Length)
            RtlCopyMemory((PVOID)(ULONG_PTR)buf, nt64.Buffer, nt64.Length);
        NtName32->Length = nt64.Length;
        NtName32->MaximumLength = nt64.MaximumLength;
        NtName32->Buffer = buf;
        if (FilePart32)
        {
            if (fp64 && nt64.Buffer && fp64 >= nt64.Buffer)
                *FilePart32 = buf + (ULONG)((ULONG_PTR)fp64 - (ULONG_PTR)nt64.Buffer);
            else
                *FilePart32 = 0;
        }
    }
    if (Rel32)
    {
        Rel32->RelativeName.Length = 0;
        Rel32->RelativeName.MaximumLength = 0;
        Rel32->RelativeName.Buffer = 0;
        Rel32->ContainingDirectory = 0;
    }
    RtlFreeUnicodeString(&nt64);
    return TRUE;
}

static BOOLEAN axp32_RtlIsNameLegalDOS8Dot3(const AXP32_STRING *Name32, AXP32_STRING *OemName32, PBOOLEAN NameContainsSpaces)
{
    UNICODE_STRING u64;
    OEM_STRING oem64;
    BOOLEAN r;
    Axp32ToUstr(Name32, &u64);
    if (OemName32) Axp32ToAstr(OemName32, &oem64);
    r = RtlIsNameLegalDOS8Dot3(&u64, OemName32 ? &oem64 : NULL, NameContainsSpaces);
    if (OemName32) OemName32->Length = oem64.Length;
    return r;
}

static NTSTATUS axp32_RtlSetCurrentDirectory_U(const AXP32_STRING *Path32)
{
    UNICODE_STRING u64;
    Axp32ToUstr(Path32, &u64);
    return RtlSetCurrentDirectory_U(&u64);
}

static ULONG axp32_RtlGetFullPathName_U(PCWSTR FileName, ULONG Size, PWSTR Buffer, PULONG ShortName32)
{
    PWSTR sn64 = NULL;
    ULONG r = RtlGetFullPathName_U(FileName, Size, Buffer, ShortName32 ? &sn64 : NULL);
    if (ShortName32) *ShortName32 = (ULONG)(ULONG_PTR)sn64;
    return r;
}

static NTSTATUS axp32_RtlCreateEnvironment(BOOLEAN Inherit, PULONG Env32)
{
    PWSTR env64 = NULL;
    NTSTATUS st = RtlCreateEnvironment(Inherit, &env64);
    if (NT_SUCCESS(st) && Env32)
    {
        if (env64 && ((ULONG_PTR)env64 >= 0x7FFF0000ULL))
        {
            /* Copy environment block into low-2GB memory */
            PWSTR p = (PWSTR)env64;
            while (*p) p += wcslen(p) + 1;
            SIZE_T bytes = (SIZE_T)((p + 1) - (PWSTR)env64) * sizeof(WCHAR);
            ULONG low = axp32_LowAlloc((ULONG)(bytes < 4096 ? 4096 : bytes), TRUE);
            if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, env64, bytes);
            RtlDestroyEnvironment(env64);
            *Env32 = low;
        }
        else
        {
            *Env32 = (ULONG)(ULONG_PTR)env64;
        }
    }
    return st;
}

static NTSTATUS axp32_RtlSetEnvironmentVariable(PULONG Env32, const AXP32_STRING *Name32, const AXP32_STRING *Val32)
{
    PWSTR env64 = Env32 ? (PWSTR)(ULONG_PTR)(*Env32) : NULL;
    UNICODE_STRING n64, v64;
    Axp32ToUstr(Name32, &n64);
    if (Val32) Axp32ToUstr(Val32, &v64);
    NTSTATUS st = RtlSetEnvironmentVariable(Env32 ? &env64 : NULL, &n64, Val32 ? &v64 : NULL);
    if (NT_SUCCESS(st) && Env32)
    {
        if (env64 && ((ULONG_PTR)env64 >= 0x7FFF0000ULL))
        {
            PWSTR p = (PWSTR)env64;
            while (*p) p += wcslen(p) + 1;
            SIZE_T bytes = (SIZE_T)((p + 1) - (PWSTR)env64) * sizeof(WCHAR);
            ULONG low = axp32_LowAlloc((ULONG)(bytes < 4096 ? 4096 : bytes), TRUE);
            if (low) RtlCopyMemory((PVOID)(ULONG_PTR)low, env64, bytes);
            RtlDestroyEnvironment(env64);
            *Env32 = low;
        }
        else
        {
            *Env32 = (ULONG)(ULONG_PTR)env64;
        }
    }
    return st;
}

static NTSTATUS axp32_RtlDestroyEnvironment(ULONG Env32)
{
    if (!Env32) return STATUS_SUCCESS;
    if (Env32 >= g_LowHeapBase && Env32 < g_LowHeapEnd)
    {
        axp32_LowFree(Env32);
        return STATUS_SUCCESS;
    }
    return RtlDestroyEnvironment((PVOID)(ULONG_PTR)Env32);
}

static NTSTATUS axp32_NtOpenKey(PULONG KeyHandle32, ACCESS_MASK DesiredAccess, const AXP32_OBJECT_ATTRIBUTES *OA32)
{
    HANDLE h = NULL;
    OBJECT_ATTRIBUTES oa64;
    UNICODE_STRING name64;
    Axp32ToObjAttr(OA32, &oa64, &name64);
    NTSTATUS st = NtOpenKey(&h, DesiredAccess, &oa64);
    if (!NT_SUCCESS(st))
        DbgPrint("WOW64AXP32[REG]: NtOpenKey('%wZ') FAILED 0x%x\n", &name64, st);
    if (NT_SUCCESS(st) && KeyHandle32) *KeyHandle32 = HandleToUlong(h);
    return st;
}

static NTSTATUS axp32_NtOpenSymbolicLinkObject(PULONG Handle32, ACCESS_MASK DesiredAccess, const AXP32_OBJECT_ATTRIBUTES *OA32)
{
    HANDLE h = NULL;
    OBJECT_ATTRIBUTES oa64;
    UNICODE_STRING name64;
    Axp32ToObjAttr(OA32, &oa64, &name64);
    NTSTATUS st = NtOpenSymbolicLinkObject(&h, DesiredAccess, &oa64);
    if (NT_SUCCESS(st) && Handle32) *Handle32 = HandleToUlong(h);
    return st;
}

static NTSTATUS axp32_NtQuerySymbolicLinkObject(ULONG LinkHandle, AXP32_STRING *Target32, PULONG ReturnedLength)
{
    UNICODE_STRING t64;
    Axp32ToUstr(Target32, &t64);
    NTSTATUS st = NtQuerySymbolicLinkObject((HANDLE)(LONG_PTR)(LONG)LinkHandle, &t64, ReturnedLength);
    if (Target32) Target32->Length = t64.Length;
    return st;
}

static NTSTATUS axp32_NtCreateFile(PULONG FileHandle32, ACCESS_MASK DesiredAccess, const AXP32_OBJECT_ATTRIBUTES *OA32,
                                   AXP32_IO_STATUS_BLOCK *Iosb32, PLARGE_INTEGER AllocSize, ULONG FileAttributes,
                                   ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    HANDLE h = NULL;
    OBJECT_ATTRIBUTES oa64;
    UNICODE_STRING name64;
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    Axp32ToObjAttr(OA32, &oa64, &name64);
    NTSTATUS st = NtCreateFile(&h, DesiredAccess, &oa64, &iosb64, AllocSize, FileAttributes,
                               ShareAccess, CreateDisposition, CreateOptions, EaBuffer, EaLength);
    DbgPrint("WOW64AXP32[FILE]: NtCreateFile('%wZ') -> 0x%x\n", &name64, st);
    Axp32CopyIosb(Iosb32, &iosb64);
    if (NT_SUCCESS(st) && FileHandle32) *FileHandle32 = HandleToUlong(h);
    return st;
}

static NTSTATUS axp32_NtOpenFile(PULONG FileHandle32, ACCESS_MASK DesiredAccess, const AXP32_OBJECT_ATTRIBUTES *OA32,
                                 AXP32_IO_STATUS_BLOCK *Iosb32, ULONG ShareAccess, ULONG OpenOptions)
{
    HANDLE h = NULL;
    OBJECT_ATTRIBUTES oa64;
    UNICODE_STRING name64;
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    Axp32ToObjAttr(OA32, &oa64, &name64);
    NTSTATUS st = NtOpenFile(&h, DesiredAccess, &oa64, &iosb64, ShareAccess, OpenOptions);
    DbgPrint("WOW64AXP32[FILE]: NtOpenFile('%wZ') -> 0x%x\n", &name64, st);
    Axp32CopyIosb(Iosb32, &iosb64);
    if (NT_SUCCESS(st) && FileHandle32) *FileHandle32 = HandleToUlong(h);
    return st;
}

static NTSTATUS axp32_NtDeviceIoControlFile(ULONG FileHandle, ULONG Event, PVOID ApcRoutine, PVOID ApcContext,
                                            AXP32_IO_STATUS_BLOCK *Iosb32, ULONG IoControlCode, PVOID InputBuffer,
                                            ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength)
{
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    NTSTATUS st = NtDeviceIoControlFile((HANDLE)(LONG_PTR)(LONG)FileHandle, (HANDLE)(LONG_PTR)(LONG)Event,
                                        (PIO_APC_ROUTINE)ApcRoutine, ApcContext, &iosb64, IoControlCode,
                                        InputBuffer, InputBufferLength, OutputBuffer, OutputBufferLength);
    Axp32CopyIosb(Iosb32, &iosb64);
    return st;
}

static NTSTATUS axp32_NtFsControlFile(ULONG FileHandle, ULONG Event, PVOID ApcRoutine, PVOID ApcContext,
                                      AXP32_IO_STATUS_BLOCK *Iosb32, ULONG FsControlCode, PVOID InputBuffer,
                                      ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength)
{
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    NTSTATUS st = NtFsControlFile((HANDLE)(LONG_PTR)(LONG)FileHandle, (HANDLE)(LONG_PTR)(LONG)Event,
                                  (PIO_APC_ROUTINE)ApcRoutine, ApcContext, &iosb64, FsControlCode,
                                  InputBuffer, InputBufferLength, OutputBuffer, OutputBufferLength);
    Axp32CopyIosb(Iosb32, &iosb64);
    return st;
}

static NTSTATUS axp32_NtQueryInformationFile(ULONG FileHandle, AXP32_IO_STATUS_BLOCK *Iosb32,
                                             PVOID FileInfo, ULONG Length, FILE_INFORMATION_CLASS InfoClass)
{
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    NTSTATUS st = NtQueryInformationFile((HANDLE)(LONG_PTR)(LONG)FileHandle, &iosb64, FileInfo, Length, InfoClass);
    Axp32CopyIosb(Iosb32, &iosb64);
    return st;
}

static NTSTATUS axp32_NtQueryVolumeInformationFile(ULONG FileHandle, AXP32_IO_STATUS_BLOCK *Iosb32,
                                                   PVOID FsInfo, ULONG Length, FS_INFORMATION_CLASS InfoClass)
{
    IO_STATUS_BLOCK iosb64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    NTSTATUS st = NtQueryVolumeInformationFile((HANDLE)(LONG_PTR)(LONG)FileHandle, &iosb64, FsInfo, Length, InfoClass);
    Axp32CopyIosb(Iosb32, &iosb64);
    return st;
}

static NTSTATUS axp32_NtQueryDirectoryFile(ULONG FileHandle, ULONG Event, PVOID ApcRoutine, PVOID ApcContext,
                                           AXP32_IO_STATUS_BLOCK *Iosb32, PVOID FileInfo, ULONG Length,
                                           FILE_INFORMATION_CLASS InfoClass, BOOLEAN ReturnSingleEntry,
                                           const AXP32_STRING *FileName32, BOOLEAN RestartScan)
{
    IO_STATUS_BLOCK iosb64;
    UNICODE_STRING fn64;
    RtlZeroMemory(&iosb64, sizeof(iosb64));
    if (FileName32) Axp32ToUstr(FileName32, &fn64);
    NTSTATUS st = NtQueryDirectoryFile((HANDLE)(LONG_PTR)(LONG)FileHandle, (HANDLE)(LONG_PTR)(LONG)Event,
                                       (PIO_APC_ROUTINE)ApcRoutine, ApcContext, &iosb64, FileInfo, Length,
                                       InfoClass, ReturnSingleEntry, FileName32 ? &fn64 : NULL, RestartScan);
    Axp32CopyIosb(Iosb32, &iosb64);
    return st;
}

static NTSTATUS axp32_NtWaitForMultipleObjects(ULONG Count, const ULONG *Handles32, WAIT_TYPE WaitType,
                                               BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HANDLE h64[64];
    ULONG n = Count > 64 ? 64 : Count;
    for (ULONG i = 0; i < n; i++)
        h64[i] = (HANDLE)(LONG_PTR)(LONG)Handles32[i];
    return NtWaitForMultipleObjects(n, h64, WaitType, Alertable, Timeout);
}

static NTSTATUS axp32_NtQueryInformationProcess(ULONG ProcessHandle, PROCESSINFOCLASS InfoClass,
                                                PVOID Info, ULONG Length, PULONG ReturnLength)
{
    if (InfoClass == ProcessBasicInformation && Info && Length >= sizeof(AXP32_PROCESS_BASIC_INFORMATION))
    {
        PROCESS_BASIC_INFORMATION pbi64;
        ULONG retLen = 0;
        NTSTATUS st = NtQueryInformationProcess((HANDLE)(LONG_PTR)(LONG)ProcessHandle, ProcessBasicInformation,
                                                &pbi64, sizeof(pbi64), &retLen);
        if (NT_SUCCESS(st))
        {
            AXP32_PROCESS_BASIC_INFORMATION *p32 = (AXP32_PROCESS_BASIC_INFORMATION *)Info;
            p32->ExitStatus = pbi64.ExitStatus;
            p32->PebBaseAddress = (ULONG)(ULONG_PTR)pbi64.PebBaseAddress;
            p32->AffinityMask = (ULONG)pbi64.AffinityMask;
            p32->BasePriority = pbi64.BasePriority;
            p32->UniqueProcessId = (ULONG)pbi64.UniqueProcessId;
            p32->InheritedFromUniqueProcessId = (ULONG)pbi64.InheritedFromUniqueProcessId;
            if (ReturnLength) *ReturnLength = sizeof(*p32);
        }
        return st;
    }
    if (InfoClass == ProcessDebugPort && Info && Length == sizeof(ULONG))
    {
        *(ULONG *)Info = 0;
        if (ReturnLength) *ReturnLength = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    return NtQueryInformationProcess((HANDLE)(LONG_PTR)(LONG)ProcessHandle, InfoClass, Info, Length, ReturnLength);
}

static NTSTATUS axp32_NtVdmControl(ULONG Service, PVOID ServiceData)
{
    DbgPrint("WOW64AXP32[VDM]: NtVdmControl(Service=%u, Data=%p)\n", Service, ServiceData);
    return STATUS_SUCCESS;
}

static void Axp32DumpVdmScreen(const char *tag);
static int g_VdmCmdCount = 0;

static BOOL axp32_GetNextVDMCommand(AXP32_VDM_COMMAND_INFO *Info32)
{
    DbgPrint("WOW64AXP32[VDM]: GetNextVDMCommand(Info=%p state=0x%x appLen=%u cmdLen=%u envLen=%lu curDirLen=%u call#%d)\n",
             Info32, Info32 ? Info32->VDMState : 0,
             Info32 ? Info32->AppLen : 0, Info32 ? Info32->CmdLen : 0,
             Info32 ? Info32->EnvLen : 0, Info32 ? Info32->CurDirectoryLen : 0,
             g_VdmCmdCount);
    if (!Info32) return TRUE;
    BOOL isFirst = (Info32->VDMState & 0x100) != 0;
    if (!isFirst && g_VdmCmdCount > 0) { Axp32DumpVdmScreen("DONE"); return FALSE; }
    if (!isFirst) g_VdmCmdCount++;

    const char *app = "C:\\ntvdm\\mem.exe";
    const char *cmd = "\r\n";
    const char *dir = "C:\\ntvdm";
    const char env[] = "COMSPEC=C:\\ntvdm\\COMMAND.COM\0PATH=C:\\ntvdm;C:\\ReactOS\\system32\0SYSTEMROOT=C:\\ReactOS\0";
    ULONG appLen = (ULONG)strlen(app) + 1;
    ULONG cmdLen = (ULONG)strlen(cmd) + 1;
    ULONG dirLen = (ULONG)strlen(dir) + 1;
    ULONG envLen = sizeof(env);

    Info32->TaskId = 1;
    Info32->CreationFlags = 0;
    Info32->ExitCode = 0;
    Info32->CodePage = 437;
    Info32->StdIn = HandleToUlong(GetStdHandle(STD_INPUT_HANDLE));
    Info32->StdOut = HandleToUlong(GetStdHandle(STD_OUTPUT_HANDLE));
    Info32->StdErr = HandleToUlong(GetStdHandle(STD_ERROR_HANDLE));
    Info32->CurrentDrive = 2; /* C: */
    Info32->ComingFromBat = FALSE;
    Info32->VDMState = 0x04; /* VDM_FLAG_DOS */

    if (Info32->AppName && Info32->AppLen >= appLen)
        RtlCopyMemory((PVOID)(ULONG_PTR)Info32->AppName, app, appLen);
    Info32->AppLen = (USHORT)appLen;

    if (Info32->CmdLine && Info32->CmdLen >= cmdLen)
        RtlCopyMemory((PVOID)(ULONG_PTR)Info32->CmdLine, cmd, cmdLen);
    Info32->CmdLen = (USHORT)cmdLen;

    if (Info32->CurDirectory && Info32->CurDirectoryLen >= dirLen)
        RtlCopyMemory((PVOID)(ULONG_PTR)Info32->CurDirectory, dir, dirLen);
    Info32->CurDirectoryLen = (USHORT)dirLen;

    if (Info32->Env && Info32->EnvLen >= envLen)
        RtlCopyMemory((PVOID)(ULONG_PTR)Info32->Env, env, envLen);
    Info32->EnvLen = envLen;

    if (Info32->PifFile && Info32->PifLen > 0)
        *(char *)(ULONG_PTR)Info32->PifFile = 0;
    Info32->PifLen = 0;

    return TRUE;
}

static ULONG axp32_g_VdmBuf32 = 0;
static COORD axp32_g_VdmBufSize = {80, 25};

static BOOL axp32_RegisterConsoleVDM(DWORD dwRegisterFlags, HANDLE hStartHardwareEvent,
                                     HANDLE hEndHardwareEvent, HANDLE hErrorHardwareEvent,
                                     DWORD Reserved, LPDWORD lpVideoStateLength,
                                     PULONG lpVideoState32, PVOID lpUnusedBuffer,
                                     DWORD dwUnusedBufferLength, COORD dwVDMBufferSize,
                                     PULONG lpVDMBuffer32)
{
    DbgPrint("WOW64AXP32[VDM]: RegisterConsoleVDM(flags=0x%lx buf=%dx%d)\n",
             dwRegisterFlags, dwVDMBufferSize.X, dwVDMBufferSize.Y);
    if (dwRegisterFlags && lpVDMBuffer32)
    {
        ULONG sz = (ULONG)(dwVDMBufferSize.X * dwVDMBufferSize.Y * 4);
        if (sz < 65536) sz = 65536;
        ULONG buf = axp32_LowAlloc(sz, TRUE);
        *lpVDMBuffer32 = buf;
        axp32_g_VdmBuf32 = buf;
        axp32_g_VdmBufSize = dwVDMBufferSize;
    }
    if (lpVideoStateLength) *lpVideoStateLength = 0;
    if (lpVideoState32) *lpVideoState32 = 0;
    return TRUE;
}

static BOOL axp32_VDMConsoleOperation(DWORD iFunction, PVOID lpData)
{
    DbgPrint("WOW64AXP32[VDM]: VDMConsoleOperation(func=%lu, data=%p)\n", iFunction, lpData);
    return TRUE;
}

static HANDLE axp32_CreateThread(const SECURITY_ATTRIBUTES32 *sa32, DWORD stackSize, PVOID startAddr, PVOID param, DWORD flags, LPDWORD tid)
{
    SECURITY_ATTRIBUTES sa64;
    LPSECURITY_ATTRIBUTES psa = NULL;
    if (sa32)
    {
        sa64.nLength = sizeof(sa64);
        sa64.lpSecurityDescriptor = NULL;
        sa64.bInheritHandle = sa32->bInheritHandle;
        psa = &sa64;
    }
    HANDLE h = CreateThread(psa, stackSize, (LPTHREAD_START_ROUTINE)startAddr, param, flags, tid);
    DbgPrint("WOW64AXP32[THR]: CreateThread(fn=%p param=%p flags=0x%lx) -> h=%p err=%lu\n",
             startAddr, param, flags, h, h ? 0 : GetLastError());
    return h;
}

static VOID axp32_ExitVDM(BOOL IsWow, ULONG iWowTask)
{
    volatile ULONG64 marker = 0;
    const ULONG64 *sp = (const ULONG64 *)&marker;
    DbgPrint("WOW64AXP32[VDM]: ExitVDM(IsWow=%d, task=%lu, lastErr=%lu, base=%p) bt:",
             IsWow, iWowTask, GetLastError(), (PVOID)g_ImageBase);
    int found = 0;
    for (int i = 0; i < 256 && found < 10; i++)
    {
        ULONG64 v = sp[i];
        if (v >= g_ImageBase + 0x1000 && v < g_ImageBase + 0x100000 && (v & 3) == 0)
        {
            DbgPrint(" 0x%llx", (unsigned long long)v);
            found++;
        }
    }
    DbgPrint("\n");
    if (g_ImageBase == 0x0FC20000ULL)
    {
        typedef USHORT (*PFN_GETREG)(void);
        USHORT cs = ((PFN_GETREG)0x0FC320C0ULL)();
        USHORT ip = ((PFN_GETREG)0x0FC308A0ULL)();
        USHORT ax = ((PFN_GETREG)0x0FC470A0ULL)();
        USHORT bx = ((PFN_GETREG)0x0FC30CA0ULL)();
        USHORT cx = ((PFN_GETREG)0x0FC4A990ULL)();
        USHORT dx = ((PFN_GETREG)0x0FC31610ULL)();
        DbgPrint("WOW64AXP32[VDM]: x86 CS:IP=%04X:%04X AX=%04X BX=%04X CX=%04X DX=%04X\n",
                 cs, ip, ax, bx, cx, dx);
    }
}

static BOOL axp32_SetVDMCurrentDirectories(ULONG cch, LPSTR lpszz)
{
    DbgPrint("WOW64AXP32[VDM]: SetVDMCurrentDirectories(cch=%lu)\n", cch);
    return TRUE;
}

static VOID axp32_ExitProcess(UINT uExitCode)
{
    Axp32DumpVdmScreen("EXIT");
    DbgPrint("WOW64AXP32[VDM]: ExitProcess(%u / 0x%x)\n", uExitCode, uExitCode);
    ExitProcess(uExitCode);
}

static NTSTATUS axp32_NtTerminateProcess(ULONG hProc, NTSTATUS ExitStatus)
{
    DbgPrint("WOW64AXP32[VDM]: NtTerminateProcess(h=0x%x, status=0x%x)\n", hProc, ExitStatus);
    return NtTerminateProcess((HANDLE)(LONG_PTR)(LONG)hProc, ExitStatus);
}

static BOOL axp32_GetConsoleScreenBufferInfo(HANDLE hCon, PCONSOLE_SCREEN_BUFFER_INFO lpInfo)
{
    BOOL ok = GetConsoleScreenBufferInfo(hCon, lpInfo);
    DbgPrint("WOW64AXP32[VDM]: GetConsoleScreenBufferInfo(h=%p) -> %d\n", hCon, ok);
    if (!ok && lpInfo)
    {
        /* Provide a synthetic 80x25 console buffer so NTVDM doesn't bail out without conhost */
        RtlZeroMemory(lpInfo, sizeof(*lpInfo));
        lpInfo->dwSize.X = 80;
        lpInfo->dwSize.Y = 25;
        lpInfo->dwCursorPosition.X = 0;
        lpInfo->dwCursorPosition.Y = 0;
        lpInfo->wAttributes = 0x07;
        lpInfo->srWindow.Left = 0;
        lpInfo->srWindow.Top = 0;
        lpInfo->srWindow.Right = 79;
        lpInfo->srWindow.Bottom = 24;
        lpInfo->dwMaximumWindowSize.X = 80;
        lpInfo->dwMaximumWindowSize.Y = 25;
        return TRUE;
    }
    return ok;
}

static BOOL axp32_WriteConsoleA(HANDLE hConsole, LPCVOID lpBuffer, DWORD nChars, LPDWORD lpWritten, LPVOID lpReserved)
{
    if (lpBuffer && nChars > 0)
    {
        char tmp[256];
        DWORD n = nChars < sizeof(tmp) - 1 ? nChars : (DWORD)(sizeof(tmp) - 1);
        RtlCopyMemory(tmp, lpBuffer, n);
        tmp[n] = 0;
        DbgPrint("WOW64AXP32[CON]: %s", tmp);
    }
    BOOL ok = WriteConsoleA(hConsole, lpBuffer, nChars, lpWritten, lpReserved);
    if (!ok && lpWritten)
    {
        *lpWritten = nChars;
        return TRUE;
    }
    return ok;
}

static HANDLE axp32_CreateConsoleScreenBuffer(DWORD acc, DWORD share, const SECURITY_ATTRIBUTES32 *sa32, DWORD flags, LPVOID data)
{
    HANDLE h = CreateConsoleScreenBuffer(acc, share, NULL, flags, data);
    if (h == INVALID_HANDLE_VALUE)
    {
        DbgPrint("WOW64AXP32[CON]: CreateConsoleScreenBuffer -> synthetic handle\n");
        return Axp32GetFakeConOut();
    }
    return h;
}

static HANDLE axp32_GetConsoleInputWaitHandle(void)
{
    return Axp32GetFakeConIn();
}

static BOOL axp32_GetConsoleMode(HANDLE h, LPDWORD mode)
{
    if (GetConsoleMode(h, mode)) return TRUE;
    if (mode) *mode = 0x07;
    return TRUE;
}

static BOOL axp32_SetConsoleMode(HANDLE h, DWORD mode)
{
    SetConsoleMode(h, mode);
    return TRUE;
}

static BOOL axp32_GetConsoleCursorInfo(HANDLE h, PCONSOLE_CURSOR_INFO info)
{
    if (GetConsoleCursorInfo(h, info)) return TRUE;
    if (info) { info->dwSize = 25; info->bVisible = TRUE; }
    return TRUE;
}

static BOOL axp32_GetCurrentConsoleFont(HANDLE h, BOOL maxWin, PCONSOLE_FONT_INFO info)
{
    if (GetCurrentConsoleFont(h, maxWin, info)) return TRUE;
    if (info) { info->nFont = 0; info->dwFontSize.X = 8; info->dwFontSize.Y = 16; }
    return TRUE;
}

static COORD axp32_GetConsoleFontSize(HANDLE h, DWORD idx)
{
    COORD c = GetConsoleFontSize(h, idx);
    if (c.X == 0 && c.Y == 0) { c.X = 8; c.Y = 16; }
    return c;
}

static BOOL axp32_ConOk(void) { return TRUE; }

static BOOL axp32_FillConsoleOutputCharacterA(HANDLE h, CHAR c, DWORD n, COORD pos, LPDWORD written)
{
    if (FillConsoleOutputCharacterA(h, c, n, pos, written)) return TRUE;
    if (written) *written = n;
    return TRUE;
}

static BOOL axp32_FillConsoleOutputAttribute(HANDLE h, WORD attr, DWORD n, COORD pos, LPDWORD written)
{
    if (FillConsoleOutputAttribute(h, attr, n, pos, written)) return TRUE;
    if (written) *written = n;
    return TRUE;
}

static BOOL axp32_ReadConsoleOutputA(HANDLE h, PCHAR_INFO buf, COORD sz, COORD coord, PSMALL_RECT region)
{
    if (ReadConsoleOutputA(h, buf, sz, coord, region)) return TRUE;
    if (buf && sz.X > 0 && sz.Y > 0)
    {
        int n = sz.X * sz.Y;
        for (int i = 0; i < n; i++) { buf[i].Char.AsciiChar = ' '; buf[i].Attributes = 0x07; }
    }
    return TRUE;
}

static DWORD axp32_GetConsoleTitleA(LPSTR buf, DWORD sz)
{
    if (buf && sz > 6) { strcpy(buf, "NTVDM"); return 5; }
    return 0;
}

static BOOL axp32_GetConsoleKeyboardLayoutNameA(LPSTR buf)
{
    if (buf) strcpy(buf, "00000409");
    return TRUE;
}

static UINT axp32_GetConsoleCP(void)
{
    UINT cp = GetConsoleCP();
    return cp ? cp : 437;
}

static BOOL axp32_ReadConsoleInputExW(HANDLE h, PVOID buf, DWORD len, LPDWORD read, USHORT flags)
{
    if (read) *read = 0;
    return TRUE;
}

static void Axp32DumpVdmScreen(const char *tag)
{
    if (!axp32_g_VdmBuf32) return;
    PCHAR_INFO ci = (PCHAR_INFO)(ULONG_PTR)axp32_g_VdmBuf32;
    int cols = axp32_g_VdmBufSize.X > 0 && axp32_g_VdmBufSize.X <= 132 ? axp32_g_VdmBufSize.X : 80;
    int rows = axp32_g_VdmBufSize.Y > 0 && axp32_g_VdmBufSize.Y <= 50 ? axp32_g_VdmBufSize.Y : 25;
    DbgPrint("WOW64AXP32[VDM SCREEN %s %dx%d]:\n", tag, cols, rows);
    for (int r = 0; r < rows; r++)
    {
        char line[136];
        int last = -1;
        for (int c = 0; c < cols; c++)
        {
            char ch = ci[r * cols + c].Char.AsciiChar;
            if (ch < 32 || ch > 126) ch = ' ';
            line[c] = ch;
            if (ch != ' ') last = c;
        }
        if (last >= 0)
        {
            line[last + 1] = 0;
            DbgPrint("  [%02d] %s\n", r, line);
        }
    }
}

/* -------------------------------------------------------------------------
 * Import Resolver
 * ------------------------------------------------------------------------- */
static ULONG ResolveAxp32ImportEx(LPCSTR DllName, HMODULE NativeMod, LPCSTR FuncName, WORD Ordinal, BOOL AllowMissing)
{
    PVOID Target64 = NULL;

    if (FuncName)
    {
        /* Data imports (return low-2 GB data cell address directly, not a trampoline!) */
        if (!strcmp(FuncName, "_fmode") || !strcmp(FuncName, "_fmode_dll")) return g_FmodeAddr;
        if (!strcmp(FuncName, "_commode") || !strcmp(FuncName, "_commode_dll")) return g_CommodeAddr;
        if (!strcmp(FuncName, "_acmdln") || !strcmp(FuncName, "_acmdln_dll")) return g_AcmdlnAddr;
        if (!strcmp(FuncName, "_wcmdln")) return g_WcmdlnAddr;
        if (!strcmp(FuncName, "__initenv")) return g_InitenvAddr;
        if (!strcmp(FuncName, "__argc")) return g_ArgcAddr;
        if (!strcmp(FuncName, "__wargv")) return g_WargvAddr;
        if (!strcmp(FuncName, "__mb_cur_max")) return g_MbCurMaxAddr;
        if (!strcmp(FuncName, "_iob")) return g_Iob32Addr;

        /* Function thunks */
        if (!strcmp(FuncName, "GetModuleHandleA")) Target64 = axp32_GetModuleHandleA;
        else if (!strcmp(FuncName, "GetModuleHandleW")) Target64 = axp32_GetModuleHandleW;
        else if (!strcmp(FuncName, "GetModuleFileNameA")) Target64 = axp32_GetModuleFileNameA;
        else if (!strcmp(FuncName, "GetModuleFileNameW")) Target64 = axp32_GetModuleFileNameW;
        else if (!strcmp(FuncName, "LoadLibraryA")) Target64 = axp32_LoadLibraryA;
        else if (!strcmp(FuncName, "LoadLibraryW")) Target64 = axp32_LoadLibraryW;
        else if (!strcmp(FuncName, "LoadLibraryExA")) Target64 = axp32_LoadLibraryExA;
        else if (!strcmp(FuncName, "LoadLibraryExW")) Target64 = axp32_LoadLibraryExW;
        else if (!strcmp(FuncName, "SetWindowLongA")) Target64 = axp32_SetWindowLongA;
        else if (!strcmp(FuncName, "SetWindowLongW")) Target64 = axp32_SetWindowLongW;
        else if (!strcmp(FuncName, "GetWindowLongA")) Target64 = axp32_GetWindowLongA;
        else if (!strcmp(FuncName, "GetWindowLongW")) Target64 = axp32_GetWindowLongW;
        else if (!strcmp(FuncName, "VerQueryValueA") && NativeMod)
        {
            g_RealVerQueryValueA = (PFN_VERQUERYVALUEA)GetProcAddress(NativeMod, "VerQueryValueA");
            Target64 = axp32_VerQueryValueA;
        }
        else if (!strcmp(FuncName, "VerQueryValueW") && NativeMod)
        {
            g_RealVerQueryValueW = (PFN_VERQUERYVALUEW)GetProcAddress(NativeMod, "VerQueryValueW");
            Target64 = axp32_VerQueryValueW;
        }
        else if (!strcmp(FuncName, "GetProcAddress")) Target64 = axp32_GetProcAddress;
        else if (!strcmp(FuncName, "CreateProcessA")) Target64 = axp32_CreateProcessA;
        else if (!strcmp(FuncName, "CreateFileA")) Target64 = axp32_CreateFileA;
        else if (!strcmp(FuncName, "CreateFileW")) Target64 = axp32_CreateFileW;
        else if (!strcmp(FuncName, "CreateIoCompletionPort")) Target64 = axp32_CreateIoCompletionPort;
        else if (!strcmp(FuncName, "ReadFile")) Target64 = axp32_ReadFile;
        else if (!strcmp(FuncName, "WriteFile")) Target64 = axp32_WriteFile;
        else if (!strcmp(FuncName, "CreateNamedPipeA")) Target64 = axp32_CreateNamedPipeA;
        else if (!strcmp(FuncName, "ConnectNamedPipe")) Target64 = axp32_ConnectNamedPipe;
        else if (!strcmp(FuncName, "TransactNamedPipe")) Target64 = axp32_TransactNamedPipe;
        else if (!strcmp(FuncName, "GetOverlappedResult")) Target64 = axp32_GetOverlappedResult;
        else if (!strcmp(FuncName, "PostQueuedCompletionStatus")) Target64 = axp32_PostQueuedCompletionStatus;
        else if (!strcmp(FuncName, "GetQueuedCompletionStatus")) Target64 = axp32_GetQueuedCompletionStatus;
        else if (!strcmp(FuncName, "ReadFileScatter")) Target64 = axp32_ReadFileScatter;
        else if (!strcmp(FuncName, "WriteFileGather")) Target64 = axp32_WriteFileGather;
        else if (!strcmp(FuncName, "WaitForMultipleObjects")) Target64 = axp32_WaitForMultipleObjects;
        else if (!strcmp(FuncName, "WaitForMultipleObjectsEx")) Target64 = axp32_WaitForMultipleObjectsEx;
        else if (!strcmp(FuncName, "MsgWaitForMultipleObjects")) Target64 = axp32_MsgWaitForMultipleObjects;
        else if (!strcmp(FuncName, "GetCommandLineA")) Target64 = axp32_GetCommandLineA;
        else if (!strcmp(FuncName, "GetCommandLineW")) Target64 = axp32_GetCommandLineW;
        else if (!strcmp(FuncName, "GetStartupInfoA")) Target64 = axp32_GetStartupInfoA;
        else if (!strcmp(FuncName, "GetStartupInfoW")) Target64 = axp32_GetStartupInfoW;
        else if (!strcmp(FuncName, "GetSystemInfo")) Target64 = axp32_GetSystemInfo;
        else if (!strcmp(FuncName, "fflush")) Target64 = axp32_fflush;
        else if (!strcmp(FuncName, "fprintf")) Target64 = axp32_fprintf;
        else if (!strcmp(FuncName, "fwprintf")) Target64 = axp32_fwprintf;
        else if (!strcmp(FuncName, "fputs")) Target64 = axp32_fputs;
        else if (!strcmp(FuncName, "fputws")) Target64 = axp32_fputws;
        else if (!strcmp(FuncName, "fputc") || !strcmp(FuncName, "putc")) Target64 = axp32_fputc;
        else if (!strcmp(FuncName, "fputwc") || !strcmp(FuncName, "putwc")) Target64 = axp32_fputwc;
        else if (!strcmp(FuncName, "vfprintf")) Target64 = axp32_vfprintf;
        else if (!strcmp(FuncName, "vfwprintf")) Target64 = axp32_vfwprintf;
        else if (!strcmp(FuncName, "fwrite")) Target64 = axp32_fwrite;
        else if (!strcmp(FuncName, "_vsnprintf")) Target64 = axp32__vsnprintf;
        else if (!strcmp(FuncName, "_vsnwprintf")) Target64 = axp32__vsnwprintf;
        else if (!strcmp(FuncName, "vsprintf")) Target64 = axp32_vsprintf;
        else if (!strcmp(FuncName, "vswprintf")) Target64 = axp32_vswprintf;
        else if (!strcmp(FuncName, "FormatMessageA")) Target64 = axp32_FormatMessageA;
        else if (!strcmp(FuncName, "FormatMessageW")) Target64 = axp32_FormatMessageW;
        else if (!strcmp(FuncName, "LocalAlloc")) Target64 = axp32_LocalAlloc;
        else if (!strcmp(FuncName, "LocalReAlloc")) Target64 = axp32_LocalReAlloc;
        else if (!strcmp(FuncName, "LocalFree")) Target64 = axp32_LocalFree;
        else if (!strcmp(FuncName, "LocalLock")) Target64 = axp32_LocalLock;
        else if (!strcmp(FuncName, "LocalUnlock")) Target64 = axp32_LocalUnlock;
        else if (!strcmp(FuncName, "GlobalAlloc")) Target64 = axp32_GlobalAlloc;
        else if (!strcmp(FuncName, "GlobalReAlloc")) Target64 = axp32_GlobalReAlloc;
        else if (!strcmp(FuncName, "GlobalFree")) Target64 = axp32_GlobalFree;
        else if (!strcmp(FuncName, "GlobalLock")) Target64 = axp32_GlobalLock;
        else if (!strcmp(FuncName, "GlobalUnlock")) Target64 = axp32_GlobalUnlock;
        else if (!strcmp(FuncName, "GlobalSize")) Target64 = axp32_GlobalSize;
        else if (!strcmp(FuncName, "HeapCreate")) Target64 = axp32_HeapCreate;
        else if (!strcmp(FuncName, "HeapDestroy")) Target64 = axp32_HeapDestroy;
        else if (!strcmp(FuncName, "HeapAlloc") || !strcmp(FuncName, "RtlAllocateHeap")) Target64 = axp32_HeapAlloc;
        else if (!strcmp(FuncName, "HeapReAlloc") || !strcmp(FuncName, "RtlReAllocateHeap")) Target64 = axp32_HeapReAlloc;
        else if (!strcmp(FuncName, "HeapFree") || !strcmp(FuncName, "RtlFreeHeap")) Target64 = axp32_HeapFree;
        else if (!strcmp(FuncName, "HeapSize")) Target64 = axp32_HeapSize;
        else if (!strcmp(FuncName, "InitializeCriticalSection") || !strcmp(FuncName, "RtlInitializeCriticalSection")) Target64 = axp32_InitializeCriticalSection;
        else if (!strcmp(FuncName, "InitializeCriticalSectionAndSpinCount")) Target64 = axp32_InitializeCriticalSectionAndSpinCount;
        else if (!strcmp(FuncName, "EnterCriticalSection") || !strcmp(FuncName, "RtlEnterCriticalSection")) Target64 = axp32_EnterCriticalSection;
        else if (!strcmp(FuncName, "LeaveCriticalSection") || !strcmp(FuncName, "RtlLeaveCriticalSection")) Target64 = axp32_LeaveCriticalSection;
        else if (!strcmp(FuncName, "TryEnterCriticalSection")) Target64 = axp32_TryEnterCriticalSection;
        else if (!strcmp(FuncName, "DeleteCriticalSection") || !strcmp(FuncName, "RtlDeleteCriticalSection")) Target64 = axp32_DeleteCriticalSection;
        else if (!strcmp(FuncName, "GlobalMemoryStatus")) Target64 = axp32_GlobalMemoryStatus;
        else if (!strcmp(FuncName, "_msize")) Target64 = axp32_msize;
        else if (!strcmp(FuncName, "_expand")) Target64 = axp32_expand;
        else if (!strcmp(FuncName, "GlobalHandle")) Target64 = axp32_GlobalHandle;
        else if (!strcmp(FuncName, "_wcsdup")) Target64 = axp32_wcsdup;
        else if (!strcmp(FuncName, "_strdup")) Target64 = axp32_strdup;
        else if (!strcmp(FuncName, "__dllonexit")) Target64 = axp32_dllonexit;
        else if (!strcmp(FuncName, "_onexit")) Target64 = axp32_onexit;
        else if (!strcmp(FuncName, "GetFullPathNameA")) Target64 = axp32_GetFullPathNameA;
        else if (!strcmp(FuncName, "GetFullPathNameW")) Target64 = axp32_GetFullPathNameW;
        else if (!strcmp(FuncName, "SearchPathA")) Target64 = axp32_SearchPathA;
        else if (!strcmp(FuncName, "SearchPathW")) Target64 = axp32_SearchPathW;
        else if (!strcmp(FuncName, "MapViewOfFile")) Target64 = axp32_MapViewOfFile;
        else if (!strcmp(FuncName, "MapViewOfFileEx")) Target64 = axp32_MapViewOfFileEx;
        else if (!strcmp(FuncName, "GetClassInfoW")) Target64 = axp32_GetClassInfoW;
        else if (!strcmp(FuncName, "GetClassInfoA")) Target64 = axp32_GetClassInfoA;
        else if (!strcmp(FuncName, "DefWindowProcA")) Target64 = axp32_DefWindowProcA;
        else if (!strcmp(FuncName, "DefWindowProcW")) Target64 = axp32_DefWindowProcW;
        else if (!strcmp(FuncName, "NtQuerySystemInformation")) Target64 = axp32_NtQuerySystemInformation;
        else if (!strcmp(FuncName, "RegOpenKeyA") && NativeMod) { g_RealRegOpenKeyA = (PFN_REGOPENKEYA)GetProcAddress(NativeMod, "RegOpenKeyA"); Target64 = axp32_RegOpenKeyA; }
        else if (!strcmp(FuncName, "RegOpenKeyExA") && NativeMod) { g_RealRegOpenKeyExA = (PFN_REGOPENKEYEXA)GetProcAddress(NativeMod, "RegOpenKeyExA"); Target64 = axp32_RegOpenKeyExA; }
        else if (!strcmp(FuncName, "RegQueryValueExA") && NativeMod) { g_RealRegQueryValueExA = (PFN_REGQUERYVALUEEXA)GetProcAddress(NativeMod, "RegQueryValueExA"); Target64 = axp32_RegQueryValueExA; }
        else if (!strcmp(FuncName, "RegQueryInfoKeyA") && NativeMod) { g_RealRegQueryInfoKeyA = (PFN_REGQUERYINFOKEYA)GetProcAddress(NativeMod, "RegQueryInfoKeyA"); Target64 = axp32_RegQueryInfoKeyA; }
        else if (!strcmp(FuncName, "RegCloseKey") && NativeMod) { g_RealRegCloseKey = (PFN_REGCLOSEKEY)GetProcAddress(NativeMod, "RegCloseKey"); Target64 = axp32_RegCloseKey; }
        else if (!strcmp(FuncName, "RegOpenKeyExW") && NativeMod) { g_RealRegOpenKeyExW = (PFN_REGOPENKEYEXW)GetProcAddress(NativeMod, "RegOpenKeyExW"); Target64 = axp32_RegOpenKeyExW; }
        else if (!strcmp(FuncName, "RegCreateKeyExA") && NativeMod) { g_RealRegCreateKeyExA = (PFN_REGCREATEKEYEXA)GetProcAddress(NativeMod, "RegCreateKeyExA"); Target64 = axp32_RegCreateKeyExA; }
        else if (!strcmp(FuncName, "RegCreateKeyExW") && NativeMod) { g_RealRegCreateKeyExW = (PFN_REGCREATEKEYEXW)GetProcAddress(NativeMod, "RegCreateKeyExW"); Target64 = axp32_RegCreateKeyExW; }
        else if (!strcmp(FuncName, "VirtualAlloc")) Target64 = axp32_VirtualAlloc;
        else if (!strcmp(FuncName, "malloc") || !strcmp(FuncName, "??2@YAPAXI@Z")) Target64 = axp32_malloc;
        else if (!strcmp(FuncName, "calloc")) Target64 = axp32_calloc;
        else if (!strcmp(FuncName, "realloc")) Target64 = axp32_realloc;
        else if (!strcmp(FuncName, "free") || !strcmp(FuncName, "??3@YAXPAX@Z")) Target64 = axp32_free;
        else if (!strcmp(FuncName, "_initterm")) Target64 = axp32__initterm;
        else if (!strcmp(FuncName, "__getmainargs") || !strcmp(FuncName, "__GetMainArgs")) Target64 = axp32___getmainargs;
        else if (!strcmp(FuncName, "__wgetmainargs")) Target64 = axp32___wgetmainargs;
        else if (!strcmp(FuncName, "_OtsCSpecificHandler") ||
                 !strcmp(FuncName, "_CxxFrameHandler")) Target64 = axp32_OtsCSpecificHandler;
        else if (!strcmp(FuncName, "_OtsDivide32")) Target64 = axp32_OtsDivide32;
        else if (!strcmp(FuncName, "_OtsDivide32Unsigned")) Target64 = axp32_OtsDivide32Unsigned;
        else if (!strcmp(FuncName, "_OtsRemainder32")) Target64 = axp32_OtsRemainder32;
        else if (!strcmp(FuncName, "_OtsRemainder32Unsigned")) Target64 = axp32_OtsRemainder32Unsigned;
        else if (!strcmp(FuncName, "_OtsDivide64")) Target64 = axp32_OtsDivide64;
        else if (!strcmp(FuncName, "_OtsDivide64Unsigned")) Target64 = axp32_OtsDivide64Unsigned;
        else if (!strcmp(FuncName, "_OtsRemainder64")) Target64 = axp32_OtsRemainder64;
        else if (!strcmp(FuncName, "_OtsRemainder64Unsigned")) Target64 = axp32_OtsRemainder64Unsigned;
        else if (!strcmp(FuncName, "_OtsMove") || !strcmp(FuncName, "_OtsMoveMinimum")) Target64 = axp32_OtsMove;
        else if (!strcmp(FuncName, "_OtsZero")) Target64 = axp32_OtsZero;
        else if (!strcmp(FuncName, "_OtsFill")) Target64 = axp32_OtsFill;
        else if (!strcmp(FuncName, "_OtsFieldInsert")) Target64 = axp32_OtsFieldInsert;
        else if (!strcmp(FuncName, "_Otsstrlen")) Target64 = axp32_Otsstrlen;
        else if (!strcmp(FuncName, "_Otsstrcmp")) Target64 = axp32_Otsstrcmp;
        else if (!strcmp(FuncName, "_Otsstrcpy")) Target64 = axp32_Otsstrcpy;
        else if (!strcmp(FuncName, "_OtsStringCompareEqlSameLen")) Target64 = axp32_OtsStringCompareEqlSameLen;
        else if (!strcmp(FuncName, "__set_app_type") ||
                 !strcmp(FuncName, "__setusermatherr") ||
                 !strcmp(FuncName, "_XcptFilter") ||
                 !strcmp(FuncName, "_OtsLocalFinallyUnwind") ||
                 !strcmp(FuncName, "__CxxEHGoto") ||
                 !strcmp(FuncName, "??1type_info@@UAA@XZ") ||
                 !strcmp(FuncName, "?_set_se_translator@@YAP6AXIPAU_EXCEPTION_POINTERS@@@ZP6AXI0@Z@Z")) Target64 = axp32_noop0;
        else if (!strcmp(FuncName, "RegisterClassA")) Target64 = axp32_RegisterClassA;
        else if (!strcmp(FuncName, "RegisterClassExA")) Target64 = axp32_RegisterClassExA;
        else if (!strcmp(FuncName, "RegisterClassW")) Target64 = axp32_RegisterClassW;
        else if (!strcmp(FuncName, "RegisterClassExW")) Target64 = axp32_RegisterClassExW;
        else if (!strcmp(FuncName, "GetMessageA")) Target64 = axp32_GetMessageA;
        else if (!strcmp(FuncName, "PeekMessageA")) Target64 = axp32_PeekMessageA;
        else if (!strcmp(FuncName, "DispatchMessageA")) Target64 = axp32_DispatchMessageA;
        else if (!strcmp(FuncName, "IsDialogMessageA")) Target64 = axp32_IsDialogMessageA;
        else if (!strcmp(FuncName, "TranslateAcceleratorA")) Target64 = axp32_TranslateAcceleratorA;
        else if (!strcmp(FuncName, "GetMessageW")) Target64 = axp32_GetMessageW;
        else if (!strcmp(FuncName, "PeekMessageW")) Target64 = axp32_PeekMessageW;
        else if (!strcmp(FuncName, "TranslateMessage")) Target64 = axp32_TranslateMessage;
        else if (!strcmp(FuncName, "DispatchMessageW")) Target64 = axp32_DispatchMessageW;
        else if (!strcmp(FuncName, "IsDialogMessageW")) Target64 = axp32_IsDialogMessageW;
        else if (!strcmp(FuncName, "TranslateAcceleratorW")) Target64 = axp32_TranslateAcceleratorW;
        else if (!strcmp(FuncName, "GetEnvironmentStrings") || !strcmp(FuncName, "GetEnvironmentStringsA")) Target64 = axp32_GetEnvironmentStringsA;
        else if (!strcmp(FuncName, "GetEnvironmentStringsW")) Target64 = axp32_GetEnvironmentStringsW;
        else if (!strcmp(FuncName, "FreeEnvironmentStringsA") || !strcmp(FuncName, "FreeEnvironmentStringsW")) Target64 = axp32_FreeEnvironmentStrings;
        else if (!strcmp(FuncName, "RegCreateKeyW") && NativeMod)
        {
            g_RealRegCreateKeyW = (PFN_REGCREATEKEYW)GetProcAddress(NativeMod, "RegCreateKeyW");
            Target64 = axp32_RegCreateKeyW;
        }
        else if (!strcmp(FuncName, "RegOpenKeyW") && NativeMod)
        {
            g_RealRegOpenKeyW = (PFN_REGOPENKEYW)GetProcAddress(NativeMod, "RegOpenKeyW");
            Target64 = axp32_RegOpenKeyW;
        }
        else if (!strcmp(FuncName, "BeginPaint")) Target64 = axp32_BeginPaint;
        else if (!strcmp(FuncName, "EndPaint")) Target64 = axp32_EndPaint;
        else if (!strcmp(FuncName, "RtlExtendedLargeIntegerDivide")) Target64 = axp32_RtlExtendedLargeIntegerDivide;
        else if (!strcmp(FuncName, "RtlExtendedIntegerMultiply")) Target64 = axp32_RtlExtendedIntegerMultiply;
        else if (!strcmp(FuncName, "RtlInitUnicodeString")) Target64 = axp32_RtlInitUnicodeString;
        else if (!strcmp(FuncName, "RtlInitString") || !strcmp(FuncName, "RtlInitAnsiString")) Target64 = axp32_RtlInitString;
        else if (!strcmp(FuncName, "RtlFreeUnicodeString") || !strcmp(FuncName, "RtlFreeAnsiString") || !strcmp(FuncName, "RtlFreeOemString")) Target64 = axp32_RtlFreeString;
        else if (!strcmp(FuncName, "RtlUnicodeStringToAnsiString")) Target64 = axp32_RtlUnicodeStringToAnsiString;
        else if (!strcmp(FuncName, "RtlAnsiStringToUnicodeString")) Target64 = axp32_RtlAnsiStringToUnicodeString;
        else if (!strcmp(FuncName, "RtlUnicodeStringToOemString")) Target64 = axp32_RtlUnicodeStringToOemString;
        else if (!strcmp(FuncName, "RtlOemStringToUnicodeString")) Target64 = axp32_RtlOemStringToUnicodeString;
        else if (!strcmp(FuncName, "RtlUpcaseUnicodeStringToCountedOemString")) Target64 = axp32_RtlUpcaseUnicodeStringToCountedOemString;
        else if (!strcmp(FuncName, "RtlAppendUnicodeToString")) Target64 = axp32_RtlAppendUnicodeToString;
        else if (!strcmp(FuncName, "RtlEqualUnicodeString")) Target64 = axp32_RtlEqualUnicodeString;
        else if (!strcmp(FuncName, "RtlCompareUnicodeString")) Target64 = axp32_RtlCompareUnicodeString;
        else if (!strcmp(FuncName, "RtlCreateUnicodeString")) Target64 = axp32_RtlCreateUnicodeString;
        else if (!strcmp(FuncName, "RtlDosPathNameToNtPathName_U")) Target64 = axp32_RtlDosPathNameToNtPathName_U;
        else if (!strcmp(FuncName, "RtlIsNameLegalDOS8Dot3")) Target64 = axp32_RtlIsNameLegalDOS8Dot3;
        else if (!strcmp(FuncName, "RtlSetCurrentDirectory_U")) Target64 = axp32_RtlSetCurrentDirectory_U;
        else if (!strcmp(FuncName, "RtlGetFullPathName_U")) Target64 = axp32_RtlGetFullPathName_U;
        else if (!strcmp(FuncName, "RtlCreateEnvironment")) Target64 = axp32_RtlCreateEnvironment;
        else if (!strcmp(FuncName, "RtlSetEnvironmentVariable")) Target64 = axp32_RtlSetEnvironmentVariable;
        else if (!strcmp(FuncName, "RtlDestroyEnvironment")) Target64 = axp32_RtlDestroyEnvironment;
        else if (!strcmp(FuncName, "NtOpenKey")) Target64 = axp32_NtOpenKey;
        else if (!strcmp(FuncName, "NtOpenSymbolicLinkObject")) Target64 = axp32_NtOpenSymbolicLinkObject;
        else if (!strcmp(FuncName, "NtQuerySymbolicLinkObject")) Target64 = axp32_NtQuerySymbolicLinkObject;
        else if (!strcmp(FuncName, "NtCreateFile")) Target64 = axp32_NtCreateFile;
        else if (!strcmp(FuncName, "NtOpenFile")) Target64 = axp32_NtOpenFile;
        else if (!strcmp(FuncName, "NtDeviceIoControlFile")) Target64 = axp32_NtDeviceIoControlFile;
        else if (!strcmp(FuncName, "NtFsControlFile")) Target64 = axp32_NtFsControlFile;
        else if (!strcmp(FuncName, "NtQueryInformationFile")) Target64 = axp32_NtQueryInformationFile;
        else if (!strcmp(FuncName, "NtQueryVolumeInformationFile")) Target64 = axp32_NtQueryVolumeInformationFile;
        else if (!strcmp(FuncName, "NtQueryDirectoryFile")) Target64 = axp32_NtQueryDirectoryFile;
        else if (!strcmp(FuncName, "NtWaitForMultipleObjects")) Target64 = axp32_NtWaitForMultipleObjects;
        else if (!strcmp(FuncName, "NtQueryInformationProcess")) Target64 = axp32_NtQueryInformationProcess;
        else if (!strcmp(FuncName, "NtVdmControl")) Target64 = axp32_NtVdmControl;
        else if (!strcmp(FuncName, "GetNextVDMCommand")) Target64 = axp32_GetNextVDMCommand;
        else if (!strcmp(FuncName, "RegisterConsoleVDM")) Target64 = axp32_RegisterConsoleVDM;
        else if (!strcmp(FuncName, "VDMConsoleOperation")) Target64 = axp32_VDMConsoleOperation;
        else if (!strcmp(FuncName, "CreateThread")) Target64 = axp32_CreateThread;
        else if (!strcmp(FuncName, "ExitVDM")) Target64 = axp32_ExitVDM;
        else if (!strcmp(FuncName, "SetVDMCurrentDirectories")) Target64 = axp32_SetVDMCurrentDirectories;
        else if (!strcmp(FuncName, "ExitProcess")) Target64 = axp32_ExitProcess;
        else if (!strcmp(FuncName, "NtTerminateProcess")) Target64 = axp32_NtTerminateProcess;
        else if (!strcmp(FuncName, "GetConsoleScreenBufferInfo")) Target64 = axp32_GetConsoleScreenBufferInfo;
        else if (!strcmp(FuncName, "WriteConsoleA")) Target64 = axp32_WriteConsoleA;
        else if (!strcmp(FuncName, "CreateConsoleScreenBuffer")) Target64 = axp32_CreateConsoleScreenBuffer;
        else if (!strcmp(FuncName, "GetConsoleInputWaitHandle")) Target64 = axp32_GetConsoleInputWaitHandle;
        else if (!strcmp(FuncName, "GetConsoleMode")) Target64 = axp32_GetConsoleMode;
        else if (!strcmp(FuncName, "SetConsoleMode")) Target64 = axp32_SetConsoleMode;
        else if (!strcmp(FuncName, "GetConsoleCursorInfo")) Target64 = axp32_GetConsoleCursorInfo;
        else if (!strcmp(FuncName, "GetCurrentConsoleFont")) Target64 = axp32_GetCurrentConsoleFont;
        else if (!strcmp(FuncName, "GetConsoleFontSize")) Target64 = axp32_GetConsoleFontSize;
        else if (!strcmp(FuncName, "FillConsoleOutputCharacterA")) Target64 = axp32_FillConsoleOutputCharacterA;
        else if (!strcmp(FuncName, "FillConsoleOutputAttribute")) Target64 = axp32_FillConsoleOutputAttribute;
        else if (!strcmp(FuncName, "ReadConsoleInputExW")) Target64 = axp32_ReadConsoleInputExW;
        else if (!strcmp(FuncName, "ReadConsoleOutputA")) Target64 = axp32_ReadConsoleOutputA;
        else if (!strcmp(FuncName, "GetConsoleTitleA")) Target64 = axp32_GetConsoleTitleA;
        else if (!strcmp(FuncName, "GetConsoleKeyboardLayoutNameA")) Target64 = axp32_GetConsoleKeyboardLayoutNameA;
        else if (!strcmp(FuncName, "GetConsoleCP")) Target64 = axp32_GetConsoleCP;
        else if (!strcmp(FuncName, "SetConsoleActiveScreenBuffer") ||
                 !strcmp(FuncName, "SetConsoleScreenBufferSize") ||
                 !strcmp(FuncName, "SetConsoleWindowInfo") ||
                 !strcmp(FuncName, "SetConsoleCursorInfo") ||
                 !strcmp(FuncName, "SetConsoleCursorPosition") ||
                 !strcmp(FuncName, "ShowConsoleCursor") ||
                 !strcmp(FuncName, "SetConsoleCtrlHandler") ||
                 !strcmp(FuncName, "SetConsoleDisplayMode") ||
                 !strcmp(FuncName, "SetConsolePalette") ||
                 !strcmp(FuncName, "SetConsoleKeyShortcuts") ||
                 !strcmp(FuncName, "SetConsoleTitleA") ||
                 !strcmp(FuncName, "ConsoleMenuControl") ||
                 !strcmp(FuncName, "InvalidateConsoleDIBits") ||
                 !strcmp(FuncName, "SetLastConsoleEventActive") ||
                 !strcmp(FuncName, "WriteConsoleInputVDMW")) Target64 = axp32_ConOk;
        else if (NativeMod)
            Target64 = (PVOID)GetProcAddress(NativeMod, FuncName);
    }
    else if (NativeMod)
    {
        /* Ordinal import (e.g. WSOCK32 @115 = WSAStartup) */
        if (!_stricmp(DllName, "WSOCK32.dll") && Ordinal == 115)
        {
            g_RealWSAStartup = (PFN_WSASTARTUP)GetProcAddress(NativeMod, (LPCSTR)(ULONG_PTR)115);
            Target64 = axp32_WSAStartup;
        }
        else
        {
            Target64 = (PVOID)GetProcAddress(NativeMod, (LPCSTR)(ULONG_PTR)Ordinal);
        }
    }

    if (!Target64)
    {
        if (AllowMissing)
            return 0;
        DbgPrint("WOW64AXP32: unresolved %s!%s (ord %u)\n", DllName, FuncName ? FuncName : "(ord)", Ordinal);
        Target64 = axp32_noop0;
    }

    return EmitTrampoline(Target64);
}

static ULONG ResolveAxp32Import(LPCSTR DllName, HMODULE NativeMod, LPCSTR FuncName, WORD Ordinal)
{
    return ResolveAxp32ImportEx(DllName, NativeMod, FuncName, Ordinal, FALSE);
}

static BOOL BindPe32Imports(ULONG_PTR Base)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS32 Nt32 = (PIMAGE_NT_HEADERS32)(Base + Dos->e_lfanew);
    PIMAGE_NT_HEADERS64 Nt64 = (PIMAGE_NT_HEADERS64)(Base + Dos->e_lfanew);
    IMAGE_DATA_DIRECTORY ImpDir =
        (Nt32->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
            ? Nt64->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]
            : Nt32->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Desc;

    if (!ImpDir.VirtualAddress || !ImpDir.Size)
        return TRUE;

    Desc = (PIMAGE_IMPORT_DESCRIPTOR)(Base + ImpDir.VirtualAddress);
    while (Desc->Name)
    {
        LPCSTR DllName = (LPCSTR)(Base + Desc->Name);
        LPCSTR MappedName = DllName;
        ULONG_PTR Axp32Mod = 0;
        HMODULE NativeMod = NULL;
        ULONG *Ilt = (ULONG *)(Base + (Desc->OriginalFirstThunk ? Desc->OriginalFirstThunk : Desc->FirstThunk));
        ULONG *Iat = (ULONG *)(Base + Desc->FirstThunk);
        DWORD OldProt = 0;
        ULONG Count = 0;

        if (!_stricmp(DllName, "WSOCK32.dll")) MappedName = "ws2_32.dll";
        else if (!_stricmp(DllName, "MSVCRT40.dll") || !_stricmp(DllName, "CRTDLL.dll")) MappedName = "msvcrt.dll";

        /* First try loading an AXP32 PE32 DLL (e.g. CARDS.dll, MFC42u.dll, MSPDB40.dll, GUTILS.dll) */
        Axp32Mod = LoadAxp32Dll(DllName);
        if (!Axp32Mod)
            NativeMod = LoadLibraryA(MappedName);

        while (Ilt[Count]) Count++;
        if (Count)
        {
            VirtualProtect(Iat, Count * sizeof(ULONG), PAGE_EXECUTE_READWRITE, &OldProt);
            for (ULONG i = 0; i < Count; i++)
            {
                ULONG Entry = Ilt[i];
                if (Axp32Mod)
                {
                    ULONG ExpAddr = (Entry & IMAGE_ORDINAL_FLAG32)
                        ? FindAxp32Export(Axp32Mod, NULL, (WORD)(Entry & 0xFFFF))
                        : FindAxp32Export(Axp32Mod, (LPCSTR)((PIMAGE_IMPORT_BY_NAME)(Base + Entry))->Name, 0);
                    Iat[i] = ExpAddr ? ExpAddr : EmitTrampoline(axp32_noop0);
                }
                else if (Entry & IMAGE_ORDINAL_FLAG32)
                {
                    Iat[i] = ResolveAxp32Import(DllName, NativeMod, NULL, (WORD)(Entry & 0xFFFF));
                }
                else
                {
                    PIMAGE_IMPORT_BY_NAME ByName = (PIMAGE_IMPORT_BY_NAME)(Base + Entry);
                    Iat[i] = ResolveAxp32Import(DllName, NativeMod, (LPCSTR)ByName->Name, 0);
                }
            }
            VirtualProtect(Iat, Count * sizeof(ULONG), OldProt, &OldProt);
        }
        Desc++;
    }

    /* Make .rsrc writable for legacy NT 4.0 apps (e.g. winmine.exe) that patch DIB palettes in-place */
    {
        IMAGE_DATA_DIRECTORY RsrcDir =
            (Nt32->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
                ? Nt64->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE]
                : Nt32->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE];
        if (RsrcDir.VirtualAddress && RsrcDir.Size)
        {
            DWORD OldP = 0;
            VirtualProtect((PVOID)(Base + RsrcDir.VirtualAddress), RsrcDir.Size, PAGE_READWRITE, &OldP);
        }
    }

    /* Flush Alpha I-cache so all newly emitted 24-byte trampolines are visible */
    __asm__ __volatile__("call_pal 0x86" ::: "memory");
    return TRUE;
}

extern void Axp32JumpToEntry(ULONG_PTR EntryPoint, ULONG_PTR Stack32) __attribute__((noreturn));
__asm__(
    ".text\n\t"
    ".align 4\n\t"
    ".globl Axp32JumpToEntry\n"
    "Axp32JumpToEntry:\n\t"
    "mov $17, $30\n\t"      /* SP = Stack32 (low-2 GB 32-bit stack) */
    "mov $16, $27\n\t"      /* PV = EntryPoint */
    "jsr $26, ($27)\n\t"    /* Call AXP32 entry point natively! */
    "mov $0, $16\n\t"
    "bsr $26, Axp32ExitAfterReturn\n\t"
);

void Axp32ExitAfterReturn(UINT Code)
{
    ExitProcess(Code);
}

static AlphaPsehRegistration g_Axp32DiagReg;
static long Axp32DiagFilter(struct _EXCEPTION_POINTERS *Ep, int Unused)
{
    (void)Unused;
    if (Ep && Ep->ExceptionRecord && Ep->ContextRecord)
    {
        PEXCEPTION_RECORD er = Ep->ExceptionRecord;
        PCONTEXT cx = Ep->ContextRecord;
        /* Emulate NT 4.0 Alpha PAL_rdteb (call_pal 0xab) -> return 32-bit TEB32 in v0 */
        if (er->ExceptionCode == STATUS_ILLEGAL_INSTRUCTION &&
            er->ExceptionAddress &&
            *(const ULONG *)er->ExceptionAddress == 0x000000ABu &&
            g_Teb32Addr)
        {
            cx->IntV0 = (ULONG64)GetCurrentAxp32Teb();
            cx->Fir = (ULONG64)(ULONG_PTR)er->ExceptionAddress + 4;
            return -1; /* EXCEPTION_CONTINUE_EXECUTION */
        }
        DbgPrint("WOW64AXP32 EXC: code=0x%08lx addr=%p fir=%p ra=%p sp=%p a0=%p a1=%p a2=%p info0=%p info1=%p\n",
                 er->ExceptionCode, er->ExceptionAddress,
                 (PVOID)(ULONG_PTR)cx->Fir, (PVOID)(ULONG_PTR)cx->IntRa, (PVOID)(ULONG_PTR)cx->IntSp,
                 (PVOID)(ULONG_PTR)cx->IntA0, (PVOID)(ULONG_PTR)cx->IntA1, (PVOID)(ULONG_PTR)cx->IntA2,
                 (PVOID)(ULONG_PTR)er->ExceptionInformation[0], (PVOID)(ULONG_PTR)er->ExceptionInformation[1]);
    }
    return 0;
}

static int g_VehLogCount = 0;

static LONG WINAPI Axp32VectoredHandler(struct _EXCEPTION_POINTERS *Ep)
{
    if (Ep && Ep->ExceptionRecord && Ep->ContextRecord)
    {
        PEXCEPTION_RECORD er = Ep->ExceptionRecord;
        PCONTEXT cx = Ep->ContextRecord;
        if (er->ExceptionCode == STATUS_ILLEGAL_INSTRUCTION &&
            er->ExceptionAddress &&
            *(const ULONG *)er->ExceptionAddress == 0x000000ABu &&
            g_Teb32Addr)
        {
            cx->IntV0 = (ULONG64)GetCurrentAxp32Teb();
            cx->Fir = (ULONG64)(ULONG_PTR)er->ExceptionAddress + 4;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (g_VehLogCount < 12)
        {
            g_VehLogCount++;
            DbgPrint("WOW64AXP32[VEH#%d]: code=0x%08lx addr=%p fir=%p ra=%p sp=%p info0=%p info1=%p\n",
                     g_VehLogCount, er->ExceptionCode, er->ExceptionAddress,
                     (PVOID)(ULONG_PTR)cx->Fir, (PVOID)(ULONG_PTR)cx->IntRa, (PVOID)(ULONG_PTR)cx->IntSp,
                     er->NumberParameters > 0 ? (PVOID)er->ExceptionInformation[0] : NULL,
                     er->NumberParameters > 1 ? (PVOID)er->ExceptionInformation[1] : NULL);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG g_Axp32Initialized = 0;

VOID WINAPI Wow64Axp32LdrpInitialize(PCONTEXT Context)
{
    PPEB Peb = NtCurrentPeb();
    PTEB Teb = NtCurrentTeb();
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS32 Nt;
    ULONG_PTR EntryPoint;
    ULONG_PTR Stack32;
    PVOID HeapMem;

    /* Secondary/worker threads: install per-thread PAL_rdteb handler and return
     * so ntdll's NtContinue(Context) runs the thread's actual start routine! */
    if (InterlockedCompareExchange(&g_Axp32Initialized, 1, 0) != 0)
    {
        AlphaPsehRegistration *Reg = (AlphaPsehRegistration *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(AlphaPsehRegistration));
        if (Reg)
        {
            Reg->Previous = (AlphaPsehRegistration *)Teb->NtTib.ExceptionList;
            Reg->Callback = (uintptr_t)Axp32DiagFilter;
            Reg->Target = (uintptr_t)Axp32DiagFilter;
            Reg->Active = 1;
            Teb->NtTib.ExceptionList = (PVOID)Reg;
        }
        return;
    }

    (void)Context;

    g_ImageBase = (ULONG_PTR)Peb->ImageBaseAddress;
    Dos = (PIMAGE_DOS_HEADER)g_ImageBase;
    Nt = (PIMAGE_NT_HEADERS32)(g_ImageBase + Dos->e_lfanew);
    EntryPoint = g_ImageBase + Nt->OptionalHeader.AddressOfEntryPoint;

    /* Allocate low-2 GB trampoline pool, data pool, and 32 MB heap */
    g_TrampBase = (ULONG_PTR)AllocLowRegion(0x10000000, 0x200000, PAGE_EXECUTE_READWRITE);
    g_TrampCursor = g_TrampBase;
    g_TrampLimit = g_TrampBase + 0x200000;

    g_DataBase = (ULONG_PTR)AllocLowRegion(0x14000000, 0x200000, PAGE_READWRITE);
    g_DataCursor = g_DataBase;
    g_DataLimit = g_DataBase + 0x200000;

    HeapMem = AllocLowRegion(0x20000000, 0x8000000, PAGE_EXECUTE_READWRITE);
    g_LowHeapBase = (ULONG)(ULONG_PTR)HeapMem;
    g_LowHeapEnd = g_LowHeapBase + 0x8000000u;
    g_LowHeap = RtlCreateHeap(0, HeapMem, 0x8000000, 0x100000, NULL, NULL);

    /* Cache low-2 GB command lines and MSVCRT data cells */
    g_CmdLineA32 = DupLowStringA(GetCommandLineA());
    g_CmdLineW32 = DupLowStringW(GetCommandLineW());
    g_FmodeAddr = AllocLowData(4, 4);
    g_CommodeAddr = AllocLowData(4, 4);
    g_AcmdlnAddr = AllocLowData(4, 4);
    g_WcmdlnAddr = AllocLowData(4, 4);
    g_InitenvAddr = AllocLowData(4, 4);
    g_ArgcAddr = AllocLowData(4, 4);
    g_WargvAddr = AllocLowData(4, 4);
    g_MbCurMaxAddr = AllocLowData(4, 4);
    g_Iob32Addr = AllocLowData(96, 16);
    if (g_AcmdlnAddr) *(ULONG *)(ULONG_PTR)g_AcmdlnAddr = g_CmdLineA32;
    if (g_WcmdlnAddr) *(ULONG *)(ULONG_PTR)g_WcmdlnAddr = g_CmdLineW32;
    if (g_MbCurMaxAddr) *(int *)(ULONG_PTR)g_MbCurMaxAddr = 1;

    /* Allocate low-2 GB TEB32 and TLS pointer array for PAL_rdteb (call_pal 0xab) */
    g_Axp32TebTlsSlot = TlsAlloc();
    g_Teb32Addr = AllocLowData(4096, 16);
    g_Peb32Addr = AllocLowData(4096, 16);
    g_ProcParams32Addr = AllocLowData(4096, 16);
    if (g_Peb32Addr && g_ProcParams32Addr)
    {
        *(ULONG *)(ULONG_PTR)(g_Peb32Addr + 0x08) = (ULONG)g_ImageBase;
        *(ULONG *)(ULONG_PTR)(g_Peb32Addr + 0x10) = g_ProcParams32Addr;
        *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x00) = 4096;
        *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x04) = 4096;
        *(ULONG *)(ULONG_PTR)(g_ProcParams32Addr + 0x10) = 0x100;
    }
    g_TlsArray32 = (ULONG *)(ULONG_PTR)AllocLowData(64 * sizeof(ULONG), 16);
    if (g_Teb32Addr && g_TlsArray32)
    {
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0x18) = g_Teb32Addr;              /* NtTib.Self */
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0x20) = GetCurrentProcessId();    /* ClientId.UniqueProcess */
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0x24) = GetCurrentThreadId();     /* ClientId.UniqueThread */
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0x2C) = (ULONG)(ULONG_PTR)g_TlsArray32; /* ThreadLocalStoragePointer */
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0x30) = g_Peb32Addr;              /* ProcessEnvironmentBlock */
        /* TEB32->StaticUnicodeString (+0xBF8) -> StaticUnicodeBuffer (+0xC00, 261 WCHARs) */
        *(USHORT *)(ULONG_PTR)(g_Teb32Addr + 0xBF8) = 0;
        *(USHORT *)(ULONG_PTR)(g_Teb32Addr + 0xBFA) = 261 * sizeof(WCHAR);
        *(ULONG *)(ULONG_PTR)(g_Teb32Addr + 0xBFC) = g_Teb32Addr + 0xC00;
        if (g_Axp32TebTlsSlot != TLS_OUT_OF_INDEXES)
            TlsSetValue(g_Axp32TebTlsSlot, (LPVOID)(ULONG_PTR)g_Teb32Addr);
    }
    InitAxp32TlsForImage(g_ImageBase);
    RtlAddVectoredExceptionHandler(1, Axp32VectoredHandler);

    /* Register diagnostic exception tracer & PAL_rdteb handler before running any AXP32 code */
    RtlZeroMemory(&g_Axp32DiagReg, sizeof(g_Axp32DiagReg));
    g_Axp32DiagReg.Previous = (AlphaPsehRegistration *)Teb->NtTib.ExceptionList;
    g_Axp32DiagReg.Callback = (uintptr_t)Axp32DiagFilter;
    g_Axp32DiagReg.Target = (uintptr_t)Axp32DiagFilter;
    g_Axp32DiagReg.Active = 1;
    Teb->NtTib.ExceptionList = (PVOID)&g_Axp32DiagReg;

    /* Bind PE32 imports with 24-byte native Alpha trampolines */
    BindPe32Imports(g_ImageBase);

    /* Use low-2 GB 32-bit stack */
    Stack32 = (ULONG_PTR)AllocLowRegion(0x16000000, 0x100000, PAGE_READWRITE) + 0x100000 - 0x100;
    if (Teb->WowTebOffset)
    {
        PTEB32 Teb32 = (PTEB32)((PUCHAR)Teb + Teb->WowTebOffset);
        if (Teb32->NtTib.StackBase && Teb32->NtTib.StackBase < 0x7FFF0000u)
            Stack32 = ((ULONG_PTR)Teb32->NtTib.StackBase - 0x100) & ~15ULL;
    }

    /* Call AXP32 entry point natively */
    Axp32JumpToEntry(EntryPoint, Stack32);
}
