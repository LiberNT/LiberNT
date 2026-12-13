#include <apitest.h>
#include <string.h>

START_TEST(strcspn)
{
    const char Text[] = "code:tail";
    const char Embedded[] = {'m', 'n', 0, 'x', 0};
    const char High[] = {(char)0xe9, 'a', 0};
    const char RejectHigh[] = {(char)0xe9, 0};

    ok(strcspn(Text, ";:") == 4, "Expected the span before the first delimiter\n");
    ok(strcspn(Text, "lc") == 0, "Expected a match at the first byte\n");
    ok(strcspn(Text, "") == sizeof(Text) - 1, "Empty rejection set should span the string\n");
    ok(strcspn(Text, "XYZ") == sizeof(Text) - 1, "Expected the full span when there is no match\n");
    ok(strcspn("", ";:") == 0, "Empty input should have a zero span\n");
    ok(strcspn(Embedded, "x") == 2, "Search continued beyond the terminator\n");
    ok(strcspn(High, RejectHigh) == 0, "Expected the high byte to match\n");
}
