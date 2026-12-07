#include <apitest.h>
#include <string.h>

START_TEST(memmove_s)
{
    char Right[] = {'a', 0, 'c', 'd', 'e', 'f', 'g', '#'};
    char Left[] = {'a', 'b', 0, 'd', 'e', 'f', 'g', '#'};
    const char RightExpected[] = {'a', 'a', 0, 'c', 'd', 'e', 'g', '#'};
    const char LeftExpected[] = {'b', 0, 'd', 'e', 'f', 'f', 'g', '#'};

    errno_t Status = memmove_s(Right + 1, 5, Right, 5);
    ok(Status == 0, "Overlapping move to the right returned %d\n", Status);
    ok(memcmp(Right, RightExpected, sizeof(Right)) == 0, "Overlapping move to the right changed unexpected bytes\n");

    Status = memmove_s(Left, 5, Left + 1, 5);
    ok(Status == 0, "Overlapping move to the left returned %d\n", Status);
    ok(memcmp(Left, LeftExpected, sizeof(Left)) == 0, "Overlapping move to the left changed unexpected bytes\n");

    Status = memmove_s(Right, 5, Right, 5);
    ok(Status == 0, "Move to the same address returned %d\n", Status);
    ok(memcmp(Right, RightExpected, sizeof(Right)) == 0, "Move to the same address changed the buffer\n");
}
