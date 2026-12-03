#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrFormatKBSizeW)
{
    static const LONGLONG sizes[] = {1024, 1048576};
    WCHAR guard[32] = {L'!', L'!', L'!', 0};
    const WCHAR *returned = StrFormatKBSizeW(1024, guard, 0);
    ok_ptr(returned, guard);
    ok(guard[0] == L'!', "Zero capacity touched the destination\n");
    returned = StrFormatKBSizeW(1024, guard, MAXUINT);
    ok_ptr(returned, guard);
    ok(!guard[0] && guard[1] == L'!', "Invalid capacity did not write only the terminator\n");

    for (UINT i = 0; i < ARRAYSIZE(sizes); ++i)
    {
        WCHAR reference[32] = {0};
        WCHAR output[32] = {0};
        const WCHAR *result = StrFormatKBSizeW(sizes[i], reference, ARRAYSIZE(reference));
        ok_ptr(result, reference);
        if (result != reference)
            continue;

        UINT capacity = lstrlenW(reference) + 1;
        ok(capacity > 1 && capacity < ARRAYSIZE(output), "unexpected capacity %u\n", capacity);
        if (capacity <= 1 || capacity >= ARRAYSIZE(output))
            continue;

        output[capacity] = L'!';
        result = StrFormatKBSizeW(sizes[i], output, capacity);
        ok_ptr(result, output);
        ok(!memcmp(output, reference, capacity * sizeof(output[0])), "exact-size output differs\n");
        ok(output[capacity] == L'!', "exact-size output touched the guard\n");

        for (UINT limit = 1; limit < capacity; ++limit)
        {
            output[limit] = L'!';
            result = StrFormatKBSizeW(sizes[i], output, limit);
            ok_ptr(result, output);
            ok(!memcmp(output, reference, (limit - 1) * sizeof(output[0])) && !output[limit - 1],
               "capacity %u did not preserve the terminated prefix\n", limit);
            ok(output[limit] == L'!', "capacity %u touched the guard\n", limit);
        }
    }
}
