/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover the reported count for bounded mbsrtowcs_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

START_TEST(mbsrtowcs_s_bounded)
{
    static const char Input[] = "XYZ";
    static const struct
    {
        size_t Capacity;
        size_t Limit;
        size_t Reported;
        size_t Written;
        const wchar_t *Expected;
    } Cases[] =
    {
        {4, 4, 4, _countof(L"XYZ"), L"XYZ"},
        {5, 2, 3, _countof(L"XY"), L"XY"},
    };
    const char *Cursor = Input;
    mbstate_t State = {0};
    size_t Reported = 0;
    errno_t Status = mbsrtowcs_s(&Reported, NULL, 0, &Cursor, 0, &State);
    ok(Status == 0, "Length query returned %d\n", Status);
    ok(Reported == 4, "Length query reported %Iu wide characters\n", Reported);

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        wchar_t Storage[7] = {L'#', L'?', L'?', L'?', L'?', L'?', L'#'};
        wchar_t *Destination = Storage + 1;
        size_t Capacity = Cases[i].Capacity;
        Destination[Capacity] = L'#';
        Cursor = Input;
        State = (mbstate_t){0};
        Reported = 0;

        Status = mbsrtowcs_s(&Reported, Destination, Capacity, &Cursor, Cases[i].Limit, &State);
        ok(Status == 0, "Case %u returned %d\n", i, Status);
        ok(Reported == Cases[i].Reported, "Case %u reported %Iu wide characters\n", i, Reported);
        ok(memcmp(Destination, Cases[i].Expected, Cases[i].Written * sizeof(*Destination)) == 0,
           "Case %u produced unexpected wide characters\n", i);
        ok(Storage[0] == L'#' && Destination[Capacity] == L'#',
           "Case %u changed an adjacent sentinel\n", i);
    }
}
