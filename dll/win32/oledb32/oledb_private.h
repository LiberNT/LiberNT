/* OLE DB Internal header
 *
 * Copyright 2009 Huw Davies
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

HRESULT create_oledb_convert(IUnknown *outer, void **obj);
HRESULT create_data_init(IUnknown *outer, void **obj);
HRESULT create_error_object(IUnknown *outer, void **obj);
HRESULT create_oledb_rowpos(IUnknown *outer, void **obj);
HRESULT create_dslocator(IUnknown *outer, void **obj);

HRESULT get_data_source(IUnknown *outer, DWORD clsctx, LPCOLESTR initstring, REFIID riid,
    IUnknown **datasource);

#ifdef __LIBERNT__
#ifndef DB_E_BADORDINAL
#define DB_E_BADORDINAL ((HRESULT)0x80040E55)
#endif
#ifndef DB_E_BADCONVERTFLAG
#define DB_E_BADCONVERTFLAG ((HRESULT)0x80040E5C)
#endif
#ifndef DB_E_BADINITSTRING
#define DB_E_BADINITSTRING ((HRESULT)0x80040E73)
#endif
#ifndef DB_E_NOPROVIDERSREGISTERED
#define DB_E_NOPROVIDERSREGISTERED ((HRESULT)0x80040E74)
#endif
#ifndef DB_S_UNWANTEDPHASE
#define DB_S_UNWANTEDPHASE ((HRESULT)0x00040ECE)
#endif
#ifndef DB_S_UNWANTEDREASON
#define DB_S_UNWANTEDREASON ((HRESULT)0x00040ECF)
#endif
#ifndef DB_INVALIDCOLUMN
#define DB_INVALIDCOLUMN ((DBORDINAL)-1)
#endif

HRESULT create_enumerator(IUnknown *outer, void **obj);
HRESULT create_connection_enum(BOOL is_points, const CONNECTDATA *items, ULONG count, ULONG pos, void **obj);
HRESULT create_rowset_convert(void **obj);
void add_pool_reference(void);
void release_pool_reference(void);
HRESULT create_service_source(REFCLSID clsid, DWORD clsctx, REFIID riid, IUnknown **datasource);
BOOL get_provider_services(REFCLSID clsid, DWORD *services);
void free_property_sets(ULONG count, DBPROPSET *sets);
void free_property_info(ULONG count, DBPROPINFOSET *sets, WCHAR *descriptions);
BOOL same_property_value(const VARIANT *first, const VARIANT *second);
BOOL get_property_value_name(DBPROPID id, ULONG index, const WCHAR **name, LONG *value);
HRESULT parse_property_value(const DBPROPINFO *info, BOOL init, const WCHAR *text, VARIANT *value);
HRESULT format_property_value(BOOL init, DBPROPID id, const VARIANT *value, WCHAR **text);
const VARIANT *find_property_value(ULONG count, const DBPROPSET *sets, REFGUID set, DBPROPID id);
HRESULT get_init_property_info(IDBProperties *properties, ULONG *count, DBPROPINFOSET **sets, WCHAR **descriptions);
HRESULT get_property_values(IDBProperties *properties, ULONG info_count, const DBPROPINFOSET *info_sets,
    ULONG *count, DBPROPSET **sets);
HRESULT prompt_data_source(IUnknown *outer, HWND parent, DWORD options, ULONG type_count, const DBSOURCETYPE *types,
    const WCHAR *filter, REFIID riid, IUnknown **datasource);
HRESULT prompt_file_name(HWND parent, DWORD options, const WCHAR *directory, const WCHAR *file, WCHAR **selected);
HRESULT prompt_new_connection(HWND parent, IDispatch **connection);
HRESULT prompt_edit_connection(HWND parent, IDispatch **connection, VARIANT_BOOL *success);
HRESULT create_db_instance(REFCLSID clsid, IUnknown *outer, DWORD clsctx, REFIID riid, IUnknown **datasource);
HRESULT create_db_instance_ex(REFCLSID clsid, IUnknown *outer, DWORD clsctx, COSERVERINFO *server_info, DWORD cmq,
    MULTI_QI *results);
HRESULT get_initialization_string(IUnknown *datasource, BOOL include_password, WCHAR **initstring);
HRESULT load_string_from_storage(const WCHAR *filename, WCHAR **initstring);
HRESULT write_string_to_storage(const WCHAR *filename, const WCHAR *initstring, DWORD disposition);
#endif

extern HINSTANCE instance;
