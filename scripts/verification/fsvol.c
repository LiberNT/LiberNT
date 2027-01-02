/*
 * PROJECT:     LiberNT verification kit
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report the API filesystem type of every mounted volume for the fs lane
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

/* fsvol — report the filesystem type of each fixed/removable drive letter.
 *
 * The fs lane runs FileSystemTest once per mounted filesystem and needs an
 * honest per-letter filesystem identification harvested with the results.
 * Labels are operator-controlled and unreliable, so this tool reads the
 * volume information through the win32 API on the machine under test.
 *
 * Usage: fsvol            — scan every letter C..Z that answers a volume query
 *        fsvol E F G      — probe only the listed letters
 * Output: one line per volume, "E fs=FAT32 label=LNTKIT serial=b9d132b1"
 */
#include <windows.h>
#include <stdio.h>

static void probe(int letter)
{
    char root[4] = "C:\\";
    char fsname[64] = "", volname[64] = "";
    DWORD serial = 0, maxlen = 0, flags = 0;

    root[0] = (char)letter;
    if (!GetVolumeInformationA(root, volname, sizeof(volname), &serial, &maxlen, &flags, fsname, sizeof(fsname)))
        return;
    printf("%c fs=%s label=%s serial=%08lx\n", letter, fsname, volname, (unsigned long)serial);
}

int main(int argc, char** argv)
{
    int i;
    if (argc > 1)
    {
        for (i = 1; i < argc; i++)
            if (argv[i][0] >= 'A' && argv[i][0] <= 'Z')
                probe(argv[i][0]);
            else if (argv[i][0] >= 'a' && argv[i][0] <= 'z')
                probe(argv[i][0] - 'a' + 'A');
        return 0;
    }
    for (i = 'C'; i <= 'Z'; i++)
        probe(i);
    return 0;
}
