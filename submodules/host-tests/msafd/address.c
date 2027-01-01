/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Socket addresses as strings and back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

int HostPton(int Family, const char *String, void *Address) __asm__("inet_pton");
const char *HostNtop(int Family, const void *Address, char *String, unsigned int Length) __asm__("inet_ntop");
int HostAton(const char *String, void *Address) __asm__("inet_aton");
#define HOST_INET6 10

/* The string functions of ntdll, over those of the host */
static NTSTATUS Give(const char *Text, PWSTR String, PULONG Length)
{
    ULONG Needed = (ULONG)strlen(Text) + 1, i;

    if (*Length < Needed)
    {
        *Length = Needed;
        return STATUS_INVALID_PARAMETER;
    }
    for (i = 0; i < Needed; i++)
        String[i] = Text[i];
    *Length = Needed;
    return STATUS_SUCCESS;
}
static BOOL Take(PCWSTR String, char *Text, ULONG Size)
{
    ULONG i;

    for (i = 0; i < Size && String[i] > ' ' && String[i] < 0x7F; i++)
        Text[i] = (char)String[i];
    if (i == Size || String[i])
        return FALSE;
    Text[i] = 0;
    return TRUE;
}
static BOOL TakePort(const char *Text, PUSHORT Port)
{
    ULONG Value = 0, Digits;

    for (Digits = 0; Text[Digits] >= '0' && Text[Digits] <= '9' && Value < 65536; Digits++)
        Value = Value * 10 + Text[Digits] - '0';
    *Port = (USHORT)(Value << 8 | Value >> 8);
    return Digits && !Text[Digits] && Value < 65536;
}
NTSTATUS NTAPI RtlIpv4AddressToStringExW(const IN_ADDR *Address, USHORT Port, PWSTR String, PULONG Length)
{
    const UCHAR *Bytes = (const UCHAR *)Address;
    char Text[32];
    int Used = sprintf(Text, "%u.%u.%u.%u", Bytes[0], Bytes[1], Bytes[2], Bytes[3]);

    if (Port)
        sprintf(Text + Used, ":%u", (USHORT)(Port << 8 | Port >> 8));
    return Give(Text, String, Length);
}
NTSTATUS NTAPI RtlIpv6AddressToStringExW(const IN6_ADDR *Address, ULONG Scope, USHORT Port, PWSTR String, PULONG Length)
{
    char Number[64], Text[128], ScopeText[16] = "";

    HostNtop(HOST_INET6, Address, Number, sizeof(Number));
    if (Scope)
        sprintf(ScopeText, "%%%u", Scope);
    if (Port)
        sprintf(Text, "[%s%s]:%u", Number, ScopeText, (USHORT)(Port << 8 | Port >> 8));
    else
        sprintf(Text, "%s%s", Number, ScopeText);
    return Give(Text, String, Length);
}
NTSTATUS NTAPI RtlIpv4StringToAddressExW(PCWSTR String, BOOLEAN Strict, IN_ADDR *Address, PUSHORT Port)
{
    char Text[64], *Colon;

    HOST_CHECK(!Strict);
    if (!Take(String, Text, sizeof(Text)))
        return STATUS_INVALID_PARAMETER;
    *Port = 0;
    Colon = strchr(Text, ':');
    if (Colon)
        *Colon = 0;
    if (!HostAton(Text, Address) || (Colon && !TakePort(Colon + 1, Port)))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlIpv6StringToAddressExW(PCWSTR String, IN6_ADDR *Address, PULONG Scope, PUSHORT Port)
{
    char Text[128], *Start = Text, *End, *Percent;

    if (!Take(String, Text, sizeof(Text)))
        return STATUS_INVALID_PARAMETER;
    *Port = 0;
    *Scope = 0;
    if (*Text == '[')
    {
        Start++;
        End = strchr(Text, ']');
        if (!End || (End[1] && (End[1] != ':' || !TakePort(End + 2, Port))))
            return STATUS_INVALID_PARAMETER;
        *End = 0;
    }
    Percent = strchr(Start, '%');
    if (Percent)
    {
        *Percent = 0;
        *Scope = (ULONG)atoi(Percent + 1);
    }
    return HostPton(HOST_INET6, Start, Address) == 1 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static INT ToString(PVOID Address, DWORD Length, PWSTR String, PDWORD StringLength)
{
    INT Error = NO_ERROR, Result = WSPAddressToString(Address, Length, NULL, String, StringLength, &Error);

    HOST_CHECK(Result == (Error ? SOCKET_ERROR : 0));
    return Error;
}
static INT ToAddress(PCWSTR String, INT Family, PVOID Address, PINT Length)
{
    INT Error = NO_ERROR, Result = WSPStringToAddress((PWSTR)String, Family, NULL, Address, Length, &Error);

    HOST_CHECK_MSG(Result == (Error ? SOCKET_ERROR : 0), "result %d, error %d", Result, Error);
    return Error;
}
static BOOL Same(PCWSTR A, PCWSTR B)
{
    while (*A && *A == *B)
        A++, B++;
    return *A == *B;
}

static VOID Strings4(VOID)
{
    static const struct { ULONG Address; USHORT Port; PCWSTR String; DWORD Length; } Names[] = {
        { 0x0100007F, 0, L"127.0.0.1", 10 }, { 0x0100007F, 0x5000, L"127.0.0.1:80", 13 },
        { 0xFFFFFFFF, 0xFFFF, L"255.255.255.255:65535", 22 }, { 0, 0, L"0.0.0.0", 8 } };
    SOCKADDR_IN Name;
    WCHAR Text[64];
    DWORD Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Name = Address4(Names[i].Address, Names[i].Port);
        Length = ARRAYSIZE(Text);
        HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == NO_ERROR && Length == Names[i].Length && Same(Text, Names[i].String));
        Length = Names[i].Length;
        HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == NO_ERROR);
        Length = Names[i].Length - 1;
        HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == WSAEFAULT && Length == Names[i].Length);
    }
    Length = 0;
    HOST_CHECK(ToString(&Name, sizeof(Name), NULL, &Length) == WSAEFAULT);
    HOST_CHECK_MSG(Length == 8, "no buffer: length %u", Length);
    HOST_CHECK(ToString(&Name, sizeof(Name), Text, NULL) == WSAEFAULT && ToString(NULL, sizeof(Name), Text, &Length) == WSAEFAULT);
    Length = ARRAYSIZE(Text);
    HOST_CHECK_MSG(ToString(&Name, sizeof(Name) - 1, Text, &Length) == WSAEFAULT, "a short address");
}

static VOID Strings6(VOID)
{
    SOCKADDR_IN6 Name = { AF_INET6 };
    WCHAR Text[80];
    DWORD Length = ARRAYSIZE(Text);

    Name.sin6_addr.u.Byte[15] = 1;
    HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == NO_ERROR && Length == 4 && Same(Text, L"::1"));
    Length = 3;
    HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == WSAEFAULT && Length == 4);
    Name.sin6_port = 0x5000;
    Name.sin6_scope_id = 7;
    Length = ARRAYSIZE(Text);
    HOST_CHECK(ToString(&Name, sizeof(Name), Text, &Length) == NO_ERROR && Same(Text, L"[::1%7]:80"));
    Length = ARRAYSIZE(Text);
    HOST_CHECK_MSG(ToString(&Name, sizeof(Name) - 1, Text, &Length) == WSAEFAULT, "a short address");
}

static VOID Addresses4(VOID)
{
    static const struct { PCWSTR String; ULONG Address; USHORT Port; } Good[] = {
        { L"127.0.0.1", 0x0100007F, 0 }, { L"127.0.0.1:80", 0x0100007F, 0x5000 }, { L"1.2.3.4:65535", 0x04030201, 0xFFFF },
        { L"255.255.255.255", 0xFFFFFFFF, 0 }, { L"127.1", 0x0100007F, 0 }, { L"0x7f.0.0.1", 0x0100007F, 0 }, { L"16909060", 0x04030201, 0 } };
    static const PCWSTR Bad[] = { L"", L"x", L"1.2.3.4.5", L"1.2.3.256", L"1.2.3.4:", L"1.2.3.4:x", L"1.2.3.4:65536", L"1.2.3.4 ",
                                  L"1.2.3.4:80x", L"-1.2.3.4", L":80" };
    struct { SOCKADDR_IN Name; UCHAR After; } Data;
    INT Length, Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Good); i++)
    {
        memset(&Data, 0xCC, sizeof(Data));
        Length = sizeof(SOCKADDR_IN) + 1;
        Error = ToAddress(Good[i].String, AF_INET, &Data, &Length);
        HOST_CHECK_MSG(!Error && Length == sizeof(SOCKADDR_IN) && Data.Name.sin_family == AF_INET && Data.After == 0xCC
                       && Data.Name.sin_addr.s_addr == Good[i].Address && Data.Name.sin_port == Good[i].Port && !Data.Name.sin_zero[7],
                       "address %u: error %d, %#x port %#x", i, Error, (UINT)Data.Name.sin_addr.s_addr, Data.Name.sin_port);
    }
    for (i = 0; i < ARRAYSIZE(Bad); i++)
    {
        Length = sizeof(SOCKADDR_IN);
        Error = ToAddress(Bad[i], AF_INET, &Data, &Length);
        HOST_CHECK_MSG(Error == WSAEINVAL, "bad address %u: error %d", i, Error);
    }
}

static VOID ShortBuffers(VOID)
{
    UCHAR Data[32];
    INT Length = sizeof(SOCKADDR_IN) - 1;

    memset(Data, 0xCC, sizeof(Data));
    HOST_CHECK(ToAddress(L"1.2.3.4", AF_INET, Data, &Length) == WSAEFAULT);
    HOST_CHECK_MSG(Length == sizeof(SOCKADDR_IN), "the length that is needed: %d", Length);
    HOST_CHECK_MSG(Data[0] == 0xCC, "the short buffer is written");
    Length = sizeof(SOCKADDR_IN6) - 1;
    HOST_CHECK(ToAddress(L"::1", AF_INET6, Data, &Length) == WSAEFAULT);
    HOST_CHECK_MSG(Length == sizeof(SOCKADDR_IN6), "the length that is needed: %d", Length);
    Length = sizeof(SOCKADDR_IN);
    HOST_CHECK_MSG(ToAddress(NULL, AF_INET, Data, &Length) == WSAEFAULT, "no string");
    HOST_CHECK_MSG(ToAddress(L"1.2.3.4", AF_INET, NULL, &Length) == WSAEFAULT, "no address");
    HOST_CHECK_MSG(ToAddress(L"1.2.3.4", AF_INET, Data, NULL) == WSAEFAULT, "no length");
}

static VOID WithoutErrorPointer(VOID)
{
    SOCKADDR_IN Name;
    INT Length = sizeof(Name);

    HOST_CHECK(WSPStringToAddress((PWSTR)L"1.2.3.4", AF_INET, NULL, (SOCKADDR *)&Name, &Length, NULL) == 0);
}

static VOID Addresses6(VOID)
{
    SOCKADDR_IN6 Name;
    INT Length = sizeof(Name);

    HOST_CHECK(ToAddress(L"[::1%7]:80", AF_INET6, &Name, &Length) == NO_ERROR && Length == sizeof(Name));
    HOST_CHECK(Name.sin6_family == AF_INET6 && Name.sin6_addr.u.Byte[15] == 1 && Name.sin6_port == 0x5000 && Name.sin6_scope_id == 7);
    HOST_CHECK(Name.sin6_flowinfo == 0);
    HOST_CHECK(ToAddress(L"::1", AF_INET6, &Name, &Length) == NO_ERROR && Name.sin6_port == 0 && Name.sin6_scope_id == 0);
    HOST_CHECK(ToAddress(L"1.2.3.4", AF_INET6, &Name, &Length) == WSAEINVAL && ToAddress(L"::g", AF_INET6, &Name, &Length) == WSAEINVAL);
}

/* The other families have helpers */
static VOID Helpers(VOID)
{
    SOCKADDR Name = { AF_UNIX };
    WCHAR Text[8];
    DWORD StringLength = ARRAYSIZE(Text);
    INT Length = sizeof(Name);

    HOST_CHECK(ToString(&Name, 4, Text, &StringLength) == NO_ERROR && StringLength == 2 && Same(Text, L"u"));
    HOST_CHECK(ToAddress(L"u", AF_UNIX, &Name, &Length) == NO_ERROR && Length == 4 && Name.sa_family == AF_UNIX);
    Sim.HelperResult = WSAEINVAL;
    HOST_CHECK(ToString(&Name, 4, Text, &StringLength) == WSAEINVAL && ToAddress(L"u", AF_UNIX, &Name, &Length) == WSAEINVAL);
    Name.sa_family = 99;
    HOST_CHECK(ToString(&Name, 4, Text, &StringLength) == WSAEAFNOSUPPORT && ToAddress(L"u", 99, &Name, &Length) == WSAEAFNOSUPPORT);
}

int main(void)
{
    RUN(Strings4);
    RUN(Strings6);
    RUN(Addresses4);
    RUN(ShortBuffers);
    RUN(WithoutErrorPointer);
    RUN(Addresses6);
    RUN(Helpers);
    return HOST_CHECK_DONE();
}
