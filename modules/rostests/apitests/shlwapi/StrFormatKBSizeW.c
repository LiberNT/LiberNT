#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrFormatKBSizeW)
{
    static const LONGLONG sizes[] = {1024, 1048576};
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
    }
}
