#include <apitest.h>
#include <errno.h>
#include <string.h>

START_TEST(strncat_s)
{
    char Counted[7] = {'a', 'b', 0, '?', '?', '?', '#'};
    char Truncated[6] = {'a', 'b', 0, '?', '?', '#'};
    char Exact[6] = {'a', 'b', 0, '?', '?', '#'};

    errno_t Status = strncat_s(Counted, 6, "cdef", 2);
    ok(Status == 0, "Counted append returned %d\n", Status);
    ok(memcmp(Counted, "abcd", sizeof("abcd")) == 0, "Counted append did not store the terminated string\n");
    ok(Counted[6] == '#', "Counted append changed the neighboring element\n");

    Status = strncat_s(Truncated, 5, "cdef", _TRUNCATE);
    ok(Status == STRUNCATE, "Truncated append returned %d\n", Status);
    ok(memcmp(Truncated, "abcd", sizeof("abcd")) == 0, "Truncated append did not store the terminated prefix\n");
    ok(Truncated[5] == '#', "Truncated append changed the neighboring element\n");

    Status = strncat_s(Exact, 5, "cd", _TRUNCATE);
    ok(Status == 0, "Exact-fit append returned %d\n", Status);
    ok(memcmp(Exact, "abcd", sizeof("abcd")) == 0, "Exact-fit append did not store the terminated string\n");
    ok(Exact[5] == '#', "Exact-fit append changed the neighboring element\n");
}
