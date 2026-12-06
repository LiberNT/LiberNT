/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Implementation of _splitpath_s, from Wine dlls/msvcrt/dir.c
 * COPYRIGHT:   Copyright the Wine project authors
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stddef.h>
#include <string.h>

#define CRT_EINVAL 22
#define CRT_ERANGE 34

int
__cdecl
_splitpath_s(
    const char *inpath,
    char *drive,
    size_t sz_drive,
    char *dir,
    size_t sz_dir,
    char *fname,
    size_t sz_fname,
    char *ext,
    size_t sz_ext)
{
    const char *p, *end;

    if (!inpath ||
        (!drive && sz_drive) || (drive && !sz_drive) ||
        (!dir && sz_dir) || (dir && !sz_dir) ||
        (!fname && sz_fname) || (fname && !sz_fname) ||
        (!ext && sz_ext) || (ext && !sz_ext))
    {
        if (drive && sz_drive) drive[0] = 0;
        if (dir && sz_dir) dir[0] = 0;
        if (fname && sz_fname) fname[0] = 0;
        if (ext && sz_ext) ext[0] = 0;
        return CRT_EINVAL;
    }

    if (inpath[0] && inpath[1] == ':')
    {
        if (drive)
        {
            if (sz_drive <= 2) goto do_error;
            drive[0] = inpath[0];
            drive[1] = inpath[1];
            drive[2] = 0;
        }
        inpath += 2;
    }
    else if (drive)
    {
        drive[0] = 0;
    }

    end = NULL;
    for (p = inpath; *p; p++)
    {
        if (*p == '/' || *p == '\\') end = p + 1;
    }

    if (end)
    {
        if (dir)
        {
            if (sz_dir <= (size_t)(end - inpath)) goto do_error;
            memcpy(dir, inpath, (end - inpath));
            dir[end - inpath] = 0;
        }
        inpath = end;
    }
    else if (dir)
    {
        dir[0] = 0;
    }

    end = NULL;
    for (p = inpath; *p; p++)
    {
        if (*p == '.') end = p;
    }
    if (!end) end = p;

    if (fname)
    {
        if (sz_fname <= (size_t)(end - inpath)) goto do_error;
        memcpy(fname, inpath, (end - inpath));
        fname[end - inpath] = 0;
    }
    if (ext)
    {
        if (sz_ext <= strlen(end)) goto do_error;
        strcpy(ext, end);
    }
    return 0;

do_error:
    if (drive) drive[0] = 0;
    if (dir) dir[0] = 0;
    if (fname) fname[0] = 0;
    if (ext) ext[0] = 0;
    return CRT_ERANGE;
}
