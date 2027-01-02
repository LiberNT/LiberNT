/*
 * PROJECT:     LiberNT Alpha64 Direct Win16->Win64 Subsystem (wow16to64.dll)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Stage 3 minimal-triad Win16 (KRNL386 / USER / GDI) thunk engine:
 *              - Sentinel-safe 4-byte-aligned 16<->64 handle table (idx >= 16)
 *              - Pre-assembled .text WNDPROC stub pool (32 slots, zero runtime imb)
 *              - Bidirectional W64Dispatch (16->64) and Wow16Callback16Ex (64->16)
 *              - 16-bit NE loader + built-in 16-bit Win16 GUI self-test
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <ndk/ntndk.h>
#include <stdio.h>
#include <string.h>
#include "wow16to64.h"

typedef struct _WOW16_CB_FRAME
{
    UINT   Msg;
    LPARAM LParam64;
} WOW16_CB_FRAME;

static WOW16_CONTEXT g_Wow;
static WOW16_CB_FRAME g_CbStack[16];
static int g_CbDepth = 0;

/* -------------------------------------------------------------------------
 * Sentinel-Safe 16-bit <-> 64-bit Handle Table (idx 0..15 reserved!)
 * ------------------------------------------------------------------------- */
static USHORT Wow16Map64To16(HANDLE h64)
{
    if (!h64) return 0;
    /* Check existing mapping first */
    for (USHORT i = WOW16_HANDLE_MIN_IDX; i < WOW16_HANDLE_MAX_IDX; i++)
    {
        if (g_Wow.H16To64[i] == h64)
            return (USHORT)(i << 2);
    }
    /* Allocate next free slot (defensively clamp to sentinel-free range) */
    if (g_Wow.NextHandleIdx < WOW16_HANDLE_MIN_IDX || g_Wow.NextHandleIdx >= WOW16_HANDLE_MAX_IDX)
        g_Wow.NextHandleIdx = WOW16_HANDLE_MIN_IDX;
    for (USHORT n = 0; n < (WOW16_HANDLE_MAX_IDX - WOW16_HANDLE_MIN_IDX); n++)
    {
        USHORT idx = g_Wow.NextHandleIdx++;
        if (g_Wow.NextHandleIdx >= WOW16_HANDLE_MAX_IDX)
            g_Wow.NextHandleIdx = WOW16_HANDLE_MIN_IDX;
        if (g_Wow.H16To64[idx] == NULL)
        {
            g_Wow.H16To64[idx] = h64;
            return (USHORT)(idx << 2);
        }
    }
    return 0;
}

static HANDLE Wow16Map16To64Hwnd(USHORT h16)
{
    if (h16 == 0) return NULL;
    if (h16 == 1) return HWND_BOTTOM;
    if (h16 == 0xFFFF) return HWND_TOPMOST;
    if (h16 == 0xFFFE) return HWND_NOTOPMOST;
    if (h16 < (WOW16_HANDLE_MIN_IDX << 2) || (h16 & 3) != 0) return NULL;
    USHORT idx = h16 >> 2;
    return (idx < WOW16_HANDLE_MAX_IDX) ? g_Wow.H16To64[idx] : NULL;
}

static HANDLE Wow16Map16To64Gdi(USHORT h16)
{
    if (h16 == 0) return NULL;
    /* COLOR_* + 1 pseudo-brushes (1..30) */
    if (h16 < (WOW16_HANDLE_MIN_IDX << 2))
        return (HANDLE)(ULONG_PTR)h16;
    if ((h16 & 3) != 0) return NULL;
    USHORT idx = h16 >> 2;
    return (idx < WOW16_HANDLE_MAX_IDX) ? g_Wow.H16To64[idx] : NULL;
}

/* Read 16-bit guest far pointer (seg:off) -> host pointer in GuestBase */
static PVOID Wow16SegPtr(USHORT Seg, USHORT Off)
{
    if (!Seg && !Off) return NULL;
    ULONG phys = ((ULONG)Seg << 4) + Off;
    if (!g_Wow.Engine || phys >= g_Wow.Engine->Sas.GuestSize) return NULL;
    return g_Wow.Engine->Sas.GuestBase + phys;
}

static USHORT Wow16PopWord(PFAST486_STATE Cpu, USHORT StackOff)
{
    ULONG addr = Cpu->SegmentRegs[FAST486_REG_SS].Base +
                 ((Cpu->GeneralRegs[FAST486_REG_ESP].LowWord + StackOff) & 0xFFFF);
    USHORT v = 0;
    X86JitSasRead(&g_Wow.Engine->Sas, addr, &v, 2);
    return v;
}

static ULONG Wow16PopDword(PFAST486_STATE Cpu, USHORT StackOff)
{
    USHORT lo = Wow16PopWord(Cpu, StackOff);
    USHORT hi = Wow16PopWord(Cpu, (USHORT)(StackOff + 2));
    return ((ULONG)hi << 16) | lo;
}

/* -------------------------------------------------------------------------
 * Pre-Assembled Static .text WNDPROC Stub Pool (32 slots, zero runtime imb!)
 * ------------------------------------------------------------------------- */
static LRESULT CALLBACK Wow16CommonWndProc(int Slot, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Slot < 0 || Slot >= WOW16_MAX_WNDPROCS || !g_Wow.WndProcs[Slot].InUse)
        return DefWindowProcA(hWnd, Msg, wParam, lParam);
    return Wow16Callback16Ex(g_Wow.WndProcs[Slot].Cs16, g_Wow.WndProcs[Slot].Ip16,
                             hWnd, Msg, wParam, lParam);
}

#define DEF_WNDPROC_STUB(N) \
    static LRESULT CALLBACK Wow16WndProcStub_##N(HWND h, UINT m, WPARAM w, LPARAM l) \
    { return Wow16CommonWndProc(N, h, m, w, l); }

DEF_WNDPROC_STUB(0)  DEF_WNDPROC_STUB(1)  DEF_WNDPROC_STUB(2)  DEF_WNDPROC_STUB(3)
DEF_WNDPROC_STUB(4)  DEF_WNDPROC_STUB(5)  DEF_WNDPROC_STUB(6)  DEF_WNDPROC_STUB(7)
DEF_WNDPROC_STUB(8)  DEF_WNDPROC_STUB(9)  DEF_WNDPROC_STUB(10) DEF_WNDPROC_STUB(11)
DEF_WNDPROC_STUB(12) DEF_WNDPROC_STUB(13) DEF_WNDPROC_STUB(14) DEF_WNDPROC_STUB(15)

static const WNDPROC g_WndProcStubs[16] = {
    Wow16WndProcStub_0,  Wow16WndProcStub_1,  Wow16WndProcStub_2,  Wow16WndProcStub_3,
    Wow16WndProcStub_4,  Wow16WndProcStub_5,  Wow16WndProcStub_6,  Wow16WndProcStub_7,
    Wow16WndProcStub_8,  Wow16WndProcStub_9,  Wow16WndProcStub_10, Wow16WndProcStub_11,
    Wow16WndProcStub_12, Wow16WndProcStub_13, Wow16WndProcStub_14, Wow16WndProcStub_15
};

#define WOW16_WM_CTLCOLOR  0x0019
#define WOW16_BOUNCE_SEG   0x8900 /* 4 KB guest bounce buffer for WM_SETTEXT/GETTEXT */
#define WOW16_MAX_FILES    32
#define WOW16_MAX_GBLKS    64

typedef struct _WOW16_GBLK
{
    BOOLEAN InUse;
    USHORT  Seg;
    ULONG   Size;
} WOW16_GBLK;

static HANDLE     g_WowFiles[WOW16_MAX_FILES];
static WOW16_GBLK g_WowGblks[WOW16_MAX_GBLKS];
static USHORT     g_NextGblkSeg = 0x5000;

static VOID Wow16FreeHandle16(USHORT h16)
{
    if (h16 >= (WOW16_HANDLE_MIN_IDX << 2) && (h16 & 3) == 0)
    {
        USHORT idx = h16 >> 2;
        if (idx < WOW16_HANDLE_MAX_IDX)
            g_Wow.H16To64[idx] = NULL;
    }
}

/* Bidirectional Win16 <-> Win64 Message Translation */
BOOL WINAPI Wow16TranslateMsg64To16(UINT Msg64, WPARAM WParam64, LPARAM LParam64, PWOW16_MSG_THUNK Out)
{
    if (!Out) return FALSE;
    Out->Msg64    = Msg64;
    Out->WParam64 = WParam64;
    Out->LParam64 = LParam64;
    Out->Msg16    = (USHORT)Msg64;
    Out->WParam16 = (USHORT)WParam64;
    Out->LParam16 = (ULONG)LParam64;

    if (Msg64 == WM_COMMAND)
    {
        /* Win64: wParam = MAKEWPARAM(id, code), lParam = hwndCtl
         * Win16: wParam = id, lParam = MAKELONG(hwndCtl16, code) */
        USHORT hCtl16 = Wow16Map64To16((HANDLE)LParam64);
        Out->WParam16 = LOWORD(WParam64);
        Out->LParam16 = ((ULONG)HIWORD(WParam64) << 16) | hCtl16;
    }
    else if (Msg64 >= WM_CTLCOLORMSGBOX && Msg64 <= WM_CTLCOLORSTATIC)
    {
        /* Win64: 0x0132..0x0138, wParam = hdc, lParam = hwndCtl
         * Win16: WM_CTLCOLOR (0x0019), wParam = hdc16, lParam = MAKELONG(hwndCtl16, type) */
        USHORT hdc16  = Wow16Map64To16((HANDLE)WParam64);
        USHORT hCtl16 = Wow16Map64To16((HANDLE)LParam64);
        USHORT ctype  = (USHORT)(Msg64 - WM_CTLCOLORMSGBOX);
        Out->Msg16    = WOW16_WM_CTLCOLOR;
        Out->WParam16 = hdc16;
        Out->LParam16 = ((ULONG)ctype << 16) | hCtl16;
    }
    else if (Msg64 == WM_HSCROLL || Msg64 == WM_VSCROLL)
    {
        /* Win64: wParam = MAKEWPARAM(code, pos), lParam = hwndCtl
         * Win16: wParam = code, lParam = MAKELONG(pos, hwndCtl16) */
        USHORT hCtl16 = Wow16Map64To16((HANDLE)LParam64);
        Out->WParam16 = LOWORD(WParam64);
        Out->LParam16 = ((ULONG)hCtl16 << 16) | HIWORD(WParam64);
    }
    else if ((Msg64 == WM_SETTEXT || Msg64 == LB_ADDSTRING || Msg64 == CB_ADDSTRING) &&
             LParam64 != 0 && g_Wow.Engine != NULL)
    {
        LPCSTR s = (LPCSTR)LParam64;
        SIZE_T len = strlen(s) + 1;
        if (len > 4095) len = 4095;
        X86JitPrepareGuestWrite(g_Wow.Engine, (ULONG)WOW16_BOUNCE_SEG << 4, (ULONG)len);
        X86JitSasWrite(g_Wow.Engine, (ULONG)WOW16_BOUNCE_SEG << 4, s, (ULONG)len);
        Out->LParam16 = ((ULONG)WOW16_BOUNCE_SEG << 16);
    }
    return TRUE;
}

BOOL WINAPI Wow16TranslateMsg16To64(USHORT Msg16, USHORT WParam16, ULONG LParam16, PWOW16_MSG_THUNK Out)
{
    if (!Out) return FALSE;
    Out->Msg16    = Msg16;
    Out->WParam16 = WParam16;
    Out->LParam16 = LParam16;
    Out->Msg64    = Msg16;
    Out->WParam64 = WParam16;
    Out->LParam64 = (LPARAM)LParam16;

    if (Msg16 == WM_COMMAND)
    {
        USHORT hCtl16 = (USHORT)(LParam16 & 0xFFFF);
        USHORT code   = (USHORT)(LParam16 >> 16);
        Out->WParam64 = MAKEWPARAM(WParam16, code);
        Out->LParam64 = (LPARAM)Wow16Map16To64Hwnd(hCtl16);
    }
    else if (Msg16 == WOW16_WM_CTLCOLOR)
    {
        USHORT hCtl16 = (USHORT)(LParam16 & 0xFFFF);
        USHORT ctype  = (USHORT)(LParam16 >> 16);
        if (ctype > 6) ctype = 6;
        Out->Msg64    = WM_CTLCOLORMSGBOX + ctype;
        Out->WParam64 = (WPARAM)Wow16Map16To64Gdi(WParam16);
        Out->LParam64 = (LPARAM)Wow16Map16To64Hwnd(hCtl16);
    }
    else if (Msg16 == WM_HSCROLL || Msg16 == WM_VSCROLL)
    {
        USHORT pos    = (USHORT)(LParam16 & 0xFFFF);
        USHORT hCtl16 = (USHORT)(LParam16 >> 16);
        Out->WParam64 = MAKEWPARAM(WParam16, pos);
        Out->LParam64 = (LPARAM)Wow16Map16To64Hwnd(hCtl16);
    }
    else if (Msg16 == WM_SETTEXT || Msg16 == LB_ADDSTRING || Msg16 == CB_ADDSTRING)
    {
        PVOID p = Wow16SegPtr((USHORT)(LParam16 >> 16), (USHORT)LParam16);
        Out->LParam64 = (LPARAM)p;
    }
    else if (Msg16 == WM_GETTEXT)
    {
        USHORT seg = (USHORT)(LParam16 >> 16), off = (USHORT)LParam16;
        PVOID p = Wow16SegPtr(seg, off);
        if (p && g_Wow.Engine && WParam16 > 0)
            X86JitPrepareGuestWrite(g_Wow.Engine, ((ULONG)seg << 4) + off, WParam16);
        Out->LParam64 = (LPARAM)p;
    }
    return TRUE;
}

/* -------------------------------------------------------------------------
 * 64 -> 16 Callback Re-Entry (WOWCallback16Ex)
 * ------------------------------------------------------------------------- */
LRESULT WINAPI Wow16Callback16Ex(USHORT Cs16, USHORT Ip16, HWND hWnd64, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    PX86JIT_ENGINE eng = g_Wow.Engine;
    if (!eng) return DefWindowProcA(hWnd64, Msg, wParam, lParam);

    PFAST486_STATE cpu = &eng->Cpu;
    FAST486_STATE saved = *cpu;
    BOOLEAN savedRun = eng->Running;
    USHORT hWnd16 = Wow16Map64To16(hWnd64);
    WOW16_MSG_THUNK mt;
    Wow16TranslateMsg64To16(Msg, wParam, lParam, &mt);
    USHORT wParam16 = mt.WParam16;
    ULONG  lParam32 = mt.LParam16;

    /* Push Pascal args: hWnd16, Msg16, wParam16, lParam32 + Far Return E000:0000 (BOP 0xFE) */
    USHORT sp = cpu->GeneralRegs[FAST486_REG_ESP].LowWord;
    ULONG ssBase = cpu->SegmentRegs[FAST486_REG_SS].Base;
    USHORT frame[7] = {
        WOW16_UNSIM_OFF,         /* return IP */
        WOW16_THUNK_SEG,         /* return CS */
        (USHORT)(lParam32 & 0xFFFF),
        (USHORT)(lParam32 >> 16),
        wParam16,
        mt.Msg16,
        hWnd16
    };
    sp = (USHORT)(sp - sizeof(frame));
    X86JitPrepareGuestWrite(eng, ssBase + sp, sizeof(frame));
    X86JitSasWrite(eng, ssBase + sp, frame, sizeof(frame));

    cpu->GeneralRegs[FAST486_REG_ESP].LowWord = sp;
    Fast486ExecuteAt(cpu, Cs16, Ip16);

    g_Wow.CallbackCalls++;
    if (g_CbDepth < 16)
    {
        g_CbStack[g_CbDepth].Msg = Msg;
        g_CbStack[g_CbDepth].LParam64 = lParam;
    }
    g_CbDepth++;
    X86JitRun(eng, 500000ULL);
    g_CbDepth--;

    LRESULT res = (LRESULT)(LONG)(((ULONG)cpu->GeneralRegs[FAST486_REG_EDX].LowWord << 16) |
                                   cpu->GeneralRegs[FAST486_REG_EAX].LowWord);

    /* Restore outer CPU state */
    *cpu = saved;
    eng->Running = savedRun;
    return res;
}

/* -------------------------------------------------------------------------
 * 16 -> 64 Minimal-Triad Thunk Dispatcher (W64Dispatch)
 * Pascal calling convention: [SP+0]=retIP, [SP+2]=retCS, [SP+4]=lastArg...
 * ------------------------------------------------------------------------- */
static VOID Wow16SetRet32(PFAST486_STATE Cpu, ULONG Val)
{
    Cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)(Val & 0xFFFF);
    Cpu->GeneralRegs[FAST486_REG_EDX].LowWord = (USHORT)(Val >> 16);
}

VOID WINAPI Wow16DispatchBop(PX86JIT_ENGINE Engine)
{
    PFAST486_STATE cpu = &Engine->Cpu;
    ULONG csBase = cpu->SegmentRegs[FAST486_REG_CS].Base;
    USHORT ip = cpu->InstPtr.LowWord;
    UCHAR hdr[3] = {0, 0, 0};

    X86JitSasRead(&Engine->Sas, csBase + ip, hdr, 3);
    cpu->InstPtr.LowWord = (USHORT)(ip + 3);

    UCHAR modId = hdr[0];
    USHORT ord  = (USHORT)(hdr[1] | ((USHORT)hdr[2] << 8));
    g_Wow.ThunkCalls++;

    /* USER.EXE core GUI thunks */
    if (modId == WOW16_MOD_USER)
    {
        switch (ord)
        {
            case 1: /* MessageBox(hWnd, lpText, lpCaption, uType) [12 bytes] */
            {
                USHORT uType = Wow16PopWord(cpu, 4);
                ULONG  lpCap = Wow16PopDword(cpu, 6);
                ULONG  lpTxt = Wow16PopDword(cpu, 10);
                USHORT hWnd16 = Wow16PopWord(cpu, 14);
                LPCSTR txt = (LPCSTR)Wow16SegPtr((USHORT)(lpTxt >> 16), (USHORT)lpTxt);
                LPCSTR cap = (LPCSTR)Wow16SegPtr((USHORT)(lpCap >> 16), (USHORT)lpCap);
                int r = MessageBoxA((HWND)Wow16Map16To64Hwnd(hWnd16), txt ? txt : "", cap ? cap : "Win16", uType);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 57: /* RegisterClass(lpWndClass16) [4 bytes] */
            {
                ULONG lpWc = Wow16PopDword(cpu, 4);
                PUCHAR wc16 = (PUCHAR)Wow16SegPtr((USHORT)(lpWc >> 16), (USHORT)lpWc);
                USHORT atom = 0;
                if (wc16)
                {
                    /* Win16 WNDCLASS (26 bytes):
                     * +0: style(2), +2: lpfnWndProc(4), +6: cbClsExtra(2), +8: cbWndExtra(2),
                     * +10: hInstance(2), +12: hIcon(2), +14: hCursor(2), +16: hbrBackground(2),
                     * +18: lpszMenuName(4), +22: lpszClassName(4) */
                    USHORT style = *(USHORT *)(wc16 + 0);
                    USHORT wpOff = *(USHORT *)(wc16 + 2);
                    USHORT wpSeg = *(USHORT *)(wc16 + 4);
                    USHORT hbr16 = *(USHORT *)(wc16 + 16);
                    USHORT cnOff = *(USHORT *)(wc16 + 22);
                    USHORT cnSeg = *(USHORT *)(wc16 + 24);
                    LPCSTR clsName = (LPCSTR)Wow16SegPtr(cnSeg, cnOff);

                    int slot = -1;
                    for (int i = 0; i < 16; i++)
                        if (!g_Wow.WndProcs[i].InUse) { slot = i; break; }

                    if (slot >= 0 && clsName)
                    {
                        g_Wow.WndProcs[slot].InUse = TRUE;
                        g_Wow.WndProcs[slot].Cs16  = wpSeg;
                        g_Wow.WndProcs[slot].Ip16  = wpOff;
                        strncpy(g_Wow.WndProcs[slot].ClassName, clsName, 63);

                        WNDCLASSA wc64;
                        memset(&wc64, 0, sizeof(wc64));
                        wc64.style         = style;
                        wc64.lpfnWndProc   = g_WndProcStubs[slot];
                        wc64.hInstance     = GetModuleHandleA(NULL);
                        wc64.hIcon         = LoadIconA(NULL, IDI_APPLICATION);
                        wc64.hCursor       = LoadCursorA(NULL, IDC_ARROW);
                        wc64.hbrBackground = hbr16 ? (HBRUSH)Wow16Map16To64Gdi(hbr16) : (HBRUSH)(COLOR_WINDOW + 1);
                        wc64.lpszClassName = clsName;
                        atom = RegisterClassA(&wc64);
                        DbgPrint("WOW16: RegisterClass('%s', wndproc=%04X:%04X) -> atom=0x%04X (slot=%d)\n",
                                 clsName, wpSeg, wpOff, atom, slot);
                    }
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = atom;
                break;
            }
            case 41: /* CreateWindow(cls, title, style32, x, y, w, h, parent, menu, inst, param) [30 bytes] */
            {
                /* Pascal order: first arg at highest SP offset (+4 + 26 = +30) */
                /* +4: param(4), +8: inst(2), +10: menu(2), +12: parent(2),
                 * +14: h(2), +16: w(2), +18: y(2), +20: x(2), +22: style(4),
                 * +26: title(4), +30: cls(4) */
                SHORT  h = (SHORT)Wow16PopWord(cpu, 14);
                SHORT  w = (SHORT)Wow16PopWord(cpu, 16);
                SHORT  y = (SHORT)Wow16PopWord(cpu, 18);
                SHORT  x = (SHORT)Wow16PopWord(cpu, 20);
                ULONG  style = Wow16PopDword(cpu, 22);
                ULONG  lpTitle = Wow16PopDword(cpu, 26);
                ULONG  lpCls   = Wow16PopDword(cpu, 30);
                LPCSTR cls   = (LPCSTR)Wow16SegPtr((USHORT)(lpCls >> 16), (USHORT)lpCls);
                LPCSTR title = (LPCSTR)Wow16SegPtr((USHORT)(lpTitle >> 16), (USHORT)lpTitle);
                int rx = (x == (SHORT)0x8000) ? CW_USEDEFAULT : x;
                int ry = (y == (SHORT)0x8000) ? CW_USEDEFAULT : y;
                int rw = (w == (SHORT)0x8000) ? 560 : w;
                int rh = (h == (SHORT)0x8000) ? 300 : h;
                HWND h64 = CreateWindowExA(0, cls ? cls : "STATIC", title ? title : "Win16",
                                           style, rx, ry, rw, rh, NULL, NULL,
                                           GetModuleHandleA(NULL), NULL);
                USHORT h16 = Wow16Map64To16(h64);
                DbgPrint("WOW16: CreateWindow('%s', '%s') -> HWND64=%p HWND16=0x%04X\n",
                         cls ? cls : "", title ? title : "", h64, h16);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = h16;
                break;
            }
            case 42: /* ShowWindow(hWnd, nCmdShow) [4 bytes] */
            {
                USHORT cmd = Wow16PopWord(cpu, 4);
                USHORT h16 = Wow16PopWord(cpu, 6);
                BOOL r = ShowWindow((HWND)Wow16Map16To64Hwnd(h16), cmd);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 124: /* UpdateWindow(hWnd) [2 bytes] */
            {
                USHORT h16 = Wow16PopWord(cpu, 4);
                UpdateWindow((HWND)Wow16Map16To64Hwnd(h16));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            }
            case 107: /* DefWindowProc(hWnd, msg, wParam, lParam) [10 bytes] */
            {
                ULONG  lp  = Wow16PopDword(cpu, 4);
                USHORT wp  = Wow16PopWord(cpu, 8);
                USHORT msg = Wow16PopWord(cpu, 10);
                USHORT h16 = Wow16PopWord(cpu, 12);
                LPARAM lp64 = (LPARAM)lp;
                if (g_CbDepth > 0 && g_CbDepth <= 16 &&
                    g_CbStack[g_CbDepth - 1].Msg == msg &&
                    (ULONG)g_CbStack[g_CbDepth - 1].LParam64 == lp)
                {
                    lp64 = g_CbStack[g_CbDepth - 1].LParam64;
                }
                LRESULT r = DefWindowProcA((HWND)Wow16Map16To64Hwnd(h16), msg, wp, lp64);
                Wow16SetRet32(cpu, (ULONG)r);
                break;
            }
            case 39: /* BeginPaint(hWnd, lpPaint16) [6 bytes] */
            {
                ULONG  lpPs = Wow16PopDword(cpu, 4);
                USHORT h16  = Wow16PopWord(cpu, 8);
                HWND h64 = (HWND)Wow16Map16To64Hwnd(h16);
                PAINTSTRUCT ps64;
                HDC hdc64 = BeginPaint(h64, &ps64);
                USHORT hdc16 = Wow16Map64To16(hdc64);
                PUCHAR ps16 = (PUCHAR)Wow16SegPtr((USHORT)(lpPs >> 16), (USHORT)lpPs);
                if (ps16)
                {
                    memset(ps16, 0, 32);
                    *(USHORT *)(ps16 + 0)  = hdc16;
                    *(USHORT *)(ps16 + 2)  = (USHORT)ps64.fErase;
                    *(SHORT  *)(ps16 + 4)  = (SHORT)ps64.rcPaint.left;
                    *(SHORT  *)(ps16 + 6)  = (SHORT)ps64.rcPaint.top;
                    *(SHORT  *)(ps16 + 8)  = (SHORT)ps64.rcPaint.right;
                    *(SHORT  *)(ps16 + 10) = (SHORT)ps64.rcPaint.bottom;
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = hdc16;
                break;
            }
            case 40: /* EndPaint(hWnd, lpPaint16) [6 bytes] */
            {
                ULONG  lpPs = Wow16PopDword(cpu, 4);
                USHORT h16  = Wow16PopWord(cpu, 8);
                HWND h64 = (HWND)Wow16Map16To64Hwnd(h16);
                PUCHAR ps16 = (PUCHAR)Wow16SegPtr((USHORT)(lpPs >> 16), (USHORT)lpPs);
                PAINTSTRUCT ps64;
                memset(&ps64, 0, sizeof(ps64));
                if (ps16) ps64.hdc = (HDC)Wow16Map16To64Gdi(*(USHORT *)(ps16 + 0));
                EndPaint(h64, &ps64);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            }
            case 6: /* PostQuitMessage(nExitCode) [2 bytes] */
                PostQuitMessage((int)(SHORT)Wow16PopWord(cpu, 4));
                break;
            case 5: /* InitApp(hInstance) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            case 137: /* OpenClipboard(hWnd) [2 bytes] */
            {
                USHORT h16 = Wow16PopWord(cpu, 4);
                BOOL r = OpenClipboard(h16 ? (HWND)Wow16Map16To64Hwnd(h16) : NULL);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 138: /* CloseClipboard() [0 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)CloseClipboard();
                break;
            case 139: /* EmptyClipboard() [0 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)EmptyClipboard();
                break;
            case 141: /* SetClipboardData(uFormat, hMem16) [4 bytes] */
            {
                USHORT hMem16 = Wow16PopWord(cpu, 4);
                USHORT fmt    = Wow16PopWord(cpu, 6);
                HANDLE res = NULL;
                if (fmt == CF_TEXT || fmt == CF_OEMTEXT)
                {
                    LPCSTR src = (LPCSTR)Wow16SegPtr(hMem16, 0);
                    if (src)
                    {
                        SIZE_T len = strlen(src) + 1;
                        HGLOBAL h64 = GlobalAlloc(GMEM_MOVEABLE, len);
                        if (h64)
                        {
                            PVOID p = GlobalLock(h64);
                            if (p) { memcpy(p, src, len); GlobalUnlock(h64); }
                            res = SetClipboardData(fmt, h64);
                        }
                    }
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = res ? hMem16 : 0;
                break;
            }
            case 142: /* GetClipboardData(uFormat) [2 bytes] */
            {
                USHORT fmt = Wow16PopWord(cpu, 4);
                USHORT ret16 = 0;
                HANDLE h64 = GetClipboardData(fmt);
                if (h64 && (fmt == CF_TEXT || fmt == CF_OEMTEXT))
                {
                    LPCSTR p = (LPCSTR)GlobalLock(h64);
                    if (p)
                    {
                        SIZE_T len = strlen(p) + 1;
                        if (len > 4096) len = 4096;
                        USHORT clipSeg = 0x8800; /* dedicated clipboard transfer segment */
                        X86JitPrepareGuestWrite(Engine, (ULONG)clipSeg << 4, (ULONG)len);
                        X86JitSasWrite(Engine, (ULONG)clipSeg << 4, p, (ULONG)len);
                        GlobalUnlock(h64);
                        ret16 = clipSeg;
                    }
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = ret16;
                break;
            }
            case 145: /* RegisterClipboardFormat(lpName) [4 bytes] */
            {
                ULONG lp = Wow16PopDword(cpu, 4);
                LPCSTR name = (LPCSTR)Wow16SegPtr((USHORT)(lp >> 16), (USHORT)lp);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = name ? (USHORT)RegisterClipboardFormatA(name) : 0;
                break;
            }
            case 193: /* IsClipboardFormatAvailable(uFormat) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)IsClipboardFormatAvailable(Wow16PopWord(cpu, 4));
                break;
            case 22: /* SetFocus(hWnd) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(SetFocus((HWND)Wow16Map16To64Hwnd(Wow16PopWord(cpu, 4))));
                break;
            case 23: /* GetFocus() [0 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(GetFocus());
                break;
            case 32: /* GetWindowRect(hWnd, lpRect16) [6 bytes] */
            case 33: /* GetClientRect(hWnd, lpRect16) [6 bytes] */
            {
                ULONG lpRc = Wow16PopDword(cpu, 4);
                USHORT h16 = Wow16PopWord(cpu, 8);
                RECT rc = {0, 0, 0, 0};
                HWND h64 = (HWND)Wow16Map16To64Hwnd(h16);
                BOOL ok = (ord == 32) ? GetWindowRect(h64, &rc) : GetClientRect(h64, &rc);
                PUCHAR dst = (PUCHAR)Wow16SegPtr((USHORT)(lpRc >> 16), (USHORT)lpRc);
                if (ok && dst)
                {
                    SHORT r16[4] = { (SHORT)rc.left, (SHORT)rc.top, (SHORT)rc.right, (SHORT)rc.bottom };
                    X86JitPrepareGuestWrite(Engine, ((ULONG)(lpRc >> 16) << 4) + (USHORT)lpRc, sizeof(r16));
                    memcpy(dst, r16, sizeof(r16));
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            case 34: /* EnableWindow(hWnd, bEnable) [4 bytes] */
            {
                USHORT en  = Wow16PopWord(cpu, 4);
                USHORT h16 = Wow16PopWord(cpu, 6);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)EnableWindow((HWND)Wow16Map16To64Hwnd(h16), en != 0);
                break;
            }
            case 36: /* GetWindowText(hWnd, lpStr, nMax) [8 bytes] */
            {
                SHORT  nMax = (SHORT)Wow16PopWord(cpu, 4);
                ULONG  lpS  = Wow16PopDword(cpu, 6);
                USHORT h16  = Wow16PopWord(cpu, 10);
                USHORT seg  = (USHORT)(lpS >> 16), off = (USHORT)lpS;
                LPSTR  dst  = (LPSTR)Wow16SegPtr(seg, off);
                int r = 0;
                if (dst && nMax > 0)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)seg << 4) + off, (ULONG)nMax);
                    r = GetWindowTextA((HWND)Wow16Map16To64Hwnd(h16), dst, nMax);
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 37: /* SetWindowText(hWnd, lpStr) [6 bytes] */
            {
                ULONG  lpS = Wow16PopDword(cpu, 4);
                USHORT h16 = Wow16PopWord(cpu, 8);
                LPCSTR s   = (LPCSTR)Wow16SegPtr((USHORT)(lpS >> 16), (USHORT)lpS);
                SetWindowTextA((HWND)Wow16Map16To64Hwnd(h16), s ? s : "");
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            }
            case 38: /* GetWindowTextLength(hWnd) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)GetWindowTextLengthA((HWND)Wow16Map16To64Hwnd(Wow16PopWord(cpu, 4)));
                break;
            case 50: /* FindWindow(lpClass, lpTitle) [8 bytes] — aliases foreign HWND64 on demand! */
            {
                ULONG lpTitle = Wow16PopDword(cpu, 4);
                ULONG lpClass = Wow16PopDword(cpu, 8);
                LPCSTR cls   = (LPCSTR)Wow16SegPtr((USHORT)(lpClass >> 16), (USHORT)lpClass);
                LPCSTR title = (LPCSTR)Wow16SegPtr((USHORT)(lpTitle >> 16), (USHORT)lpTitle);
                HWND h64 = FindWindowA(cls, title);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(h64);
                break;
            }
            case 53: /* DestroyWindow(hWnd) [2 bytes] */
            {
                USHORT h16 = Wow16PopWord(cpu, 4);
                BOOL ok = DestroyWindow((HWND)Wow16Map16To64Hwnd(h16));
                if (ok) Wow16FreeHandle16(h16);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            case 91: /* GetDlgItem(hDlg, id) [4 bytes] */
            {
                USHORT id  = Wow16PopWord(cpu, 4);
                USHORT h16 = Wow16PopWord(cpu, 6);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(GetDlgItem((HWND)Wow16Map16To64Hwnd(h16), id));
                break;
            }
            case 92: /* SetDlgItemText(hDlg, id, lpStr) [8 bytes] */
            {
                ULONG  lpS = Wow16PopDword(cpu, 4);
                USHORT id  = Wow16PopWord(cpu, 8);
                USHORT h16 = Wow16PopWord(cpu, 10);
                LPCSTR s = (LPCSTR)Wow16SegPtr((USHORT)(lpS >> 16), (USHORT)lpS);
                SetDlgItemTextA((HWND)Wow16Map16To64Hwnd(h16), id, s ? s : "");
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            }
            case 93: /* GetDlgItemText(hDlg, id, lpStr, nMax) [10 bytes] */
            {
                USHORT nMax = Wow16PopWord(cpu, 4);
                ULONG  lpS  = Wow16PopDword(cpu, 6);
                USHORT id   = Wow16PopWord(cpu, 10);
                USHORT h16  = Wow16PopWord(cpu, 12);
                USHORT seg  = (USHORT)(lpS >> 16), off = (USHORT)lpS;
                LPSTR dst = (LPSTR)Wow16SegPtr(seg, off);
                UINT r = 0;
                if (dst && nMax > 0)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)seg << 4) + off, nMax);
                    r = GetDlgItemTextA((HWND)Wow16Map16To64Hwnd(h16), id, dst, nMax);
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 108: /* GetMessage(lpMsg16, hWnd, min, max) [10 bytes] */
            case 109: /* PeekMessage(lpMsg16, hWnd, min, max, remove) [12 bytes] */
            {
                USHORT base = (ord == 109) ? 6 : 4;
                USHORT wRemove = (ord == 109) ? Wow16PopWord(cpu, 4) : PM_REMOVE;
                USHORT wMax  = Wow16PopWord(cpu, base);
                USHORT wMin  = Wow16PopWord(cpu, (USHORT)(base + 2));
                USHORT h16   = Wow16PopWord(cpu, (USHORT)(base + 4));
                ULONG  lpMsg = Wow16PopDword(cpu, (USHORT)(base + 6));
                MSG msg64;
                BOOL ok = (ord == 108)
                    ? GetMessageA(&msg64, (HWND)Wow16Map16To64Hwnd(h16), wMin, wMax)
                    : PeekMessageA(&msg64, (HWND)Wow16Map16To64Hwnd(h16), wMin, wMax, wRemove);
                PUCHAR m16 = (PUCHAR)Wow16SegPtr((USHORT)(lpMsg >> 16), (USHORT)lpMsg);
                if (ok && m16)
                {
                    WOW16_MSG_THUNK mt;
                    Wow16TranslateMsg64To16(msg64.message, msg64.wParam, msg64.lParam, &mt);
                    X86JitPrepareGuestWrite(Engine, ((ULONG)(lpMsg >> 16) << 4) + (USHORT)lpMsg, 18);
                    *(USHORT *)(m16 + 0)  = Wow16Map64To16(msg64.hwnd);
                    *(USHORT *)(m16 + 2)  = mt.Msg16;
                    *(USHORT *)(m16 + 4)  = mt.WParam16;
                    *(ULONG  *)(m16 + 6)  = mt.LParam16;
                    *(ULONG  *)(m16 + 10) = msg64.time;
                    *(SHORT  *)(m16 + 14) = (SHORT)msg64.pt.x;
                    *(SHORT  *)(m16 + 16) = (SHORT)msg64.pt.y;
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            case 110: /* PostMessage(hWnd, msg, wParam, lParam) [10 bytes] */
            case 111: /* SendMessage(hWnd, msg, wParam, lParam) [10 bytes] */
            {
                ULONG  lp16  = Wow16PopDword(cpu, 4);
                USHORT wp16  = Wow16PopWord(cpu, 8);
                USHORT msg16 = Wow16PopWord(cpu, 10);
                USHORT h16   = Wow16PopWord(cpu, 12);
                WOW16_MSG_THUNK mt;
                Wow16TranslateMsg16To64(msg16, wp16, lp16, &mt);
                HWND h64 = (h16 == 0xFFFF) ? HWND_BROADCAST : (HWND)Wow16Map16To64Hwnd(h16);
                if (ord == 110)
                {
                    BOOL ok = PostMessageA(h64, mt.Msg64, mt.WParam64, mt.LParam64);
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                }
                else
                {
                    LRESULT r = SendMessageA(h64, mt.Msg64, mt.WParam64, mt.LParam64);
                    Wow16SetRet32(cpu, (ULONG)r);
                }
                break;
            }
            case 113: /* TranslateMessage(lpMsg16) [4 bytes] */
            case 114: /* DispatchMessage(lpMsg16) [4 bytes] */
            {
                ULONG lpMsg = Wow16PopDword(cpu, 4);
                PUCHAR m16 = (PUCHAR)Wow16SegPtr((USHORT)(lpMsg >> 16), (USHORT)lpMsg);
                LRESULT r = 0;
                if (m16)
                {
                    WOW16_MSG_THUNK mt;
                    Wow16TranslateMsg16To64(*(USHORT *)(m16 + 2), *(USHORT *)(m16 + 4), *(ULONG *)(m16 + 6), &mt);
                    MSG msg64;
                    memset(&msg64, 0, sizeof(msg64));
                    msg64.hwnd    = (HWND)Wow16Map16To64Hwnd(*(USHORT *)(m16 + 0));
                    msg64.message = mt.Msg64;
                    msg64.wParam  = mt.WParam64;
                    msg64.lParam  = mt.LParam64;
                    msg64.time    = *(ULONG *)(m16 + 10);
                    msg64.pt.x    = *(SHORT *)(m16 + 14);
                    msg64.pt.y    = *(SHORT *)(m16 + 16);
                    r = (ord == 113) ? (LRESULT)TranslateMessage(&msg64) : DispatchMessageA(&msg64);
                }
                Wow16SetRet32(cpu, (ULONG)r);
                break;
            }
            case 125: /* InvalidateRect(hWnd, lpRect16, bErase) [8 bytes] */
            {
                USHORT bErase = Wow16PopWord(cpu, 4);
                ULONG  lpRc   = Wow16PopDword(cpu, 6);
                USHORT h16    = Wow16PopWord(cpu, 10);
                RECT rc64, *pRc = NULL;
                if (lpRc)
                {
                    PSHORT r16 = (PSHORT)Wow16SegPtr((USHORT)(lpRc >> 16), (USHORT)lpRc);
                    if (r16) { rc64.left = r16[0]; rc64.top = r16[1]; rc64.right = r16[2]; rc64.bottom = r16[3]; pRc = &rc64; }
                }
                InvalidateRect((HWND)Wow16Map16To64Hwnd(h16), pRc, bErase != 0);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 1;
                break;
            }
            case 173: /* LoadCursor(hInst, lpName) [6 bytes] */
            {
                ULONG lpName = Wow16PopDword(cpu, 4);
                LPCSTR name = (lpName >> 16) ? (LPCSTR)Wow16SegPtr((USHORT)(lpName >> 16), (USHORT)lpName)
                                             : MAKEINTRESOURCEA((USHORT)lpName);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(LoadCursorA(NULL, name));
                break;
            }
            case 174: /* LoadIcon(hInst, lpName) [6 bytes] */
            {
                ULONG lpName = Wow16PopDword(cpu, 4);
                LPCSTR name = (lpName >> 16) ? (LPCSTR)Wow16SegPtr((USHORT)(lpName >> 16), (USHORT)lpName)
                                             : MAKEINTRESOURCEA((USHORT)lpName);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(LoadIconA(NULL, name));
                break;
            }
            case 179: /* GetSystemMetrics(nIndex) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)GetSystemMetrics((int)(SHORT)Wow16PopWord(cpu, 4));
                break;
            default:
                DbgPrint("WOW16: unhandled USER ord %u\n", ord);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                break;
        }
        return;
    }

    /* GDI.EXE core drawing thunks */
    if (modId == WOW16_MOD_GDI)
    {
        switch (ord)
        {
            case 1: /* SetBkColor(hdc, crColor) [6 bytes] */
            {
                ULONG cr = Wow16PopDword(cpu, 4);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                Wow16SetRet32(cpu, hdc ? SetBkColor(hdc, cr) : CLR_INVALID);
                break;
            }
            case 2: /* SetBkMode(hdc, mode) [4 bytes] */
            {
                USHORT mode = Wow16PopWord(cpu, 4);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 6));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = hdc ? (USHORT)SetBkMode(hdc, mode) : 0;
                break;
            }
            case 9: /* SetTextColor(hdc, crColor) [6 bytes] */
            {
                ULONG cr = Wow16PopDword(cpu, 4);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                Wow16SetRet32(cpu, hdc ? SetTextColor(hdc, cr) : CLR_INVALID);
                break;
            }
            case 19: /* LineTo(hdc, x, y) [6 bytes] */
            {
                SHORT y = (SHORT)Wow16PopWord(cpu, 4), x = (SHORT)Wow16PopWord(cpu, 6);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)(hdc ? LineTo(hdc, x, y) : FALSE);
                break;
            }
            case 20: /* MoveTo(hdc, x, y) [6 bytes] */
            {
                SHORT y = (SHORT)Wow16PopWord(cpu, 4), x = (SHORT)Wow16PopWord(cpu, 6);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                POINT prev = {0, 0};
                if (hdc) MoveToEx(hdc, x, y, &prev);
                Wow16SetRet32(cpu, ((ULONG)(USHORT)prev.y << 16) | (USHORT)prev.x);
                break;
            }
            case 27: /* Rectangle(hdc, l, t, r, b) [10 bytes] */
            {
                SHORT b = (SHORT)Wow16PopWord(cpu, 4), r = (SHORT)Wow16PopWord(cpu, 6);
                SHORT t = (SHORT)Wow16PopWord(cpu, 8), l = (SHORT)Wow16PopWord(cpu, 10);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 12));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)(hdc ? Rectangle(hdc, l, t, r, b) : FALSE);
                break;
            }
            case 33: /* TextOut(hdc, x, y, lpStr, count) [12 bytes] */
            {
                SHORT  cnt = (SHORT)Wow16PopWord(cpu, 4);
                ULONG  lpS = Wow16PopDword(cpu, 6);
                SHORT  y   = (SHORT)Wow16PopWord(cpu, 10);
                SHORT  x   = (SHORT)Wow16PopWord(cpu, 12);
                USHORT hdc16 = Wow16PopWord(cpu, 14);
                LPCSTR str = (LPCSTR)Wow16SegPtr((USHORT)(lpS >> 16), (USHORT)lpS);
                HDC hdc64 = (HDC)Wow16Map16To64Gdi(hdc16);
                BOOL r = (hdc64 && str) ? TextOutA(hdc64, x, y, str, cnt) : FALSE;
                DbgPrint("WOW16: GDI!TextOut(hdc=0x%04X, %d,%d, '%.*s') -> %d\n",
                         hdc16, x, y, cnt, str ? str : "", r);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 34: /* BitBlt(hdcDst, x, y, w, h, hdcSrc, xs, ys, rop32) [20 bytes] */
            {
                ULONG  rop = Wow16PopDword(cpu, 4);
                SHORT  ys  = (SHORT)Wow16PopWord(cpu, 8),  xs = (SHORT)Wow16PopWord(cpu, 10);
                HDC    src = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 12));
                SHORT  h   = (SHORT)Wow16PopWord(cpu, 14), w  = (SHORT)Wow16PopWord(cpu, 16);
                SHORT  y   = (SHORT)Wow16PopWord(cpu, 18), x  = (SHORT)Wow16PopWord(cpu, 20);
                HDC    dst = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 22));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)(dst ? BitBlt(dst, x, y, w, h, src, xs, ys, rop) : FALSE);
                break;
            }
            case 45: /* SelectObject(hdc, hObj) [4 bytes] */
            {
                HGDIOBJ obj = (HGDIOBJ)Wow16Map16To64Gdi(Wow16PopWord(cpu, 4));
                HDC     hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 6));
                HGDIOBJ prev = (hdc && obj) ? SelectObject(hdc, obj) : NULL;
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(prev);
                break;
            }
            case 51: /* CreateCompatibleBitmap(hdc, w, h) [6 bytes] */
            {
                SHORT h = (SHORT)Wow16PopWord(cpu, 4), w = (SHORT)Wow16PopWord(cpu, 6);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(CreateCompatibleBitmap(hdc, w, h));
                break;
            }
            case 52: /* CreateCompatibleDC(hdc) [2 bytes] */
            {
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 4));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(CreateCompatibleDC(hdc));
                break;
            }
            case 61: /* CreatePen(style, width, crColor) [8 bytes] */
            {
                ULONG cr = Wow16PopDword(cpu, 4);
                SHORT w  = (SHORT)Wow16PopWord(cpu, 8), st = (SHORT)Wow16PopWord(cpu, 10);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(CreatePen(st, w, cr));
                break;
            }
            case 66: /* CreateSolidBrush(crColor) [4 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(CreateSolidBrush(Wow16PopDword(cpu, 4)));
                break;
            case 68: /* DeleteDC(hdc) [2 bytes] */
            {
                USHORT h16 = Wow16PopWord(cpu, 4);
                BOOL ok = DeleteDC((HDC)Wow16Map16To64Gdi(h16));
                if (ok) Wow16FreeHandle16(h16);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            case 69: /* DeleteObject(hObj) [2 bytes] */
            {
                USHORT h16 = Wow16PopWord(cpu, 4);
                BOOL ok = DeleteObject((HGDIOBJ)Wow16Map16To64Gdi(h16));
                if (ok) Wow16FreeHandle16(h16);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            case 87: /* GetStockObject(nObj) [2 bytes] */
            {
                USHORT obj = Wow16PopWord(cpu, 4);
                HGDIOBJ h64 = GetStockObject(obj);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16Map64To16(h64);
                break;
            }
            case 91: /* GetDeviceCaps(hdc, idx) [4 bytes] */
            {
                SHORT idx = (SHORT)Wow16PopWord(cpu, 4);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 6));
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = hdc ? (USHORT)GetDeviceCaps(hdc, idx) : 0;
                break;
            }
            case 93: /* GetTextMetrics(hdc, lpTm16) [6 bytes] */
            {
                ULONG lpTm = Wow16PopDword(cpu, 4);
                HDC hdc = (HDC)Wow16Map16To64Gdi(Wow16PopWord(cpu, 8));
                TEXTMETRICA tm64;
                BOOL ok = (hdc && GetTextMetricsA(hdc, &tm64));
                PUCHAR tm16 = (PUCHAR)Wow16SegPtr((USHORT)(lpTm >> 16), (USHORT)lpTm);
                if (ok && tm16)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)(lpTm >> 16) << 4) + (USHORT)lpTm, 52);
                    memset(tm16, 0, 52);
                    *(SHORT *)(tm16 + 0)  = (SHORT)tm64.tmHeight;
                    *(SHORT *)(tm16 + 2)  = (SHORT)tm64.tmAscent;
                    *(SHORT *)(tm16 + 4)  = (SHORT)tm64.tmDescent;
                    *(SHORT *)(tm16 + 6)  = (SHORT)tm64.tmInternalLeading;
                    *(SHORT *)(tm16 + 8)  = (SHORT)tm64.tmExternalLeading;
                    *(SHORT *)(tm16 + 10) = (SHORT)tm64.tmAveCharWidth;
                    *(SHORT *)(tm16 + 12) = (SHORT)tm64.tmMaxCharWidth;
                    *(SHORT *)(tm16 + 14) = (SHORT)tm64.tmWeight;
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)ok;
                break;
            }
            default:
                DbgPrint("WOW16: unhandled GDI ord %u\n", ord);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                break;
        }
        return;
    }

    /* KERNEL (KRNL386.EXE) core memory, profile, directory & file thunks */
    if (modId == WOW16_MOD_KERNEL)
    {
        switch (ord)
        {
            case 3: /* GetVersion() [0 bytes] -> AX=0x0A03 (Win 3.10), DX=0x0005 (DOS 5.0) */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0x0A03;
                cpu->GeneralRegs[FAST486_REG_EDX].LowWord = 0x0005;
                break;
            case 15: /* GlobalAlloc(uFlags, dwBytes) [6 bytes] */
            {
                ULONG sz = Wow16PopDword(cpu, 4);
                USHORT flags = Wow16PopWord(cpu, 8);
                USHORT seg = 0;
                ULONG paras = ((sz ? sz : 16) + 15) >> 4;
                if (paras > 0x1000) paras = 0x1000;
                for (int i = 0; i < WOW16_MAX_GBLKS; i++)
                {
                    if (!g_WowGblks[i].InUse && (ULONG)g_NextGblkSeg + paras < 0x8800)
                    {
                        seg = g_NextGblkSeg;
                        g_NextGblkSeg = (USHORT)(g_NextGblkSeg + paras);
                        g_WowGblks[i].InUse = TRUE;
                        g_WowGblks[i].Seg   = seg;
                        g_WowGblks[i].Size  = paras << 4;
                        if (flags & GMEM_ZEROINIT)
                        {
                            X86JitPrepareGuestWrite(Engine, (ULONG)seg << 4, g_WowGblks[i].Size);
                            memset(Engine->Sas.GuestBase + ((ULONG)seg << 4), 0, g_WowGblks[i].Size);
                        }
                        break;
                    }
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = seg;
                break;
            }
            case 17: /* GlobalFree(hMem) [2 bytes] */
            {
                USHORT h = Wow16PopWord(cpu, 4);
                for (int i = 0; i < WOW16_MAX_GBLKS; i++)
                    if (g_WowGblks[i].InUse && g_WowGblks[i].Seg == h) { g_WowGblks[i].InUse = FALSE; break; }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                break;
            }
            case 18: /* GlobalLock(hMem) [2 bytes] -> DX:AX = hMem:0000 */
            {
                USHORT h = Wow16PopWord(cpu, 4);
                Wow16SetRet32(cpu, h ? ((ULONG)h << 16) : 0);
                break;
            }
            case 19: /* GlobalUnlock(hMem) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                break;
            case 20: /* GlobalSize(hMem) [2 bytes] */
            {
                USHORT h = Wow16PopWord(cpu, 4);
                ULONG sz = 0;
                for (int i = 0; i < WOW16_MAX_GBLKS; i++)
                    if (g_WowGblks[i].InUse && g_WowGblks[i].Seg == h) { sz = g_WowGblks[i].Size; break; }
                Wow16SetRet32(cpu, sz);
                break;
            }
            case 50: /* GetModuleUsage(hInst) [2 bytes] */
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = Wow16PopWord(cpu, 4) ? 1 : 0;
                break;
            case 58: /* GetProfileString(lpApp, lpKey, lpDef, lpRet, nSize) [18 bytes] */
            {
                USHORT nSz   = Wow16PopWord(cpu, 4);
                ULONG  lpRet = Wow16PopDword(cpu, 6);
                ULONG  lpDef = Wow16PopDword(cpu, 10);
                ULONG  lpKey = Wow16PopDword(cpu, 14);
                ULONG  lpApp = Wow16PopDword(cpu, 18);
                USHORT rSeg = (USHORT)(lpRet >> 16), rOff = (USHORT)lpRet;
                LPSTR dst = (LPSTR)Wow16SegPtr(rSeg, rOff);
                DWORD r = 0;
                if (dst && nSz > 0)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)rSeg << 4) + rOff, nSz);
                    r = GetProfileStringA((LPCSTR)Wow16SegPtr((USHORT)(lpApp>>16),(USHORT)lpApp),
                                          (LPCSTR)Wow16SegPtr((USHORT)(lpKey>>16),(USHORT)lpKey),
                                          (LPCSTR)Wow16SegPtr((USHORT)(lpDef>>16),(USHORT)lpDef),
                                          dst, nSz);
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            case 81: /* _lclose(hFile) [2 bytes] */
            {
                USHORT fd = Wow16PopWord(cpu, 4);
                if (fd >= 1 && fd < WOW16_MAX_FILES && g_WowFiles[fd])
                {
                    CloseHandle(g_WowFiles[fd]);
                    g_WowFiles[fd] = NULL;
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                }
                else cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0xFFFF;
                break;
            }
            case 82: /* _lread(hFile, lpBuf, uBytes) [8 bytes] */
            {
                USHORT cnt = Wow16PopWord(cpu, 4);
                ULONG  lpB = Wow16PopDword(cpu, 6);
                USHORT fd  = Wow16PopWord(cpu, 10);
                USHORT seg = (USHORT)(lpB >> 16), off = (USHORT)lpB;
                PVOID  dst = Wow16SegPtr(seg, off);
                DWORD  rd  = 0;
                if (fd >= 1 && fd < WOW16_MAX_FILES && g_WowFiles[fd] && dst)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)seg << 4) + off, cnt);
                    if (ReadFile(g_WowFiles[fd], dst, cnt, &rd, NULL))
                        cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)rd;
                    else cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0xFFFF;
                }
                else cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0xFFFF;
                break;
            }
            case 84: /* _llseek(hFile, lOff, iOrigin) [8 bytes] */
            {
                USHORT orig = Wow16PopWord(cpu, 4);
                LONG   off  = (LONG)Wow16PopDword(cpu, 6);
                USHORT fd   = Wow16PopWord(cpu, 10);
                DWORD pos = INVALID_SET_FILE_POINTER;
                if (fd >= 1 && fd < WOW16_MAX_FILES && g_WowFiles[fd])
                    pos = SetFilePointer(g_WowFiles[fd], off, NULL, orig);
                Wow16SetRet32(cpu, pos);
                break;
            }
            case 85: /* _lopen(lpPath, iMode) [6 bytes] */
            {
                USHORT mode = Wow16PopWord(cpu, 4);
                ULONG  lpP  = Wow16PopDword(cpu, 6);
                LPCSTR path = (LPCSTR)Wow16SegPtr((USHORT)(lpP >> 16), (USHORT)lpP);
                DWORD access = ((mode & 3) == 1) ? GENERIC_WRITE : (((mode & 3) == 2) ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ);
                USHORT fd = 0xFFFF;
                if (path)
                {
                    HANDLE h = CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (h != INVALID_HANDLE_VALUE)
                    {
                        for (USHORT i = 1; i < WOW16_MAX_FILES; i++)
                            if (!g_WowFiles[i]) { g_WowFiles[i] = h; fd = i; break; }
                        if (fd == 0xFFFF) CloseHandle(h);
                    }
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = fd;
                break;
            }
            case 86: /* _lwrite(hFile, lpBuf, uBytes) [8 bytes] */
            {
                USHORT cnt = Wow16PopWord(cpu, 4);
                ULONG  lpB = Wow16PopDword(cpu, 6);
                USHORT fd  = Wow16PopWord(cpu, 10);
                LPCVOID src = Wow16SegPtr((USHORT)(lpB >> 16), (USHORT)lpB);
                DWORD wr = 0;
                if (fd >= 1 && fd < WOW16_MAX_FILES && g_WowFiles[fd] && src && WriteFile(g_WowFiles[fd], src, cnt, &wr, NULL))
                    cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)wr;
                else cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0xFFFF;
                break;
            }
            case 88: /* lstrcpy(lpDst, lpSrc) [8 bytes] */
            case 89: /* lstrcat(lpDst, lpSrc) [8 bytes] */
            {
                ULONG lpS = Wow16PopDword(cpu, 4), lpD = Wow16PopDword(cpu, 8);
                LPCSTR s = (LPCSTR)Wow16SegPtr((USHORT)(lpS >> 16), (USHORT)lpS);
                LPSTR  d = (LPSTR)Wow16SegPtr((USHORT)(lpD >> 16), (USHORT)lpD);
                if (d && s)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)(lpD >> 16) << 4) + (USHORT)lpD, (ULONG)(strlen(s) + (ord == 89 ? strlen(d) : 0) + 1));
                    if (ord == 88) strcpy(d, s); else strcat(d, s);
                }
                Wow16SetRet32(cpu, lpD);
                break;
            }
            case 90: /* lstrlen(lpStr) [4 bytes] */
            {
                ULONG lpS = Wow16PopDword(cpu, 4);
                LPCSTR s = (LPCSTR)Wow16SegPtr((USHORT)(lpS >> 16), (USHORT)lpS);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = s ? (USHORT)strlen(s) : 0;
                break;
            }
            case 132: /* GetWinFlags() [0 bytes] */
                Wow16SetRet32(cpu, 0x002BUL); /* WF_PMODE | WF_ENHANCED | WF_CPU486 | WF_80x87 */
                break;
            case 134: /* GetWindowsDirectory(lpBuf, uSize) [6 bytes] */
            case 135: /* GetSystemDirectory(lpBuf, uSize) [6 bytes] */
            {
                USHORT sz  = Wow16PopWord(cpu, 4);
                ULONG  lpB = Wow16PopDword(cpu, 6);
                USHORT seg = (USHORT)(lpB >> 16), off = (USHORT)lpB;
                LPSTR dst = (LPSTR)Wow16SegPtr(seg, off);
                UINT r = 0;
                if (dst && sz > 0)
                {
                    X86JitPrepareGuestWrite(Engine, ((ULONG)seg << 4) + off, sz);
                    r = (ord == 134) ? GetWindowsDirectoryA(dst, sz) : GetSystemDirectoryA(dst, sz);
                }
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = (USHORT)r;
                break;
            }
            default:
                DbgPrint("WOW16: unhandled KERNEL ord %u\n", ord);
                cpu->GeneralRegs[FAST486_REG_EAX].LowWord = 0;
                break;
        }
        return;
    }

    DbgPrint("WOW16: unhandled mod=%u ord=%u\n", modId, ord);
}

USHORT WINAPI Wow16AllocThunk(UCHAR ModId, USHORT Ordinal, USHORT PopBytes)
{
    PX86JIT_ENGINE eng = g_Wow.Engine;
    USHORT off = g_Wow.NextThunkOff;
    UCHAR code[9] = {
        0xC4, 0xC4, 0x51,                 /* BOP 0x51 (BOP_WOW) */
        ModId,
        (UCHAR)(Ordinal & 0xFF),
        (UCHAR)(Ordinal >> 8),
        0xCA,                             /* RETF PopBytes */
        (UCHAR)(PopBytes & 0xFF),
        (UCHAR)(PopBytes >> 8)
    };
    X86JitPrepareGuestWrite(eng, ((ULONG)WOW16_THUNK_SEG << 4) + off, sizeof(code));
    X86JitSasWrite(eng, ((ULONG)WOW16_THUNK_SEG << 4) + off, code, sizeof(code));
    g_Wow.NextThunkOff = (USHORT)(off + sizeof(code));
    return off;
}

BOOL WINAPI Wow16Init(PX86JIT_ENGINE Engine)
{
    memset(&g_Wow, 0, sizeof(g_Wow));
    g_Wow.Engine        = Engine;
    g_Wow.NextHandleIdx = WOW16_HANDLE_MIN_IDX;
    g_Wow.NextThunkOff  = WOW16_FIRST_THUNK;

    /* Install BOP 0xFE (BOP_UNSIMULATE) return trampoline at E000:0000 */
    {
        UCHAR unsim[3] = { 0xC4, 0xC4, 0xFE };
        X86JitPrepareGuestWrite(Engine, ((ULONG)WOW16_THUNK_SEG << 4) + WOW16_UNSIM_OFF, sizeof(unsim));
        X86JitSasWrite(Engine, ((ULONG)WOW16_THUNK_SEG << 4) + WOW16_UNSIM_OFF, unsim, sizeof(unsim));
    }
    return TRUE;
}

VOID WINAPI Wow16Shutdown(VOID)
{
    for (int i = 1; i < WOW16_MAX_FILES; i++)
    {
        if (g_WowFiles[i]) { CloseHandle(g_WowFiles[i]); g_WowFiles[i] = NULL; }
    }
    memset(g_WowGblks, 0, sizeof(g_WowGblks));
    g_NextGblkSeg = 0x5000;
    memset(&g_Wow, 0, sizeof(g_Wow));
}

/* -------------------------------------------------------------------------
 * Built-in 16-bit x86 Win16 GUI Self-Test:
 * Real 16-bit x86 machine code calling RegisterClass, CreateWindow, ShowWindow,
 * UpdateWindow, and handling WM_PAINT via WOWCallback16Ex -> BeginPaint +
 * GDI!TextOut + EndPaint!
 * ------------------------------------------------------------------------- */
BOOL WINAPI Wow16RunGuiSelfTest(PX86JIT_ENGINE Engine, DWORD DurationMs)
{
    PFAST486_STATE cpu = &Engine->Cpu;
    const USHORT codeSeg = 0x2000;
    const USHORT dataSeg = 0x2100;
    const USHORT stackSeg = 0x2200;

    /* Allocate Win16 BOP 0x51 thunks */
    USHORT thRegClass = Wow16AllocThunk(WOW16_MOD_USER, 57, 4);
    USHORT thCreateW  = Wow16AllocThunk(WOW16_MOD_USER, 41, 30);
    USHORT thShowW    = Wow16AllocThunk(WOW16_MOD_USER, 42, 4);
    USHORT thUpdateW  = Wow16AllocThunk(WOW16_MOD_USER, 124, 2);
    USHORT thDefWp    = Wow16AllocThunk(WOW16_MOD_USER, 107, 10);
    USHORT thBegPaint = Wow16AllocThunk(WOW16_MOD_USER, 39, 6);
    USHORT thEndPaint = Wow16AllocThunk(WOW16_MOD_USER, 40, 6);
    USHORT thTextOut  = Wow16AllocThunk(WOW16_MOD_GDI,  33, 12);

    /* Populate guest DataSeg (0x2100):
     * 0x0000: WNDCLASS16 (26 bytes)
     * 0x0040: "Wow16TestClass\0"
     * 0x0060: "16-bit Win16 on LiberNT Alpha64 (ntvdm64 + wow16to64)\0"
     * 0x00C0: "Hello from 16-bit x86 Win16 on LiberNT Alpha64!" (47 chars)
     * 0x0100: "Executed via sdk/lib/x86jit + wow16to64.dll (KRNL386/USER/GDI)" (70 chars)
     * 0x0200: PAINTSTRUCT16 (32 bytes)
     */
    UCHAR data[0x240];
    memset(data, 0, sizeof(data));
    *(USHORT *)(data + 0)  = 0x0003;   /* CS_HREDRAW | CS_VREDRAW */
    *(USHORT *)(data + 2)  = 0x0100;   /* WndProc IP = 2000:0100 */
    *(USHORT *)(data + 4)  = codeSeg;  /* WndProc CS = 2000 */
    *(USHORT *)(data + 16) = 6;        /* COLOR_WINDOW + 1 */
    *(USHORT *)(data + 22) = 0x0040;   /* lpszClassName off */
    *(USHORT *)(data + 24) = dataSeg;  /* lpszClassName seg */
    strcpy((char *)(data + 0x0040), "Wow16TestClass");
    strcpy((char *)(data + 0x0060), "16-bit Win16 on LiberNT Alpha64 (ntvdm64 + wow16to64)");
    strcpy((char *)(data + 0x00C0), "Hello from 16-bit x86 Win16 on LiberNT Alpha64!");
    strcpy((char *)(data + 0x0100), "Rendered via ntvdm64 + wow16to64.dll (KRNL386/USER/GDI)");
    X86JitPrepareGuestWrite(Engine, (ULONG)dataSeg << 4, sizeof(data));
    X86JitSasWrite(Engine, (ULONG)dataSeg << 4, data, sizeof(data));

    /* Build 16-bit x86 WinMain at 2000:0000 */
    UCHAR code[0x200];
    memset(code, 0x90, sizeof(code));
    int p = 0;
    #define EMIT8(b)  code[p++] = (UCHAR)(b)
    #define EMIT16(w) do { code[p++] = (UCHAR)((w) & 0xFF); code[p++] = (UCHAR)((w) >> 8); } while (0)
    #define EMIT_PUSH_IMM16(w) do { EMIT8(0x68); EMIT16(w); } while (0)
    #define EMIT_CALL_FAR(seg, off) do { EMIT8(0x9A); EMIT16(off); EMIT16(seg); } while (0)

    /* RegisterClass(2100:0000) */
    EMIT_PUSH_IMM16(dataSeg);
    EMIT_PUSH_IMM16(0x0000);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thRegClass);

    /* CreateWindow(cls, title, WS_OVERLAPPEDWINDOW|WS_VISIBLE=0x10CF0000, 120, 100, 560, 220, 0,0,0,0) */
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x0040); /* cls */
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x0060); /* title */
    EMIT_PUSH_IMM16(0x10CF);  EMIT_PUSH_IMM16(0x0000); /* style hi, lo */
    EMIT_PUSH_IMM16(120);     EMIT_PUSH_IMM16(100);    /* x, y */
    EMIT_PUSH_IMM16(560);     EMIT_PUSH_IMM16(220);    /* w, h */
    EMIT_PUSH_IMM16(0);       EMIT_PUSH_IMM16(0);      /* parent, menu */
    EMIT_PUSH_IMM16(0);                                /* inst */
    EMIT_PUSH_IMM16(0);       EMIT_PUSH_IMM16(0);      /* lpParam */
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thCreateW);
    /* AX = hWnd16 -> save in SI */
    EMIT8(0x89); EMIT8(0xC6); /* MOV SI, AX */

    /* ShowWindow(SI, SW_SHOWNORMAL=1) */
    EMIT8(0x56);              /* PUSH SI */
    EMIT_PUSH_IMM16(1);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thShowW);

    /* UpdateWindow(SI) */
    EMIT8(0x56);              /* PUSH SI */
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thUpdateW);

    /* Return to host via BOP 0xFE */
    EMIT8(0xC4); EMIT8(0xC4); EMIT8(0xFE);

    /* Build 16-bit x86 WndProc at 2000:0100:
     * Pascal stack on entry:
     *   [BP+0] = saved BP, [BP+2] = retIP, [BP+4] = retCS,
     *   [BP+6] = lParamLo, [BP+8] = lParamHi, [BP+10] = wParam, [BP+12] = msg, [BP+14] = hWnd16
     */
    p = 0x100;
    EMIT8(0x55);                         /* PUSH BP */
    EMIT8(0x89); EMIT8(0xE5);            /* MOV BP, SP */
    EMIT8(0x8B); EMIT8(0x46); EMIT8(12); /* MOV AX, [BP+12] (msg) */
    EMIT8(0x3D); EMIT16(WM_PAINT);       /* CMP AX, WM_PAINT (0x000F) */
    int jnzDef = p;
    EMIT8(0x75); EMIT8(0x00);            /* JNZ default_proc */

    /* WM_PAINT handler in 16-bit x86! */
    /* BeginPaint([BP+14], 2100:0200) */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(14); /* PUSH WORD PTR [BP+14] (hWnd16) */
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x0200);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thBegPaint);
    EMIT8(0x89); EMIT8(0xC3);            /* MOV BX, AX (hdc16) */

    /* TextOut(BX, 24, 40, 2100:00C0, 47) */
    EMIT8(0x53);                         /* PUSH BX */
    EMIT_PUSH_IMM16(24); EMIT_PUSH_IMM16(40);
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x00C0);
    EMIT_PUSH_IMM16(47);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thTextOut);

    /* TextOut(BX, 24, 72, 2100:0100, 55) */
    EMIT8(0x53);                         /* PUSH BX */
    EMIT_PUSH_IMM16(24); EMIT_PUSH_IMM16(72);
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x0100);
    EMIT_PUSH_IMM16(55);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thTextOut);

    /* EndPaint([BP+14], 2100:0200) */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(14);
    EMIT_PUSH_IMM16(dataSeg); EMIT_PUSH_IMM16(0x0200);
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thEndPaint);

    /* Return 0 (DX:AX = 0) */
    EMIT8(0x31); EMIT8(0xC0);            /* XOR AX, AX */
    EMIT8(0x31); EMIT8(0xD2);            /* XOR DX, DX */
    EMIT8(0x5D);                         /* POP BP */
    EMIT8(0xCA); EMIT16(10);             /* RETF 10 */

    /* default_proc: DefWindowProc(hWnd16, msg, wParam, lParam) */
    code[jnzDef + 1] = (UCHAR)(p - (jnzDef + 2));
    EMIT8(0xFF); EMIT8(0x76); EMIT8(14); /* hWnd16 */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(12); /* msg */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(10); /* wParam */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(8);  /* lParamHi */
    EMIT8(0xFF); EMIT8(0x76); EMIT8(6);  /* lParamLo */
    EMIT_CALL_FAR(WOW16_THUNK_SEG, thDefWp);
    EMIT8(0x5D);                         /* POP BP */
    EMIT8(0xCA); EMIT16(10);             /* RETF 10 */

    X86JitPrepareGuestWrite(Engine, (ULONG)codeSeg << 4, sizeof(code));
    X86JitSasWrite(Engine, (ULONG)codeSeg << 4, code, sizeof(code));

    Fast486SetSegment(cpu, FAST486_REG_DS, dataSeg);
    Fast486SetSegment(cpu, FAST486_REG_ES, dataSeg);
    Fast486SetStack(cpu, stackSeg, 0xFF00);
    Fast486ExecuteAt(cpu, codeSeg, 0x0000);

    /* Execute 16-bit WinMain! */
    X86JitRun(Engine, 500000ULL);

    /* Pump Win64 messages for DurationMs so the 16-bit window stays painted on screen! */
    DWORD endTick = GetTickCount() + DurationMs;
    MSG msg;
    while (GetTickCount() < endTick)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        Sleep(20);
    }

    DbgPrint("WOW16: GUI self-test complete (thunks=%llu callbacks=%llu)\n",
             (unsigned long long)g_Wow.ThunkCalls,
             (unsigned long long)g_Wow.CallbackCalls);
    return g_Wow.CallbackCalls > 0;
}

static USHORT Wow16GetOrdinalPopBytes(UCHAR ModId, USHORT Ord)
{
    if (ModId == WOW16_MOD_KERNEL)
    {
        switch (Ord)
        {
            case 3:   return 0;  /* GetVersion */
            case 15:  return 6;  /* GlobalAlloc */
            case 17:  return 2;  /* GlobalFree */
            case 18:  return 2;  /* GlobalLock */
            case 19:  return 2;  /* GlobalUnlock */
            case 20:  return 2;  /* GlobalSize */
            case 50:  return 2;  /* GetModuleUsage */
            case 58:  return 18; /* GetProfileString */
            case 81:  return 2;  /* _lclose */
            case 82:  return 8;  /* _lread */
            case 84:  return 8;  /* _llseek */
            case 85:  return 6;  /* _lopen */
            case 86:  return 8;  /* _lwrite */
            case 88:  return 8;  /* lstrcpy */
            case 89:  return 8;  /* lstrcat */
            case 90:  return 4;  /* lstrlen */
            case 132: return 0;  /* GetWinFlags */
            case 134: return 6;  /* GetWindowsDirectory */
            case 135: return 6;  /* GetSystemDirectory */
            default:  return 0;
        }
    }
    if (ModId == WOW16_MOD_USER)
    {
        switch (Ord)
        {
            case 1:   return 12; /* MessageBox */
            case 5:   return 2;  /* InitApp */
            case 6:   return 2;  /* PostQuitMessage */
            case 22:  return 2;  /* SetFocus */
            case 23:  return 0;  /* GetFocus */
            case 32:  return 6;  /* GetWindowRect */
            case 33:  return 6;  /* GetClientRect */
            case 34:  return 4;  /* EnableWindow */
            case 36:  return 8;  /* GetWindowText */
            case 37:  return 6;  /* SetWindowText */
            case 38:  return 2;  /* GetWindowTextLength */
            case 39:  return 6;  /* BeginPaint */
            case 40:  return 6;  /* EndPaint */
            case 41:  return 30; /* CreateWindow */
            case 42:  return 4;  /* ShowWindow */
            case 50:  return 8;  /* FindWindow */
            case 53:  return 2;  /* DestroyWindow */
            case 57:  return 4;  /* RegisterClass */
            case 91:  return 4;  /* GetDlgItem */
            case 92:  return 8;  /* SetDlgItemText */
            case 93:  return 10; /* GetDlgItemText */
            case 107: return 10; /* DefWindowProc */
            case 108: return 10; /* GetMessage */
            case 109: return 12; /* PeekMessage */
            case 110: return 10; /* PostMessage */
            case 111: return 10; /* SendMessage */
            case 113: return 4;  /* TranslateMessage */
            case 114: return 4;  /* DispatchMessage */
            case 124: return 2;  /* UpdateWindow */
            case 125: return 8;  /* InvalidateRect */
            case 137: return 2;  /* OpenClipboard */
            case 138: return 0;  /* CloseClipboard */
            case 139: return 0;  /* EmptyClipboard */
            case 141: return 4;  /* SetClipboardData */
            case 142: return 2;  /* GetClipboardData */
            case 145: return 4;  /* RegisterClipboardFormat */
            case 173: return 6;  /* LoadCursor */
            case 174: return 6;  /* LoadIcon */
            case 179: return 2;  /* GetSystemMetrics */
            case 193: return 2;  /* IsClipboardFormatAvailable */
            default:  return 0;
        }
    }
    if (ModId == WOW16_MOD_GDI)
    {
        switch (Ord)
        {
            case 1:   return 6;  /* SetBkColor */
            case 2:   return 4;  /* SetBkMode */
            case 9:   return 6;  /* SetTextColor */
            case 19:  return 6;  /* LineTo */
            case 20:  return 6;  /* MoveTo */
            case 27:  return 10; /* Rectangle */
            case 33:  return 12; /* TextOut */
            case 34:  return 20; /* BitBlt */
            case 45:  return 4;  /* SelectObject */
            case 51:  return 6;  /* CreateCompatibleBitmap */
            case 52:  return 2;  /* CreateCompatibleDC */
            case 61:  return 8;  /* CreatePen */
            case 66:  return 4;  /* CreateSolidBrush */
            case 68:  return 2;  /* DeleteDC */
            case 69:  return 2;  /* DeleteObject */
            case 87:  return 2;  /* GetStockObject */
            case 91:  return 4;  /* GetDeviceCaps */
            case 93:  return 6;  /* GetTextMetrics */
            default:  return 0;
        }
    }
    return 0;
}

BOOL WINAPI Wow16LoadAndRunNe(PX86JIT_ENGINE Engine, LPCSTR Path)
{
    HANDLE h;
    DWORD fileSize, rd = 0;
    PUCHAR img;

    if (!Engine || !Path) return FALSE;
    h = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    fileSize = GetFileSize(h, NULL);
    if (fileSize < 128 || fileSize > 4 * 1024 * 1024) { CloseHandle(h); return FALSE; }
    img = (PUCHAR)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, fileSize);
    if (!img) { CloseHandle(h); return FALSE; }
    if (!ReadFile(h, img, fileSize, &rd, NULL) || rd < 128)
    {
        CloseHandle(h); HeapFree(GetProcessHeap(), 0, img); return FALSE;
    }
    CloseHandle(h);

    if (img[0] != 'M' || img[1] != 'Z') { HeapFree(GetProcessHeap(), 0, img); return FALSE; }
    ULONG neOff = *(ULONG *)(img + 0x3C);
    if (neOff + 64 > fileSize || img[neOff] != 'N' || img[neOff + 1] != 'E')
    {
        HeapFree(GetProcessHeap(), 0, img);
        return FALSE;
    }

    const UCHAR *ne = img + neOff;
    USHORT neAutoData = *(USHORT *)(ne + 0x0E);
    USHORT neInitSp   = *(USHORT *)(ne + 0x10);
    USHORT neInitSs   = *(USHORT *)(ne + 0x12);
    USHORT neInitIp   = *(USHORT *)(ne + 0x14);
    USHORT neInitCs   = *(USHORT *)(ne + 0x16);
    USHORT neCseg     = *(USHORT *)(ne + 0x1C);
    USHORT neCmod     = *(USHORT *)(ne + 0x1E);
    USHORT neSegTab   = *(USHORT *)(ne + 0x22);
    USHORT neModTab   = *(USHORT *)(ne + 0x28);
    USHORT neImpTab   = *(USHORT *)(ne + 0x2A);
    USHORT neAlign    = *(USHORT *)(ne + 0x32);
    if (neAlign == 0) neAlign = 9;
    if (neCseg == 0 || neCseg > 64) { HeapFree(GetProcessHeap(), 0, img); return FALSE; }

    /* Resolve module reference table (1-based) -> WOW16_MOD_* */
    UCHAR modIds[65];
    memset(modIds, 0, sizeof(modIds));
    for (USHORT m = 1; m <= neCmod && m <= 64; m++)
    {
        ULONG mOff = neOff + neModTab + (m - 1) * 2;
        if (mOff + 2 > fileSize) break;
        USHORT nameOff = *(USHORT *)(img + mOff);
        ULONG impPos = neOff + neImpTab + nameOff;
        if (impPos + 1 >= fileSize) continue;
        UCHAR nLen = img[impPos];
        char mName[32];
        if (nLen > 31) nLen = 31;
        memcpy(mName, img + impPos + 1, nLen);
        mName[nLen] = '\0';
        if (!_stricmp(mName, "KERNEL"))      modIds[m] = WOW16_MOD_KERNEL;
        else if (!_stricmp(mName, "USER"))   modIds[m] = WOW16_MOD_USER;
        else if (!_stricmp(mName, "GDI"))    modIds[m] = WOW16_MOD_GDI;
        else if (!_stricmp(mName, "SHELL"))  modIds[m] = WOW16_MOD_SHELL;
    }

    /* Map NE segments (1-based) into 64 KB-spaced guest segments starting at 0x2000 */
    USHORT segBase[65];
    memset(segBase, 0, sizeof(segBase));
    USHORT nextSeg = 0x2000;
    for (USHORT s = 1; s <= neCseg; s++)
    {
        ULONG eOff = neOff + neSegTab + (s - 1) * 8;
        if (eOff + 8 > fileSize) break;
        USHORT sector   = *(USHORT *)(img + eOff + 0);
        USHORT segLen   = *(USHORT *)(img + eOff + 2);
        USHORT flags    = *(USHORT *)(img + eOff + 4);
        USHORT minAlloc = *(USHORT *)(img + eOff + 6);
        ULONG  allocSz  = (minAlloc == 0 && (sector != 0 || segLen != 0)) ? 65536U : (ULONG)minAlloc;
        if (allocSz < segLen) allocSz = segLen;
        if (allocSz == 0) allocSz = 4096;

        segBase[s] = nextSeg;
        ULONG guestAddr = (ULONG)nextSeg << 4;
        X86JitPrepareGuestWrite(Engine, guestAddr, allocSz);
        memset(Engine->Sas.GuestBase + guestAddr, 0, allocSz);

        if (sector != 0 && segLen > 0)
        {
            ULONG fOff = (ULONG)sector << neAlign;
            if (fOff + segLen <= fileSize)
                X86JitSasWrite(Engine, guestAddr, img + fOff, segLen);

            /* Apply NE per-segment relocations (flags & 0x0100) */
            if (flags & 0x0100)
            {
                ULONG rPos = fOff + segLen;
                if (rPos + 2 <= fileSize)
                {
                    USHORT rCount = *(USHORT *)(img + rPos);
                    rPos += 2;
                    for (USHORT r = 0; r < rCount && rPos + 8 <= fileSize; r++, rPos += 8)
                    {
                        UCHAR  srcType = img[rPos + 0];
                        UCHAR  rFlags  = img[rPos + 1];
                        USHORT srcOff  = *(USHORT *)(img + rPos + 2);
                        USHORT t1      = *(USHORT *)(img + rPos + 4);
                        USHORT t2      = *(USHORT *)(img + rPos + 6);
                        UCHAR  rMode   = rFlags & 0x03;
                        USHORT patchOff = 0, patchSeg = 0;

                        if (rMode == 0 && t1 >= 1 && t1 <= neCseg)
                        {
                            /* Internal segment reference */
                            patchSeg = segBase[t1];
                            patchOff = t2;
                        }
                        else if (rMode == 1 && t1 >= 1 && t1 <= neCmod)
                        {
                            /* Imported ordinal -> allocate live BOP 0x51 thunk */
                            UCHAR mid = modIds[t1];
                            patchOff = Wow16AllocThunk(mid, t2, Wow16GetOrdinalPopBytes(mid, t2));
                            patchSeg = WOW16_THUNK_SEG;
                        }
                        else
                        {
                            continue;
                        }

                        /* Patch target (3=FAR PTR 16:16, 2=SEG16, 5=OFF16) */
                        if (srcType == 3)
                        {
                            X86JitSasWrite(Engine, guestAddr + srcOff, &patchOff, 2);
                            X86JitSasWrite(Engine, guestAddr + srcOff + 2, &patchSeg, 2);
                        }
                        else if (srcType == 2)
                        {
                            X86JitSasWrite(Engine, guestAddr + srcOff, &patchSeg, 2);
                        }
                        else if (srcType == 5)
                        {
                            X86JitSasWrite(Engine, guestAddr + srcOff, &patchOff, 2);
                        }
                    }
                }
            }
        }
        nextSeg += 0x1000; /* 64 KB stride per NE segment */
    }

    USHORT csSeg = (neInitCs >= 1 && neInitCs <= neCseg) ? segBase[neInitCs] : segBase[1];
    USHORT dsSeg = (neAutoData >= 1 && neAutoData <= neCseg) ? segBase[neAutoData] : csSeg;
    USHORT ssSeg = (neInitSs >= 1 && neInitSs <= neCseg) ? segBase[neInitSs] : dsSeg;
    USHORT spVal = neInitSp ? neInitSp : 0xFF00;

    g_Wow.AppDataSeg  = dsSeg;
    g_Wow.AppStackSeg = ssSeg;

    DbgPrint("WOW16: loaded NE '%s' (%u segs, %u mods) CS:IP=%04X:%04X DS=%04X SS:SP=%04X:%04X\n",
             Path, neCseg, neCmod, csSeg, neInitIp, dsSeg, ssSeg, spVal);

    PFAST486_STATE cpu = &Engine->Cpu;
    Fast486SetSegment(cpu, FAST486_REG_DS, dsSeg);
    Fast486SetSegment(cpu, FAST486_REG_ES, dsSeg);
    Fast486SetStack(cpu, ssSeg, spVal);
    Fast486ExecuteAt(cpu, csSeg, neInitIp);

    HeapFree(GetProcessHeap(), 0, img);

    /* Execute Win16 NE entry point */
    X86JitRun(Engine, 5000000ULL);

    /* Pump Win64 messages briefly if the NE app registered a window class */
    if (g_Wow.WndProcs[0].InUse)
    {
        DWORD endTick = GetTickCount() + 2000;
        MSG msg;
        while (GetTickCount() < endTick)
        {
            while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            Sleep(20);
        }
    }

    DbgPrint("WOW16: NE '%s' finished (thunks=%llu callbacks=%llu)\n",
             Path, (unsigned long long)g_Wow.ThunkCalls, (unsigned long long)g_Wow.CallbackCalls);
    return TRUE;
}
