#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(strerror_s)
{
    char Narrow[128] = {0};
    wchar_t Wide[128] = {0};
    char NarrowShort[] = {'?', '?', '?', '#'};
    wchar_t WideShort[] = {L'?', L'?', L'?', L'#'};

    errno_t Status = strerror_s(Narrow, _countof(Narrow), EDOM);
    ok(Status == 0 && Narrow[0] && Narrow[1], "Full narrow message failed, status %d\n", Status);
    Status = strerror_s(NarrowShort, 3, EDOM);
    ok(Status == 0, "Short narrow message returned %d\n", Status);
    ok(NarrowShort[0] == Narrow[0] && NarrowShort[1] == Narrow[1], "Short narrow message did not preserve the prefix\n");
    ok(NarrowShort[2] == 0, "Short narrow message was not terminated\n");
    ok(NarrowShort[3] == '#', "Narrow message changed the adjacent sentinel\n");

    Status = _wcserror_s(Wide, _countof(Wide), EDOM);
    ok(Status == 0 && Wide[0] && Wide[1], "Full wide message failed, status %d\n", Status);
    Status = _wcserror_s(WideShort, 3, EDOM);
    ok(Status == 0, "Short wide message returned %d\n", Status);
    ok(WideShort[0] == Wide[0] && WideShort[1] == Wide[1], "Short wide message did not preserve the prefix\n");
    ok(WideShort[2] == 0, "Short wide message was not terminated\n");
    ok(WideShort[3] == L'#', "Wide message changed the adjacent sentinel\n");
}
