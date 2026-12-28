/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which certificate extensions a signature's timestamp chain may carry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <mbedtls/x509_crt.h>

static int TestParseRoot(mbedtls_x509_crt *Chain, const unsigned char *Data, size_t Size);
#define mbedtls_x509_crt_parse_der TestParseRoot
#include "authenticode.c"
#undef mbedtls_x509_crt_parse_der

#define SIGNING_TIME 1609459200 /* 2021-01-01, what fixtures.sh asks for */

static unsigned char TestRoot[4096];
static size_t TestRootSize;
static unsigned int Checks, Failures;

#define CHECK(Condition, ...) do { ++Checks; if (!(Condition)) { ++Failures; printf("%s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

void *
CiAllocate(size_t Count, size_t Size)
{
    return calloc(Count, Size);
}

void
CiFree(void *Memory)
{
    free(Memory);
}

/* The test root stands in for the built-in ones */
static int
TestParseRoot(mbedtls_x509_crt *Chain, const unsigned char *Data, size_t Size)
{
    if (Data == CiMicrosoftRoot2010 || Data == CiMicrosoftRoot2011)
        return mbedtls_x509_crt_parse_der(Chain, TestRoot, TestRootSize);
    return mbedtls_x509_crt_parse_der(Chain, Data, Size);
}

static size_t
TestReadFile(const char *Name, unsigned char *Data, size_t Size)
{
    char Path[1024];
    FILE *File;
    size_t Length;

    snprintf(Path, sizeof(Path), "%s/%s", CI_FIXTURES, Name);
    File = fopen(Path, "rb");
    if (!File)
        return 0;
    Length = fread(Data, 1, Size, File);
    fclose(File);
    return Length;
}

static void
TestChain(const char *Name, int Accepted)
{
    static unsigned char Data[16384];
    static CI_SIGNED_DATA Signed;
    CI_CURSOR Cursor = {Data, TestReadFile(Name, Data, sizeof(Data))};
    CI_DER Contents;
    uint64_t Time = 0;
    int Result;

    Result = CiReadDer(&Cursor, 0x30, &Contents) && CiParseSignedData(Contents, 0, &Signed);
    CHECK(Result, "%s: signature not read", Name);
    if (!Result)
        return;

    Result = CiVerifyTimestamp(&Signed, SIGNING_TIME + 1, &Time);
    CHECK(Result == Accepted, "%s: timestamp %s", Name, Result ? "accepted" : "refused");
    CHECK(!Result || Time == SIGNING_TIME, "%s: signing time %llu", Name, (unsigned long long)Time);

    CHECK(!CiVerifyTimestamp(&Signed, SIGNING_TIME - 1, &Time), "%s: timestamp of the future accepted", Name);
    ((unsigned char *)Signed.Signature.Data)[0] ^= 1;
    CHECK(!CiVerifyTimestamp(&Signed, SIGNING_TIME + 1, &Time), "%s: timestamp of another signature accepted", Name);
}

int
main(void)
{
    TestRootSize = TestReadFile("root.der", TestRoot, sizeof(TestRoot));
    CHECK(TestRootSize != 0, "no test root");

    TestChain("policy.p7", 1);
    TestChain("critical.p7", 1);
    TestChain("constraint.p7", 0);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
