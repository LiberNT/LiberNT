#include <apitest.h>
#include <string.h>

START_TEST(memset)
{
    const size_t ZeroCount = 0;
    unsigned char Bytes[] = {0x11, 0x22, 0x33, 0x44, 0x55};
    const void *Result;

    Result = memset(Bytes + 1, 0xe9, 3);
    ok(Result == Bytes + 1, "Expected the original destination pointer\n");
    ok(Bytes[1] == 0xe9 && Bytes[2] == 0xe9 && Bytes[3] == 0xe9,
       "Expected all three selected bytes to be filled\n");
    ok(Bytes[0] == 0x11, "Expected the preceding byte to remain unchanged\n");
    ok(Bytes[4] == 0x55, "Expected the following byte to remain unchanged\n");

    Result = memset(Bytes + 2, 0x99, ZeroCount);
    ok(Result == Bytes + 2 && Bytes[2] == 0xe9, "A zero-byte fill should preserve the byte\n");

    Result = memset(Bytes + 2, 0, 1);
    ok(Result == Bytes + 2 && Bytes[2] == 0, "Expected the selected byte to be cleared\n");
    ok(Bytes[1] == 0xe9 && Bytes[3] == 0xe9, "Expected both neighboring fill bytes to remain\n");
}
