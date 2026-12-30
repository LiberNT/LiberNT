#include <apitest.h>
#include <string.h>

START_TEST(_strrev)
{
    struct
    {
        char Text[8];
        char Expected[8];
    } Cases[] =
    {
        {"orbit", "tibro"},
        {"abcd", "dcba"},
        {"level", "level"},
        {"x", "x"},
        {"", ""},
        {{'a', (char)0xe9, 'z'}, {'z', (char)0xe9, 'a'}},
        {{'a', 'b', 0, 'z'}, {'b', 'a', 0, 'z'}},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        const char *Result = _strrev(Cases[Index].Text);

        ok(Result == Cases[Index].Text &&
           memcmp(Cases[Index].Text, Cases[Index].Expected, sizeof(Cases[Index].Text)) == 0,
           "Case %Iu: unexpected result pointer or reversed bytes\n", Index);
    }
}
