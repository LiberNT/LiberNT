#include <apitest.h>
#include <errno.h>
#include <string.h>

START_TEST(strncpy_s)
{
    char Counted[7] = {'?', '?', '?', '?', '?', '?', '#'};
    char Truncated[5] = {'?', '?', '?', '?', '#'};
    char Exact[5] = {'?', '?', '?', '?', '#'};

    errno_t Status = strncpy_s(Counted, 6, "abcdef", 3);
    ok(Status == 0, "Counted copy returned %d\n", Status);
    ok(memcmp(Counted, "abc", sizeof("abc")) == 0, "Counted copy did not store the terminated prefix\n");
    ok(Counted[6] == '#', "Counted copy changed the neighboring element\n");

    Status = strncpy_s(Truncated, 4, "abcdef", _TRUNCATE);
    ok(Status == STRUNCATE, "Truncated copy returned %d\n", Status);
    ok(memcmp(Truncated, "abc", sizeof("abc")) == 0, "Truncated copy did not store the terminated prefix\n");
    ok(Truncated[4] == '#', "Truncated copy changed the neighboring element\n");

    Status = strncpy_s(Exact, 4, "abc", _TRUNCATE);
    ok(Status == 0, "Exact-fit copy returned %d\n", Status);
    ok(memcmp(Exact, "abc", sizeof("abc")) == 0, "Exact-fit copy did not store the terminated string\n");
    ok(Exact[4] == '#', "Exact-fit copy changed the neighboring element\n");
}
