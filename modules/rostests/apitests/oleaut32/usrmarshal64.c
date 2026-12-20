/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exports of the oleaut32 64-bit user-marshal routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <propidl.h>

static const char *const UserMarshal64Routines[] =
{
    "BSTR_UserSize64",
    "BSTR_UserMarshal64",
    "BSTR_UserUnmarshal64",
    "BSTR_UserFree64",
    "VARIANT_UserSize64",
    "VARIANT_UserMarshal64",
    "VARIANT_UserUnmarshal64",
    "VARIANT_UserFree64",
    "LPSAFEARRAY_UserSize64",
    "LPSAFEARRAY_UserMarshal64",
    "LPSAFEARRAY_UserUnmarshal64",
    "LPSAFEARRAY_UserFree64",
};

START_TEST(usrmarshal64)
{
    HMODULE Module;
    ULONG Index;

    if (sizeof(void *) < 8)
    {
        skip("the 64-bit user-marshal routines exist only in 64-bit oleaut32\n");
        return;
    }

    Module = LoadLibraryW(L"oleaut32.dll");
    ok(Module != NULL, "LoadLibraryW(oleaut32.dll) failed, error %lu\n", GetLastError());
    if (!Module)
        return;

    for (Index = 0; Index < ARRAYSIZE(UserMarshal64Routines); Index++)
    {
        ok(GetProcAddress(Module, UserMarshal64Routines[Index]) != NULL,
           "%s is not exported\n", UserMarshal64Routines[Index]);
    }

    FreeLibrary(Module);
}


static SAFEARRAY *RoundTripInterfaceArray(SAFEARRAY *Source)
{
    RPC_MESSAGE Message = {0};
    MIDL_STUB_MESSAGE Stub = {0};
    USER_MARSHAL_CB Callback = {0};
    SAFEARRAY *Copy = NULL;
    unsigned char *Buffer, *End;
    ULONG Size;

    Stub.RpcMsg = &Message;
    Stub.pfnAllocate = CoTaskMemAlloc;
    Stub.pfnFree = CoTaskMemFree;
    Callback.Flags = MAKELONG(MSHCTX_LOCAL, NDR_LOCAL_DATA_REPRESENTATION);
    Callback.pStubMsg = &Stub;
    Callback.Signature = USER_MARSHAL_CB_SIGNATURE;
    Callback.CBType = USER_MARSHAL_CB_BUFFER_SIZE;
    Size = LPSAFEARRAY_UserSize(&Callback.Flags, 0, &Source);
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    ok(Buffer != NULL, "Could not allocate the interface array buffer.\n");
    if (!Buffer)
        return NULL;

    Message.Buffer = Buffer;
    Message.BufferLength = Size;
    Stub.Buffer = Stub.BufferStart = Buffer;
    Stub.BufferEnd = Buffer + Size;
    Callback.CBType = USER_MARSHAL_CB_MARSHALL;
    End = LPSAFEARRAY_UserMarshal(&Callback.Flags, Buffer, &Source);
    ok(End > Buffer && End <= Buffer + Size, "The interface array exceeded its buffer.\n");
    Callback.CBType = USER_MARSHAL_CB_UNMARSHALL;
    End = LPSAFEARRAY_UserUnmarshal(&Callback.Flags, Buffer, &Copy);
    ok(End > Buffer && End <= Buffer + Size && Copy, "Unmarshalling the interface array returned %p.\n", Copy);
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Copy;
}

static void CheckInterfaceArray(VARTYPE Type, REFIID Iid, IStream *Stream)
{
    SAFEARRAYBOUND Bounds = {Stream ? 1 : 0, -2};
    SAFEARRAY *Source, *Copy;
    STATSTG Stat;
    IStream *Element = NULL;
    VARTYPE CopyType = VT_EMPTY;
    LONG Lower = 0, Upper = 0, Index = Bounds.lLbound;
    GUID CopyIid = {0};
    HRESULT Hr, TypeStatus, IidStatus;

    Source = SafeArrayCreateEx(Type, 1, &Bounds, (void *)Iid);
    ok(Source != NULL, "Creating interface array type %u failed.\n", Type);
    if (!Source)
        return;
    if (Stream)
    {
        Hr = SafeArrayPutElement(Source, &Index, Stream);
        ok(Hr == S_OK, "Storing the stream returned %#lx.\n", Hr);
    }

    Copy = RoundTripInterfaceArray(Source);
    SafeArrayDestroy(Source);
    if (!Copy)
        return;

    TypeStatus = SafeArrayGetVartype(Copy, &CopyType);
    ok(TypeStatus == S_OK && CopyType == Type, "Type %u restored as %u, status %#lx.\n", Type, CopyType, TypeStatus);
    IidStatus = SafeArrayGetIID(Copy, &CopyIid);
    ok(IidStatus == S_OK && IsEqualIID(Iid, &CopyIid), "IID for type %u was not restored, status %#lx.\n", Type, IidStatus);
    Hr = SafeArrayGetLBound(Copy, 1, &Lower);
    ok(Hr == S_OK && Lower == Bounds.lLbound, "Restored lower bound %ld, status %#lx.\n", Lower, Hr);
    Hr = SafeArrayGetUBound(Copy, 1, &Upper);
    ok(Hr == S_OK && Upper == Bounds.lLbound + (LONG)Bounds.cElements - 1,
            "Restored upper bound %ld, status %#lx.\n", Upper, Hr);

    if (Stream && SUCCEEDED(TypeStatus) && SUCCEEDED(IidStatus))
    {
        Hr = SafeArrayGetElement(Copy, &Index, &Element);
        ok(Hr == S_OK && Element, "Reading the restored stream returned %#lx, %p.\n", Hr, Element);
        if (Element)
        {
            Hr = IStream_Stat(Element, &Stat, STATFLAG_NONAME);
            ok(Hr == S_OK && Stat.cbSize.QuadPart == 3, "Restored stream Stat returned %#lx.\n", Hr);
            IStream_Release(Element);
        }
    }
    SafeArrayDestroy(Copy);
}

START_TEST(safearray_iid)
{
    IStream *Stream = NULL;
    ULONG Written = 0;
    HRESULT Hr;

    Hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(Hr), "Initialising COM returned %#lx.\n", Hr);
    if (FAILED(Hr))
        return;

    Hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(Hr == S_OK && Stream, "Creating an interface for the array returned %#lx, %p.\n", Hr, Stream);
    if (Stream)
    {
        Hr = IStream_Write(Stream, "ABC", 3, &Written);
        ok(Hr == S_OK && Written == 3, "Writing the stream returned %#lx, %lu bytes.\n", Hr, Written);
        CheckInterfaceArray(VT_UNKNOWN, &IID_IStream, Stream);
        IStream_Release(Stream);
    }
    CheckInterfaceArray(VT_DISPATCH, &IID_IDispatch, NULL);

    CoUninitialize();
}
