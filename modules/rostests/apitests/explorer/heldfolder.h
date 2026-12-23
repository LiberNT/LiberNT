/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shell folder that lists its items when the test says so
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define HELD_FOLDER_CLSID L"{6B0E6E53-0C0B-4D0B-9C5D-2A2C0A6E7F41}"
#define HELD_FOLDER_KEY L"Software\\Classes\\CLSID\\" HELD_FOLDER_CLSID
/* a value of the key: the folder on the disk whose items it shows */
#define HELD_FOLDER_PATH L"Path"
/* as long as this event exists, a listing of its folders waits until it is set */
#define HELD_FOLDER_GO L"lntheldfolder-go"
#define HELD_FOLDER_ASKED L"lntheldfolder-asked"
#define HELD_FOLDER_SECTION L"lntheldfolder-data"

typedef struct _HELD_FOLDER_DATA
{
    DWORD Thread;
} HELD_FOLDER_DATA;
