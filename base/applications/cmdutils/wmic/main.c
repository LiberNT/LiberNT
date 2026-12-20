/*
 * Copyright 2010 Louis Lenders
 * Copyright 2012 Hans Leidekker for CodeWeavers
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

#define COBJMACROS

#ifdef __LIBERNT__
#include <assert.h>
#endif
#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <stdio.h>
#include "windows.h"
#include "ocidl.h"
#include "initguid.h"
#include "objidl.h"
#include "wbemcli.h"
#include "shellapi.h"
#include "wmic.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmic);

#define MAX_STRING    4096
static const struct
{
    const WCHAR *alias;
    const WCHAR *class;
}
alias_map[] =
{
#ifdef __LIBERNT__
    { L"baseboard", L"Win32_BaseBoard" },
    { L"bios", L"Win32_BIOS" },
    { L"bootconfig", L"Win32_BootConfiguration" },
    { L"cdrom", L"Win32_CDROMDrive" },
    { L"computersystem", L"Win32_ComputerSystem" },
    { L"cpu", L"WIN32_PROCESSOR" },
    { L"csproduct", L"Win32_ComputerSystemProduct" },
    { L"datafile", L"CIM_DataFile" },
    { L"dcomapp", L"WIN32_DCOMApplication" },
    { L"desktop", L"WIN32_DESKTOP" },
    { L"desktopmonitor", L"WIN32_DESKTOPMONITOR" },
    { L"devicememoryaddress", L"Win32_DeviceMemoryAddress" },
    { L"diskdrive", L"Win32_DiskDrive" },
    { L"diskquota", L"Win32_DiskQuota" },
    { L"dmachannel", L"Win32_DMAChannel" },
    { L"environment", L"Win32_Environment" },
    { L"fsdir", L"Win32_Directory" },
    { L"group", L"Win32_Group" },
    { L"idecontroller", L"Win32_IDEController" },
    { L"irq", L"Win32_IRQResource" },
    { L"job", L"Win32_ScheduledJob" },
    { L"loadorder", L"Win32_LoadOrderGroup" },
    { L"logicaldisk", L"Win32_LogicalDisk" },
    { L"logon", L"Win32_LogonSession" },
    { L"memcache", L"WIN32_CACHEMEMORY" },
    { L"memorychip", L"Win32_PhysicalMemory" },
    { L"memphysical", L"Win32_PhysicalMemoryArray" },
    { L"netclient", L"WIN32_NetworkClient" },
    { L"netlogin", L"Win32_NetworkLoginProfile" },
    { L"netprotocol", L"Win32_NetworkProtocol" },
    { L"netuse", L"Win32_NetworkConnection" },
    { L"nic", L"Win32_NetworkAdapter" },
    { L"nicconfig", L"Win32_NetworkAdapterConfiguration" },
    { L"ntdomain", L"Win32_NTDomain" },
    { L"ntevent", L"Win32_NTLogEvent" },
    { L"nteventlog", L"Win32_NTEventlogFile" },
    { L"onboarddevice", L"Win32_OnBoardDevice" },
    { L"os", L"Win32_OperatingSystem" },
    { L"pagefile", L"Win32_PageFileUsage" },
    { L"pagefileset", L"Win32_PageFileSetting" },
    { L"partition", L"Win32_DiskPartition" },
    { L"port", L"Win32_PortResource" },
    { L"portconnector", L"Win32_PortConnector" },
    { L"printer", L"Win32_Printer" },
    { L"printerconfig", L"Win32_PrinterConfiguration" },
    { L"printjob", L"Win32_PrintJob" },
    { L"process", L"Win32_Process" },
    { L"product", L"Win32_Product" },
    { L"qfe", L"Win32_QuickFixEngineering" },
    { L"quotasetting", L"Win32_QuotaSetting" },
    { L"rdaccount", L"Win32_TSAccount" },
    { L"rdnic", L"Win32_TSNetworkAdapterSetting" },
    { L"rdpermissions", L"Win32_TSPermissionsSetting" },
    { L"rdtoggle", L"Win32_TerminalServiceSetting" },
    { L"recoveros", L"Win32_OSRecoveryConfiguration" },
    { L"registry", L"Win32_Registry" },
    { L"scsicontroller", L"Win32_SCSIController" },
    { L"server", L"Win32_PerfRawData_PerfNet_Server" },
    { L"service", L"Win32_Service" },
    { L"shadowcopy", L"Win32_ShadowCopy" },
    { L"shadowstorage", L"Win32_ShadowStorage" },
    { L"share", L"Win32_Share" },
    { L"softwareelement", L"Win32_SoftwareElement" },
    { L"softwarefeature", L"Win32_SoftwareFeature" },
    { L"sounddev", L"WIN32_SoundDevice" },
    { L"startup", L"Win32_StartupCommand" },
    { L"sysaccount", L"Win32_SystemAccount" },
    { L"sysdriver", L"Win32_SystemDriver" },
    { L"systemenclosure", L"Win32_SystemEnclosure" },
    { L"systemslot", L"Win32_SystemSlot" },
    { L"tapedrive", L"Win32_TapeDrive" },
    { L"temperature", L"Win32_TemperatureProbe" },
    { L"timezone", L"Win32_TimeZone" },
    { L"ups", L"Win32_UninterruptiblePowerSupply" },
    { L"useraccount", L"Win32_UserAccount" },
    { L"voltage", L"Win32_VoltageProbe" },
    { L"volume", L"Win32_Volume" },
    { L"volumequotasetting", L"Win32_VolumeQuotaSetting" },
    { L"volumeuserquota", L"Win32_VolumeUserQuota" },
    { L"wmiset", L"Win32_WMISetting" },
#else
    { L"baseboard", L"Win32_BaseBoard" },
    { L"bios", L"Win32_BIOS" },
    { L"computersystem", L"Win32_ComputerSystem" },
    { L"cpu", L"Win32_Processor" },
    { L"csproduct", L"Win32_ComputerSystemProduct" },
    { L"diskdrive", L"Win32_DiskDrive" },
    { L"logicaldisk", L"Win32_LogicalDisk" },
    { L"memorychip", L"Win32_PhysicalMemory" },
    { L"nic", L"Win32_NetworkAdapter" },
    { L"nicconfig", L"Win32_NetworkAdapterConfiguration" },
    { L"os", L"Win32_OperatingSystem" },
    { L"process", L"Win32_Process" },
    { L"qfe", L"Win32_QuickFixEngineering" },
    { L"systemenclosure", L"Win32_SystemEnclosure" },
#endif
};

#ifdef __LIBERNT__
static WCHAR *where_clause;
static const WCHAR *raw_command;

static WCHAR *get_raw_where_clause( const WCHAR *cmdline )
{
    const WCHAR *p = cmdline, *start, *cond = NULL, *cond_end = NULL;
    BOOL in_quotes;
    WCHAR *ret;
    int len;

    if (!p) return NULL;
    while (*p)
    {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        start = p;
        in_quotes = FALSE;
        while (*p && (in_quotes || (*p != ' ' && *p != '\t')))
        {
            if (*p == '"') in_quotes = !in_quotes;
            p++;
        }
        if (cond)
        {
            if (p - start == 3 && !wcsnicmp( start, L"get", 3 )) break;
            cond_end = p;
        }
        else if (p - start == 5 && !wcsnicmp( start, L"where", 5 ))
        {
            cond = p;
        }
    }
    if (!cond || !cond_end) return NULL;

    while (*cond == ' ' || *cond == '\t') cond++;
    len = cond_end - cond;
    if (len >= 2 && cond[0] == '"' && cond[len - 1] == '"')
    {
        cond++;
        len -= 2;
    }
    if (!(ret = malloc( (len + 1) * sizeof(WCHAR) ))) return NULL;
    memcpy( ret, cond, len * sizeof(WCHAR) );
    ret[len] = 0;
    return ret;
}
#endif

static const WCHAR *find_class( const WCHAR *alias )
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(alias_map); i++)
    {
        if (!wcsicmp( alias, alias_map[i].alias )) return alias_map[i].class;
    }
    return NULL;
}

static int WINAPIV output_string( const WCHAR *msg, ... )
{
    int count, bom_count = 0;
    static BOOL bom;
    va_list va_args;

    if (!bom)
    {
        if (GetFileType((HANDLE)_get_osfhandle( STDOUT_FILENO )) == FILE_TYPE_DISK)
        {
            _setmode( STDOUT_FILENO, _O_U16TEXT );
            bom_count = wprintf( L"\xfeff" );
        }
        bom = TRUE;
    }

    va_start( va_args, msg );
    count = vwprintf( msg, va_args );
    va_end( va_args );
    return count + bom_count;
}

static int output_error( int msg )
{
    WCHAR buffer[8192];

    LoadStringW( GetModuleHandleW(NULL), msg, buffer, ARRAY_SIZE(buffer));
    return fwprintf( stderr, L"%s", buffer );
}

static int output_text( const WCHAR *str, ULONG column_width )
{
    return output_string( L"%-*s", column_width, str );
}

static int output_newline( void )
{
    return output_string( L"\n" );
}

static WCHAR *strip_spaces( WCHAR *start )
{
    WCHAR *str = start, *end = start + wcslen( start ) - 1;
    while (*str == ' ') str++;
    while (end >= start && *end == ' ') *end-- = 0;
    return str;
}

static HRESULT append_property( IWbemClassObject *obj, const WCHAR *prop, WCHAR *proplist )
{
    HRESULT hr;

    if (FAILED(hr = IWbemClassObject_Get( obj, prop, 0, NULL, NULL, NULL ))) return hr;
    if (*proplist) wcscat( proplist, L"," );
    wcscat( proplist, prop );
    return S_OK;
}

static HRESULT process_property_list( IWbemClassObject *obj, int argc, WCHAR *argv[], WCHAR **ret )
{
    WCHAR *str = NULL, *ctx, *ptr, *stripped;
    UINT i, len = 0;
    HRESULT hr;

    for (i = 0; i < argc; i++) len += wcslen( argv[i] );
    if (!(stripped = malloc( (len + 1) * sizeof(*stripped) ))) return E_OUTOFMEMORY;
    *stripped = 0;

    for (i = 0; i < argc; i++)
    {
        if (!(str = wcsdup( argv[i] )))
        {
            free( stripped );
            return E_OUTOFMEMORY;
        }

        /* Validate that every requested property is supported. */
        ptr = wcstok_s( str, L",", &ctx );
        if (!ptr)
        {
            ptr = strip_spaces( str );
            if (FAILED(hr = append_property( obj, ptr, stripped ))) goto error;
        }
        else
        {
            while (ptr)
            {
                ptr = strip_spaces( ptr );
                if (FAILED(hr = append_property( obj, ptr, stripped ))) goto error;
                ptr = wcstok_s( NULL, L",", &ctx );
            }
        }
        free( str );
    }

    *ret = stripped;
    return S_OK;

error:
    free( str );
    free( stripped );
    return hr;
}

#ifdef __LIBERNT__
static void convert_to_bstr( VARIANT *v, CIMTYPE type )
#else
static void convert_to_bstr( VARIANT *v )
#endif
{
    BSTR out = NULL;
    VARTYPE vt;

    /* treat VT_I4 values as unsigned */
#ifdef __LIBERNT__
    if (V_VT(v) == VT_I4 && type != CIM_SINT32) V_VT(v) = VT_UI4;
#else
    if (V_VT(v) == VT_I4) V_VT(v) = VT_UI4;
#endif

#ifdef __LIBERNT__
    if (V_VT(v) == VT_BOOL)
    {
        vt = VT_BOOL;
        out = SysAllocString( V_BOOL(v) ? L"TRUE" : L"FALSE" );
        goto done;
    }
#endif
    if (SUCCEEDED(VariantChangeType( v, v, 0, VT_BSTR ))) return;
    vt = V_VT(v);
    if (vt == (VT_ARRAY | VT_BSTR))
    {
        unsigned int i, count, len;
        BSTR *strings;
        WCHAR *ptr;

        if (FAILED(SafeArrayAccessData( V_ARRAY(v), (void **)&strings )))
        {
            WINE_ERR( "Could not access array.\n" );
            goto done;
        }
        count = V_ARRAY(v)->rgsabound->cElements;
        len = 0;
        for (i = 0; i < count; ++i)
            len += wcslen( strings[i] );
        len += count * 2 + 2;
        if (count) len += 2 * (count - 1);
        out = SysAllocStringLen( NULL, len );
        ptr = out;
        *ptr++ = '{';
        for (i = 0; i < count; ++i)
        {
            if (i)
            {
                memcpy( ptr, L", ", 2 * sizeof(*ptr) );
                ptr += 2;
            }
            *ptr++ = '\"';
            len = wcslen( strings[i] );
            memcpy( ptr, strings[i], len * sizeof(*ptr) );
            ptr += len;
            *ptr++ = '\"';
        }
        *ptr++ = '}';
        *ptr = 0;
        SafeArrayUnaccessData( V_ARRAY(v) );
    }
done:
    VariantClear( v );
    V_VT(v) = VT_BSTR;
    V_BSTR(v) = out ? out : SysAllocString( L"" );
    if (vt != VT_NULL && vt != VT_EMPTY && !out)
        WINE_FIXME( "Could not convert variant, vt %u.\n", vt );
}

#ifdef __LIBERNT__
static BOOL property_listed( const WCHAR *proplist, const WCHAR *name )
{
    const WCHAR *ptr = proplist, *end;
    size_t len = wcslen( name ), token;

    if (!wcscmp( proplist, L"*" )) return TRUE;
    for (;;)
    {
        end = wcschr( ptr, ',' );
        token = end ? (size_t)(end - ptr) : wcslen( ptr );
        if (token == len && !wcsnicmp( ptr, name, len )) return TRUE;
        if (!end) return FALSE;
        ptr = end + 1;
    }
}

static int __cdecl compare_names( const void *a, const void *b )
{
    return wcsicmp( *(const BSTR *)a, *(const BSTR *)b );
}

static ULONG collect_columns( IWbemClassObject *obj, const WCHAR *proplist, BSTR *names, ULONG capacity )
{
    ULONG columns = 0;
    BSTR name;

    IWbemClassObject_BeginEnumeration( obj, WBEM_FLAG_NONSYSTEM_ONLY );
    while (IWbemClassObject_Next( obj, 0, &name, NULL, NULL, NULL ) == S_OK)
    {
        if (!property_listed( proplist, name ))
        {
            SysFreeString( name );
            continue;
        }
        if (columns < capacity)
            names[columns] = name;
        else
            SysFreeString( name );
        columns++;
    }
    IWbemClassObject_EndEnumeration( obj );
    return columns;
}

static BSTR column_value( IWbemClassObject *obj, const WCHAR *name, VARIANT *v )
{
    CIMTYPE type;

    if (FAILED(IWbemClassObject_Get( obj, name, 0, v, &type, NULL )))
    {
        VariantInit( v );
        type = CIM_EMPTY;
    }
    convert_to_bstr( v, type );
    return V_BSTR( v );
}

/* FIXME: every character counts as one column, Windows counts characters above U+00FF as two */
static int output_table( IEnumWbemClassObject *result, const WCHAR *proplist )
{
    IWbemClassObject *obj;
    ULONG count, columns, i;
    BSTR *names;
    ULONG *widths;
    VARIANT v;

    IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
    if (!count) return 0;
    columns = collect_columns( obj, proplist, NULL, 0 );
    names = calloc( columns ? columns : 1, sizeof(*names) );
    widths = calloc( columns ? columns : 1, sizeof(*widths) );
    if (!names || !widths)
    {
        IWbemClassObject_Release( obj );
        free( names );
        free( widths );
        return -1;
    }
    count = collect_columns( obj, proplist, names, columns );
    IWbemClassObject_Release( obj );
    assert( count == columns );
    columns = min( count, columns );
    qsort( names, columns, sizeof(*names), compare_names );

    for (i = 0; i < columns; i++) widths[i] = wcslen( names[i] );
    IEnumWbemClassObject_Reset( result );
    for (;;)
    {
        IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
        if (!count) break;
        for (i = 0; i < columns; i++)
        {
            ULONG width = wcslen( column_value( obj, names[i], &v ) );

            widths[i] = max( widths[i], width );
            VariantClear( &v );
        }
        IWbemClassObject_Release( obj );
    }

    for (i = 0; i < columns; i++) output_text( names[i], widths[i] + 2 );
    output_newline();

    IEnumWbemClassObject_Reset( result );
    for (;;)
    {
        IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
        if (!count) break;
        for (i = 0; i < columns; i++)
        {
            output_text( column_value( obj, names[i], &v ), widths[i] + 2 );
            VariantClear( &v );
        }
        output_newline();
        IWbemClassObject_Release( obj );
    }

    for (i = 0; i < columns; i++) SysFreeString( names[i] );
    free( names );
    free( widths );
    return 0;
}
#endif

static int query_prop( const WCHAR *class, int argc, WCHAR *argv[] )
{
    HRESULT hr;
    IWbemLocator *locator = NULL;
    IWbemServices *services = NULL;
    IEnumWbemClassObject *result = NULL;
    LONG flags = WBEM_FLAG_RETURN_IMMEDIATELY;
    BSTR path = NULL, wql = NULL, query = NULL, name, str = NULL;
    WCHAR *proplist = NULL;
    int len, ret = -1;
    IWbemClassObject *obj;
#ifdef __LIBERNT__
    ULONG count;
#else
    ULONG count, width = 0;
#endif
    VARIANT v;
    int i;
#ifdef __LIBERNT__
    BOOL list = FALSE;
    CIMTYPE type;
#endif

    WINE_TRACE( "%s", debugstr_w(class) );
    for (i = 0; i < argc; i++) WINE_TRACE( " %s", debugstr_w(argv[i]) );
    WINE_TRACE( "\n" );

    CoInitialize( NULL );
    CoInitializeSecurity( NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT,
                          RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL );

    hr = CoCreateInstance( &CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemLocator,
                           (void **)&locator );
    if (hr != S_OK) goto done;

    if (!(path = SysAllocString(L"ROOT\\CIMV2" ))) goto done;
    hr = IWbemLocator_ConnectServer( locator, path, NULL, NULL, NULL, 0, NULL, NULL, &services );
    if (hr != S_OK) goto done;

    if (!(str = SysAllocString( class ))) goto done;
    hr = IWbemServices_GetObject( services, str, 0, NULL, &obj, NULL );
    SysFreeString( str );
    if (hr != S_OK)
    {
        WARN("Unrecognized class %s.\n", debugstr_w(class));
        goto done;
    }

#ifdef __LIBERNT__
    {
        int props = 0;

        for (i = 0; i < argc; i++)
        {
            if (argv[i][0] != '/')
            {
                argv[props++] = argv[i];
                continue;
            }
            if (!wcsicmp( argv[i], L"/value" ) || !wcsicmp( argv[i], L"/format:list" ))
                list = TRUE;
            else if (wcsicmp( argv[i], L"/all" ) && wcsicmp( argv[i], L"/format:table" ))
            {
                IWbemClassObject_Release( obj );
                output_error( STRING_INVALID_QUERY );
                goto done;
            }
        }
        argc = props;
    }
#endif

    /* Check that this class supports all requested properties. */
    hr = process_property_list( obj, argc, argv, &proplist );
    IWbemClassObject_Release( obj );
    if (FAILED(hr))
    {
        output_error( STRING_INVALID_QUERY );
        goto done;
    }
#ifdef __LIBERNT__
    if (!*proplist)
    {
        free( proplist );
        if (!(proplist = wcsdup( L"*" ))) goto done;
    }
#endif

#ifdef __LIBERNT__
    len = lstrlenW( class ) + lstrlenW( proplist ) + ARRAY_SIZE(L"SELECT * FROM ");
    if (where_clause) len += lstrlenW( where_clause ) + ARRAY_SIZE(L" WHERE ");
    if (!(query = SysAllocStringLen( NULL, len ))) goto done;
    if (where_clause)
        swprintf( query, len, L"SELECT %s FROM %s WHERE %s", proplist, class, where_clause );
    else
        swprintf( query, len, L"SELECT %s FROM %s", proplist, class );
#else
    len = lstrlenW( class ) + lstrlenW( proplist ) + ARRAY_SIZE(L"SELECT * FROM ");
    if (!(query = SysAllocStringLen( NULL, len ))) goto done;
    swprintf( query, len, L"SELECT %s FROM %s", proplist, class );
#endif

    if (!(wql = SysAllocString(L"WQL" ))) goto done;
    hr = IWbemServices_ExecQuery( services, wql, query, flags, NULL, &result );
    if (hr != S_OK) goto done;

#ifdef __LIBERNT__
    if (list)
    {
        for (;;)
        {
            IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
            if (!count) break;
            output_string( L"\n\n" );
            IWbemClassObject_BeginEnumeration( obj, WBEM_FLAG_NONSYSTEM_ONLY );
            while (IWbemClassObject_Next( obj, 0, &name, &v, &type, NULL ) == S_OK)
            {
                convert_to_bstr( &v, type );
                output_string( L"%s=%s\n", name, V_BSTR( &v ) );
                VariantClear( &v );
                SysFreeString( name );
            }
            IWbemClassObject_Release( obj );
        }
        output_string( L"\n\n" );
        ret = 0;
        goto done;
    }
#endif

#ifdef __LIBERNT__
    ret = output_table( result, proplist );
#else
    for (;;) /* get column width */
    {
        IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
        if (!count) break;

        IWbemClassObject_BeginEnumeration( obj, WBEM_FLAG_NONSYSTEM_ONLY );
#ifdef __LIBERNT__
        while (IWbemClassObject_Next( obj, 0, &name, &v, &type, NULL ) == S_OK)
        {
            convert_to_bstr( &v, type );
#else
        while (IWbemClassObject_Next( obj, 0, &name, &v, NULL, NULL ) == S_OK)
        {
            convert_to_bstr( &v );
#endif
            width = max( lstrlenW( V_BSTR( &v ) ), width );
            VariantClear( &v );
            SysFreeString( name );
        }

        IWbemClassObject_Release( obj );
    }
    width += 2;

    /* Header */
    IEnumWbemClassObject_Reset( result );
    IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
    if (count)
    {
        IWbemClassObject_BeginEnumeration( obj, WBEM_FLAG_NONSYSTEM_ONLY );
        while (IWbemClassObject_Next( obj, 0, &name, NULL, NULL, NULL ) == S_OK)
        {
            output_text( name, width );
            SysFreeString( name );
        }
        output_newline();
        IWbemClassObject_Release( obj );
    }

    /* Values */
    IEnumWbemClassObject_Reset( result );
    for (;;)
    {
        IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
        if (!count) break;
        IWbemClassObject_BeginEnumeration( obj, WBEM_FLAG_NONSYSTEM_ONLY );
#ifdef __LIBERNT__
        while (IWbemClassObject_Next( obj, 0, NULL, &v, &type, NULL ) == S_OK)
        {
            convert_to_bstr( &v, type );
#else
        while (IWbemClassObject_Next( obj, 0, NULL, &v, NULL, NULL ) == S_OK)
        {
            convert_to_bstr( &v );
#endif
            output_text( V_BSTR( &v ), width );
            VariantClear( &v );
        }
        output_newline();
        IWbemClassObject_Release( obj );
    }
    ret = 0;
#endif

done:
    if (result) IEnumWbemClassObject_Release( result );
    if (services) IWbemServices_Release( services );
    if (locator) IWbemLocator_Release( locator );
    SysFreeString( path );
    SysFreeString( query );
    SysFreeString( wql );
    free( proplist );
    CoUninitialize();
    return ret;
}

static int process_args( int argc, WCHAR *argv[] )
{
    const WCHAR *class;
    int i;

    if (!wcscmp( argv[0], L"/?" ))
    {
        output_error( STRING_HELP );
        return 0;
    }

    for (i = 0; i < argc && argv[i][0] == '/'; i++)
        WINE_FIXME( "switch %s not supported\n", debugstr_w(argv[i]) );

    if (i >= argc)
        goto not_supported;

    if (!wcsicmp( argv[i], L"quit" ) || !wcsicmp( argv[i], L"exit" ))
    {
        return 0;
    }

    if (!wcsicmp( argv[i], L"class" ) || !wcsicmp( argv[i], L"context" ))
    {
        WINE_FIXME( "command %s not supported\n", debugstr_w(argv[i]) );
        goto not_supported;
    }

    if (!wcsicmp( argv[i], L"path" ))
    {
        if (++i >= argc)
        {
            output_error( STRING_INVALID_PATH );
            return 1;
        }
        class = argv[i];
    }
    else
    {
        class = find_class( argv[i] );
        if (!class)
        {
            output_error( STRING_ALIAS_NOT_FOUND );
            return 1;
        }
    }

    if (++i >= argc)
        goto not_supported;

#ifdef __LIBERNT__
    if (!wcsicmp( argv[i], L"where" ))
    {
        int first = ++i, len = 0, j;

        while (i < argc && wcsicmp( argv[i], L"get" )) len += lstrlenW( argv[i++] ) + 1;
        if (i == first)
        {
            output_error( STRING_INVALID_QUERY );
            return 1;
        }
        free( where_clause );
        if (!(where_clause = get_raw_where_clause( raw_command )))
        {
            if (!(where_clause = malloc( len * sizeof(WCHAR) ))) return 1;
            where_clause[0] = 0;
            for (j = first; j < i; j++)
            {
                if (j > first) lstrcatW( where_clause, L" " );
                lstrcatW( where_clause, argv[j] );
            }
        }
        if (i >= argc)
            goto not_supported;
    }
#endif

    if (!wcsicmp( argv[i], L"get" ))
    {
#ifdef __LIBERNT__
        ++i;
        return query_prop( class, argc - i, argv + i );
#else
        if (++i >= argc)
            goto not_supported;
        return query_prop( class, argc - i, argv + i );
#endif
    }

not_supported:
    output_error( STRING_COMMAND_NOT_SUPPORTED );
    return 1;
}

int __cdecl wmain(int argc, WCHAR *argv[])
{
    WCHAR cmd[MAX_STRING];
    int ret = 0;

    setlocale( LC_ALL, "" );

    if (argc == 1)
    {
        fputws( L"wmic:root\\cli>", stdout );

        while (fgetws( cmd, sizeof(cmd), stdin ) != NULL)
        {
            const WCHAR *stripped;

            cmd[wcslen(cmd) - 1] = 0; /* remove trailing '\n' */
            stripped = strip_spaces( cmd );

            WINE_TRACE( "command: %s\n", debugstr_w(stripped) );
            if (!wcsicmp( stripped, L"exit" ) || !wcsicmp( stripped, L"quit" ))
                return 0;

            if (!stripped[0])
                output_error( STRING_USAGE );
            else
            {
                int new_argc;
                WCHAR **new_argv;

                if (!(new_argv = CommandLineToArgvW( stripped, &new_argc ))) return 1;
#ifdef __LIBERNT__
                raw_command = stripped;
#endif
                ret = process_args( new_argc, new_argv );
                LocalFree( new_argv );

                output_newline();
            }
            fputws( L"wmic:root\\cli>", stdout );
        }
        return ret;
    }

#ifdef __LIBERNT__
    raw_command = GetCommandLineW();
#endif
    return process_args( argc - 1, argv + 1 );
}
