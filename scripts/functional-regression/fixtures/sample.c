/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check deterministic C code generation and CRT behavior
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <stdio.h>
#include <stdlib.h>

static int
compare(const void *left, const void *right)
{
    int a = *(const int *)left;
    int b = *(const int *)right;
    return (a > b) - (a < b);
}

int
main(void)
{
    int values[100];
    int i, sum = 0;
    for (i = 0; i < 100; ++i)
        values[i] = 100 - i;
    qsort(values, 100, sizeof(values[0]), compare);
    for (i = 0; i < 100; ++i)
    {
        if (values[i] != i + 1)
            return 1;
        sum += values[i];
    }
    if (sum != 5050)
        return 2;
    if (printf("C PASS %d\n", sum) < 0 || fflush(stdout) != 0)
        return 3;
    return 0;
}
