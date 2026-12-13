/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the HSTRING wire marshalers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <objbase.h>
#include <rpcndr.h>
#include <winstring.h>

typedef ULONG (__RPC_USER *SIZE_FN)(ULONG *, ULONG, HSTRING *);
typedef unsigned char *(__RPC_USER *MARSHAL_FN)(ULONG *, unsigned char *, HSTRING *);
typedef void (__RPC_USER *FREE_FN)(ULONG *, HSTRING *);

typedef struct _MARSHALER
{
    SIZE_FN Size;
    MARSHAL_FN Marshal;
    MARSHAL_FN Unmarshal;
    FREE_FN Free;
} MARSHALER;

typedef struct _RESULT
{
    ULONG Size;
    ULONG End;
    ULONG UnmarshalEnd;
    unsigned char Bytes[80];
    HSTRING Unmarshaled;
} RESULT;

static HRESULT (WINAPI *pWindowsCreateString)(LPCWSTR, UINT32, HSTRING *);
static HRESULT (WINAPI *pWindowsDeleteString)(HSTRING);
static HRESULT (WINAPI *pWindowsCompareStringOrdinal)(HSTRING, HSTRING, INT32 *);

static
VOID
InitCallback(
    _Out_ USER_MARSHAL_CB *Callback,
    _Out_ PMIDL_STUB_MESSAGE StubMessage,
    _Out_ PRPC_MESSAGE RpcMessage,
    _In_opt_ unsigned char *Buffer,
    _In_ ULONG Size,
    _In_ ULONG Context)
{
    memset(RpcMessage, 0, sizeof(*RpcMessage));
    RpcMessage->Buffer = Buffer;
    RpcMessage->BufferLength = Size;
    memset(StubMessage, 0, sizeof(*StubMessage));
    StubMessage->RpcMsg = RpcMessage;
    StubMessage->Buffer = Buffer;
    memset(Callback, 0, sizeof(*Callback));
    Callback->Flags = MAKELONG(Context, NDR_LOCAL_DATA_REPRESENTATION);
    Callback->pStubMsg = StubMessage;
    Callback->Signature = USER_MARSHAL_CB_SIGNATURE;
    Callback->CBType = Buffer ? USER_MARSHAL_CB_UNMARSHALL : USER_MARSHAL_CB_BUFFER_SIZE;
}

static
VOID
Run(
    _In_ const MARSHALER *M,
    _In_ ULONG Context,
    _In_ ULONG Start,
    _In_ HSTRING String,
    _Out_ RESULT *Result)
{
    __declspec(align(16)) unsigned char Buffer[80];
    MIDL_STUB_MESSAGE StubMessage;
    RPC_MESSAGE RpcMessage;
    USER_MARSHAL_CB Callback;
    unsigned char *End;

    memset(Buffer, 0xcc, sizeof(Buffer));
    InitCallback(&Callback, &StubMessage, &RpcMessage, NULL, 0, Context);
    Result->Size = M->Size(&Callback.Flags, Start, &String);
    InitCallback(&Callback, &StubMessage, &RpcMessage, Buffer + Start, Result->Size, Context);
    End = M->Marshal(&Callback.Flags, Buffer + Start, &String);
    Result->End = (ULONG)(End - Buffer);
    memcpy(Result->Bytes, Buffer, sizeof(Buffer));
    Result->Unmarshaled = NULL;
    StubMessage.Buffer = Buffer + Start;
    End = M->Unmarshal(&Callback.Flags, Buffer + Start, &Result->Unmarshaled);
    Result->UnmarshalEnd = (ULONG)(End - Buffer);
}

START_TEST(HStringMarshal)
{
    static const ULONG Contexts[] = { MSHCTX_INPROC, MSHCTX_LOCAL };
    static const ULONG Starts[] = { 0, 1, 4, 8 };
    HMODULE Combase = LoadLibraryW(L"combase.dll");
    MARSHALER Plain, Wide;
    RESULT A, B;
    HSTRING Strings[2] = { NULL, NULL };
    ULONG C, S, I, J, Header;
    MIDL_STUB_MESSAGE StubMessage;
    RPC_MESSAGE RpcMessage;
    USER_MARSHAL_CB Callback;
    INT32 Order;

    if (sizeof(void *) == 4)
    {
        skip("the 64-bit marshalers exist on 64-bit Windows only\n");
        return;
    }
    pWindowsCreateString = (void *)GetProcAddress(Combase, "WindowsCreateString");
    pWindowsDeleteString = (void *)GetProcAddress(Combase, "WindowsDeleteString");
    pWindowsCompareStringOrdinal = (void *)GetProcAddress(Combase, "WindowsCompareStringOrdinal");
    Plain.Size = (SIZE_FN)GetProcAddress(Combase, "HSTRING_UserSize");
    Plain.Marshal = (MARSHAL_FN)GetProcAddress(Combase, "HSTRING_UserMarshal");
    Plain.Unmarshal = (MARSHAL_FN)GetProcAddress(Combase, "HSTRING_UserUnmarshal");
    Plain.Free = (FREE_FN)GetProcAddress(Combase, "HSTRING_UserFree");
    Wide.Size = (SIZE_FN)GetProcAddress(Combase, "HSTRING_UserSize64");
    Wide.Marshal = (MARSHAL_FN)GetProcAddress(Combase, "HSTRING_UserMarshal64");
    Wide.Unmarshal = (MARSHAL_FN)GetProcAddress(Combase, "HSTRING_UserUnmarshal64");
    Wide.Free = (FREE_FN)GetProcAddress(Combase, "HSTRING_UserFree64");
    ok(Plain.Size && Plain.Marshal && Plain.Unmarshal && Plain.Free, "missing HSTRING marshalers\n");
    ok(Wide.Size && Wide.Marshal && Wide.Unmarshal && Wide.Free, "missing 64-bit HSTRING marshalers\n");
    if (!Plain.Size || !Wide.Size || !Wide.Marshal || !Wide.Unmarshal || !Wide.Free)
        return;

    ok(pWindowsCreateString(L"marshal_test1", 13, &Strings[1]) == S_OK, "WindowsCreateString failed\n");
    for (I = 0; I < 2; I++)
    {
        for (C = 0; C < RTL_NUMBER_OF(Contexts); C++)
        {
            for (S = 0; S < RTL_NUMBER_OF(Starts); S++)
            {
                Run(&Plain, Contexts[C], Starts[S], Strings[I], &A);
                Run(&Wide, Contexts[C], Starts[S], Strings[I], &B);
                Header = (Starts[S] + 7) & ~7UL;
                ok(B.Size == A.Size, "string %lu ctx %lu start %lu: size %lu, %lu\n", I, Contexts[C], Starts[S],
                   B.Size, A.Size);
                ok(B.End == A.End && B.End == B.Size, "string %lu ctx %lu start %lu: end %lu, %lu, size %lu\n", I,
                   Contexts[C], Starts[S], B.End, A.End, B.Size);
                ok(B.UnmarshalEnd == B.End, "string %lu ctx %lu start %lu: unmarshal end %lu\n", I, Contexts[C],
                   Starts[S], B.UnmarshalEnd);
                ok(!memcmp(B.Bytes, A.Bytes, sizeof(A.Bytes)), "string %lu ctx %lu start %lu: bytes differ\n", I,
                   Contexts[C], Starts[S]);
                ok(*(ULONG *)(B.Bytes + Header) == WDT_INPROC64_CALL, "string %lu ctx %lu start %lu: context %lx\n",
                   I, Contexts[C], Starts[S], *(ULONG *)(B.Bytes + Header));
                for (J = 0; J < Starts[S]; J++)
                    ok(B.Bytes[J] == 0xcc, "string %lu ctx %lu start %lu: byte %lu %02x\n", I, Contexts[C],
                       Starts[S], J, B.Bytes[J]);
                for (; J < Header; J++)
                    ok(B.Bytes[J] == (Contexts[C] == MSHCTX_INPROC ? 0xcc : 0), "string %lu ctx %lu start %lu: "
                       "padding %lu %02x\n", I, Contexts[C], Starts[S], J, B.Bytes[J]);
                if (Contexts[C] == MSHCTX_INPROC)
                {
                    for (J = Header + 4; J < Header + 8; J++)
                        ok(B.Bytes[J] == 0xcc, "string %lu start %lu: gap %lu %02x\n", I, Starts[S], J, B.Bytes[J]);
                    ok(*(HSTRING UNALIGNED *)(B.Bytes + Header + 8) == Strings[I], "string %lu start %lu: handle\n",
                       I, Starts[S]);
                }
                else
                {
                    ok(*(ULONG *)(B.Bytes + Header + 4) == (I ? 26u : 0u), "string %lu start %lu: length %lu\n", I,
                       Starts[S], *(ULONG *)(B.Bytes + Header + 4));
                    ok(!I || !memcmp(B.Bytes + Header + 8, L"marshal_test1", 26), "string %lu start %lu: data\n", I,
                       Starts[S]);
                }
                if (Contexts[C] == MSHCTX_INPROC)
                {
                    ok(B.Unmarshaled == Strings[I], "string %lu start %lu: unmarshaled %p\n", I, Starts[S],
                       B.Unmarshaled);
                }
                else
                {
                    Order = -1;
                    ok(pWindowsCompareStringOrdinal(B.Unmarshaled, Strings[I], &Order) == S_OK && Order == 0,
                       "string %lu start %lu: unmarshaled string differs\n", I, Starts[S]);
                    ok(I == 0 ? B.Unmarshaled == NULL : B.Unmarshaled != Strings[I],
                       "string %lu start %lu: unmarshaled %p\n", I, Starts[S], B.Unmarshaled);
                }
                InitCallback(&Callback, &StubMessage, &RpcMessage, NULL, 0, Contexts[C]);
                Plain.Free(&Callback.Flags, &A.Unmarshaled);
                Wide.Free(&Callback.Flags, &B.Unmarshaled);
            }
        }
    }
    pWindowsDeleteString(Strings[1]);
}
