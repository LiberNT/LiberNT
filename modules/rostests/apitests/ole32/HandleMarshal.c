/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the window and GDI handle wire marshalers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <objbase.h>
#include <pseh/pseh2.h>

typedef ULONG (__RPC_USER *SIZE_FN)(ULONG *, ULONG, HANDLE *);
typedef unsigned char *(__RPC_USER *MARSHAL_FN)(ULONG *, unsigned char *, HANDLE *);
typedef void (__RPC_USER *FREE_FN)(ULONG *, HANDLE *);

typedef struct _MARSHALER
{
    SIZE_FN Size;
    MARSHAL_FN Marshal;
    MARSHAL_FN Unmarshal;
    FREE_FN Free;
} MARSHALER;

static
BOOL
GetMarshaler(
    _In_ HMODULE Module,
    _In_ PCSTR Type,
    _In_ PCSTR Suffix,
    _Out_ MARSHALER *Marshaler)
{
    char Name[64];

    sprintf(Name, "%s_UserSize%s", Type, Suffix);
    Marshaler->Size = (SIZE_FN)GetProcAddress(Module, Name);
    sprintf(Name, "%s_UserMarshal%s", Type, Suffix);
    Marshaler->Marshal = (MARSHAL_FN)GetProcAddress(Module, Name);
    sprintf(Name, "%s_UserUnmarshal%s", Type, Suffix);
    Marshaler->Unmarshal = (MARSHAL_FN)GetProcAddress(Module, Name);
    sprintf(Name, "%s_UserFree%s", Type, Suffix);
    Marshaler->Free = (FREE_FN)GetProcAddress(Module, Name);
    return Marshaler->Size && Marshaler->Marshal && Marshaler->Unmarshal && Marshaler->Free;
}

static
VOID
TestRoundTrip(
    _In_ const MARSHALER *M,
    _In_ PCSTR What,
    _In_ ULONG Context,
    _In_ ULONG Start,
    _In_ HANDLE Handle)
{
    __declspec(align(16)) unsigned char Buffer[48];
    ULONG Flags = MAKELONG(Context, NDR_LOCAL_DATA_REPRESENTATION);
    ULONG Aligned = (Start + 3) & ~3UL, Value = (ULONG)(ULONG_PTR)Handle, Index;
    unsigned char *End;
    HANDLE Out = (HANDLE)(ULONG_PTR)0x5555;

    memset(Buffer, 0xcc, sizeof(Buffer));
    ok(M->Size(&Flags, Start, &Handle) == Aligned + 8, "%s ctx %lu start %lu: size %lu\n", What, Context, Start,
       M->Size(&Flags, Start, &Handle));
    End = M->Marshal(&Flags, Buffer + Start, &Handle);
    ok(End == Buffer + Aligned + 8, "%s ctx %lu start %lu: end %Id\n", What, Context, Start, End - Buffer);
    for (Index = 0; Index < Start; Index++)
        ok(Buffer[Index] == 0xcc, "%s ctx %lu start %lu: byte %lu %02x\n", What, Context, Start, Index, Buffer[Index]);
    for (; Index < Aligned; Index++)
        ok(Buffer[Index] == 0, "%s ctx %lu start %lu: padding %lu %02x\n", What, Context, Start, Index, Buffer[Index]);
    ok(*(ULONG UNALIGNED *)(Buffer + Aligned) == WDT_INPROC_CALL, "%s ctx %lu start %lu: context %lx\n", What, Context,
       Start, *(ULONG UNALIGNED *)(Buffer + Aligned));
    ok(*(ULONG UNALIGNED *)(Buffer + Aligned + 4) == Value, "%s ctx %lu start %lu: handle %lx\n", What, Context,
       Start, *(ULONG UNALIGNED *)(Buffer + Aligned + 4));
    ok(Buffer[Aligned + 8] == 0xcc, "%s ctx %lu start %lu: past the end %02x\n", What, Context, Start,
       Buffer[Aligned + 8]);
    End = M->Unmarshal(&Flags, Buffer + Start, &Out);
    ok(End == Buffer + Aligned + 8, "%s ctx %lu start %lu: unmarshal end %Id\n", What, Context, Start, End - Buffer);
    ok(Out == (HANDLE)(LONG_PTR)(LONG)Value, "%s ctx %lu start %lu: unmarshaled %p\n", What, Context, Start, Out);
    M->Free(&Flags, &Out);
}

static
VOID
TestRemote(
    _In_ const MARSHALER *M,
    _In_ PCSTR What)
{
    __declspec(align(16)) unsigned char Buffer[16];
    ULONG Flags = MAKELONG(MSHCTX_DIFFERENTMACHINE, NDR_LOCAL_DATA_REPRESENTATION);
    HANDLE Handle = (HANDLE)(ULONG_PTR)0x1234;
    DWORD Code;

    Code = 0;
    _SEH2_TRY
    {
        M->Size(&Flags, 0, &Handle);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Code == RPC_S_INVALID_TAG, "%s: size raised %lx\n", What, Code);
    Code = 0;
    _SEH2_TRY
    {
        M->Marshal(&Flags, Buffer, &Handle);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Code == RPC_S_INVALID_TAG, "%s: marshal raised %lx\n", What, Code);

    Flags = MAKELONG(MSHCTX_LOCAL, NDR_LOCAL_DATA_REPRESENTATION);
    memset(Buffer, 0, sizeof(Buffer));
    *(ULONG *)Buffer = WDT_REMOTE_CALL;
    Code = 0;
    _SEH2_TRY
    {
        M->Unmarshal(&Flags, Buffer, &Handle);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Code == RPC_S_INVALID_TAG, "%s: unmarshal of a remote handle raised %lx\n", What, Code);

    *(ULONG *)Buffer = 0x12345678;
    Code = 0;
    _SEH2_TRY
    {
        M->Unmarshal(&Flags, Buffer, &Handle);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Code == RPC_S_INVALID_TAG, "%s: unmarshal of an unknown context raised %lx\n", What, Code);
}

START_TEST(HandleMarshal)
{
    static const PCSTR Types[] = { "HACCEL", "HBRUSH", "HDC", "HICON", "HMENU", "HWND" };
    static const PCSTR Suffixes[] = { "", "64" };
    static const ULONG Contexts[] = { MSHCTX_INPROC, MSHCTX_LOCAL, MSHCTX_NOSHAREDMEM };
    static const ULONG Starts[] = { 0, 1, 2, 3, 4, 5, 8 };
    HMODULE Ole32 = GetModuleHandleW(L"ole32.dll");
    HANDLE Handles[2];
    MARSHALER M;
    char What[32];
    ULONG T, S, C, P, H;

    Handles[0] = (HANDLE)(ULONG_PTR)0x123456789abcULL;
    Handles[1] = (HANDLE)(ULONG_PTR)0x80001234UL;
    for (T = 0; T < RTL_NUMBER_OF(Types); T++)
    {
        for (S = 0; S < RTL_NUMBER_OF(Suffixes); S++)
        {
            sprintf(What, "%s%s", Types[T], Suffixes[S]);
            if (!GetMarshaler(Ole32, Types[T], Suffixes[S], &M))
            {
                ok(sizeof(void *) == 4 && S == 1, "%s is missing\n", What);
                continue;
            }
            for (C = 0; C < RTL_NUMBER_OF(Contexts); C++)
                for (P = 0; P < RTL_NUMBER_OF(Starts); P++)
                    for (H = 0; H < RTL_NUMBER_OF(Handles); H++)
                        TestRoundTrip(&M, What, Contexts[C], Starts[P], Handles[H]);
            TestRemote(&M, What);
        }
    }
}
