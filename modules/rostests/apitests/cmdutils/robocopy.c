/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the robocopy command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#include <ctype.h>
#include <aclapi.h>
#include <sddl.h>

#define QUIET L" /NP /NJH /NJS /NFL /NDL"
#define LIST L" /NP /NJH /NJS"

/*
 * A tree is a list of names: "name=year:text:attributes" is a file and "name\=year::attributes" a folder.
 * The year is the one of the last write time. A '~' after it gives the file another change time.
 */
typedef struct _COPY_TEST
{
    PCSTR Source;
    PCSTR Dest;
    PCWSTR Arguments;
    DWORD Result;
    PCSTR SourceAfter;
    PCSTR DestAfter;
    PCSTR Output;
} COPY_TEST, *PCOPY_TEST;

static WCHAR Root[MAX_PATH];
static CHAR RootText[MAX_PATH];
static CHAR Tree[8192];

#define SMALL "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d"
#define MIXED "changed=2020:12345; modified=2020~:same; newer=2020:old; older=2020:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x"
#define MIXED_SOURCE "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same"
#define ATTRIBUTES "arch=2020:a:a; hid=2020:h:h; norm=2020:n; ro=2020:r:r; subh\\=2018::h; sys=2020:s:s"

static const COPY_TEST CopyTests[] =
{
    { SMALL, NULL, L"s d /L /QUIT", 0, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : *.*\r\n"
      "\t    \r\n"
      "  Options : *.* /L /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      " Quitting : /QUIT Specified on Command Line.\r\n" },
    { SMALL, NULL, L"s d /S", 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source : R:\\s\\\r\n"
      "     Dest : R:\\d\\\r\n"
      "\r\n"
      "    Files : *.*\r\n"
      "\t    \r\n"
      "  Options : *.* /S /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r100%  \r\n"
      "\t    New File  \t\t       2\tb.log\r100%  \r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r100%  \r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r100%  \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "               Total    Copied   Skipped  Mismatch    FAILED    Extras\r\n"
      "    Dirs :         4         4         0         0         0         0\r\n"
      "   Files :         4         4         0         0         0         0\r\n"
      "   Bytes :        11        11         0         0         0         0\r\n" },
    { SMALL, NULL, L"s d" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n" },
    { SMALL, NULL, L"s d /S" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d *.txt /E" LIST, 1, NULL,
      "a.txt=2020:aaaaa; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          1\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d a.txt b.* /V" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n" },
    { SMALL, NULL, L"s d /E /LEV:2" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n" },
    { SMALL, NULL, L"s d /E /XF *.txt /V" LIST, 1, NULL,
      "b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\deep\\=2018",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t         named\t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t         named\t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t         named\t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /XD deep /V" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t       named      -1\tR:\\s\\sub\\deep\\\r\n" },
    { SMALL, NULL, L"s d /E /MAX:2" LIST, 1, NULL,
      "b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /MIN:2 /V" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t         small\t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /MAXAGE:20200101" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\deep\\=2018",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n" },
    { SMALL, NULL, L"s d /E /MINAGE:20200101" LIST, 1, NULL,
      "empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /L" LIST, 1, NULL,
      "gone",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /NP /NJH", 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "               Total    Copied   Skipped  Mismatch    FAILED    Extras\r\n"
      "    Dirs :         4         4         0         0         0         0\r\n"
      "   Files :         4         4         0         0         0         0\r\n"
      "   Bytes :        11        11         0         0         0         0\r\n" },
    { SMALL, NULL, L"s d /E /NS /NC" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t\tR:\\s\\\r\n"
      "\t  \t\t\ta.txt\r\n"
      "\t  \t\t\tb.log\r\n"
      "\t\tR:\\s\\empty\\\r\n"
      "\t\tR:\\s\\sub\\\r\n"
      "\t  \t\t\tc.txt\r\n"
      "\t\tR:\\s\\sub\\deep\\\r\n"
      "\t  \t\t\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /FP /BYTES" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\tR:\\s\\a.txt\r\n"
      "\t    New File  \t\t       2\tR:\\s\\b.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tR:\\s\\sub\\c.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\tR:\\s\\sub\\deep\\d e.txt\r\n" },
    { SMALL, NULL, L"s d /E /NDL" L" /NP /NJH /NJS", 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t    New File  \t\t       5\tR:\\s\\a.txt\r\n"
      "\t    New File  \t\t       2\tR:\\s\\b.log\r\n"
      "\t    New File  \t\t       3\tR:\\s\\sub\\c.txt\r\n"
      "\t    New File  \t\t       1\tR:\\s\\sub\\deep\\d e.txt\r\n" },
    { SMALL, NULL, L"s d /NJH /NJS", 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r100%  \r\n"
      "\t    New File  \t\t       2\tb.log\r100%  \r\n" },
    { SMALL, NULL, L"s d /MOV" LIST, 1, "empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "a.txt=2020:aaaaa; b.log=2021:bb",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n" },
    { SMALL, NULL, L"s d /E /MOVE" LIST, 1, "gone",
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /S /MOVE" LIST, 1, "gone",
      "a.txt=2020:aaaaa; b.log=2021:bb; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /CREATE" LIST, 1, NULL,
      "a.txt=2020; b.log=2021; empty\\=2018; sub\\=2018; sub\\c.txt=2019; sub\\deep\\=2018; sub\\deep\\d e.txt=2017",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /NODCOPY" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /E /DCOPY:DAT" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t    New File  \t\t       3\tc.txt\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n"
      "\t    New File  \t\t       1\td e.txt\r\n" },
    { SMALL, NULL, L"s d /NOCOPY /E" LIST, 0, NULL,
      "empty\\=2018; sub\\=2018; sub\\deep\\=2018",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t  New Dir          0\tR:\\s\\empty\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\\r\n"
      "\t  New Dir          1\tR:\\s\\sub\\deep\\\r\n" },
    { SMALL, NULL, L"s d /E /Z" QUIET, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n" },
    { SMALL, NULL, L"s d /E /J" QUIET, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n" },
    { SMALL, NULL, L"s d /E /COPY:D" QUIET, 1, NULL,
      "a.txt=2020:aaaaa:a; b.log=2021:bb:a; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc:a; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d:a",
      "\r\n" },
    { SMALL, SMALL, L"s d /E" LIST, 0, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t                   2\tR:\\s\\\r\n"
      "\t                   0\tR:\\s\\empty\\\r\n"
      "\t                   1\tR:\\s\\sub\\\r\n"
      "\t                   1\tR:\\s\\sub\\deep\\\r\n" },
    { SMALL, SMALL, L"s d /E /V" LIST, 0, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t                   2\tR:\\s\\\r\n"
      "\t          same\t\t       5\ta.txt\r\n"
      "\t          same\t\t       2\tb.log\r\n"
      "\t                   0\tR:\\s\\empty\\\r\n"
      "\t                   1\tR:\\s\\sub\\\r\n"
      "\t          same\t\t       3\tc.txt\r\n"
      "\t                   1\tR:\\s\\sub\\deep\\\r\n"
      "\t          same\t\t       1\td e.txt\r\n" },
    { SMALL, SMALL, L"s d /E /IS" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb; empty\\=2018; sub\\=2018; sub\\c.txt=2019:ccc; sub\\deep\\=2018; sub\\deep\\d e.txt=2017:d",
      "\r\n"
      "\t                   2\tR:\\s\\\r\n"
      "\t    Same      \t\t       5\ta.txt\r\n"
      "\t    Same      \t\t       2\tb.log\r\n"
      "\t                   0\tR:\\s\\empty\\\r\n"
      "\t                   1\tR:\\s\\sub\\\r\n"
      "\t    Same      \t\t       3\tc.txt\r\n"
      "\t                   1\tR:\\s\\sub\\deep\\\r\n"
      "\t    Same      \t\t       1\td e.txt\r\n" },
    { MIXED_SOURCE, MIXED, L"s d" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /V" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t      modified\t\t       4\tmodified\r\n"
      "\t          same\t\t       4\tsame\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /V /X" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t      modified\t\t       4\tmodified\r\n"
      "\t          same\t\t       4\tsame\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XO" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2020:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XN" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2020:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XC /V" LIST, 3, NULL,
      "changed=2020:12345; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t       changed\t\t       3\tchanged\r\n"
      "\t      modified\t\t       4\tmodified\r\n"
      "\t          same\t\t       4\tsame\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XL /V" LIST, 3, NULL,
      "changed=2020:123; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t        lonely\t\t       1\tlonely\r\n"
      "\t      modified\t\t       4\tmodified\r\n"
      "\t          same\t\t       4\tsame\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XX" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /IS /IT" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n"
      "\t    Same      \t\t       4\tsame\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XO /XN /XC /IM" LIST, 3, NULL,
      "changed=2020:12345; lonely=2020:l; modified=2020:same; newer=2020:old; older=2020:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Modified  \t\t       4\tmodified\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /MIR" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\tin\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /PURGE /L" LIST, 3, NULL,
      "changed=2020:12345; modified=2020:same; newer=2020:old; older=2020:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\tin\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d x* /PURGE" LIST, 2, NULL,
      "changed=2020:12345; modified=2020:same; newer=2020:old; older=2020:new; same=2020:same",
      "\r\n"
      "\t                   0\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\tin\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /MIR /XF xtra /XD xdir" LIST, 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\t    Older     \t\t       3\tolder\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /CREATE" QUIET, 3, NULL,
      "changed=2020:12345; lonely=2020; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XO /MIR /NP /NJH", 3, NULL,
      "changed=2020:123; lonely=2020:l; modified=2020:same; newer=2022:old; older=2020:new; same=2020:same",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\tin\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t    Changed   \t\t       3\tchanged\r\n"
      "\t    New File  \t\t       1\tlonely\r\n"
      "\t    Newer     \t\t       3\tnewer\r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "               Total    Copied   Skipped  Mismatch    FAILED    Extras\r\n"
      "    Dirs :         1         0         1         0         0         1\r\n"
      "   Files :         6         3         3         0         0         2\r\n"
      "   Bytes :        18         7        11         0         0         2\r\n" },
    { MIXED_SOURCE, MIXED, L"s d /XC /XN /XO /TIMFIX /V" LIST, 3, NULL,
      "changed=2020:12345; lonely=2020:l; modified=2020:same; newer=2022:old; older=2018:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   6\tR:\\s\\\r\n"
      "\t*EXTRA Dir        -1\tR:\\d\\xdir\\\r\n"
      "\t  *EXTRA File \t\t       1\txtra\r\n"
      "\t  fix    newer\t\t       3\tnewer\r\n"
      "\t  fix    older\t\t       3\tolder\r\n"
      "\t  fix  changed\t\t       3\tchanged\r\n"
      "\t  fix modified\t\t       4\tmodified\r\n"
      "\t  fix     same\t\t       4\tsame\r\n"
      "\t    New File  \t\t       1\tlonely\r\n" },
    { ATTRIBUTES, NULL, L"s d /E" LIST, 1, NULL,
      "arch=2020:a:a; hid=2020:h:h; norm=2020:n; ro=2020:r:r; subh\\=2018::h; sys=2020:s:s",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t    New File  \t\t       1\tarch\r\n"
      "\t    New File  \t\t       1\thid\r\n"
      "\t    New File  \t\t       1\tnorm\r\n"
      "\t    New File  \t\t       1\tro\r\n"
      "\t    New File  \t\t       1\tsys\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /A" LIST, 1, NULL,
      "arch=2020:a:a; subh\\=2018::h",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t    New File  \t\t       1\tarch\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /M" LIST, 1, "arch=2020:a; hid=2020:h:h; norm=2020:n; ro=2020:r:r; subh\\=2018::h; sys=2020:s:s",
      "arch=2020:a:a; subh\\=2018::h",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t    New File  \t\t       1\tarch\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /IA:RH" LIST, 1, NULL,
      "hid=2020:h:h; ro=2020:r:r; subh\\=2018::h",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t    New File  \t\t       1\thid\r\n"
      "\t    New File  \t\t       1\tro\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /XA:SH /V" LIST, 1, NULL,
      "arch=2020:a:a; norm=2020:n; ro=2020:r:r; subh\\=2018::h",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t        attrib\t\t       1\thid\r\n"
      "\t        attrib\t\t       1\tsys\r\n"
      "\t    New File  \t\t       1\tarch\r\n"
      "\t    New File  \t\t       1\tnorm\r\n"
      "\t    New File  \t\t       1\tro\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /A+:R /A-:H" LIST, 1, NULL,
      "arch=2020:a:ar; hid=2020:h:r; norm=2020:n:r; ro=2020:r:r; subh\\=2018::h; sys=2020:s:rs",
      "\r\n"
      "\t  New Dir          5\tR:\\s\\\r\n"
      "\t    New File  \t\t       1\tarch\r\n"
      "\t    New File  \t\t       1\thid\r\n"
      "\t    New File  \t\t       1\tnorm\r\n"
      "\t    New File  \t\t       1\tro\r\n"
      "\t    New File  \t\t       1\tsys\r\n"
      "\t  New Dir          0\tR:\\s\\subh\\\r\n" },
    { ATTRIBUTES, NULL, L"s d /E /DCOPY:D" QUIET, 1, NULL,
      "arch=2020:a:a; hid=2020:h:h; norm=2020:n; ro=2020:r:r; subh\\=2018::h; sys=2020:s:s",
      "\r\n" },
    { "a=2020:a", "a=2019:b:r; x=2019:x:r", L"s d /MIR" LIST, 3, NULL,
      "a=2020:a",
      "\r\n"
      "\t                   1\tR:\\s\\\r\n"
      "\t  *EXTRA File \t\t       1\tx\r\n"
      "\t    Newer     \t\t       1\ta\r\n" },
    { "a=2020:a; b\\=2018; b\\c=2020:c", "a\\=2019; b=2019:b", L"s d /E /R:0" LIST, 4, NULL,
      "a\\=2019; b=2019:b",
      "\r\n"
      "\t                   1\tR:\\s\\\r\n"
      "\t  *MISMATCH   \t\t       1\ta\r\n"
      "\t*MISMATCH         -1\tR:\\s\\b\\\r\n" },
    { SMALL, NULL, L"none d" LIST, 16, NULL,
      "gone",
      "\r\n"
      "T ERROR 2 (0x00000002) Accessing Source Directory R:\\none\\\r\n"
      "The system cannot find the file specified.\r\n" },
    { SMALL, NULL, L"s d /ZZ", 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : \r\n"
      "  Options : /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : Invalid Parameter #3 : \"/ZZ\"\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d /COPY:Q" LIST, 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : \r\n"
      "  Options : /DCOPY:D /COPY: /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : Invalid Parameter #3 : \"/COPY:Q\"\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d /R:x" LIST, 1, NULL,
      "a.txt=2020:aaaaa; b.log=2021:bb",
      "\r\n"
      "\t  New Dir          2\tR:\\s\\\r\n"
      "\t    New File  \t\t       5\ta.txt\r\n"
      "\t    New File  \t\t       2\tb.log\r\n" },
    { SMALL, NULL, L"s d /LEV:x" LIST, 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : \r\n"
      "  Options : /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : Invalid Parameter #3 : \"/LEV:x\"\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d /MAX:x" LIST, 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : \r\n"
      "  Options : /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : Invalid Parameter #3 : \"/MAX:x\"\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d a.txt /MT:200" LIST, 1, NULL,
      "a.txt=2020:aaaaa",
      "\r\n"
      "\t    New File  \t\t       5\tR:\\s\\a.txt\r\n" },
    { MIXED_SOURCE, MIXED, L"s d y* /PURGE" LIST, 0, NULL,
      "changed=2020:12345; modified=2020:same; newer=2020:old; older=2020:new; same=2020:same; xdir\\=2020; xdir\\in=2020:y; xtra=2020:x",
      "\r\n"
      "\t                   0\tR:\\s\\\r\n" },
    { SMALL, NULL, L"s", 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source : R:\\s\\\r\n"
      "     Dest - \r\n"
      "\r\n"
      "    Files : *.*\r\n"
      "\t    \r\n"
      "  Options : *.* /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : No Destination Directory Specified.\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d a\\b" LIST, 16, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : \r\n"
      "  Options : /DCOPY:DA /COPY:DAT /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      "ERROR : Invalid Parameter #3 : \"a\\b\"\r\n"
      "\r\n" },
    { SMALL, NULL, L"s d /QUIT /XJ /XC /XN /XO /XX /XL /IS /IT /IM /FFT /DST /TS /FP /BYTES /NP /NS /NC /X /V /ETA /Z /B /J", 0, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : *.*\r\n"
      "\t    \r\n"
      "  Options : *.* /FFT /DST /V /X /TS /FP /BYTES /NS /NC /DCOPY:DA /COPY:DAT /B /J /NP /ETA /IS /IM /IT /XL /XX /XO /XN /XC /XJ /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      " Quitting : /QUIT Specified on Command Line.\r\n" },
    { SMALL, NULL, L"s d *.a *.b /QUIT /S /MAX:5 /MIN:1 /MAXAGE:3 /MINAGE:1 /LEV:3 /MT:3 /IA:RA /XA:SH /A+:R /A-:S /R:2 /W:4 /XF q /XD w", 0, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : *.a\r\n"
      "\t    *.b\r\n"
      "\t    \r\n"
      "Exc Files : q\r\n"
      "\t    \r\n"
      " Exc Dirs : w\r\n"
      "\t    \r\n"
      "  Options : /S /DCOPY:DA /COPY:DAT /IA:RA /XA:SH /A+:R /A-:S /MAX:5 /MIN:1 /MAXAGE:3 /MINAGE:1 /LEV:3 /MT:3 /R:2 /W:4 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      " Quitting : /QUIT Specified on Command Line.\r\n" },
    { SMALL, NULL, L"s d /QUIT /MIR /MOVE /COPYALL /DCOPY:DATEX /ZB /NFL /NDL /TEE", 0, NULL,
      "gone",
      "\r\n"
      "-------------------------------------------------------------------------------\r\n"
      "   ROBOCOPY     ::     Robust File Copy for Windows                              \r\n"
      "-------------------------------------------------------------------------------\r\n"
      "\r\n"
      "  Started : T\r\n"
      "   Source - R:\\s\\\r\n"
      "     Dest - R:\\d\\\r\n"
      "\r\n"
      "    Files : *.*\r\n"
      "\t    \r\n"
      "  Options : *.* /NDL /NFL /TEE /S /E /DCOPY:EDATX /COPY:DATSOU /MOVE /PURGE /MIR /ZB /R:1000000 /W:30 \r\n"
      "\r\n"
      "------------------------------------------------------------------------------\r\n"
      "\r\n"
      " Quitting : /QUIT Specified on Command Line.\r\n" },
};

static VOID
RootPath(PWSTR Path, PCSTR Name)
{
    _snwprintf(Path, MAX_PATH, L"%ls\\%hs", Root, Name);
}

static VOID
YearTime(ULONG Year, PLARGE_INTEGER Time)
{
    SYSTEMTIME System = { (WORD)Year, 6, 0, 15, 12 };
    FILETIME File;

    SystemTimeToFileTime(&System, &File);
    Time->LowPart = File.dwLowDateTime;
    Time->HighPart = File.dwHighDateTime;
}

static VOID
SetBasic(PCWSTR Path, ULONG Year, BOOL OtherChange, DWORD Attributes)
{
    FILE_BASIC_INFO Basic;
    HANDLE Handle;

    YearTime(Year, &Basic.LastWriteTime);
    Basic.CreationTime = Basic.LastAccessTime = Basic.ChangeTime = Basic.LastWriteTime;
    if (OtherChange)
        YearTime(Year + 1, &Basic.ChangeTime);
    Basic.FileAttributes = Attributes ? Attributes : FILE_ATTRIBUTE_NORMAL;
    Handle = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(SetFileInformationByHandle(Handle, FileBasicInfo, &Basic, sizeof(Basic)), "'%ls': got %lu\n", Path, GetLastError());
    CloseHandle(Handle);
}

static DWORD
ParseAttributes(PCSTR Text)
{
    DWORD Attributes = 0;

    for (; *Text; ++Text)
    {
        if (*Text == 'a') Attributes |= FILE_ATTRIBUTE_ARCHIVE;
        if (*Text == 'h') Attributes |= FILE_ATTRIBUTE_HIDDEN;
        if (*Text == 'r') Attributes |= FILE_ATTRIBUTE_READONLY;
        if (*Text == 's') Attributes |= FILE_ATTRIBUTE_SYSTEM;
    }
    return Attributes;
}

/* The second pass sets the times, which the files of a folder change */
static VOID
CreateTree(PCSTR Name, PCSTR Text)
{
    CHAR Entry[256], Data[64], Letters[16], Relative[MAX_PATH];
    WCHAR Path[MAX_PATH];
    ULONG Pass, Year;
    PCSTR Next, Start;
    PSTR Value;
    BOOL Directory, OtherChange;

    if (!Text)
        return;
    RootPath(Path, Name);
    ok(CreateDirectoryW(Path, NULL), "got %lu\n", GetLastError());
    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (Start = Text; *Start; Start = Next)
        {
            Next = strchr(Start, ';');
            if (!Next)
                Next = Start + strlen(Start);
            _snprintf(Entry, sizeof(Entry), "%.*s", (int)(Next - Start), Start);
            Next += strspn(Next, "; ");
            Value = strchr(Entry, '=');
            *Value++ = 0;
            Directory = Value[-2] == '\\';
            if (Directory)
                Value[-2] = 0;
            Data[0] = Letters[0] = 0;
            Year = strtoul(Value, &Value, 10);
            OtherChange = *Value == '~';
            Value += OtherChange;
            if (*Value == ':')
            {
                PSTR End = strchr(++Value, ':');

                if (End)
                {
                    *End = 0;
                    strcpy(Letters, End + 1);
                }
                strcpy(Data, Value);
            }
            _snprintf(Relative, sizeof(Relative), "%s\\%s", Name, Entry);
            RootPath(Path, Relative);
            if (!Pass && Directory)
                ok(CreateDirectoryW(Path, NULL), "'%ls': got %lu\n", Path, GetLastError());
            else if (!Pass)
                CreateTestFile(Root, wcschr(Path + wcslen(Root), L'\\') + 1, Data);
            else
                SetBasic(Path, Year, OtherChange, ParseAttributes(Letters));
        }
    }
    RootPath(Path, Name);
    SetBasic(Path, 2016, FALSE, 0);
}

static VOID
AddText(PCSTR Format, ...)
{
    SIZE_T Length = strlen(Tree);
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnprintf(Tree + Length, sizeof(Tree) - Length - 1, Format, Arguments);
    va_end(Arguments);
}

static VOID
AddFolder(PCWSTR Path, PCSTR Prefix)
{
    WCHAR Child[MAX_PATH];
    CHAR Name[MAX_PATH], Data[64];
    WIN32_FIND_DATAW Found;
    SYSTEMTIME Time;
    HANDLE Find, File;
    DWORD Size;

    _snwprintf(Child, ARRAYSIZE(Child), L"%ls\\*", Path);
    Find = FindFirstFileW(Child, &Found);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!wcscmp(Found.cFileName, L".") || !wcscmp(Found.cFileName, L".."))
            continue;
        _snwprintf(Child, ARRAYSIZE(Child), L"%ls\\%ls", Path, Found.cFileName);
        _snprintf(Name, sizeof(Name), "%s%ls", Prefix, Found.cFileName);
        FileTimeToSystemTime(&Found.ftLastWriteTime, &Time);
        AddText("%s%s%s=%s", *Tree ? "; " : "", Name, Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? "\\" : "",
                Time.wYear > 2022 ? "now" : "");
        if (Time.wYear <= 2022)
            AddText("%u", Time.wYear);
        Data[0] = 0;
        if (!(Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        {
            File = CreateFileW(Child, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            Size = 0;
            ReadFile(File, Data, sizeof(Data) - 1, &Size, NULL);
            Data[Size] = 0;
            CloseHandle(File);
        }
        Size = Found.dwFileAttributes &
               (FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM);
        if (Data[0] || Size)
            AddText(":%s", Data);
        if (Size)
        {
            AddText(":%s%s%s%s", Size & FILE_ATTRIBUTE_ARCHIVE ? "a" : "", Size & FILE_ATTRIBUTE_HIDDEN ? "h" : "",
                    Size & FILE_ATTRIBUTE_READONLY ? "r" : "", Size & FILE_ATTRIBUTE_SYSTEM ? "s" : "");
        }
        if (Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            strcat(Name, "\\");
            AddFolder(Child, Name);
        }
    } while (FindNextFileW(Find, &Found));
    FindClose(Find);
}

static PCSTR
ReadTree(PCSTR Name)
{
    WCHAR Path[MAX_PATH];

    Tree[0] = 0;
    RootPath(Path, Name);
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        return "gone";
    AddFolder(Path, "");
    return Tree;
}

static VOID
ClearRoot(VOID)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Found;
    HANDLE Find;

    RootPath(Path, "*");
    Find = FindFirstFileW(Path, &Found);
    while (FindNextFileW(Find, &Found))
    {
        if (!wcscmp(Found.cFileName, L".."))
            continue;
        _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Root, Found.cFileName);
        if (Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            DeleteTestFolder(Path);
        else
            DeleteFileW(Path);
    }
    FindClose(Find);
}

static VOID
Remove(PSTR Text, SIZE_T Length)
{
    memmove(Text, Text + Length, strlen(Text + Length) + 1);
}

/* The root becomes "R:", dates become "T", line ends become "\\r\\n", and the times at the end and the help text are cut off */
static VOID
SimplifyOutput(VOID)
{
    PSTR Text;
    ULONG Index;

    for (Text = Output; (Text = strstr(Text, RootText)) != NULL; Text += 2)
    {
        Remove(Text, strlen(RootText) - 2);
        memcpy(Text, "R:", 2);
    }
    while ((Text = strstr(Output, "\r\r\n")) != NULL)
        Remove(Text, 1);
    Text = strstr(Output, "  Started : ");
    if (Text)
    {
        Text += 12;
        Remove(Text + 1, strcspn(Text + 1, "\r"));
        *Text = 'T';
    }
    for (Text = Output; *Text; ++Text)
    {
        static const CHAR Pattern[] = "0000/00/00 00:00:00 ";

        for (Index = 0; Pattern[Index]; ++Index)
        {
            if (Pattern[Index] == '0' ? !isdigit((UCHAR)Text[Index]) : Text[Index] != Pattern[Index])
                break;
        }
        if (!Pattern[Index])
        {
            Remove(Text + 1, sizeof(Pattern) - 3);
            *Text = 'T';
        }
    }
    Text = strstr(Output, "   Times :");
    if (Text)
        *Text = 0;
    Text = strstr(Output, "       Simple Usage ::");
    if (Text)
        *Text = 0;
}

static DWORD
RunCopy(PCWSTR Arguments)
{
    DWORD Result = RunTool(L"robocopy", Arguments, NULL);

    SimplifyOutput();
    ok(!Errors[0], "%ls reported '%s'\n", Arguments, Errors);
    return Result;
}

static VOID
TestCopies(VOID)
{
    const COPY_TEST *Test;
    DWORD Result;
    PCSTR Found;

    for (Test = CopyTests; Test < CopyTests + ARRAYSIZE(CopyTests); ++Test)
    {
        ClearRoot();
        CreateTree("s", Test->Source);
        CreateTree("d", Test->Dest);
        Result = RunCopy(Test->Arguments);
        ok(Result == Test->Result, "%ls returned %ld\n", Test->Arguments, Result);
        Found = ReadTree("s");
        ok(!strcmp(Found, Test->SourceAfter ? Test->SourceAfter : Test->Source), "%ls: the source is '%s'\n", Test->Arguments, Found);
        Found = ReadTree("d");
        ok(!strcmp(Found, Test->DestAfter), "%ls: the destination is '%s'\n", Test->Arguments, Found);
        if (IsEnglish())
            ok(!strcmp(Output, Test->Output), "%ls wrote '%s'\n", Test->Arguments, Output);
    }
}

static VOID
TestLockedFile(VOID)
{
    WCHAR Path[MAX_PATH];
    HANDLE Lock;
    DWORD Result;

    ClearRoot();
    CreateTree("s", "a=2020:a; b=2020:b");
    RootPath(Path, "s\\a");
    Lock = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    Result = RunCopy(L"s d /R:1 /W:0" LIST);
    CloseHandle(Lock);
    ok(Result == 9, "got %ld\n", Result);
    ok(!strcmp(ReadTree("d"), "b=2020:b"), "the destination is '%s'\n", Tree);
    if (IsEnglish())
    {
        ok(!strcmp(Output,
                   "\r\n\t  New Dir          2\tR:\\s\\\r\n\t    New File  \t\t       1\ta\r\n"
                   "T ERROR 32 (0x00000020) Copying File R:\\s\\a\r\n"
                   "The process cannot access the file because it is being used by another process.\r\n"
                   "Waiting 0 seconds... Retrying...\r\n\t    New File  \t\t       1\ta\r\n"
                   "T ERROR 32 (0x00000020) Copying File R:\\s\\a\r\n"
                   "The process cannot access the file because it is being used by another process.\r\n\r\n"
                   "ERROR: RETRY LIMIT EXCEEDED.\r\n\r\n\t    New File  \t\t       1\tb\r\n"),
           "wrote '%s'\n", Output);
    }
}

static VOID
TestJobFile(VOID)
{
    WCHAR Path[MAX_PATH];
    DWORD Result;

    ClearRoot();
    CreateTree("s", SMALL);
    Result = RunCopy(L"s d *.txt /S /XF c* /XD deep /MAX:100 /R:3 /SAVE:job /QUIT");
    ok(Result == 0, "got %ld\n", Result);
    RootPath(Path, "job.rcj");
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "got %lu\n", GetLastError());
    ok(!strcmp(ReadTree("d"), "gone"), "the destination is '%s'\n", Tree);
    Result = RunCopy(L"/JOB:job" LIST);
    ok(Result == 1, "got %ld\n", Result);
    ok(!strcmp(ReadTree("d"), "a.txt=2020:aaaaa"), "the destination is '%s'\n", Tree);
    Result = RunCopy(L"/JOB:none" LIST);
    ok(Result == 16, "got %ld\n", Result);
    CreateTestFile(Root, L"bad.rcj", "/S\r\n:: a comment\r\n/BOGUS\r\n");
    Result = RunCopy(L"s d /JOB:bad" LIST);
    ok(Result == 16, "got %ld\n", Result);
    if (IsEnglish())
        ok(strstr(Output, "ERROR : Invalid Job File, Line #3 :\"/BOGUS\"") != NULL, "wrote '%s'\n", Output);
}

static VOID
TestLog(VOID)
{
    static CHAR Data[4096];
    WCHAR Path[MAX_PATH];
    DWORD Result, Size = 0;
    HANDLE File;

    ClearRoot();
    CreateTree("s", "a=2020:a");
    CreateTestFile(Root, L"log", "before\r\n");
    Result = RunCopy(L"s d /LOG+:log" LIST);
    ok(Result == 1, "got %ld\n", Result);
    RootPath(Path, "log");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ReadFile(File, Data, sizeof(Data) - 1, &Size, NULL);
    CloseHandle(File);
    Data[Size] = 0;
    ok(!strncmp(Data, "before\r\n", 8) && strstr(Data, "\ta\r\n"), "the log is '%s'\n", Data);
    Result = RunCopy(L"s d /IS /UNILOG:log" LIST);
    ok(Result == 1, "got %ld\n", Result);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ReadFile(File, Data, sizeof(Data) - 2, &Size, NULL);
    CloseHandle(File);
    Data[Size] = Data[Size + 1] = 0;
    ok(*(PWSTR)Data == 0xFEFF && wcsstr((PWSTR)Data, L"\ta\r\n"), "the log has %lu bytes\n", Size);
}

static VOID
SetDacl(PCSTR Name, PCWSTR Text)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    WCHAR Path[MAX_PATH];

    RootPath(Path, Name);
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL), "got %lu\n", GetLastError());
    ok(SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor), "'%ls': got %lu\n", Path, GetLastError());
    LocalFree(Descriptor);
}

static BOOL
HasDacl(PCSTR Name, PCWSTR Expected)
{
    BYTE Descriptor[1024];
    WCHAR Path[MAX_PATH];
    PWSTR Text = NULL;
    BOOL Same;
    DWORD Size;

    RootPath(Path, Name);
    if (!GetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor, sizeof(Descriptor), &Size) ||
        !ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, NULL))
    {
        return FALSE;
    }
    Same = !wcscmp(Text, Expected);
    LocalFree(Text);
    return Same;
}

static VOID
TestSecurity(VOID)
{
    static const WCHAR Closed[] = L"D:P(A;;FA;;;BA)(A;;FR;;;WD)";
    DWORD Result;

    ClearRoot();
    CreateTree("s", "a=2020:a; sub\\=2018");
    SetDacl("s\\a", Closed);
    SetDacl("s\\sub", Closed);
    Result = RunCopy(L"s d /E" QUIET);
    ok(Result == 1, "got %ld\n", Result);
    ok(!HasDacl("d\\a", Closed), "the permissions of the file were copied\n");
    Result = RunCopy(L"s e /E /SEC" QUIET);
    ok(Result == 1, "got %ld\n", Result);
    ok(HasDacl("e\\a", Closed), "the permissions of the file were not copied\n");
    ok(HasDacl("e\\sub", Closed), "the permissions of the folder were not copied\n");

    SetDacl("s\\a", L"D:P(D;;FR;;;WD)(A;;WDRC;;;WD)");
    Result = RunCopy(L"s f /R:0" QUIET);
    ok(Result == 8, "got %ld\n", Result);
    ok(!strcmp(ReadTree("f"), ""), "the destination is '%s'\n", Tree);
    Result = RunCopy(L"s g /R:0 /B" QUIET);
    ok(Result == 1, "got %ld\n", Result);
    ok(!strcmp(ReadTree("g"), "a=2020:a:a"), "the destination is '%s'\n", Tree);
    SetDacl("s\\a", L"D:(A;;FA;;;WD)");
}

static VOID
TestThreads(VOID)
{
    CHAR Name[32];
    WCHAR Path[MAX_PATH];
    ULONG Index, Missing = 0;
    DWORD Result;

    ClearRoot();
    CreateTree("s", "");
    for (Index = 0; Index < 200; ++Index)
    {
        _snprintf(Name, sizeof(Name), "s\\f%03lu", Index);
        _snwprintf(Path, ARRAYSIZE(Path), L"%hs", Name);
        CreateTestFile(Root, Path, Name);
    }
    Result = RunCopy(L"s d /MT:8" QUIET);
    ok(Result == 1, "got %ld\n", Result);
    for (Index = 0; Index < 200; ++Index)
    {
        _snprintf(Name, sizeof(Name), "d\\f%03lu", Index);
        RootPath(Path, Name);
        Missing += GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES;
    }
    ok(!Missing, "%lu files were not copied\n", Missing);
}

static VOID
TestLongPath(VOID)
{
    WCHAR Path[1024];
    ULONG Index, Length;
    HANDLE File;
    DWORD Result;

    ClearRoot();
    for (Index = 0; Index < 2; ++Index)
    {
        Length = _snwprintf(Path, ARRAYSIZE(Path), L"\\\\?\\%ls\\%ls", Root, Index ? L"d" : L"s");
        while (Length < 400)
        {
            if (!Index)
                CreateDirectoryW(Path, NULL);
            Length += _snwprintf(Path + Length, ARRAYSIZE(Path) - Length, L"\\%050u", 0);
        }
        if (!Index)
        {
            ok(CreateDirectoryW(Path, NULL), "got %lu\n", GetLastError());
            Result = RunCopy(L"s d /E" QUIET);
            ok(Result == 0, "got %ld\n", Result);
        }
    }
    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    CloseHandle(File);
    RunCopy(L"none s /MIR" QUIET);
    ok(CreateDirectoryW(L"none", NULL), "got %lu\n", GetLastError());
    Result = RunCopy(L"none s /MIR" QUIET);
    ok(Result == 2, "got %ld\n", Result);
    Result = RunCopy(L"none d /MIR" QUIET);
    ok(Result == 2, "got %ld\n", Result);
    ok(!strcmp(ReadTree("s"), "") && !strcmp(ReadTree("d"), ""), "a long path was left\n");
}

START_TEST(robocopy)
{
    if (!CreateTestFolder(Root))
    {
        skip("no test folder\n");
        return;
    }
    WideCharToMultiByte(CP_OEMCP, 0, Root, -1, RootText, sizeof(RootText), NULL, NULL);
    EnterTestFolder(Root);
    TestCopies();
    TestLockedFile();
    TestJobFile();
    TestLog();
    TestSecurity();
    TestThreads();
    TestLongPath();
    LeaveTestFolder();
    DeleteTestFolder(Root);
}
