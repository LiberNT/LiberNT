/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded conversion with mblen
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>

START_TEST(mblen)
{
    int result = mblen("Q", 1);
    ok(result == 1, "Single byte returned %d\n", result);
    result = mblen("QR", 2);
    ok(result == 1, "First byte of two returned %d\n", result);
    result = mblen("", 1);
    ok(result == 0, "Terminator returned %d\n", result);
    result = mblen(NULL, 0);
    ok(result == 0, "Null source returned %d\n", result);
}
