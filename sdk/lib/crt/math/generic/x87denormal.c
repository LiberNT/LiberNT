/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     No x87 denormal-input status hook on non-x87 architectures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

void crt_raise_x87_denormal(double x)
{
    (void)x;
}
