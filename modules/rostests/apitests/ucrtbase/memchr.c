#include <apitest.h>
#include <string.h>

START_TEST(memchr)
{
    const unsigned char Data[] = {0x11, 0xff, 0, 0xff, 0x22};
    void *(__cdecl *volatile SearchMemory)(const void *, int, size_t) = memchr;

    ok(SearchMemory(Data, 0xff, sizeof(Data)) == Data + 1, "Expected the first high-byte match\n");
    ok(SearchMemory(Data, 0x1ff, sizeof(Data)) == Data + 1, "Expected conversion of the search value to a byte\n");
    ok(SearchMemory(Data, 0, sizeof(Data)) == Data + 2, "Expected the embedded zero byte\n");
    ok(SearchMemory(Data, 0xff, 1) == NULL, "Search crossed a one-byte bound\n");
    ok(SearchMemory(Data, 0x11, 0) == NULL, "Zero-length search returned a match\n");
    ok(SearchMemory(Data, 0x22, sizeof(Data) - 1) == NULL, "Search found the excluded final byte\n");
    ok(SearchMemory(Data + 2, 0xff, sizeof(Data) - 2) == Data + 3, "Expected the match after the embedded zero\n");
}
