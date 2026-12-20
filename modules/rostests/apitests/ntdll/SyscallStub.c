#include "precomp.h"

#ifdef _M_AMD64
static void
CheckStub(PCSTR Name)
{
    static const UCHAR Head[] = { 0x4c, 0x8b, 0xd1, 0xb8 };
    static const UCHAR Tail[] = { 0xf6, 0x04, 0x25, 0x08, 0x03, 0xfe, 0x7f, 0x01,
                                  0x75, 0x03, 0x0f, 0x05, 0xc3, 0xcd, 0x2e, 0xc3 };
    const UCHAR *Stub;

    Stub = (const UCHAR *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), Name);
    ok(Stub != NULL, "%s not exported\n", Name);
    if (!Stub)
        return;

    ok(!memcmp(Stub, Head, sizeof(Head)),
       "%s starts with %02x %02x %02x %02x\n", Name, Stub[0], Stub[1], Stub[2], Stub[3]);
    ok(!memcmp(Stub + 8, Tail, sizeof(Tail)),
       "%s bytes 8-23: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
       Name, Stub[8], Stub[9], Stub[10], Stub[11], Stub[12], Stub[13], Stub[14], Stub[15],
       Stub[16], Stub[17], Stub[18], Stub[19], Stub[20], Stub[21], Stub[22], Stub[23]);
}
#endif

START_TEST(SyscallStub)
{
#ifdef _M_AMD64
    CheckStub("NtClose");
    CheckStub("NtCreateFile");
    CheckStub("NtMapViewOfSection");
    CheckStub("ZwMapViewOfSection");
#endif
}
