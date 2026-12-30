/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the HBITMAP user marshalers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <objbase.h>
#include <stdio.h>

typedef ULONG (__RPC_USER *SIZE_ROUTINE)(ULONG *, ULONG, HBITMAP *);
typedef unsigned char *(__RPC_USER *MARSHAL_ROUTINE)(ULONG *, unsigned char *, HBITMAP *);
typedef void (__RPC_USER *FREE_ROUTINE)(ULONG *, HBITMAP *);

static const DWORD Bits[8] = { 0x11223344, 0x55667788, 1, 2, 3, 4, 5, 6 };
static const BYTE Header[] = { 0, 0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0, 0x10, 0, 0, 0, 1, 0, 0x20, 0 };

static ULONG Put32(BYTE *Buffer, ULONG Offset, ULONG Value)
{
    memcpy(Buffer + Offset, &Value, sizeof(Value));
    return Offset + sizeof(Value);
}

static ULONG Expected(BOOL Wide, ULONG Context, HBITMAP Bitmap, BYTE *Buffer)
{
    ULONG Offset = 1;
    ULONG64 Handle = (ULONG64)(LONG_PTR)Bitmap;

    memset(Buffer, 0, 256);
    Buffer[0] = 0xcc;
    if (!Wide)
    {
        Offset = Put32(Buffer, 4, Context == MSHCTX_INPROC ? WDT_INPROC_CALL : WDT_REMOTE_CALL);
        Offset = Put32(Buffer, Offset, (ULONG)Handle);
        if (Context == MSHCTX_INPROC || !Bitmap)
            return Offset;
        Offset = Put32(Buffer, Offset, sizeof(Bits));
        memcpy(Buffer + Offset, Header, sizeof(Header));
        Offset += sizeof(Header);
    }
    else
    {
        Offset = Put32(Buffer, 8, Context == MSHCTX_INPROC ? WDT_INPROC64_CALL : WDT_REMOTE_CALL);
        Offset += 4;
        memcpy(Buffer + Offset, &Handle, sizeof(Handle));
        Offset += sizeof(Handle);
        if (Context == MSHCTX_INPROC || !Bitmap)
            return Offset;
        Offset = Put32(Buffer, Offset, sizeof(Bits)) + 4;
        memcpy(Buffer + Offset, Header, sizeof(Header));
        Offset = Put32(Buffer, Offset + sizeof(Header), sizeof(Bits));
    }
    memcpy(Buffer + Offset, Bits, sizeof(Bits));
    return Offset + sizeof(Bits);
}

static VOID TestForm(HMODULE Module, BOOL Wide)
{
    static const ULONG Contexts[] = { MSHCTX_INPROC, MSHCTX_LOCAL, MSHCTX_DIFFERENTMACHINE };
    static const ULONG Sizes[2][2][2] = { { { 8, 8 }, { 8, 68 } }, { { 16, 16 }, { 16, 80 } } };
    const char *Suffix = Wide ? "64" : "";
    SIZE_ROUTINE Size;
    MARSHAL_ROUTINE Marshal, Unmarshal;
    FREE_ROUTINE Free;
    BYTE Buffer[256], Want[256];
    char Name[64];
    ULONG c, b, Flags, Length;
    HBITMAP Bitmap = CreateBitmap(4, 2, 1, 32, Bits), Source, Out;
    unsigned char *End;

    sprintf(Name, "HBITMAP_UserSize%s", Suffix);
    Size = (SIZE_ROUTINE)GetProcAddress(Module, Name);
    sprintf(Name, "HBITMAP_UserMarshal%s", Suffix);
    Marshal = (MARSHAL_ROUTINE)GetProcAddress(Module, Name);
    sprintf(Name, "HBITMAP_UserUnmarshal%s", Suffix);
    Unmarshal = (MARSHAL_ROUTINE)GetProcAddress(Module, Name);
    sprintf(Name, "HBITMAP_UserFree%s", Suffix);
    Free = (FREE_ROUTINE)GetProcAddress(Module, Name);
    ok(Size && Marshal && Unmarshal && Free, "HBITMAP%s exports missing\n", Suffix);
    if (!Size || !Marshal || !Unmarshal || !Free)
        return;

    for (c = 0; c < ARRAYSIZE(Contexts); c++)
    {
        for (b = 0; b < 2; b++)
        {
            Source = b ? Bitmap : NULL;
            Flags = MAKELONG(Contexts[c], NDR_LOCAL_DATA_REPRESENTATION);
            ok(Size(&Flags, 0, &Source) == Sizes[Wide][Contexts[c] != MSHCTX_INPROC][b],
               "%s context %lu bitmap %lu: size %lu\n", Suffix, Contexts[c], b, Size(&Flags, 0, &Source));
            ok(Size(&Flags, 1, &Source) == (Wide ? 8 : 4) + Sizes[Wide][Contexts[c] != MSHCTX_INPROC][b],
               "%s context %lu bitmap %lu: size from 1 %lu\n", Suffix, Contexts[c], b, Size(&Flags, 1, &Source));
            memset(Buffer, 0xcc, sizeof(Buffer));
            End = Marshal(&Flags, Buffer + 1, &Source);
            Length = Expected(Wide, Contexts[c], Source, Want);
            ok(End == Buffer + Length && !memcmp(Buffer, Want, Length) && Buffer[Length] == 0xcc,
               "%s context %lu bitmap %lu: %Id bytes written, %lu expected\n", Suffix, Contexts[c], b,
               End - Buffer, Length);
            Out = (HBITMAP)(ULONG_PTR)0x77;
            End = Unmarshal(&Flags, Buffer + 1, &Out);
            ok(End == Buffer + Length, "%s context %lu bitmap %lu: %Id bytes read\n", Suffix, Contexts[c], b,
               End - Buffer);
            if (Contexts[c] == MSHCTX_INPROC || !Source)
            {
                ok(Out == Source, "%s context %lu bitmap %lu: %p\n", Suffix, Contexts[c], b, Out);
            }
            else
            {
                DWORD Read[8] = { 0 };
                BITMAP Info;

                ok(Out && Out != Source && GetObjectW(Out, sizeof(Info), &Info) == sizeof(Info) &&
                   Info.bmWidth == 4 && Info.bmHeight == 2 && Info.bmBitsPixel == 32 &&
                   GetBitmapBits(Out, sizeof(Read), Read) == sizeof(Read) && !memcmp(Read, Bits, sizeof(Bits)),
                   "%s context %lu: copied bitmap\n", Suffix, Contexts[c]);
            }
            if (Out)
            {
                Free(&Flags, &Out);
                ok(GetObjectType(Out) == OBJ_BITMAP, "%s context %lu bitmap %lu: freed\n", Suffix, Contexts[c], b);
                if (Out != Source)
                    DeleteObject(Out);
            }
        }
    }

    Flags = MAKELONG(MSHCTX_INPROC, NDR_LOCAL_DATA_REPRESENTATION);
    memset(Buffer, 0, sizeof(Buffer));
    Put32(Buffer, Wide ? 8 : 4, 0x12345678);
    _SEH2_TRY
    {
        Unmarshal(&Flags, Buffer + 1, &Out);
        ok(0, "%s: bad context accepted\n", Suffix);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(_SEH2_GetExceptionCode() == RPC_S_INVALID_TAG, "%s: bad context %#lx\n", Suffix, _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    DeleteObject(Bitmap);
}

START_TEST(BitmapMarshal)
{
    HMODULE Ole32 = GetModuleHandleW(L"ole32.dll");

    TestForm(Ole32, FALSE);
    if (sizeof(void *) == 8)
        TestForm(Ole32, TRUE);
}
