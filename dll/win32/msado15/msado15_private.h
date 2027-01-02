/*
 * Copyright 2019 Hans Leidekker for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef _WINE_MSADO15_PRIVATE_H_
#define _WINE_MSADO15_PRIVATE_H_

#define MAKE_ADO_HRESULT( err ) MAKE_HRESULT( SEVERITY_ERROR, FACILITY_CONTROL, err )

HRESULT Command_create( void ** );
HRESULT Connection_create( void ** );
#ifdef __LIBERNT__
struct Errors;
HRESULT Errors_create( struct Errors ** );
HRESULT Errors_record( struct Errors *, HRESULT, IErrorInfo * );
#endif
HRESULT Recordset_create( void ** );
HRESULT Stream_create( void ** );

#ifdef __LIBERNT__
struct _Connection;
struct list;
void connection_add_command( struct _Connection *connection, struct list *entry );
void command_disconnect( struct list *entry );
#endif

HRESULT create_client_cursor( int, const DBCOLUMNINFO *, IUnknown ** );
#ifdef __LIBERNT__
HRESULT client_cursor_discard_last( IRowset *, HROW );
HRESULT client_cursor_delete_row( IRowset *, HROW );
BOOL client_cursor_row_deleted( IRowset *, HROW );
HRESULT client_cursor_begin_edit( IRowset *, HROW );
void client_cursor_finish_edit( IRowset *, BOOL );
#endif
HRESULT create_server_cursor( IUnknown *, IUnknown ** );

typedef enum tid_t {
    ADORecordsetConstruction_tid,
    Command_tid,
    Connection_tid,
#ifdef __LIBERNT__
    Error_tid,
    Errors_tid,
#endif
    Field_tid,
    Fields_tid,
    Parameter_tid,
    Parameters_tid,
    Properties_tid,
    Property_tid,
    Recordset_tid,
    Stream_tid,
    LAST_tid
} tid_t;

HRESULT get_typeinfo(tid_t tid, ITypeInfo **typeinfo);

void dbtype_free( DBTYPE, void *data );

#endif /* _WINE_MSADO15_PRIVATE_H_ */
