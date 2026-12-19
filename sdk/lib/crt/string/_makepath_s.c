/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Implementation of _makepath_s and _wmakepath_s, from Wine dlls/msvcrt/dir.c
 * COPYRIGHT:   Copyright the Wine project authors
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stddef.h>
#include <string.h>

#define CRT_EINVAL 22
#define CRT_ERANGE 34
#define CRT_MIN(a, b) ((a) < (b) ? (a) : (b))

int
__cdecl
_makepath_s(
    char *path,
    size_t size,
    const char *drive,
    const char *directory,
    const char *filename,
    const char *extension)
{
    char *p = path;

    if (!path || !size)
        return CRT_EINVAL;

    if (drive && drive[0])
    {
        if (size <= 2)
            goto range;

        *p++ = drive[0];
        *p++ = ':';
        size -= 2;
    }

    if (directory && directory[0])
    {
        size_t len = strlen(directory);
        size_t needs_separator = directory[len - 1] != '/' && directory[len - 1] != '\\';
        size_t copylen = CRT_MIN(size - 1, len);

        if (size < 2)
            goto range;

        memmove(p, directory, copylen);

        if (size <= len)
            goto range;

        p += copylen;
        size -= copylen;

        if (needs_separator)
        {
            if (size < 2)
                goto range;

            *p++ = '\\';
            size -= 1;
        }
    }

    if (filename && filename[0])
    {
        size_t len = strlen(filename);
        size_t copylen = CRT_MIN(size - 1, len);

        if (size < 2)
            goto range;

        memmove(p, filename, copylen);

        if (size <= len)
            goto range;

        p += len;
        size -= len;
    }

    if (extension && extension[0])
    {
        size_t len = strlen(extension);
        size_t needs_period = extension[0] != '.';
        size_t copylen;

        if (size < 2)
            goto range;

        if (needs_period)
        {
            *p++ = '.';
            size -= 1;
        }

        copylen = CRT_MIN(size - 1, len);
        memcpy(p, extension, copylen);

        if (size <= len)
            goto range;

        p += copylen;
    }

    *p = '\0';
    return 0;

range:
    path[0] = '\0';
    return CRT_ERANGE;
}

int
__cdecl
_wmakepath_s(
    wchar_t *path,
    size_t size,
    const wchar_t *drive,
    const wchar_t *directory,
    const wchar_t *filename,
    const wchar_t *extension)
{
    wchar_t *p = path;

    if (!path || !size)
        return CRT_EINVAL;

    if (drive && drive[0])
    {
        if (size <= 2)
            goto range;

        *p++ = drive[0];
        *p++ = L':';
        size -= 2;
    }

    if (directory && directory[0])
    {
        size_t len = wcslen(directory);
        size_t needs_separator = directory[len - 1] != L'/' && directory[len - 1] != L'\\';
        size_t copylen = CRT_MIN(size - 1, len);

        if (size < 2)
            goto range;

        memmove(p, directory, copylen * sizeof(wchar_t));

        if (size <= len)
            goto range;

        p += copylen;
        size -= copylen;

        if (needs_separator)
        {
            if (size < 2)
                goto range;

            *p++ = L'\\';
            size -= 1;
        }
    }

    if (filename && filename[0])
    {
        size_t len = wcslen(filename);
        size_t copylen = CRT_MIN(size - 1, len);

        if (size < 2)
            goto range;

        memmove(p, filename, copylen * sizeof(wchar_t));

        if (size <= len)
            goto range;

        p += len;
        size -= len;
    }

    if (extension && extension[0])
    {
        size_t len = wcslen(extension);
        size_t needs_period = extension[0] != L'.';
        size_t copylen;

        if (size < 2)
            goto range;

        if (needs_period)
        {
            *p++ = L'.';
            size -= 1;
        }

        copylen = CRT_MIN(size - 1, len);
        memcpy(p, extension, copylen * sizeof(wchar_t));

        if (size <= len)
            goto range;

        p += copylen;
    }

    *p = L'\0';
    return 0;

range:
    path[0] = L'\0';
    return CRT_ERANGE;
}
