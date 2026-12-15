/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate floating-point reset and status behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

typedef unsigned int (__cdecl *CONTROLFP)(unsigned int, unsigned int);
typedef unsigned int (__cdecl *STATUSFP)(void);
typedef unsigned int (__cdecl *CLEARFP)(void);
typedef void (__cdecl *FPRESET)(void);

#if defined(_M_AMD64)
static unsigned int ReadMxcsr(void)
{
    unsigned int Value;
    __asm__ __volatile__("stmxcsr %[value]" : [value] "=m" (Value) : : "memory");
    return Value;
}

static void WriteMxcsr(unsigned int Value)
{
    __asm__ __volatile__("ldmxcsr %[value]" : : [value] "m" (Value) : "memory");
}

static unsigned short ReadX87Control(void)
{
    unsigned short Value;
    __asm__ __volatile__("fnstcw %[value]" : [value] "=m" (Value) : : "memory");
    return Value;
}

static void WriteX87Control(unsigned short Value)
{
    __asm__ __volatile__("fldcw %[value]" : : [value] "m" (Value) : "memory");
}

static unsigned short ReadX87Status(void)
{
    unsigned short Value;
    __asm__ __volatile__("fnstsw %[value]" : [value] "=m" (Value) : : "memory");
    return Value;
}
#endif

static CONTROLFP p_controlfp;
static CONTROLFP p_control87;
static STATUSFP p_statusfp;
static CLEARFP p_clearfp;
static FPRESET p_fpreset;

START_TEST(runtime_fpreset)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    volatile double Zero = 0.0;
    volatile double One = 1.0;
    volatile double Sink;
    unsigned int InitialControl;
    unsigned int Status;
    unsigned int ClearResult;
    int Error;

    p_controlfp = (CONTROLFP)GetProcAddress(Ucrt, "_controlfp");
    p_control87 = (CONTROLFP)GetProcAddress(Ucrt, "_control87");
    p_statusfp = (STATUSFP)GetProcAddress(Ucrt, "_statusfp");
    p_clearfp = (CLEARFP)GetProcAddress(Ucrt, "_clearfp");
    p_fpreset = (FPRESET)GetProcAddress(Ucrt, "_fpreset");
    ok(p_controlfp && p_control87 && p_statusfp && p_clearfp && p_fpreset, "floating-point control exports are missing\n");
    if (!p_controlfp || !p_control87 || !p_statusfp || !p_clearfp || !p_fpreset)
        return;

    InitialControl = p_controlfp(0, 0);
    ok(InitialControl == 0x0008001fu, "initial control %x expected 0008001f\n", InitialControl);
    ok(p_control87(0, 0) == InitialControl, "initial control87 differs from controlfp\n");
    ok(p_statusfp() == 0, "initial status %x expected 0\n", p_statusfp());

    p_clearfp();
    Sink = One / Zero;
    (void)Sink;
    Status = p_statusfp();
    ok(Status == _SW_ZERODIVIDE, "divide status %x expected %x\n", Status, (unsigned int)_SW_ZERODIVIDE);

    errno = 7;
    ClearResult = p_clearfp();
    Error = errno;
    ok(ClearResult == _SW_ZERODIVIDE, "clear result %x expected %x\n", ClearResult, (unsigned int)_SW_ZERODIVIDE);
    ok(p_statusfp() == 0, "status after clear %x expected 0\n", p_statusfp());
    ok(Error == 7, "clear errno %d expected 7\n", Error);

    p_controlfp(_RC_UP, _MCW_RC);
    ok(p_controlfp(0, 0) == 0x0008021fu, "round-up control %x expected 0008021f\n", p_controlfp(0, 0));
    p_clearfp();
    Sink = One / Zero;
    (void)Sink;
    p_fpreset();
    ok(p_controlfp(0, 0) == InitialControl, "fpreset control %x expected %x\n", p_controlfp(0, 0), InitialControl);
    ok(p_control87(0, 0) == InitialControl, "fpreset control87 %x expected %x\n", p_control87(0, 0), InitialControl);
    ok(p_statusfp() == 0, "fpreset status %x expected 0\n", p_statusfp());

#if defined(_M_AMD64)
    WriteMxcsr(0x00009fe1u);
    WriteX87Control(0x037fu);
    ok(ReadMxcsr() == 0x00009fe1u, "mxcsr setup %x expected 9fe1\n", ReadMxcsr());
    ok(ReadX87Control() == 0x037f, "x87 control setup %x expected 037f\n", ReadX87Control());
    errno = 7;
    p_fpreset();
    Error = errno;
    ok(ReadMxcsr() == 0x00001f80u, "fpreset mxcsr %x expected 1f80\n", ReadMxcsr());
    ok(ReadX87Control() == 0x037f, "fpreset x87 control %x expected unchanged 037f\n", ReadX87Control());
    ok(Error == 7, "fpreset errno %d expected 7\n", Error);

    WriteMxcsr(0x00001f80u);
    WriteX87Control(0x027f);
    {
        volatile double XZero = 0.0;
        __asm__ __volatile__("fld1\n\t"
                             "fdivl %[zero]\n\t"
                             "fstp %%st(0)"
                             : : [zero] "m" (XZero) : "st");
    }
    ok((ReadX87Status() & 4u) == 4u, "x87 status setup %x expected zerodivide bit\n", ReadX87Status());
    ok((ReadX87Status() & 1u) == 0, "x87 status invalid %x expected clear\n", ReadX87Status());
    p_fpreset();
    ok(ReadX87Status() == 4u, "fpreset x87 status %x expected unchanged zerodivide\n", ReadX87Status());

    WriteMxcsr(0x00001f80u);
    {
        volatile double XZero = 0.0;
        volatile double XOne = 1.0;
        volatile double XSink;
        XSink = XOne / XZero;
        (void)XSink;
    }
    ok((ReadMxcsr() & 4u) == 4u, "mxcsr status setup %x expected zerodivide bit\n", ReadMxcsr());
    p_fpreset();
    ok((ReadMxcsr() & 0x3fu) == 0, "fpreset mxcsr status %x expected clear\n", ReadMxcsr() & 0x3fu);
#endif

    p_controlfp(InitialControl, 0xffffffffu);
    p_clearfp();
}
