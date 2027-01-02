/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adapt the documented 64-bit CRT resize contract to POSIX status
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <unistd.h>

int ftruncate64(int FileHandle, _off64_t Length)
{
    return _chsize_s(FileHandle, Length) == 0 ? 0 : -1;
}
