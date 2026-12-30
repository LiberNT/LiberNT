/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for DsCrackSpn(2)A/W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <dsparse.h>

/* Each line is what Windows 11 produced for the same call and formatting */
static const char *const Golden[] =
{
    "SN w [http/host.domain.com:80/service] 0 class 5[http] name 8[service] inst 16[host.domain.com] port 80",
    "SN w [http/host] 0 class 5[http] name 5[host] inst 5[host] port 0",
    "SN w [http/host:8080] 0 class 5[http] name 5[host] inst 5[host] port 8080",
    "SN w [http] 87 class 64[~] name 64[~] inst 64[~] port 7777",
    "SN w [/host] 0 class 1[] name 5[host] inst 5[host] port 0",
    "SN w [http/] 0 class 5[http] name 1[] inst 1[] port 0",
    "SN w [http/host:abc] 0 class 5[http] name 5[host] inst 5[host] port 0",
    "SN w [http/host:99999] 0 class 5[http] name 5[host] inst 5[host] port 34463",
    "SN w [http/host:0] 0 class 5[http] name 5[host] inst 5[host] port 0",
    "SN w [a/b/c/d] 87 class 64[~] name 64[~] inst 64[~] port 7777",
    "SN w [http/host/] 0 class 5[http] name 1[] inst 5[host] port 0",
    "SN w [http//svc] 0 class 5[http] name 4[svc] inst 1[] port 0",
    "SN w [HTTP/Host.Dom/Svc.Dom] 0 class 5[HTTP] name 8[Svc.Dom] inst 9[Host.Dom] port 0",
    "SN w [http/host:80:90] 0 class 5[http] name 5[host] inst 5[host] port 80",
    "SN w [http/ho\\/st] 0 class 5[http] name 3[st] inst 4[ho\\] port 0",
    "SN w [ldap/dc1.corp.com/corp.com@CORP.COM] 0 class 5[ldap] name 18[corp.com@CORP.COM] inst 13[dc1.corp.com] port 0",
    "SN w [MSSQLSvc/sql.corp.com:1433] 0 class 9[MSSQLSvc] name 13[sql.corp.com] inst 13[sql.corp.com] port 1433",
    "SN w [http/host:] 0 class 5[http] name 5[host] inst 5[host] port 0",
    "SN w [] 87 class 64[~] name 64[~] inst 64[~] port 7777",
    "SN w [http/host:65535] 0 class 5[http] name 5[host] inst 5[host] port 65535",
    "SN w [http/host:65536] 0 class 5[http] name 5[host] inst 5[host] port 0",
    "SN w [h t t p/host] 0 class 8[h t t p] name 5[host] inst 5[host] port 0",
    "SN small class 111 cc 5 cn 8 ci 16 port 80 c0 7e n[service] in[host.domain.com]",
    "SN lengths only 0 cc 0 cn 0 ci 0 port 80",
    "SN all null 0",
    "SN exact5 0 cc 5",
    "SN exact4 111 cc 5 c0 7e",
    "SN null spn 87",
    "SN a 0 class 5[http] name 8[service] inst 16[host.domain.com] port 80",
    "SN 2w 0 class 5[http] name 5[svc] inst 5[host] port 80",
    "SN 2w zero 87",
    "S2 [http/host:80/svcXXXX] 16 -> 0 class 5[http] name 5[svc] inst 5[host] port 80",
    "S2 [http/host:80/svc] 16 -> 0 class 5[http] name 5[svc] inst 5[host] port 80",
    "S2 [http/host:80/svc] 17 -> 0 class 5[http] name 6[svc] inst 5[host] port 80",
    "S2 [http/hostXX] 9 -> 0 class 5[http] name 6[host] inst 6[host] port 7777",
    "S2 [http/host] 9 -> 0 class 5[http] name 6[host] inst 6[host] port 7777",
    "S2 [http/host:80XX] 12 -> 0 class 5[http] name 5[host] inst 5[host] port 80",
    "S2 [http/host/aXXX] 11 -> 0 class 5[http] name 3[a] inst 5[host] port 7777",
    "S2 [http/host/a] 11 -> 0 class 5[http] name 3[a] inst 5[host] port 7777",
    "S2 [http/XX] 5 -> 0 class 5[http] name 2[] inst 2[] port 7777",
    "S2 [http/host:8099] 12 -> 0 class 5[http] name 5[host] inst 5[host] port 80",
    "S2 [a/b] 3 -> 0 class 2[a] name 3[b] inst 3[b] port 7777",
    "S2 [a/bc] 3 -> 0 class 2[a] name 3[b] inst 3[b] port 7777",
    "S2 a 0 class 5[http] name 5[svc] inst 5[host] port 80",
    "S2 namebuf 3 -> 0 cn 5 [ZZZZZZZ]",
    "S2 namebuf 4 -> 0 cn 5 [ZZZZZZZ]",
    "S2 namebuf 5 -> 0 cn 5 [svc]",
    "S2 hostbuf 4 -> 0 cn 6 [ZZZZZZZ]",
    "S2 hostbuf 5 -> 0 cn 6 [ZZZZZZZ]",
    "S2 hostbuf 6 -> 0 cn 6 [host]",
};

static ULONG GoldenIndex;

static VOID Check(PCSTR Format, ...)
{
    char Line[512];
    va_list Args;

    va_start(Args, Format);
    vsnprintf(Line, sizeof(Line), Format, Args);
    va_end(Args);
    ok(GoldenIndex < ARRAYSIZE(Golden) && !strcmp(Line, Golden[GoldenIndex]), "line %lu: %s, expected %s\n", GoldenIndex,
       Line, GoldenIndex < ARRAYSIZE(Golden) ? Golden[GoldenIndex] : "nothing");
    GoldenIndex++;
}

START_TEST(CrackSpn)
{
    static const WCHAR *Spns[] =
    {
        L"http/host.domain.com:80/service", L"http/host", L"http/host:8080", L"http", L"/host", L"http/", L"http/host:abc",
        L"http/host:99999", L"http/host:0", L"a/b/c/d", L"http/host/", L"http//svc", L"HTTP/Host.Dom/Svc.Dom",
        L"http/host:80:90", L"http/ho\\/st", L"ldap/dc1.corp.com/corp.com@CORP.COM", L"MSSQLSvc/sql.corp.com:1433",
        L"http/host:", L"", L"http/host:65535", L"http/host:65536", L"h t t p/host"
    };
    WCHAR Class[64], Name[64], Instance[64], Small[4];
    DWORD ClassSize, NameSize, InstanceSize, Result;
    USHORT Port;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Spns); i++)
    {
        wcscpy(Class, L"~");
        wcscpy(Name, L"~");
        wcscpy(Instance, L"~");
        ClassSize = NameSize = InstanceSize = 64;
        Port = 7777;
        Result = DsCrackSpnW(Spns[i], &ClassSize, Class, &NameSize, Name, &InstanceSize, Instance, &Port);
        Check("SN w [%ls] %lu class %lu[%ls] name %lu[%ls] inst %lu[%ls] port %u", Spns[i], Result, ClassSize, Class,
              NameSize, Name, InstanceSize, Instance, Port);
    }

    wcscpy(Small, L"~");
    wcscpy(Name, L"~");
    wcscpy(Instance, L"~");
    ClassSize = 4;
    NameSize = InstanceSize = 64;
    Port = 7777;
    Result = DsCrackSpnW(L"http/host.domain.com:80/service", &ClassSize, Small, &NameSize, Name, &InstanceSize, Instance,
                         &Port);
    Check("SN small class %lu cc %lu cn %lu ci %lu port %u c0 %x n[%ls] in[%ls]", Result, ClassSize, NameSize,
          InstanceSize, Port, Small[0], Name, Instance);
    ClassSize = NameSize = InstanceSize = 0;
    Port = 7777;
    Result = DsCrackSpnW(L"http/host.domain.com:80/service", &ClassSize, NULL, &NameSize, NULL, &InstanceSize, NULL, &Port);
    Check("SN lengths only %lu cc %lu cn %lu ci %lu port %u", Result, ClassSize, NameSize, InstanceSize, Port);
    Result = DsCrackSpnW(L"http/host.domain.com:80/service", NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    Check("SN all null %lu", Result);
    ClassSize = 5;
    Result = DsCrackSpnW(L"http/host", &ClassSize, Class, NULL, NULL, NULL, NULL, NULL);
    Check("SN exact5 %lu cc %lu", Result, ClassSize);
    ClassSize = 4;
    Small[0] = L'~';
    Result = DsCrackSpnW(L"http/host", &ClassSize, Small, NULL, NULL, NULL, NULL, NULL);
    Check("SN exact4 %lu cc %lu c0 %x", Result, ClassSize, Small[0]);
    Result = DsCrackSpnW(NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    Check("SN null spn %lu", Result);
    {
        char ClassA[64] = "~", NameA[64] = "~", InstanceA[64] = "~";

        ClassSize = NameSize = InstanceSize = 64;
        Port = 7777;
        Result = DsCrackSpnA("http/host.domain.com:80/service", &ClassSize, ClassA, &NameSize, NameA, &InstanceSize,
                             InstanceA, &Port);
        Check("SN a %lu class %lu[%s] name %lu[%s] inst %lu[%s] port %u", Result, ClassSize, ClassA, NameSize, NameA,
              InstanceSize, InstanceA, Port);
    }
    wcscpy(Class, L"~");
    wcscpy(Name, L"~");
    wcscpy(Instance, L"~");
    ClassSize = NameSize = InstanceSize = 64;
    Port = 7777;
    Result = DsCrackSpn2W(L"http/host:80/svcXXXX", 16, &ClassSize, Class, &NameSize, Name, &InstanceSize, Instance, &Port);
    Check("SN 2w %lu class %lu[%ls] name %lu[%ls] inst %lu[%ls] port %u", Result, ClassSize, Class, NameSize, Name,
          InstanceSize, Instance, Port);
    ClassSize = NameSize = InstanceSize = 64;
    Result = DsCrackSpn2W(L"http/host", 0, &ClassSize, Class, &NameSize, Name, &InstanceSize, Instance, &Port);
    Check("SN 2w zero %lu", Result);
    {
        static const struct { const WCHAR *Spn; DWORD Length; } Counted[] =
        {
            { L"http/host:80/svcXXXX", 16 }, { L"http/host:80/svc", 16 }, { L"http/host:80/svc", 17 }, { L"http/hostXX", 9 },
            { L"http/host", 9 }, { L"http/host:80XX", 12 }, { L"http/host/aXXX", 11 }, { L"http/host/a", 11 },
            { L"http/XX", 5 }, { L"http/host:8099", 12 }, { L"a/b", 3 }, { L"a/bc", 3 }
        };
        static const DWORD Sizes[3] = { 3, 4, 5 };
        char ClassA[64], NameA[64], InstanceA[64];
        WCHAR Buffer[8];

        for (i = 0; i < ARRAYSIZE(Counted); i++)
        {
            memset(Class, 0x41, sizeof(Class) - 2);
            Class[63] = 0;
            memset(Name, 0x41, sizeof(Name) - 2);
            Name[63] = 0;
            memset(Instance, 0x41, sizeof(Instance) - 2);
            Instance[63] = 0;
            ClassSize = NameSize = InstanceSize = 64;
            Port = 7777;
            Result = DsCrackSpn2W(Counted[i].Spn, Counted[i].Length, &ClassSize, Class, &NameSize, Name, &InstanceSize,
                                  Instance, &Port);
            Check("S2 [%ls] %lu -> %lu class %lu[%.8ls] name %lu[%.8ls] inst %lu[%.8ls] port %u", Counted[i].Spn,
                  Counted[i].Length, Result, ClassSize, Class, NameSize, Name, InstanceSize, Instance, Port);
        }
        memset(ClassA, 'A', 63);
        ClassA[63] = 0;
        memset(NameA, 'A', 63);
        NameA[63] = 0;
        memset(InstanceA, 'A', 63);
        InstanceA[63] = 0;
        ClassSize = NameSize = InstanceSize = 64;
        Port = 7777;
        Result = DsCrackSpn2A("http/host:80/svcXXXX", 16, &ClassSize, ClassA, &NameSize, NameA, &InstanceSize, InstanceA,
                              &Port);
        Check("S2 a %lu class %lu[%.8s] name %lu[%.8s] inst %lu[%.8s] port %u", Result, ClassSize, ClassA, NameSize,
              NameA, InstanceSize, InstanceA, Port);
        for (i = 0; i < 3; i++)
        {
            wcscpy(Buffer, L"ZZZZZZZ");
            NameSize = Sizes[i];
            Port = 7777;
            Result = DsCrackSpn2W(L"http/host:80/svcXXXX", 16, NULL, NULL, &NameSize, Buffer, NULL, NULL, &Port);
            Check("S2 namebuf %lu -> %lu cn %lu [%ls]", Sizes[i], Result, NameSize, Buffer);
        }
        for (i = 0; i < 3; i++)
        {
            wcscpy(Buffer, L"ZZZZZZZ");
            NameSize = Sizes[i] + 1;
            Result = DsCrackSpn2W(L"http/host", 9, NULL, NULL, &NameSize, Buffer, NULL, NULL, NULL);
            Check("S2 hostbuf %lu -> %lu cn %lu [%ls]", Sizes[i] + 1, Result, NameSize, Buffer);
        }
    }
    ok(GoldenIndex == ARRAYSIZE(Golden), "%lu of %u lines\n", GoldenIndex, (UINT)ARRAYSIZE(Golden));
}
