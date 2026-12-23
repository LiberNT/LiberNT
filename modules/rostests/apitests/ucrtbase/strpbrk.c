#include <apitest.h>
#include <string.h>

START_TEST(strpbrk)
{
    const char Text[] = "zone:tail";
    const char Embedded[] = {'m', 'n', 0, 'x', 0};
    const char High[] = {'a', (char)0xe9, 'b', 0};
    const char SearchHigh[] = {(char)0xe9, 0};

    ok(strpbrk(Text, "l:") == Text + 4, "Expected the first match in the string\n");
    ok(strpbrk(Text, "z") == Text, "Expected a match at the start\n");
    ok(strpbrk(Text, "XYZ") == NULL, "Expected no match for absent bytes\n");
    ok(strpbrk(Text, "") == NULL, "Expected no match for an empty search set\n");
    ok(strpbrk("", "z") == NULL, "Expected no match for an empty string\n");
    ok(strpbrk(Embedded, "x") == NULL, "Search continued beyond the terminator\n");
    ok(strpbrk(High, SearchHigh) == High + 1, "Expected the high byte to match\n");
}
