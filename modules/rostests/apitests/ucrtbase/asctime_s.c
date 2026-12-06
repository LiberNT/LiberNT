/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure asctime conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#define BUFFER_SIZE 40

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

enum
{
    FIELD_NONE,
    FIELD_YEAR,
    FIELD_MON,
    FIELD_HOUR,
    FIELD_MIN,
    FIELD_SEC,
    FIELD_WDAY,
    FIELD_MDAY,
    FIELD_YDAY,
    FIELD_ISDST
};

typedef struct _ROW {
    const char *Name;
    size_t Count;
    int NullBuffer;
    int NullTm;
    int Field;
    int Value;
    int Preset;
    const char *Output;
} ROW;

static const char BaseOutput[] = "Tue Feb 29 23:59:58 2000\n";

static const ROW Rows[] =
{
    { "exact26", 26, 0, 0, FIELD_NONE, 0, 0, BaseOutput },
    { "large32", 32, 0, 0, FIELD_NONE, 0, 0, BaseOutput },
    { "count25", 25, 0, 0, FIELD_NONE, 0, 0, NULL },
    { "count1", 1, 0, 0, FIELD_NONE, 0, 0, NULL },
    { "count0", 0, 0, 0, FIELD_NONE, 0, 0, NULL },
    { "nullbuf", 26, 1, 0, FIELD_NONE, 0, 0, NULL },
    { "nulltm", 26, 0, 1, FIELD_NONE, 0, 0, NULL },
    { "yearneg", 26, 0, 0, FIELD_YEAR, -1, 0, NULL },
    { "monneg", 26, 0, 0, FIELD_MON, -1, 0, NULL },
    { "mon12", 26, 0, 0, FIELD_MON, 12, 0, NULL },
    { "hourneg", 26, 0, 0, FIELD_HOUR, -1, 0, NULL },
    { "hour24", 26, 0, 0, FIELD_HOUR, 24, 0, NULL },
    { "minneg", 26, 0, 0, FIELD_MIN, -1, 0, NULL },
    { "min60", 26, 0, 0, FIELD_MIN, 60, 0, NULL },
    { "secneg", 26, 0, 0, FIELD_SEC, -1, 0, NULL },
    { "sec60", 26, 0, 0, FIELD_SEC, 60, 0, "Tue Feb 29 23:59:60 2000\n" },
    { "sec61", 26, 0, 0, FIELD_SEC, 61, 0, NULL },
    { "wdayneg", 26, 0, 0, FIELD_WDAY, -1, 0, NULL },
    { "wday7", 26, 0, 0, FIELD_WDAY, 7, 0, NULL },
    { "mday0", 26, 0, 0, FIELD_MDAY, 0, 0, NULL },
    { "mday32", 26, 0, 0, FIELD_MDAY, 32, 0, NULL },
    { "feb30", 26, 0, 0, FIELD_MDAY, 30, 0, NULL },
    { "day1", 26, 0, 0, FIELD_MDAY, 1, 0, "Tue Feb  1 23:59:58 2000\n" },
    { "ydayneg", 26, 0, 0, FIELD_YDAY, -999, 0, BaseOutput },
    { "isdst99", 26, 0, 0, FIELD_ISDST, 99, 0, BaseOutput },
    { "errno-success", 26, 0, 0, FIELD_NONE, 0, 7, BaseOutput },
    { "errno-error", 25, 0, 0, FIELD_NONE, 0, 7, NULL },
};

static void ApplyField(struct tm *Tm, int Field, int Value)
{
    switch (Field)
    {
    case FIELD_YEAR: Tm->tm_year = Value; break;
    case FIELD_MON: Tm->tm_mon = Value; break;
    case FIELD_HOUR: Tm->tm_hour = Value; break;
    case FIELD_MIN: Tm->tm_min = Value; break;
    case FIELD_SEC: Tm->tm_sec = Value; break;
    case FIELD_WDAY: Tm->tm_wday = Value; break;
    case FIELD_MDAY: Tm->tm_mday = Value; break;
    case FIELD_YDAY: Tm->tm_yday = Value; break;
    case FIELD_ISDST: Tm->tm_isdst = Value; break;
    default: break;
    }
}

static void CheckNarrowErrorBytes(const char *Name, const char *Buffer, size_t Count)
{
    unsigned int i;
    int TailIntact = 1;

    if (Count == 0)
    {
        for (i = 0; i < 8; ++i)
            if ((unsigned char)Buffer[i] != 0x55)
                TailIntact = 0;
        ok(TailIntact, "n-%s count-zero bytes changed\n", Name);
        return;
    }

    for (i = 1; i < 8; ++i)
        if ((unsigned char)Buffer[i] != 0x55)
            TailIntact = 0;
    ok((unsigned char)Buffer[0] == 0 && TailIntact,
       "n-%s error bytes %02x %02x %02x %02x\n", Name,
       (unsigned char)Buffer[0], (unsigned char)Buffer[1],
       (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
}

static void CheckWideErrorBytes(const char *Name, const wchar_t *Buffer, size_t Count)
{
    unsigned int i;
    int TailIntact = 1;

    if (Count == 0)
    {
        for (i = 0; i < 8; ++i)
            if ((unsigned int)Buffer[i] != 0x5555)
                TailIntact = 0;
        ok(TailIntact, "w-%s count-zero words changed\n", Name);
        return;
    }

    for (i = 1; i < 8; ++i)
        if ((unsigned int)Buffer[i] != 0x5555)
            TailIntact = 0;
    ok((unsigned int)Buffer[0] == 0 && TailIntact,
       "w-%s error words %04x %04x %04x %04x\n", Name,
       (unsigned int)Buffer[0], (unsigned int)Buffer[1],
       (unsigned int)Buffer[2], (unsigned int)Buffer[3]);
}

static void RunNarrow(const ROW *Row)
{
    struct tm Tm = {58, 59, 23, 29, 1, 100, 2, 59, 0};
    char Buffer[BUFFER_SIZE];
    errno_t Status;
    int Error;
    int Success = Row->Output != NULL;

    ApplyField(&Tm, Row->Field, Row->Value);
    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = Row->Preset;
    Status = asctime_s(Row->NullBuffer ? NULL : Buffer, Row->Count, Row->NullTm ? NULL : &Tm);
    Error = errno;

    ok(Status == (Success ? 0 : EINVAL), "n-%s status %d expected %d\n",
       Row->Name, Status, Success ? 0 : EINVAL);
    ok(Error == (Success ? Row->Preset : EINVAL), "n-%s errno %d expected %d\n",
       Row->Name, Error, Success ? Row->Preset : EINVAL);
    ok(InvalidParameters == !Success, "n-%s handlers %u expected %u\n",
       Row->Name, InvalidParameters, !Success);

    if (Row->NullBuffer)
        return;

    if (Success)
    {
        size_t Length = strlen(Row->Output);
        ok(memcmp(Buffer, Row->Output, Length + 1) == 0,
           "n-%s output differs\n", Row->Name);
        ok((unsigned char)Buffer[Length + 1] == 0x55,
           "n-%s trailing byte %02x\n", Row->Name, (unsigned char)Buffer[Length + 1]);
        ok(Row->Count >= BUFFER_SIZE || (unsigned char)Buffer[Row->Count] == 0x55,
           "n-%s capacity neighbor %02x\n", Row->Name,
           Row->Count < BUFFER_SIZE ? (unsigned char)Buffer[Row->Count] : 0);
    }
    else
    {
        CheckNarrowErrorBytes(Row->Name, Buffer, Row->Count);
    }
}

static void RunWide(const ROW *Row)
{
    struct tm Tm = {58, 59, 23, 29, 1, 100, 2, 59, 0};
    wchar_t Buffer[BUFFER_SIZE];
    wchar_t Expected[32];
    errno_t Status;
    int Error;
    int Success = Row->Output != NULL;
    size_t Length = 0;
    size_t i;

    ApplyField(&Tm, Row->Field, Row->Value);
    if (Success)
    {
        Length = strlen(Row->Output);
        for (i = 0; i <= Length; ++i)
            Expected[i] = (unsigned char)Row->Output[i];
    }

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = Row->Preset;
    Status = _wasctime_s(Row->NullBuffer ? NULL : Buffer, Row->Count, Row->NullTm ? NULL : &Tm);
    Error = errno;

    ok(Status == (Success ? 0 : EINVAL), "w-%s status %d expected %d\n",
       Row->Name, Status, Success ? 0 : EINVAL);
    ok(Error == (Success ? Row->Preset : EINVAL), "w-%s errno %d expected %d\n",
       Row->Name, Error, Success ? Row->Preset : EINVAL);
    ok(InvalidParameters == !Success, "w-%s handlers %u expected %u\n",
       Row->Name, InvalidParameters, !Success);

    if (Row->NullBuffer)
        return;

    if (Success)
    {
        ok(memcmp(Buffer, Expected, (Length + 1) * sizeof(*Buffer)) == 0,
           "w-%s output differs\n", Row->Name);
        ok((unsigned int)Buffer[Length + 1] == 0x5555,
           "w-%s trailing word %04x\n", Row->Name, (unsigned int)Buffer[Length + 1]);
        ok(Row->Count >= BUFFER_SIZE || (unsigned int)Buffer[Row->Count] == 0x5555,
           "w-%s capacity neighbor %04x\n", Row->Name,
           Row->Count < BUFFER_SIZE ? (unsigned int)Buffer[Row->Count] : 0);
    }
    else
    {
        CheckWideErrorBytes(Row->Name, Buffer, Row->Count);
    }
}

START_TEST(asctime_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Rows); ++i)
        RunNarrow(&Rows[i]);
    for (i = 0; i < ARRAY_SIZE(Rows); ++i)
        RunWide(&Rows[i]);

    _set_thread_local_invalid_parameter_handler(Previous);
}
