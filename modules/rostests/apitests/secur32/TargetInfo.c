/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for CredMarshalTargetInfo and CredUnmarshalTargetInfo
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#include <wincred.h>

typedef LONG (NTAPI *MARSHAL)(PCREDENTIAL_TARGET_INFORMATIONW, PUSHORT *, PULONG);
typedef LONG (NTAPI *UNMARSHAL)(PUSHORT, ULONG, PCREDENTIAL_TARGET_INFORMATIONW *, PULONG);

static MARSHAL pMarshal;
static UNMARSHAL pUnmarshal;

static
BOOL
SameString(
    _In_opt_ PCWSTR Actual,
    _In_opt_ PCWSTR Expected)
{
    if (!Expected || !*Expected)
        return Actual == NULL;
    return Actual && !wcscmp(Actual, Expected);
}

/* A 32-bit process on Windows 11 leaves the two bytes that pad the header uninitialized, characters 34 to 37 */
static
BOOL
SameMarshaled(
    _In_ PCWSTR Actual,
    _In_ ULONG Size,
    _In_ PCWSTR Expected)
{
    return Size == wcslen(Expected) * sizeof(WCHAR) && !memcmp(Actual, Expected, 34 * sizeof(WCHAR)) &&
           !memcmp(Actual + 38, Expected + 38, Size - 38 * sizeof(WCHAR));
}

static
VOID
CheckInfo(
    _In_ PCSTR What,
    _In_ PCREDENTIAL_TARGET_INFORMATIONW Actual,
    _In_ PCREDENTIAL_TARGET_INFORMATIONW Expected)
{
    ok(SameString(Actual->TargetName, Expected->TargetName), "%s: target name\n", What);
    ok(SameString(Actual->NetbiosServerName, Expected->NetbiosServerName), "%s: NetBIOS server\n", What);
    ok(SameString(Actual->DnsServerName, Expected->DnsServerName), "%s: DNS server\n", What);
    ok(SameString(Actual->NetbiosDomainName, Expected->NetbiosDomainName), "%s: NetBIOS domain\n", What);
    ok(SameString(Actual->DnsDomainName, Expected->DnsDomainName), "%s: DNS domain\n", What);
    ok(SameString(Actual->DnsTreeName, Expected->DnsTreeName), "%s: DNS tree\n", What);
    ok(SameString(Actual->PackageName, Expected->PackageName), "%s: package\n", What);
    ok(Actual->Flags == Expected->Flags, "%s: flags %lx\n", What, Actual->Flags);
    ok(Actual->CredTypeCount == Expected->CredTypeCount, "%s: %lu types\n", What, Actual->CredTypeCount);
    if (Actual->CredTypeCount == Expected->CredTypeCount && Expected->CredTypeCount)
        ok(!memcmp(Actual->CredTypes, Expected->CredTypes, Expected->CredTypeCount * sizeof(DWORD)), "%s: types\n",
           What);
}

static
VOID
RoundTrip(
    _In_ PCSTR What,
    _In_ PCREDENTIAL_TARGET_INFORMATIONW Info,
    _In_ PCWSTR Expected)
{
    PCREDENTIAL_TARGET_INFORMATIONW Out = NULL;
    PUSHORT Buffer = NULL;
    ULONG Size = 0, Actual;
    LONG Status;

    Status = pMarshal(Info, &Buffer, &Size);
    ok(Status == STATUS_SUCCESS, "%s: marshal %lx\n", What, Status);
    if (Status != STATUS_SUCCESS)
        return;
    ok(SameMarshaled((PCWSTR)Buffer, Size, Expected), "%s: marshaled [%.*ls] %lu\n",
       What, (int)(Size / sizeof(WCHAR)), (PCWSTR)Buffer, Size);

    Actual = 0x5555;
    Status = pUnmarshal(Buffer, Size, &Out, &Actual);
    ok(Status == STATUS_SUCCESS && Actual == Size, "%s: unmarshal %lx %lu\n", What, Status, Actual);
    if (Status == STATUS_SUCCESS)
    {
        CheckInfo(What, Out, Info);
        CredFree(Out);
    }
    Actual = 0x5555;
    Status = pUnmarshal(Buffer, Size, NULL, &Actual);
    ok(Status == STATUS_SUCCESS && Actual == Size, "%s: validation %lx %lu\n", What, Status, Actual);
    Status = pUnmarshal(Buffer, Size, NULL, NULL);
    ok(Status == STATUS_SUCCESS, "%s: no outputs %lx\n", What, Status);

    Actual = 0x5555;
    Status = pUnmarshal(Buffer, Size - sizeof(WCHAR), &Out, &Actual);
    ok(Status == STATUS_INVALID_PARAMETER && Actual == 0x5555, "%s: one character short %lx\n", What, Status);
    Status = pUnmarshal(Buffer, 12, &Out, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "%s: 12 bytes %lx\n", What, Status);
    Status = pUnmarshal(Buffer, 0, &Out, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "%s: no bytes %lx\n", What, Status);
    ((BYTE *)Buffer)[Size - 1] ^= 0xff;
    Status = pUnmarshal(Buffer, Size, &Out, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "%s: damaged size %lx\n", What, Status);
    ((BYTE *)Buffer)[Size - 1] ^= 0xff;
    ((BYTE *)Buffer)[0] ^= 0x7f;
    Status = pUnmarshal(Buffer, Size, &Out, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "%s: damaged header %lx\n", What, Status);
    CredFree(Buffer);
}

START_TEST(TargetInfo)
{
    static const WCHAR Prefix[] = L"Domain:target=server";
    CREDENTIAL_TARGET_INFORMATIONW Info = { 0 };
    PCREDENTIAL_TARGET_INFORMATIONW Out;
    DWORD Types[3] = { 1, 2, 0x1234 };
    WCHAR Combined[256];
    PUSHORT Buffer;
    ULONG Size, Actual;
    LONG Status;
    HMODULE Secur32 = LoadLibraryW(L"secur32.dll");

    pMarshal = (MARSHAL)GetProcAddress(Secur32, "CredMarshalTargetInfo");
    pUnmarshal = (UNMARSHAL)GetProcAddress(Secur32, "CredUnmarshalTargetInfo");
    ok(pMarshal && pUnmarshal, "missing exports\n");
    if (!pMarshal || !pUnmarshal)
        return;

    RoundTrip("empty", &Info, L"1UWhRCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAYBAAAA");
    Info.TargetName = L"";
    Info.PackageName = L"";
    RoundTrip("empty strings", &Info, L"1UWhRCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAYBAAAA");
    Info.TargetName = L"t";
    Info.PackageName = NULL;
    RoundTrip("target", &Info, L"1UWhRCAAAAAAAAAACAAAAAAAAAAAAAAAAAAAAAtaBAAAA");
    Info.TargetName = NULL;
    Info.Flags = 1;
    RoundTrip("flags", &Info, L"1UWhRGAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAYBAAAA");
    Info.TargetName = L"t";
    Info.NetbiosServerName = L"nbs";
    Info.DnsServerName = L"dns.srv";
    Info.NetbiosDomainName = L"NBD";
    Info.DnsDomainName = L"dom.com";
    Info.DnsTreeName = L"tree.com";
    Info.PackageName = L"Kerberos";
    Info.Flags = 0x11;
    Info.CredTypeCount = RTL_NUMBER_OF(Types);
    Info.CredTypes = Types;
    RoundTrip("everything", &Info, L"1UWhRGBAAAwAAAAACAgBA4AAGAgDAABAQAAAAABAAAAIAAAAANSAAAtnbsdns.srvNBDdom.comtree.comKerberosCDAAAA");

    memset(&Info, 0, sizeof(Info));
    Info.TargetName = L"server";
    Info.PackageName = L"NTLM";
    Info.Flags = 2;
    Status = pMarshal(&Info, &Buffer, &Size);
    ok(Status == STATUS_SUCCESS, "marshal %lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;
    wcscpy(Combined, Prefix);
    memcpy(Combined + wcslen(Prefix), Buffer, Size);
    Actual = 0x5555;
    Out = NULL;
    Status = pUnmarshal((PUSHORT)Combined, (ULONG)(wcslen(Prefix) * sizeof(WCHAR) + Size), &Out, &Actual);
    ok(Status == STATUS_SUCCESS && Actual == Size, "after a target name: %lx %lu\n", Status, Actual);
    if (Status == STATUS_SUCCESS)
    {
        CheckInfo("after a target name", Out, &Info);
        CredFree(Out);
    }
    Actual = 0x5555;
    Status = pUnmarshal((PUSHORT)Combined, (ULONG)(wcslen(Prefix) * sizeof(WCHAR) + Size - 1), &Out, &Actual);
    ok(Status == STATUS_INVALID_PARAMETER && Actual == 0x5555, "odd size: %lx %lu\n", Status, Actual);
    Status = pUnmarshal((PUSHORT)Prefix, sizeof(Prefix) - sizeof(WCHAR), &Out, &Actual);
    ok(Status == STATUS_INVALID_PARAMETER, "target name only: %lx\n", Status);
    CredFree(Buffer);
}
