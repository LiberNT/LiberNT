/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry points of the reg.exe operations the ownership test does not exercise
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * reg.o references the sibling operation entry points from its dispatch in
 * wmain even though the test never calls it, so the link needs these stubs.
 * Only query/find ownership is under test here; the other operations keep
 * their production implementations in the reg.exe build.
 */

#include <windows.h>

int reg_add(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_compare(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_copy(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_delete(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_export(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_import(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_load(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}

int reg_unload(int argc, WCHAR *argvW[])
{
    (void)argc; (void)argvW;
    return 1;
}
