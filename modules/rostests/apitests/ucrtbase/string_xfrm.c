#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
    unsigned int Input;
    unsigned int Count;
    unsigned int NullDestination;
    unsigned int Expected;
    int ExpectedError;
    const char *ExpectedHex;
} XFRM_CASE;

static const char *const Inputs[] = { "", "abc", "aBcD", "\x82\xa0", "\xa1", "\xff" };

static const XFRM_CASE Cases[] =
{
    { 0, 0, 0, 4u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 1, 0, 4u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 2, 0, 4u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 4, 0, 4u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 8, 0, 4u, 7, "0101010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 32, 0, 4u, 7, "0101010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 0, 0, 1, 4u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 0, 0, 10u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 1, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 2, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 4, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 8, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 32, 0, 10u, 7, "0e020e090e0a0101010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 1, 0, 1, 10u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 0, 0, 16u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 1, 0, 16u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 2, 0, 16u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 4, 0, 16u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 8, 0, 16u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 32, 0, 16u, 7, "0e020e090e0a0e1a010102120212010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 0, 1, 16u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 0, 0, 10u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 1, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 2, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 4, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 8, 0, 10u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 32, 0, 10u, 7, "2202010101ff02ffff0100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 0, 1, 10u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 0, 0, 6u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 1, 0, 6u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 2, 0, 6u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 4, 0, 6u, 34, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 8, 0, 6u, 7, "07340101010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 32, 0, 6u, 7, "07340101010100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 0, 1, 6u, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 0, 0, 2147483647u, 42, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 1, 0, 2147483647u, 42, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 2, 0, 2147483647u, 42, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 4, 0, 2147483647u, 42, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 8, 0, 2147483647u, 42, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 32, 0, 2147483647u, 42, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 0, 1, 2147483647u, 42, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
};

static void HexBytes(const unsigned char *Bytes, size_t Count, char *Out)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
        sprintf(Out + Index * 2, "%02x", Bytes[Index]);
}

START_TEST(string_xfrm)
{
    const char *LocaleName = setlocale(LC_COLLATE, "Japanese_Japan.932");
    size_t Index;

    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese collation locale: %s\n", LocaleName ? LocaleName : "null");
    if (!LocaleName)
        return;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); ++Index)
    {
        unsigned char Buffer[32];
        char ActualHex[65];
        size_t Result;
        int Error;

        memset(Buffer, 0xaa, sizeof(Buffer));
        errno = 7;
        Result = strxfrm(Cases[Index].NullDestination ? NULL : (char *)Buffer,
                     Inputs[Cases[Index].Input], Cases[Index].Count);
        Error = errno;
        HexBytes((const unsigned char *)Buffer, sizeof(Buffer), ActualHex);
        ActualHex[64] = 0;
        ok(Result == (size_t)Cases[Index].Expected && Error == Cases[Index].ExpectedError &&
           strcmp(ActualHex, Cases[Index].ExpectedHex) == 0,
           "Case %Iu input %u count %u null %u: expected result %u error %d hex %s, got result %Iu error %d hex %s\n",
           Index, Cases[Index].Input, Cases[Index].Count, Cases[Index].NullDestination,
           Cases[Index].Expected, Cases[Index].ExpectedError, Cases[Index].ExpectedHex,
           Result, Error, ActualHex);
    }
    setlocale(LC_COLLATE, "C");
}
