#include <apitest.h>
#include <string.h>

START_TEST(strstr)
{
    const char Text[] = "aaabaaab";
    const char Empty[] = "";
    const char Embedded[] = {'a', 0, 'b', 'c', 0};

    ok(strstr(Text, "aab") == Text + 1, "Expected the first overlapping match\n");
    ok(strstr(Text, "abaaab") == Text + 2, "Expected a match ending at the terminator\n");
    ok(strstr(Text, "") == Text, "An empty needle should match at the start\n");
    ok(strstr(Empty, "") == Empty, "Two empty strings should match at the start\n");
    ok(strstr(Text, "aaabaaaba") == NULL, "A needle longer than the haystack should not match\n");
    ok(strstr(Text, "AAB") == NULL, "The search should be case-sensitive\n");
    ok(strstr(Embedded, "bc") == NULL, "Search continued past the first terminator\n");
}
