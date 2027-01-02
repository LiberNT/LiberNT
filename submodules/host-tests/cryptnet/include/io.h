/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file functions of the C runtime that the certificate network library names
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once
#include <stdint.h>
#include <stdio.h>

intptr_t _get_osfhandle(int Descriptor);
int _fileno(FILE *File);
