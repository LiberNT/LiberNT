#include <apitest.h>
#include <string.h>

START_TEST(_memccpy)
{
    const unsigned char Source[] = {'x', 0, 0xe9, 'y', 0xe9, 0x5a};
    const struct
    {
        int Stop;
        size_t Count;
        size_t Copied;
        BOOL Found;
    } Cases[] =
    {
        {0xe9, 5, 3, TRUE},
        {0, 5, 2, TRUE},
        {'y', 3, 3, FALSE},
        {'y', 4, 4, TRUE},
        {'z', 5, 5, FALSE},
        {'x', 5, 1, TRUE},
        {'x', 0, 0, FALSE},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        unsigned char Destination[] = {0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5};
        const void *Expected = Cases[Index].Found ? Destination + Cases[Index].Copied : NULL;
        const void *Result = _memccpy(Destination, Source, Cases[Index].Stop, Cases[Index].Count);
        BOOL Matches = TRUE;

        for (size_t Byte = 0; Byte < sizeof(Destination); ++Byte)
            Matches &= Destination[Byte] == (Byte < Cases[Index].Copied ? Source[Byte] : 0xa5);

        ok(Result == Expected && Matches, "Case %Iu: unexpected result pointer or copied bytes\n", Index);
    }
}
