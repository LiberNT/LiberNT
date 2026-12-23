#include <apitest.h>
#include <string.h>

START_TEST(strchr)
{
    const char Text[] = "river";
    const char Empty[] = "";
    const char Embedded[] = {'a', 0, 'x', 0};
    const char High[] = {'a', (char)0xe9, 'b', 0};

    ok(strchr(Text, 'r') == Text, "Expected the first repeated letter\n");
    ok(strchr(Text, 'v') == Text + 2, "Expected the interior match\n");
    ok(strchr(Text, 'x') == NULL, "Expected no match for the absent letter\n");
    ok(strchr(Text, 0) == Text + sizeof(Text) - 1, "Expected the terminating zero\n");
    ok(strchr(Empty, 0) == Empty, "Expected the zero in the empty string\n");
    ok(strchr(Embedded, 'x') == NULL, "Search continued beyond the first zero\n");
    ok(strchr(High, 0xe9) == High + 1, "Expected the high-byte match\n");
}
