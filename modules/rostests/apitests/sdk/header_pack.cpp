/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify that header packing does not leak into the headers they include
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <shlobj.h>
#include <oledb.h>

#define PTR64 (sizeof(void *) == 8)

static_assert(sizeof(KNOWNFOLDER_DEFINITION) == (PTR64 ? 112 : 76), "KNOWNFOLDER_DEFINITION size");
static_assert(FIELD_OFFSET(KNOWNFOLDER_DEFINITION, pszName) == (PTR64 ? 8 : 4), "KNOWNFOLDER_DEFINITION pszName");
static_assert(TYPE_ALIGNMENT(KNOWNFOLDER_DEFINITION) == sizeof(void *), "KNOWNFOLDER_DEFINITION alignment");
static_assert(sizeof(SHDRAGIMAGE) == (PTR64 ? 32 : 24), "SHDRAGIMAGE size");
static_assert(TYPE_ALIGNMENT(SHDRAGIMAGE) == sizeof(void *), "SHDRAGIMAGE alignment");
static_assert(sizeof(NSTCCUSTOMDRAW) == (PTR64 ? 48 : 32), "NSTCCUSTOMDRAW size");
static_assert(FIELD_OFFSET(NSTCCUSTOMDRAW, himl) == (PTR64 ? 32 : 20), "NSTCCUSTOMDRAW himl");
static_assert(sizeof(PREVIEWHANDLERFRAMEINFO) == (PTR64 ? 16 : 8), "PREVIEWHANDLERFRAMEINFO size");
static_assert(TYPE_ALIGNMENT(COMDLG_FILTERSPEC) == sizeof(void *), "COMDLG_FILTERSPEC alignment");

static_assert(TYPE_ALIGNMENT(PROPSHEETHEADERA_V1) == sizeof(void *), "PROPSHEETHEADERA_V1 alignment");
static_assert(TYPE_ALIGNMENT(PROPSHEETHEADERW_V2) == sizeof(void *), "PROPSHEETHEADERW_V2 alignment");

static_assert(TYPE_ALIGNMENT(XACTTRANSINFO) == 4, "XACTTRANSINFO alignment");
static_assert(TYPE_ALIGNMENT(XACTSTATS) == 4, "XACTSTATS alignment");
static_assert(TYPE_ALIGNMENT(XACTOPT) == 4, "XACTOPT alignment");

#if defined(_X86_)
static_assert(TYPE_ALIGNMENT(DBBINDING) == 2 && sizeof(DBBINDING) == 52, "DBBINDING packing");
static_assert(TYPE_ALIGNMENT(DBPROP) == 2 && sizeof(DBPROP) == 52, "DBPROP packing");
static_assert(FIELD_OFFSET(DBPROP, vValue) == 36, "DBPROP vValue");
#elif defined(_ARM_)
static_assert(TYPE_ALIGNMENT(DBBINDING) == 4 && sizeof(DBBINDING) == 52, "DBBINDING packing");
static_assert(TYPE_ALIGNMENT(DBPROP) == 8 && sizeof(DBPROP) == 56, "DBPROP packing");
static_assert(FIELD_OFFSET(DBPROP, vValue) == 40, "DBPROP vValue");
#else
static_assert(TYPE_ALIGNMENT(DBBINDING) == 8 && sizeof(DBBINDING) == 88, "DBBINDING packing");
static_assert(TYPE_ALIGNMENT(DBPROP) == 8 && sizeof(DBPROP) == 72, "DBPROP packing");
static_assert(FIELD_OFFSET(DBPROP, vValue) == 48, "DBPROP vValue");
#endif
