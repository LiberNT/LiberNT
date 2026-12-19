/*
 * PROJECT:     LiberNT Print to File printer driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device description shared by the rendering and configuration modules
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define LNTFILE_DRIVER_VERSION  0x0100
#define LNTFILE_RESOLUTION      300
#define LNTFILE_MAX_COPIES      9999
#define LNTFILE_BIN             DMBIN_FORMSOURCE
#define LNTFILE_BIN_NAME        L"Automatically Select"
#define LNTFILE_ORIENTATION     90
#define LNTFILE_PAPER_NAME_CHARS 64
#define LNTFILE_BIN_NAME_CHARS  24

#define LNTFILE_DEVMODE_FIELDS  (DM_ORIENTATION | DM_PAPERSIZE | DM_PAPERLENGTH | DM_PAPERWIDTH | \
                                 DM_SCALE | DM_COPIES | DM_DEFAULTSOURCE | DM_PRINTQUALITY | \
                                 DM_COLOR | DM_YRESOLUTION | DM_TTOPTION | DM_COLLATE | DM_FORMNAME)

typedef struct _LNTFILE_PAPER
{
    WORD wPaperSize;
    PCWSTR pwszName;
    LONG cx;
    LONG cy;
} LNTFILE_PAPER, *PLNTFILE_PAPER;

static const LNTFILE_PAPER LntFilePapers[] =
{
    { DMPAPER_LETTER, L"Letter", 2159, 2794 },
    { DMPAPER_LEGAL,  L"Legal",  2159, 3556 },
    { DMPAPER_A3,     L"A3",     2970, 4200 },
    { DMPAPER_A4,     L"A4",     2100, 2970 },
    { DMPAPER_A5,     L"A5",     1480, 2100 },
};

static inline const LNTFILE_PAPER*
LntFileFindPaper(WORD wPaperSize)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(LntFilePapers); i++)
    {
        if (LntFilePapers[i].wPaperSize == wPaperSize)
            return &LntFilePapers[i];
    }

    return NULL;
}

#define LNTFILE_DM_HAS(pdm, field) \
    ((DWORD)(pdm)->dmSize >= FIELD_OFFSET(DEVMODEW, field) + sizeof((pdm)->field))

static inline const LNTFILE_PAPER*
LntFileDefaultPaper(VOID)
{
    WCHAR wszPaper[8];
    WORD wPaperSize = DMPAPER_LETTER;

    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IPAPERSIZE, wszPaper, ARRAYSIZE(wszPaper)))
    {
        switch (_wtoi(wszPaper))
        {
            case 5:
                wPaperSize = DMPAPER_LEGAL;
                break;

            case 8:
                wPaperSize = DMPAPER_A3;
                break;

            case 9:
                wPaperSize = DMPAPER_A4;
                break;
        }
    }

    return LntFileFindPaper(wPaperSize);
}
