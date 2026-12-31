/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-only rowset kept in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct ROWSET ROWSET;

typedef struct
{
    const WCHAR *Name;
    DBPROPID Propid;
    DBTYPE Type;
    USHORT Size;
    BYTE Precision;
    DBCOLUMNFLAGS Flags;
} ROWSET_COLUMN;

typedef struct
{
    BOOL Present;
    union
    {
        WCHAR *Text;
        GUID Guid;
        DBLENGTH Size;
        ULONG Long;
        USHORT Short;
        VARIANT_BOOL Bool;
    };
} ROWSET_CELL;

HRESULT create_rowset(IUnknown *Outer, const ROWSET_COLUMN *Columns, ULONG Count, ROWSET **Out);
HRESULT set_rowset_properties(ROWSET *Rowset, ULONG Count, DBPROPSET *Sets);
ROWSET_CELL *add_rowset_row(ROWSET *Rowset);
BOOL set_rowset_text(ROWSET_CELL *Cell, const WCHAR *Text);
HRESULT finish_rowset(ROWSET *Rowset, REFIID Iid, IUnknown **Out);
void destroy_rowset(ROWSET *Rowset);
