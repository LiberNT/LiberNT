#include <apitest.h>
#include <string.h>

START_TEST(strspn)
{
    const char Text[] = "AAB12";
    const char Embedded[] = {'a', 'a', 0, 'a', 0};
    const char High[] = {(char)0xe9, 'x', 0};
    const char AcceptHigh[] = {(char)0xe9, 0};

    ok(strspn(Text, "BA") == 3, "Expected the initial run of accepted bytes\n");
    ok(strspn(Text, "12AB") == sizeof(Text) - 1, "Expected the entire string to be accepted\n");
    ok(strspn(Text, "Z") == 0, "Expected a zero span when the first byte is rejected\n");
    ok(strspn(Text, "") == 0, "Expected a zero span for an empty acceptance set\n");
    ok(strspn("", "AB") == 0, "Expected a zero span for an empty string\n");
    ok(strspn(Embedded, "a") == 2, "Search continued beyond the terminator\n");
    ok(strspn(High, AcceptHigh) == 1, "Expected the high byte to be accepted\n");
}
