#include <apitest.h>
#include <string.h>

START_TEST(strrchr)
{
    const char Text[] = "mississippi";
    const char Embedded[] = {'a', 'x', 0, 'x', 0};
    const char High[] = {'a', (char)0xe9, 'b', (char)0xe9, 0};

    ok(strrchr(Text, 'i') == Text + 10, "Expected the last repeated letter\n");
    ok(strrchr(Text, 's') == Text + 6, "Expected the last interior match\n");
    ok(strrchr(Text, 'm') == Text, "Expected the initial singleton match\n");
    ok(strrchr(Text, 'x') == NULL, "Expected no match for the absent letter\n");
    ok(strrchr(Text, 0) == Text + sizeof(Text) - 1, "Expected the terminating zero\n");
    ok(strrchr(Embedded, 'x') == Embedded + 1, "Search continued beyond the first zero\n");
    ok(strrchr(High, 0xe9) == High + 3, "Expected the last high-byte match\n");
}
