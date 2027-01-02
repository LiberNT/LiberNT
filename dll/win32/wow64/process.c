/*
 * WoW64 process (and thread) functions
 *
 * Copyright 2021 Alexandre Julliard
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

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnt.h"
#include "winternl.h"
#include "ddk/ntddk.h"
#include "wow64_private.h"
#include "wine/asm.h"
#include "wine/exception.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wow);


static BOOL is_process_wow64( HANDLE handle )
{
    ULONG_PTR info;

    if (handle == GetCurrentProcess()) return TRUE;
    if (NtQueryInformationProcess( handle, ProcessWow64Information, &info, sizeof(info), NULL ))
        return FALSE;
    return !!info;
}


static BOOL is_process_id_wow64( const CLIENT_ID *id )
{
    OBJECT_ATTRIBUTES attr = { sizeof(attr) };
    HANDLE handle;
    BOOL ret = FALSE;

    if (id->UniqueProcess == ULongToHandle(GetCurrentProcessId())) return TRUE;
    if (!NtOpenProcess( &handle, PROCESS_QUERY_LIMITED_INFORMATION, &attr, id ))
    {
        ret = is_process_wow64( handle );
        NtClose( handle );
    }
    return ret;
}


#ifdef __LIBERNT__
static SIZE_T get_environment_size( const WCHAR *env )
{
    const WCHAR *end = env;

    while (*end) end += wcslen( end ) + 1;
    return (end + 1 - env) * sizeof(WCHAR);
}

static WCHAR *copy_environment( const WCHAR *env )
{
    SIZE_T size = get_environment_size( env );
    WCHAR *copy;

    if ((copy = RtlAllocateHeap( GetProcessHeap(), HEAP_ZERO_MEMORY, size + sizeof(WCHAR) )))
        memcpy( copy, env, size );
    return copy;
}

static BOOL get_environment_var( WCHAR *env, const WCHAR *name, UNICODE_STRING *value, WCHAR *buffer, USHORT size )
{
    UNICODE_STRING nameW;

    RtlInitUnicodeString( &nameW, name );
    value->Buffer = buffer;
    value->Length = 0;
    value->MaximumLength = size;
    return !RtlQueryEnvironmentVariable_U( env, &nameW, value );
}

static void set_environment_var( WCHAR **env, const WCHAR *name, UNICODE_STRING *value )
{
    UNICODE_STRING nameW;

    RtlInitUnicodeString( &nameW, name );
    RtlSetEnvironmentVariable( env, &nameW, value );
}

static void copy_environment_var( WCHAR **env, const WCHAR *from, const WCHAR *to )
{
    WCHAR buffer[1024];
    UNICODE_STRING value;

    if (get_environment_var( *env, from, &value, buffer, sizeof(buffer) ))
        set_environment_var( env, to, &value );
}

void init_reactos_wow64_environment(void)
{
    RTL_USER_PROCESS_PARAMETERS32 *params32;
    WCHAR buffer[64], *env, *env32 = NULL;
    const WCHAR *native_env;
    SIZE_T size, alloc_size;
    UNICODE_STRING value;
    PEB32 *peb32 = NULL;

    if (current_machine != IMAGE_FILE_MACHINE_I386) return;
    if (NtQueryInformationProcess( GetCurrentProcess(), ProcessWow64Information, &peb32, sizeof(peb32), NULL ) || !peb32) return;
    if (!(params32 = ULongToPtr( peb32->ProcessParameters ))) return;

    /* The native loader moved the environment into its heap and released the block both parameter sets were given */
    params32->Environment = 0;
    params32->EnvironmentSize = 0;
    native_env = NtCurrentTeb()->Peb->ProcessParameters->Environment;
    if (!native_env || !(env = copy_environment( native_env ))) return;

    copy_environment_var( &env, L"ProgramFiles(x86)", L"ProgramFiles" );
    copy_environment_var( &env, L"CommonProgramFiles(x86)", L"CommonProgramFiles" );
    if (!get_environment_var( env, L"PROCESSOR_ARCHITEW6432", &value, buffer, sizeof(buffer) ))
        copy_environment_var( &env, L"PROCESSOR_ARCHITECTURE", L"PROCESSOR_ARCHITEW6432" );
    RtlInitUnicodeString( &value, L"x86" );
    set_environment_var( &env, L"PROCESSOR_ARCHITECTURE", &value );

    size = alloc_size = get_environment_size( env );
    if (!NtAllocateVirtualMemory( GetCurrentProcess(), (void **)&env32, default_zero_bits, &alloc_size,
                                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE ))
    {
        memcpy( env32, env, size );
        params32->Environment = PtrToUlong( env32 );
        params32->EnvironmentSize = size;
    }
    RtlFreeHeap( GetProcessHeap(), 0, env );
}

static WCHAR *get_native_environment( const WCHAR *env32 )
{
    WCHAR buffer[64], *env;
    UNICODE_STRING value;

    if (!env32 || !(env = copy_environment( env32 ))) return NULL;

    copy_environment_var( &env, L"ProgramW6432", L"ProgramFiles" );
    copy_environment_var( &env, L"CommonProgramW6432", L"CommonProgramFiles" );
    if (get_environment_var( env, L"PROCESSOR_ARCHITEW6432", &value, buffer, sizeof(buffer) ))
    {
        set_environment_var( &env, L"PROCESSOR_ARCHITECTURE", &value );
        set_environment_var( &env, L"PROCESSOR_ARCHITEW6432", NULL );
    }
    return env;
}

static UNICODE_STRING *image_path_32to64( UNICODE_STRING *image, const UNICODE_STRING32 *image32 )
{
    static const WCHAR prefixW[] = L"\\??\\";
    const ULONG prefix_len = ARRAY_SIZE( prefixW ) - 1;
    OBJECT_ATTRIBUTES attr;
    UNICODE_STRING nt_name;
    const WCHAR *name;

    unicode_str_32to64( image, image32 );
    name = image->Buffer;
    if (image->Length < 3 * sizeof(WCHAR) || (image->Length & 1) || name[1] != ':' || (name[2] != '\\' && name[2] != '/'))
        return image;

    nt_name.Length = prefix_len * sizeof(WCHAR) + image->Length;
    nt_name.MaximumLength = nt_name.Length + sizeof(WCHAR);
    if (!(nt_name.Buffer = Wow64AllocateTemp( nt_name.MaximumLength ))) return image;
    memcpy( nt_name.Buffer, prefixW, prefix_len * sizeof(WCHAR) );
    memcpy( nt_name.Buffer + prefix_len, name, image->Length );
    nt_name.Buffer[nt_name.Length / sizeof(WCHAR)] = 0;
    InitializeObjectAttributes( &attr, &nt_name, OBJ_CASE_INSENSITIVE, 0, 0 );
    if (!get_file_redirect( &attr )) return image;

    image->Buffer = attr.ObjectName->Buffer + prefix_len;
    image->Length = attr.ObjectName->Length - prefix_len * sizeof(WCHAR);
    image->MaximumLength = image->Length;
    return image;
}

#endif
static RTL_USER_PROCESS_PARAMETERS *process_params_32to64( RTL_USER_PROCESS_PARAMETERS **params,
                                                           RTL_USER_PROCESS_PARAMETERS32 *params32 )
{
    UNICODE_STRING image, dllpath, curdir, cmdline, title, desktop, shell, runtime;
    RTL_USER_PROCESS_PARAMETERS *ret;
#ifdef __LIBERNT__
    WCHAR *env;
#endif

    *params = NULL;
#ifdef __LIBERNT__
    env = get_native_environment( ULongToPtr( params32->Environment ) );
    if (RtlCreateProcessParametersEx( &ret, image_path_32to64( &image, &params32->ImagePathName ), unicode_str_32to64( &dllpath, &params32->DllPath ), unicode_str_32to64( &curdir, &params32->CurrentDirectory.DosPath ), unicode_str_32to64( &cmdline, &params32->CommandLine ), env ? env : ULongToPtr( params32->Environment ), unicode_str_32to64( &title, &params32->WindowTitle ), unicode_str_32to64( &desktop, &params32->Desktop ), unicode_str_32to64( &shell, &params32->ShellInfo ), unicode_str_32to64( &runtime, &params32->RuntimeInfo ), PROCESS_PARAMS_FLAG_NORMALIZED ))
    {
        if (env) RtlFreeHeap( GetProcessHeap(), 0, env );
        return NULL;
    }
    if (env) RtlFreeHeap( GetProcessHeap(), 0, env );
#else
    if (RtlCreateProcessParametersEx( &ret, unicode_str_32to64( &image, &params32->ImagePathName ), unicode_str_32to64( &dllpath, &params32->DllPath ), unicode_str_32to64( &curdir, &params32->CurrentDirectory.DosPath ), unicode_str_32to64( &cmdline, &params32->CommandLine ), ULongToPtr( params32->Environment ), unicode_str_32to64( &title, &params32->WindowTitle ), unicode_str_32to64( &desktop, &params32->Desktop ), unicode_str_32to64( &shell, &params32->ShellInfo ), unicode_str_32to64( &runtime, &params32->RuntimeInfo ), PROCESS_PARAMS_FLAG_NORMALIZED ))
        return NULL;
#endif

    ret->DebugFlags            = params32->DebugFlags;
    ret->ConsoleHandle         = LongToHandle( params32->ConsoleHandle );
    ret->ConsoleFlags          = params32->ConsoleFlags;
    ret->hStdInput             = LongToHandle( params32->hStdInput );
    ret->hStdOutput            = LongToHandle( params32->hStdOutput );
    ret->hStdError             = LongToHandle( params32->hStdError );
    ret->dwX                   = params32->dwX;
    ret->dwY                   = params32->dwY;
    ret->dwXSize               = params32->dwXSize;
    ret->dwYSize               = params32->dwYSize;
    ret->dwXCountChars         = params32->dwXCountChars;
    ret->dwYCountChars         = params32->dwYCountChars;
    ret->dwFillAttribute       = params32->dwFillAttribute;
    ret->dwFlags               = params32->dwFlags;
    ret->wShowWindow           = params32->wShowWindow;
    ret->EnvironmentVersion    = params32->EnvironmentVersion;
    ret->PackageDependencyData = ULongToPtr( params32->PackageDependencyData );
    ret->ProcessGroupId        = params32->ProcessGroupId;
    ret->LoaderThreads         = params32->LoaderThreads;
    *params = ret;
    return ret;
}


static void put_ps_create_info( PS_CREATE_INFO32 *info32, const PS_CREATE_INFO *info )
{
    info32->State = info->State;
    switch (info->State)
    {
    case PsCreateInitialState:
        info32->InitState.InitFlags            = info->InitState.InitFlags;
        info32->InitState.AdditionalFileAccess = info->InitState.AdditionalFileAccess;
        break;
    case PsCreateFailOnSectionCreate:
        info32->FailSection.FileHandle = HandleToLong( info->FailSection.FileHandle );
        break;
    case PsCreateFailExeFormat:
        info32->ExeFormat.DllCharacteristics = info->ExeFormat.DllCharacteristics;
        break;
    case PsCreateFailExeName:
        info32->ExeName.IFEOKey = HandleToLong( info->ExeName.IFEOKey );
        break;
    case PsCreateSuccess:
        info32->SuccessState.OutputFlags                 = info->SuccessState.OutputFlags;
        info32->SuccessState.FileHandle                  = HandleToLong( info->SuccessState.FileHandle );
        info32->SuccessState.SectionHandle               = HandleToLong( info->SuccessState.SectionHandle );
        info32->SuccessState.UserProcessParametersNative = info->SuccessState.UserProcessParametersNative;
        info32->SuccessState.UserProcessParametersWow64  = info->SuccessState.UserProcessParametersWow64;
        info32->SuccessState.CurrentParameterFlags       = info->SuccessState.CurrentParameterFlags;
        info32->SuccessState.PebAddressNative            = info->SuccessState.PebAddressNative;
        info32->SuccessState.PebAddressWow64             = info->SuccessState.PebAddressWow64;
        info32->SuccessState.ManifestAddress             = info->SuccessState.ManifestAddress;
        info32->SuccessState.ManifestSize                = info->SuccessState.ManifestSize;
        break;
    default:
        break;
    }
}


/* the kernel refuses more */
#define MAX_BNO_HANDLES 10

static PS_ATTRIBUTE_LIST *ps_attributes_32to64( PS_ATTRIBUTE_LIST **attr, const PS_ATTRIBUTE_LIST32 *attr32 )
{
    PS_ATTRIBUTE_LIST *ret;
    ULONG i, count;

    if (!attr32) return NULL;
    count = (attr32->TotalLength - sizeof(attr32->TotalLength)) / sizeof(PS_ATTRIBUTE32);
    ret = Wow64AllocateTemp( offsetof(PS_ATTRIBUTE_LIST, Attributes[count]) );
    ret->TotalLength = offsetof( PS_ATTRIBUTE_LIST, Attributes[count] );
    for (i = 0; i < count; i++)
    {
        ret->Attributes[i].Attribute    = attr32->Attributes[i].Attribute;
        ret->Attributes[i].Size         = attr32->Attributes[i].Size;
        ret->Attributes[i].Value        = attr32->Attributes[i].Value;
        ret->Attributes[i].ReturnLength = NULL;
        switch (ret->Attributes[i].Attribute)
        {
        case PS_ATTRIBUTE_IMAGE_NAME:
            {
                OBJECT_ATTRIBUTES attr;
                UNICODE_STRING path;

                path.Length = ret->Attributes[i].Size;
                path.Buffer = ret->Attributes[i].ValuePtr;
                InitializeObjectAttributes( &attr, &path, OBJ_CASE_INSENSITIVE, 0, 0 );
                if (get_file_redirect( &attr ))
                {
                    ret->Attributes[i].Size = attr.ObjectName->Length;
                    ret->Attributes[i].ValuePtr = attr.ObjectName->Buffer;
                }
            }
            break;
        case PS_ATTRIBUTE_HANDLE_LIST:
        case PS_ATTRIBUTE_JOB_LIST:
            {
                ULONG j, handles_count = attr32->Attributes[i].Size / sizeof(ULONG);

                ret->Attributes[i].Size     = handles_count * sizeof(HANDLE);
                ret->Attributes[i].ValuePtr = Wow64AllocateTemp( ret->Attributes[i].Size );
                for (j = 0; j < handles_count; j++)
                    ((HANDLE *)ret->Attributes[i].ValuePtr)[j] =
                        LongToHandle( ((LONG *)ULongToPtr(attr32->Attributes[i].Value))[j] );
            }
            break;
        case PS_ATTRIBUTE_PARENT_PROCESS:
        case PS_ATTRIBUTE_DEBUG_PORT:
        case PS_ATTRIBUTE_TOKEN:
            ret->Attributes[i].Size     = sizeof(HANDLE);
            ret->Attributes[i].ValuePtr = LongToHandle( attr32->Attributes[i].Value );
            break;
        case PS_ATTRIBUTE_CLIENT_ID:
            ret->Attributes[i].Size     = sizeof(CLIENT_ID);
            ret->Attributes[i].ValuePtr = Wow64AllocateTemp( ret->Attributes[i].Size );
            break;
        case PS_ATTRIBUTE_IMAGE_INFO:
            ret->Attributes[i].Size     = sizeof(SECTION_IMAGE_INFORMATION);
            ret->Attributes[i].ValuePtr = Wow64AllocateTemp( ret->Attributes[i].Size );
            break;
        case PS_ATTRIBUTE_TEB_ADDRESS:
            ret->Attributes[i].Size     = sizeof(TEB *);
            ret->Attributes[i].ValuePtr = Wow64AllocateTemp( ret->Attributes[i].Size );
            break;
        case PS_ATTRIBUTE_BNO_ISOLATION:
            if (attr32->Attributes[i].Size == sizeof(PS_BNO_ISOLATION_PARAMETERS32))
            {
                PS_BNO_ISOLATION_PARAMETERS32 *bno32 = ret->Attributes[i].ValuePtr;
                PS_BNO_ISOLATION_PARAMETERS *bno;
                ULONG j;

                ret->Attributes[i].Size     = sizeof(*bno);
                ret->Attributes[i].ValuePtr = bno = Wow64AllocateTemp( sizeof(*bno) );
                memset( bno, 0, sizeof(*bno) );
                unicode_str_32to64( &bno->IsolationPrefix, &bno32->IsolationPrefix );
                bno->HandleCount      = bno32->HandleCount;
                bno->IsolationEnabled = bno32->IsolationEnabled;
                bno->Handles          = ULongToPtr( bno32->Handles );
                if (bno32->HandleCount && bno32->HandleCount <= MAX_BNO_HANDLES)
                {
                    bno->Handles = Wow64AllocateTemp( bno32->HandleCount * sizeof(HANDLE) );
                    for (j = 0; j < bno32->HandleCount; j++)
                        bno->Handles[j] = LongToHandle( ((LONG *)ULongToPtr( bno32->Handles ))[j] );
                }
            }
            else ret->Attributes[i].Size = 0;
            break;
        case PS_ATTRIBUTE_GROUP_AFFINITY:
            {
                GROUP_AFFINITY32 *aff32 = ret->Attributes[i].ValuePtr;
                GROUP_AFFINITY *aff64;
                ret->Attributes[i].Size     = sizeof(GROUP_AFFINITY);
                ret->Attributes[i].ValuePtr = Wow64AllocateTemp( ret->Attributes[i].Size );
                aff64 = ret->Attributes[i].ValuePtr;
                aff64->Mask = aff32->Mask;
                aff64->Group = aff32->Group;
                aff64->Reserved[0] = aff32->Reserved[0];
                aff64->Reserved[1] = aff32->Reserved[1];
                aff64->Reserved[2] = aff32->Reserved[2];
            }
            break;
        }
    }
    *attr = ret;
    return ret;
}


static void put_ps_attributes( PS_ATTRIBUTE_LIST32 *attr32, const PS_ATTRIBUTE_LIST *attr )
{
    ULONG i;

    if (!attr32) return;
    for (i = 0; i < (attr32->TotalLength - sizeof(attr32->TotalLength)) / sizeof(PS_ATTRIBUTE32); i++)
    {
        switch (attr->Attributes[i].Attribute)
        {
        case PS_ATTRIBUTE_CLIENT_ID:
        {
            CLIENT_ID32 id32;
            ULONG size = min( attr32->Attributes[i].Size, sizeof(id32) );
            put_client_id( &id32, attr->Attributes[i].ValuePtr );
            memcpy( ULongToPtr( attr32->Attributes[i].Value ), &id32, size );
            if (attr32->Attributes[i].ReturnLength)
                *(ULONG *)ULongToPtr(attr32->Attributes[i].ReturnLength) = size;
            break;
        }
        case PS_ATTRIBUTE_IMAGE_INFO:
        {
            SECTION_IMAGE_INFORMATION32 info32;
            ULONG size = min( attr32->Attributes[i].Size, sizeof(info32) );
            put_section_image_info( &info32, attr->Attributes[i].ValuePtr );
            memcpy( ULongToPtr( attr32->Attributes[i].Value ), &info32, size );
            if (attr32->Attributes[i].ReturnLength)
                *(ULONG *)ULongToPtr(attr32->Attributes[i].ReturnLength) = size;
            break;
        }
        case PS_ATTRIBUTE_TEB_ADDRESS:
        {
            TEB **teb = attr->Attributes[i].ValuePtr;
            ULONG teb32 = PtrToUlong( *teb ) + 0x2000;
            ULONG size = min( attr->Attributes[i].Size, sizeof(teb32) );
            memcpy( ULongToPtr( attr32->Attributes[i].Value ), &teb32, size );
            if (attr32->Attributes[i].ReturnLength)
                *(ULONG *)ULongToPtr(attr32->Attributes[i].ReturnLength) = size;
            break;
        }
        }
    }
}

void put_vm_counters( VM_COUNTERS_EX32 *info32, const VM_COUNTERS_EX *info, ULONG size )
{
#ifdef __LIBERNT__
    info32->PeakVirtualSize            = min( info->PeakVirtualSize, ~0u );
    info32->VirtualSize                = min( info->VirtualSize, ~0u );
#else
    info32->PeakVirtualSize            = info->PeakVirtualSize;
    info32->VirtualSize                = info->VirtualSize;
#endif
    info32->PageFaultCount             = info->PageFaultCount;
    info32->PeakWorkingSetSize         = info->PeakWorkingSetSize;
    info32->WorkingSetSize             = info->WorkingSetSize;
    info32->QuotaPeakPagedPoolUsage    = info->QuotaPeakPagedPoolUsage;
    info32->QuotaPagedPoolUsage        = info->QuotaPagedPoolUsage;
    info32->QuotaPeakNonPagedPoolUsage = info->QuotaPeakNonPagedPoolUsage;
    info32->QuotaNonPagedPoolUsage     = info->QuotaNonPagedPoolUsage;
    info32->PagefileUsage              = info->PagefileUsage;
    info32->PeakPagefileUsage          = info->PeakPagefileUsage;
    if (size == sizeof(VM_COUNTERS_EX32)) info32->PrivateUsage = info->PrivateUsage;
}


/**********************************************************************
 *           wow64_NtAlertMultipleThreadByThreadId
 */
NTSTATUS WINAPI wow64_NtAlertMultipleThreadByThreadId( UINT *args )
{
    LONG *handles_ptr = get_ptr( &args );
    ULONG count = get_ulong( &args );
    void *unk1 = get_ptr( &args );
    void *unk2 = get_ptr( &args );
    HANDLE handles_buf[256], *handles;
    unsigned int i;

    if (count <= ARRAY_SIZE(handles_buf)) handles = handles_buf;
    else                                  handles = Wow64AllocateTemp( count * sizeof(*handles) );
    for (i = 0; i < count; ++i) handles[i] = (HANDLE)(ULONG_PTR)handles_ptr[i];

    return NtAlertMultipleThreadByThreadId( handles, count, unk1, unk2 );
}


/**********************************************************************
 *           wow64_NtAlertResumeThread
 */
NTSTATUS WINAPI wow64_NtAlertResumeThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    ULONG *count = get_ptr( &args );

    return NtAlertResumeThread( handle, count );
}


/**********************************************************************
 *           wow64_NtAlertThread
 */
NTSTATUS WINAPI wow64_NtAlertThread( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtAlertThread( handle );
}


/**********************************************************************
 *           wow64_NtAlertThreadByThreadId
 */
NTSTATUS WINAPI wow64_NtAlertThreadByThreadId( UINT *args )
{
    HANDLE tid = get_handle( &args );

    return NtAlertThreadByThreadId( tid );
}


/**********************************************************************
 *           wow64_NtAssignProcessToJobObject
 */
NTSTATUS WINAPI wow64_NtAssignProcessToJobObject( UINT *args )
{
    HANDLE job = get_handle( &args );
    HANDLE process = get_handle( &args );

    return NtAssignProcessToJobObject( job, process );
}


/**********************************************************************
 *           wow64_NtCreateThread
 */
NTSTATUS WINAPI wow64_NtCreateThread( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    HANDLE process = get_handle( &args );
    CLIENT_ID32 *id32 = get_ptr( &args );
    I386_CONTEXT *context = get_ptr( &args );
#ifdef __LIBERNT__
    ULONG *initial_teb32 = get_ptr( &args );
#else
    void *initial_teb = get_ptr( &args );
#endif
    BOOLEAN suspended = get_ulong( &args );

#ifdef __LIBERNT__
    struct object_attr64 attr;
    INITIAL_TEB teb;
    CLIENT_ID id;
    HANDLE handle = 0;
    NTSTATUS status;
    int i;

    *handle_ptr = 0;
    if (!is_process_wow64( process )) return STATUS_ACCESS_DENIED;
    if (!context || !initial_teb32) return STATUS_INVALID_PARAMETER;

#ifdef __x86_64__
    CONTEXT ctx;

    memset( &ctx, 0, sizeof(ctx) );
    ctx.ContextFlags = CONTEXT_FULL;
    ctx.Rip = context->Eip;
    ctx.Rsp = context->Esp;
    ctx.Rax = context->Eax;
    ctx.Rbx = context->Ebx;
    ctx.Rcx = context->Ecx;
    ctx.Rdx = context->Edx;
    ctx.Rsi = context->Esi;
    ctx.Rdi = context->Edi;
    ctx.Rbp = context->Ebp;
    ctx.EFlags = context->EFlags;
    ctx.SegCs = 0x23;
    ctx.SegDs = 0x2b;
    ctx.SegEs = 0x2b;
    ctx.SegFs = 0x53;
    ctx.SegGs = 0x2b;
    ctx.SegSs = 0x2b;

#endif
    C_ASSERT( sizeof(teb) == 5 * sizeof(void *) );
    for (i = 0; i < 5; i++) ((void **)&teb)[i] = ULongToPtr( initial_teb32[i] );

#ifdef __x86_64__
    status = NtCreateThread( &handle, access, objattr_32to64( &attr, attr32 ), process, &id, &ctx, &teb, suspended );
#else
    status = NtCreateThread( &handle, access, objattr_32to64( &attr, attr32 ), process, &id, (CONTEXT *)context, &teb, suspended );
#endif
    if (NT_SUCCESS(status))
    {
        put_handle( handle_ptr, handle );
        if (id32) put_client_id( id32, &id );
    }
    return status;
#else
    FIXME( "%p %lx %p %p %p %p %p %u: stub\n", handle_ptr, access, attr32, process, id32, context, initial_teb, suspended );
    return STATUS_NOT_IMPLEMENTED;
#endif
}


/**********************************************************************
 *           wow64_NtCreateThreadEx
 */
NTSTATUS WINAPI wow64_NtCreateThreadEx( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    HANDLE process = get_handle( &args );
    PRTL_THREAD_START_ROUTINE start = get_ptr( &args );
    void *param = get_ptr( &args );
    ULONG flags = get_ulong( &args );
    ULONG_PTR zero_bits = get_ulong( &args );
    SIZE_T stack_commit = get_ulong( &args );
    SIZE_T stack_reserve = get_ulong( &args );
    PS_ATTRIBUTE_LIST32 *attr_list32 = get_ptr( &args );

    struct object_attr64 attr;
    PS_ATTRIBUTE_LIST *attr_list;
    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    if (is_process_wow64( process ))
    {
        status = NtCreateThreadEx( &handle, access, objattr_32to64( &attr, attr32 ), process, start, param, flags, get_zero_bits( zero_bits ), stack_commit, stack_reserve, ps_attributes_32to64( &attr_list, attr_list32 ));
        put_ps_attributes( attr_list32, attr_list );
    }
    else status = STATUS_ACCESS_DENIED;

    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtCreateUserProcess
 */
NTSTATUS WINAPI wow64_NtCreateUserProcess( UINT *args )
{
    ULONG *process_handle_ptr = get_ptr( &args );
    ULONG *thread_handle_ptr = get_ptr( &args );
    ACCESS_MASK process_access = get_ulong( &args );
    ACCESS_MASK thread_access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *process_attr32 = get_ptr( &args );
    OBJECT_ATTRIBUTES32 *thread_attr32 = get_ptr( &args );
    ULONG process_flags = get_ulong( &args );
    ULONG thread_flags = get_ulong( &args );
    RTL_USER_PROCESS_PARAMETERS32 *params32 = get_ptr( &args );
    PS_CREATE_INFO32 *info32 = get_ptr( &args );
    PS_ATTRIBUTE_LIST32 *attr32 = get_ptr( &args );

    struct object_attr64 process_attr, thread_attr;
    RTL_USER_PROCESS_PARAMETERS *params;
    PS_CREATE_INFO info;
    PS_ATTRIBUTE_LIST *attr;
    HANDLE process_handle = 0, thread_handle = 0;

    NTSTATUS status;

    *process_handle_ptr = *thread_handle_ptr = 0;
#ifdef __LIBERNT__
    memset( &info, 0, sizeof(info) );
    info.Size = sizeof(info);
    info.State = info32->State;
    if (info32->State == PsCreateInitialState)
    {
        info.InitState.InitFlags = info32->InitState.InitFlags;
        info.InitState.AdditionalFileAccess = info32->InitState.AdditionalFileAccess;
    }
#endif
    status = NtCreateUserProcess( &process_handle, &thread_handle, process_access, thread_access, objattr_32to64( &process_attr, process_attr32 ), objattr_32to64( &thread_attr, thread_attr32 ), process_flags, thread_flags, process_params_32to64( &params, params32), &info, ps_attributes_32to64( &attr, attr32 ));
    put_handle( process_handle_ptr, process_handle );
    put_handle( thread_handle_ptr, thread_handle );
    put_ps_create_info( info32, &info );
    put_ps_attributes( attr32, attr );
    RtlDestroyProcessParameters( params );
    return status;
}


/**********************************************************************
 *           wow64_NtDebugActiveProcess
 */
NTSTATUS WINAPI wow64_NtDebugActiveProcess( UINT *args )
{
    HANDLE process = get_handle( &args );
    HANDLE debug = get_handle( &args );

    return NtDebugActiveProcess( process, debug );
}


/**********************************************************************
 *           wow64_NtFlushProcessWriteBuffers
 */
NTSTATUS WINAPI wow64_NtFlushProcessWriteBuffers( UINT *args )
{
    return NtFlushProcessWriteBuffers();
}


/**********************************************************************
 *           wow64_NtGetNextProcess
 */
NTSTATUS WINAPI wow64_NtGetNextProcess( UINT *args )
{
    HANDLE process = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG attributes = get_ulong( &args );
    ULONG flags = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtGetNextProcess( process, access, attributes, flags, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtGetNextThread
 */
NTSTATUS WINAPI wow64_NtGetNextThread( UINT *args )
{
    HANDLE process = get_handle( &args );
    HANDLE thread = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG attributes = get_ulong( &args );
    ULONG flags = get_ulong( &args );
    ULONG *handle_ptr = get_ptr( &args );

    HANDLE handle = 0;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtGetNextThread( process, thread, access, attributes, flags, &handle );
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtIsProcessInJob
 */
NTSTATUS WINAPI wow64_NtIsProcessInJob( UINT *args )
{
    HANDLE process = get_handle( &args );
    HANDLE job = get_handle( &args );

    return NtIsProcessInJob( process, job );
}


/**********************************************************************
 *           wow64_NtOpenProcess
 */
NTSTATUS WINAPI wow64_NtOpenProcess( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    CLIENT_ID32 *id32 = get_ptr( &args );

    struct object_attr64 attr;
    HANDLE handle = 0;
    CLIENT_ID id;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenProcess( &handle, access, objattr_32to64( &attr, attr32 ), client_id_32to64( &id, id32 ));
    put_handle( handle_ptr, handle );
    return status;
}


/**********************************************************************
 *           wow64_NtOpenThread
 */
NTSTATUS WINAPI wow64_NtOpenThread( UINT *args )
{
    ULONG *handle_ptr = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    CLIENT_ID32 *id32 = get_ptr( &args );

    struct object_attr64 attr;
    HANDLE handle = 0;
    CLIENT_ID id;
    NTSTATUS status;

    *handle_ptr = 0;
    status = NtOpenThread( &handle, access, objattr_32to64( &attr, attr32 ), client_id_32to64( &id, id32 ));
    put_handle( handle_ptr, handle );
    return status;
}


#ifdef __LIBERNT__
#define PROCESS_HANDLE_TRACING_MAX_STACKS 16

typedef struct _POOLED_USAGE_AND_LIMITS
{
    SIZE_T PeakPagedPoolUsage;
    SIZE_T PagedPoolUsage;
    SIZE_T PagedPoolLimit;
    SIZE_T PeakNonPagedPoolUsage;
    SIZE_T NonPagedPoolUsage;
    SIZE_T NonPagedPoolLimit;
    SIZE_T PeakPagefileUsage;
    SIZE_T PagefileUsage;
    SIZE_T PagefileLimit;
} POOLED_USAGE_AND_LIMITS;

typedef struct _PROCESS_WS_WATCH_INFORMATION
{
    PVOID FaultingPc;
    PVOID FaultingVa;
} PROCESS_WS_WATCH_INFORMATION;

typedef struct _PROCESS_EXTENDED_BASIC_INFORMATION
{
    SIZE_T Size;
    PROCESS_BASIC_INFORMATION BasicInfo;
    ULONG Flags;
} PROCESS_EXTENDED_BASIC_INFORMATION;

typedef struct _VM_COUNTERS_EX2
{
    VM_COUNTERS_EX CountersEx;
    SIZE_T PrivateWorkingSetSize;
    ULONGLONG SharedCommitUsage;
} VM_COUNTERS_EX2;

typedef struct _PROCESS_DEVICEMAP_INFORMATION
{
    union
    {
        struct
        {
            HANDLE DirectoryHandle;
        } Set;
        struct
        {
            ULONG DriveMap;
            UCHAR DriveType[32];
        } Query;
    };
} PROCESS_DEVICEMAP_INFORMATION;

typedef struct _THREAD_LAST_SYSCALL_INFORMATION
{
    PVOID FirstArgument;
    USHORT SystemCallNumber;
    USHORT Pad[3];
    ULONG64 WaitTime;
} THREAD_LAST_SYSCALL_INFORMATION;

typedef struct _PROCESS_HANDLE_TRACING_ENTRY
{
    HANDLE Handle;
    CLIENT_ID ClientId;
    ULONG Type;
    PVOID Stacks[PROCESS_HANDLE_TRACING_MAX_STACKS];
} PROCESS_HANDLE_TRACING_ENTRY;

typedef struct _PROCESS_HANDLE_TRACING_QUERY
{
    HANDLE Handle;
    ULONG TotalTraces;
    PROCESS_HANDLE_TRACING_ENTRY HandleTrace[1];
} PROCESS_HANDLE_TRACING_QUERY;

static NTSTATUS check_info_buffer32( const void *ptr, ULONG len, ULONG size, ULONG align )
{
    if (len != size) return STATUS_INFO_LENGTH_MISMATCH;
    if ((ULONG_PTR)ptr & (align - 1)) return STATUS_DATATYPE_MISALIGNMENT;
    return STATUS_SUCCESS;
}

static NTSTATUS check_info_buffer32_min( const void *ptr, ULONG len, ULONG size, ULONG align )
{
    if (len < size) return STATUS_INFO_LENGTH_MISMATCH;
    if ((ULONG_PTR)ptr & (align - 1)) return STATUS_DATATYPE_MISALIGNMENT;
    return STATUS_SUCCESS;
}

static NTSTATUS query_info_through_buffer( HANDLE handle, ULONG class, BOOL thread, void *ptr, ULONG len,
                                           ULONG *retlen, ULONG max_copy )
{
    ULONGLONG buffer[8] = { 0 };
    ULONG size = 0;
    NTSTATUS status = STATUS_INFO_LENGTH_MISMATCH;

    if (len <= sizeof(buffer))
    {
        if (thread)
            status = NtQueryInformationThread( handle, class, ptr ? buffer : NULL, len, &size );
        else
            status = NtQueryInformationProcess( handle, class, ptr ? buffer : NULL, len, &size );
    }
    if (!status)
    {
        size = min( size, max_copy );
        memcpy( ptr, buffer, size );
    }
    if (retlen) *retlen = size;
    return status;
}

typedef struct
{
    ULONG PagedPoolLimit;
    ULONG NonPagedPoolLimit;
    ULONG MinimumWorkingSetSize;
    ULONG MaximumWorkingSetSize;
    ULONG PagefileLimit;
    LARGE_INTEGER TimeLimit;
    ULONG WorkingSetLimit;
    ULONG Reserved2;
    ULONG Reserved3;
    ULONG Reserved4;
    ULONG Flags;
    ULONG CpuRateLimit;
} QUOTA_LIMITS_EX32;

typedef struct
{
    ULONG PeakPagedPoolUsage;
    ULONG PagedPoolUsage;
    ULONG PagedPoolLimit;
    ULONG PeakNonPagedPoolUsage;
    ULONG NonPagedPoolUsage;
    ULONG NonPagedPoolLimit;
    ULONG PeakPagefileUsage;
    ULONG PagefileUsage;
    ULONG PagefileLimit;
} POOLED_USAGE_AND_LIMITS32;

typedef struct
{
    ULONG FaultingPc;
    ULONG FaultingVa;
} PROCESS_WS_WATCH_INFORMATION32;

typedef struct
{
    ULONG Handle;
    CLIENT_ID32 ClientId;
    ULONG Type;
    ULONG Stacks[PROCESS_HANDLE_TRACING_MAX_STACKS];
} PROCESS_HANDLE_TRACING_ENTRY32;

typedef struct
{
    ULONG Handle;
    ULONG TotalTraces;
    PROCESS_HANDLE_TRACING_ENTRY32 HandleTrace[1];
} PROCESS_HANDLE_TRACING_QUERY32;

C_ASSERT( sizeof(QUOTA_LIMITS_EX32) == 56 );
C_ASSERT( sizeof(POOLED_USAGE_AND_LIMITS32) == 36 );
C_ASSERT( sizeof(PROCESS_HANDLE_TRACING_QUERY32) == 88 );
C_ASSERT( sizeof(VM_COUNTERS_EX2_32) == 64 );
C_ASSERT( sizeof(PROCESS_EXTENDED_BASIC_INFORMATION32) == 32 );
C_ASSERT( sizeof(PROCESS_DEVICEMAP_INFORMATION32) == 36 );
C_ASSERT( sizeof(THREAD_LAST_SYSCALL_INFORMATION32) == 16 );
C_ASSERT( FIELD_OFFSET(THREAD_LAST_SYSCALL_INFORMATION32, WaitTime) == 8 );
C_ASSERT( sizeof(PROCESS_EXTENDED_BASIC_INFORMATION) == 64 );
C_ASSERT( sizeof(VM_COUNTERS_EX2) == 112 );
C_ASSERT( sizeof(PROCESS_DEVICEMAP_INFORMATION) == 40 );
C_ASSERT( sizeof(THREAD_LAST_SYSCALL_INFORMATION) == 24 );
C_ASSERT( sizeof(THREAD_TEB_INFORMATION32) == 12 );

#define TEB32_SIZE 0x1038

static void probe_write32( void *ptr, ULONG size )
{
    volatile UCHAR *p = ptr, *end = (volatile UCHAR *)ptr + size;

    if (!size) return;
    for (;;)
    {
        *p = *p;
        p = (volatile UCHAR *)(((ULONG_PTR)p & ~(ULONG_PTR)0xfff) + 0x1000);
        if (p >= end) break;
    }
    p = end - 1;
    *p = *p;
}

static void put_quota_limits( QUOTA_LIMITS_EX32 *info32, const QUOTA_LIMITS_EX *info, ULONG size )
{
    info32->PagedPoolLimit        = info->PagedPoolLimit;
    info32->NonPagedPoolLimit     = info->NonPagedPoolLimit;
    info32->MinimumWorkingSetSize = info->MinimumWorkingSetSize;
    info32->MaximumWorkingSetSize = info->MaximumWorkingSetSize;
    info32->PagefileLimit         = info->PagefileLimit;
    info32->TimeLimit             = info->TimeLimit;
    if (size < sizeof(QUOTA_LIMITS_EX32)) return;
    info32->WorkingSetLimit       = info->Reserved1;
    info32->Reserved2             = info->Reserved2;
    info32->Reserved3             = info->Reserved3;
    info32->Reserved4             = info->Reserved4;
    info32->Flags                 = info->Flags;
    info32->CpuRateLimit          = info->CpuRateLimit.RateData;
}

static void get_quota_limits( QUOTA_LIMITS_EX *info, const QUOTA_LIMITS_EX32 *info32, ULONG size )
{
    memset( info, 0, sizeof(*info) );
    info->PagedPoolLimit        = info32->PagedPoolLimit;
    info->NonPagedPoolLimit     = info32->NonPagedPoolLimit;
    info->MinimumWorkingSetSize = info32->MinimumWorkingSetSize == ~0u ? (SIZE_T)-1 : info32->MinimumWorkingSetSize;
    info->MaximumWorkingSetSize = info32->MaximumWorkingSetSize == ~0u ? (SIZE_T)-1 : info32->MaximumWorkingSetSize;
    info->PagefileLimit         = info32->PagefileLimit;
    info->TimeLimit             = info32->TimeLimit;
    if (size < sizeof(QUOTA_LIMITS_EX32)) return;
    info->Reserved1             = info32->WorkingSetLimit;
    info->Reserved2             = info32->Reserved2;
    info->Reserved3             = info32->Reserved3;
    info->Reserved4             = info32->Reserved4;
    info->Flags                 = info32->Flags;
    info->CpuRateLimit.RateData = info32->CpuRateLimit;
}
#endif

/**********************************************************************
 *           wow64_NtQueryInformationProcess
 */
NTSTATUS WINAPI wow64_NtQueryInformationProcess( UINT *args )
{
    HANDLE handle = get_handle( &args );
    PROCESSINFOCLASS class = get_ulong( &args );
    void *ptr = get_ptr( &args );
    ULONG len = get_ulong( &args );
    ULONG *retlen = get_ptr( &args );

    NTSTATUS status;

    switch (class)
    {
    case ProcessBasicInformation:  /* PROCESS_BASIC_INFORMATION */
#ifdef __LIBERNT__
        if (len == sizeof(PROCESS_BASIC_INFORMATION32) || len == sizeof(PROCESS_EXTENDED_BASIC_INFORMATION32))
        {
            PROCESS_EXTENDED_BASIC_INFORMATION info;
            PROCESS_EXTENDED_BASIC_INFORMATION32 info32;
            ULONG_PTR peb32 = 0;
            BOOL extended = len == sizeof(PROCESS_EXTENDED_BASIC_INFORMATION32);

            info.Size = sizeof(info);
            status = NtQueryInformationProcess( handle, class, extended ? (void *)&info : &info.BasicInfo,
                                                extended ? sizeof(info) : sizeof(info.BasicInfo), NULL );
            if (!status)
            {
                if (NtQueryInformationProcess( handle, ProcessWow64Information, &peb32, sizeof(peb32), NULL )) peb32 = 0;
                info32.Size = sizeof(info32);
                info32.BasicInfo.ExitStatus = info.BasicInfo.ExitStatus;
                info32.BasicInfo.PebBaseAddress = (ULONG)peb32;
                info32.BasicInfo.AffinityMask = info.BasicInfo.AffinityMask;
                info32.BasicInfo.BasePriority = info.BasicInfo.BasePriority;
                info32.BasicInfo.UniqueProcessId = info.BasicInfo.UniqueProcessId;
                info32.BasicInfo.InheritedFromUniqueProcessId = info.BasicInfo.InheritedFromUniqueProcessId;
                info32.Flags = extended ? info.Flags : 0;
                if (retlen) *retlen = len;
                if (extended) memcpy( ptr, &info32, sizeof(info32) );
                else memcpy( ptr, &info32.BasicInfo, sizeof(info32.BasicInfo) );
            }
            return status;
        }
        return STATUS_INFO_LENGTH_MISMATCH;
#else
        if (len == sizeof(PROCESS_BASIC_INFORMATION32))
        {
            PROCESS_BASIC_INFORMATION info;
            PROCESS_BASIC_INFORMATION32 *info32 = ptr;

            if (!(status = NtQueryInformationProcess( handle, class, &info, sizeof(info), NULL )))
            {
                if (is_process_wow64( handle ))
                    info32->PebBaseAddress = PtrToUlong( info.PebBaseAddress ) + 0x1000;
                else
                    info32->PebBaseAddress = 0;
                info32->ExitStatus = info.ExitStatus;
                info32->AffinityMask = info.AffinityMask;
                info32->BasePriority = info.BasePriority;
                info32->UniqueProcessId = info.UniqueProcessId;
                info32->InheritedFromUniqueProcessId = info.InheritedFromUniqueProcessId;
                if (retlen) *retlen = sizeof(*info32);
            }
            return status;
        }
        if (retlen) *retlen = sizeof(PROCESS_BASIC_INFORMATION32);
        return STATUS_INFO_LENGTH_MISMATCH;
#endif

    case ProcessIoCounters:  /* IO_COUNTERS */
#ifndef __LIBERNT__
    case ProcessTimes:  /* KERNEL_USER_TIMES */
#endif
    case ProcessDefaultHardErrorMode:  /* ULONG */
    case ProcessPriorityClass:  /* PROCESS_PRIORITY_CLASS */
    case ProcessPriorityBoost:  /* ULONG */
    case ProcessHandleCount:  /* ULONG */
#ifdef __LIBERNT__
    case ProcessMitigationPolicy:  /* ULONG policy, ULONG flags */
    case ProcessHandleCheckingMode:  /* ULONG */
    case ProcessLdtInformation:  /* PROCESS_LDT_INFORMATION */
    case ProcessWx86Information:  /* ULONG */
    case ProcessLUIDDeviceMapsEnabled:  /* ULONG */
    case ProcessBreakOnTermination:  /* ULONG */
    case ProcessPagePriority:  /* PAGE_PRIORITY_INFORMATION */
    case ProcessGroupInformation:  /* USHORT[] */
    case ProcessHandleTable:  /* ULONG[] */
    case ProcessCheckStackExtentsMode:  /* ULONG */
    case ProcessTelemetryIdInformation:  /* PROCESS_TELEMETRY_ID_INFORMATION */
    case ProcessPowerThrottlingState:  /* PROCESS_POWER_THROTTLING_STATE */
    case ProcessProtectionInformation:  /* PS_PROTECTION */
#endif
    case ProcessSessionInformation:  /* ULONG */
    case ProcessDebugFlags:  /* ULONG */
    case ProcessExecuteFlags:  /* ULONG */
    case ProcessCookie:  /* ULONG */
#ifndef __LIBERNT__
    case ProcessCycleTime:  /* PROCESS_CYCLE_TIME_INFORMATION */
#endif
        /* FIXME: check buffer alignment */
        return NtQueryInformationProcess( handle, class, ptr, len, retlen );

#ifdef __LIBERNT__
    case ProcessTimes:  /* KERNEL_USER_TIMES */
    case ProcessCycleTime:  /* PROCESS_CYCLE_TIME_INFORMATION */
        return query_info_through_buffer( handle, class, FALSE, ptr, len, retlen, len );

    case ProcessDeviceMap:  /* PROCESS_DEVICEMAP_INFORMATION.Query */
        return query_info_through_buffer( handle, class, FALSE, ptr, len, retlen,
                                          sizeof(((PROCESS_DEVICEMAP_INFORMATION *)NULL)->Query) );

    case ProcessQuotaLimits:  /* QUOTA_LIMITS or QUOTA_LIMITS_EX */
        if (len != sizeof(QUOTA_LIMITS32) && len != sizeof(QUOTA_LIMITS_EX32)) return STATUS_INFO_LENGTH_MISMATCH;
        {
            QUOTA_LIMITS_EX info;
            ULONG size = len == sizeof(QUOTA_LIMITS32) ? sizeof(QUOTA_LIMITS) : sizeof(QUOTA_LIMITS_EX);

            if (!(status = NtQueryInformationProcess( handle, class, ptr ? &info : NULL, size, NULL )))
            {
                if (retlen) *retlen = len;
                put_quota_limits( ptr, &info, len );
            }
            return status;
        }

    case ProcessPooledUsageAndLimits:  /* POOLED_USAGE_AND_LIMITS */
        {
            const ULONG delta = sizeof(POOLED_USAGE_AND_LIMITS) - sizeof(POOLED_USAGE_AND_LIMITS32);
            POOLED_USAGE_AND_LIMITS info;
            POOLED_USAGE_AND_LIMITS32 *info32 = ptr;
            ULONG size = 0;

            status = STATUS_INFO_LENGTH_MISMATCH;
            if ((SIZE_T)len + delta <= sizeof(info))
                status = NtQueryInformationProcess( handle, class, ptr ? &info : NULL, len + delta, &size );
            if (!status)
            {
                info32->PeakPagedPoolUsage    = info.PeakPagedPoolUsage;
                info32->PagedPoolUsage        = info.PagedPoolUsage;
                info32->PagedPoolLimit        = info.PagedPoolLimit;
                info32->PeakNonPagedPoolUsage = info.PeakNonPagedPoolUsage;
                info32->NonPagedPoolUsage     = info.NonPagedPoolUsage;
                info32->NonPagedPoolLimit     = info.NonPagedPoolLimit;
                info32->PeakPagefileUsage     = info.PeakPagefileUsage;
                info32->PagefileUsage         = info.PagefileUsage;
                info32->PagefileLimit         = info.PagefileLimit;
            }
            if (retlen) *retlen = size - delta;
            return status;
        }

    case ProcessWorkingSetWatch:  /* PROCESS_WS_WATCH_INFORMATION[] */
        if ((status = check_info_buffer32_min( ptr, len, sizeof(PROCESS_WS_WATCH_INFORMATION32), sizeof(ULONG) ))) return status;
        {
            ULONG i, count = len / sizeof(PROCESS_WS_WATCH_INFORMATION32), size = 0;
            PROCESS_WS_WATCH_INFORMATION *info = Wow64AllocateTemp( count * sizeof(*info) );
            PROCESS_WS_WATCH_INFORMATION32 *info32 = ptr;

            status = NtQueryInformationProcess( handle, class, info, count * sizeof(*info), &size );
            count = size / sizeof(*info);
            if (!status)
            {
                for (i = 0; i < count; i++)
                {
                    info32[i].FaultingPc = PtrToUlong( info[i].FaultingPc );
                    info32[i].FaultingVa = PtrToUlong( info[i].FaultingVa );
                }
            }
            if (retlen && (!status || status == STATUS_BUFFER_TOO_SMALL))
                *retlen = count * sizeof(PROCESS_WS_WATCH_INFORMATION32);
            return status;
        }

    case ProcessHandleTracing:  /* PROCESS_HANDLE_TRACING_QUERY */
        if ((status = check_info_buffer32_min( ptr, len, FIELD_OFFSET( PROCESS_HANDLE_TRACING_QUERY32, HandleTrace ), sizeof(ULONG) )))
            return status;
        {
            PROCESS_HANDLE_TRACING_QUERY32 *info32 = ptr;
            PROCESS_HANDLE_TRACING_QUERY *info;
            ULONG i, j, count, size;

            count = (len - FIELD_OFFSET( PROCESS_HANDLE_TRACING_QUERY32, HandleTrace )) / sizeof(PROCESS_HANDLE_TRACING_ENTRY32);
            size = FIELD_OFFSET( PROCESS_HANDLE_TRACING_QUERY, HandleTrace[count] );
            if (!(info = Wow64AllocateTemp( max( size, sizeof(*info) ) ))) return STATUS_NO_MEMORY;
            info->Handle = NULL;
            status = NtQueryInformationProcess( handle, class, info, size, NULL );
            if (!status && info32->Handle)
            {
                info->Handle = LongToHandle( info32->Handle );
                status = NtQueryInformationProcess( handle, class, info, size, NULL );
            }
            if (!status)
            {
                info32->Handle = HandleToLong( info->Handle );
                info32->TotalTraces = info->TotalTraces;
                for (i = 0; i < min( count, info->TotalTraces ); i++)
                {
                    info32->HandleTrace[i].Handle = HandleToLong( info->HandleTrace[i].Handle );
                    info32->HandleTrace[i].ClientId.UniqueProcess = HandleToULong( info->HandleTrace[i].ClientId.UniqueProcess );
                    info32->HandleTrace[i].ClientId.UniqueThread = HandleToULong( info->HandleTrace[i].ClientId.UniqueThread );
                    info32->HandleTrace[i].Type = info->HandleTrace[i].Type;
                    for (j = 0; j < PROCESS_HANDLE_TRACING_MAX_STACKS; j++)
                        info32->HandleTrace[i].Stacks[j] = PtrToUlong( info->HandleTrace[i].Stacks[j] );
                }
                if (retlen) *retlen = FIELD_OFFSET( PROCESS_HANDLE_TRACING_QUERY32, HandleTrace[min( count, info->TotalTraces )] );
            }
            return status;
        }
#else
    case ProcessQuotaLimits:  /* QUOTA_LIMITS */
        if (len == sizeof(QUOTA_LIMITS32))
        {
            QUOTA_LIMITS info;
            QUOTA_LIMITS32 *info32 = ptr;

            if (!(status = NtQueryInformationProcess( handle, class, &info, sizeof(info), NULL )))
            {
                info32->PagedPoolLimit        = info.PagedPoolLimit;
                info32->NonPagedPoolLimit     = info.NonPagedPoolLimit;
                info32->MinimumWorkingSetSize = info.MinimumWorkingSetSize;
                info32->MaximumWorkingSetSize = info.MaximumWorkingSetSize;
                info32->PagefileLimit         = info.PagefileLimit;
                info32->TimeLimit             = info.TimeLimit;
                if (retlen) *retlen = len;
            }
            return status;
        }
        if (retlen) *retlen = sizeof(QUOTA_LIMITS32);
        return STATUS_INFO_LENGTH_MISMATCH;
#endif

    case ProcessVmCounters:  /* VM_COUNTERS_EX */
#ifdef __LIBERNT__
        if (len == sizeof(VM_COUNTERS32) || len == sizeof(VM_COUNTERS_EX32) || len == sizeof(VM_COUNTERS_EX2_32))
        {
            VM_COUNTERS_EX2 info;
            VM_COUNTERS_EX2_32 info32;

            if (!(status = NtQueryInformationProcess( handle, class, ptr ? &info : NULL, sizeof(info), NULL )))
            {
                put_vm_counters( &info32.CountersEx, &info.CountersEx, sizeof(info32.CountersEx) );
                info32.PrivateWorkingSetSize = info.PrivateWorkingSetSize;
                info32.SharedCommitUsage = info.SharedCommitUsage;
                if (retlen) *retlen = len;
                memcpy( ptr, &info32, len );
            }
            return status;
        }
        return STATUS_INFO_LENGTH_MISMATCH;
#else
        if (len == sizeof(VM_COUNTERS32) || len == sizeof(VM_COUNTERS_EX32))
        {
            VM_COUNTERS_EX info;
            VM_COUNTERS_EX32 *info32 = ptr;

            if (!(status = NtQueryInformationProcess( handle, class, &info, sizeof(info), NULL )))
            {
                put_vm_counters( info32, &info, len );
                if (retlen) *retlen = len;
            }
            return status;
        }
        if (retlen) *retlen = sizeof(VM_COUNTERS_EX32);
        return STATUS_INFO_LENGTH_MISMATCH;
#endif

#ifdef __LIBERNT__
    case ProcessDebugPort:  /* ULONG_PTR */
        {
            const ULONG delta = sizeof(ULONG_PTR) - sizeof(ULONG);
            ULONG_PTR data;
            ULONG size = 0;

            status = STATUS_INFO_LENGTH_MISMATCH;
            if ((SIZE_T)len + delta <= sizeof(data))
                status = NtQueryInformationProcess( handle, class, ptr ? &data : NULL, len + delta, &size );
            if (!status) *(ULONG *)ptr = data;
            if (retlen) *retlen = size - delta;
            return status;
        }
#else
    case ProcessDebugPort:  /* ULONG_PTR */
#endif
    case ProcessAffinityMask:  /* ULONG_PTR */
    case ProcessWow64Information:  /* ULONG_PTR */
    case ProcessDebugObjectHandle:  /* HANDLE */
        if (retlen) *(volatile ULONG *)retlen |= 0;
        if (len == sizeof(ULONG))
        {
            ULONG_PTR data;

            if (class == ProcessAffinityMask && ((ULONG_PTR)ptr & (sizeof(ULONG) - 1)))
                return STATUS_DATATYPE_MISALIGNMENT;
            if (!(status = NtQueryInformationProcess( handle, class, &data, sizeof(data), NULL )))
            {
                *(ULONG *)ptr = data;
                if (retlen) *retlen = sizeof(ULONG);
            }
            else if (status == STATUS_PORT_NOT_SET)
            {
                if (!ptr) return STATUS_ACCESS_VIOLATION;
                if (retlen) *retlen = sizeof(ULONG);
            }
            return status;
        }
        return STATUS_INFO_LENGTH_MISMATCH;

    case ProcessImageFileName:
    case ProcessImageFileNameWin32:  /* UNICODE_STRING + string */
    case ProcessCommandLineInformation:
        {
            ULONG retsize, size = len + sizeof(UNICODE_STRING) - sizeof(UNICODE_STRING32);
            UNICODE_STRING *str = Wow64AllocateTemp( size );
            UNICODE_STRING32 *str32 = ptr;

#ifdef __LIBERNT__
            if (!(status = NtQueryInformationProcess( handle, class, str, size, &retsize )))
            {
                if (retlen) *retlen = retsize + sizeof(UNICODE_STRING32) - sizeof(UNICODE_STRING);
                if (!str32) return STATUS_INVALID_PARAMETER;
                str32->Length = str->Length;
                str32->MaximumLength = str->MaximumLength;
                str32->Buffer = PtrToUlong( str32 + 1 );
                memcpy( str32 + 1, str->Buffer, str->MaximumLength );
                return status;
            }
#else
            if (!(status = NtQueryInformationProcess( handle, class, str, size, &retsize )))
            {
                str32->Length = str->Length;
                str32->MaximumLength = str->MaximumLength;
                str32->Buffer = PtrToUlong( str32 + 1 );
                memcpy( str32 + 1, str->Buffer, str->MaximumLength );
            }
#endif
            if (retlen) *retlen = retsize + sizeof(UNICODE_STRING32) - sizeof(UNICODE_STRING);
            return status;
        }

    case ProcessImageInformation:  /* SECTION_IMAGE_INFORMATION */
#ifdef __LIBERNT__
        {
            const ULONG delta = sizeof(SECTION_IMAGE_INFORMATION) - sizeof(SECTION_IMAGE_INFORMATION32);
            SECTION_IMAGE_INFORMATION info;
            ULONG size = 0;

            status = STATUS_INFO_LENGTH_MISMATCH;
            if ((SIZE_T)len + delta <= sizeof(info))
                status = NtQueryInformationProcess( handle, class, ptr ? &info : NULL, len + delta, &size );
            if (!status) put_section_image_info( ptr, &info );
            if (retlen) *retlen = size - delta;
            return status;
        }
#else
        if (len == sizeof(SECTION_IMAGE_INFORMATION32))
        {
            SECTION_IMAGE_INFORMATION info;
            SECTION_IMAGE_INFORMATION32 *info32 = ptr;

            if (!(status = NtQueryInformationProcess( handle, class, &info, sizeof(info), NULL )))
            {
                put_section_image_info( info32, &info );
                if (retlen) *retlen = sizeof(*info32);
            }
            return status;
        }
        if (retlen) *retlen = sizeof(SECTION_IMAGE_INFORMATION32);
        return STATUS_INFO_LENGTH_MISMATCH;
#endif

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtQueryInformationProcess: unsupported class %u\n", class );
#else
        FIXME( "unsupported class %u\n", class );
#endif
        return STATUS_INVALID_INFO_CLASS;
    }
}


/**********************************************************************
 *           wow64_NtQueryInformationThread
 */
NTSTATUS WINAPI wow64_NtQueryInformationThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    THREADINFOCLASS class = get_ulong( &args );
    void *ptr = get_ptr( &args );
    ULONG len = get_ulong( &args );
    ULONG *retlen = get_ptr( &args );

    NTSTATUS status;

    switch (class)
    {
    case ThreadBasicInformation:  /* THREAD_BASIC_INFORMATION */
    {
        THREAD_BASIC_INFORMATION32 info32;
        THREAD_BASIC_INFORMATION info;

#ifdef __LIBERNT__
        if (!ptr) status = STATUS_INVALID_PARAMETER;
        else if (len != sizeof(info32)) status = STATUS_INFO_LENGTH_MISMATCH;
        else if (!(status = NtQueryInformationThread( handle, class, &info, sizeof(info), NULL )))
        {
            info32.ExitStatus = info.ExitStatus;
            info32.TebBaseAddress = is_process_id_wow64( &info.ClientId ) && info.TebBaseAddress ?
                                    PtrToUlong(info.TebBaseAddress) + 0x2000 : 0;
            info32.ClientId.UniqueProcess = HandleToULong( info.ClientId.UniqueProcess );
            info32.ClientId.UniqueThread = HandleToULong( info.ClientId.UniqueThread );
            info32.AffinityMask = info.AffinityMask;
            info32.Priority = info.Priority;
            info32.BasePriority = info.BasePriority;
            memcpy( ptr, &info32, sizeof(info32) );
        }
        if (retlen) *retlen = sizeof(info32);
        return status;
#else
        status = NtQueryInformationThread( handle, class, &info, sizeof(info), NULL );
        if (!status)
        {
            info32.ExitStatus = info.ExitStatus;
            info32.TebBaseAddress = is_process_id_wow64( &info.ClientId ) && info.TebBaseAddress ?
                                    PtrToUlong(info.TebBaseAddress) + 0x2000 : 0;
            info32.ClientId.UniqueProcess = HandleToULong( info.ClientId.UniqueProcess );
            info32.ClientId.UniqueThread = HandleToULong( info.ClientId.UniqueThread );
            info32.AffinityMask = info.AffinityMask;
            info32.Priority = info.Priority;
            info32.BasePriority = info.BasePriority;
            memcpy( ptr, &info32, min( len, sizeof(info32) ));
            if (retlen) *retlen = min( len, sizeof(info32) );
        }
        return status;
#endif
    }

#ifdef __LIBERNT__
    case ThreadTimes:  /* KERNEL_USER_TIMES */
    case ThreadCycleTime:  /* THREAD_CYCLE_TIME_INFORMATION */
        return query_info_through_buffer( handle, class, TRUE, ptr, len, retlen, len );

    case ThreadPerformanceCount:  /* LARGE_INTEGER */
    {
        LARGE_INTEGER info;
        ULONG size = 0;

        if (len != sizeof(info)) return STATUS_INFO_LENGTH_MISMATCH;
        if (!(status = NtQueryInformationThread( handle, class, ptr ? &info : NULL, sizeof(info), &size )))
        {
            if (retlen) *retlen = size;
            memcpy( ptr, &info, sizeof(info) );
        }
        return status;
    }

    case ThreadLastSystemCall:  /* THREAD_LAST_SYSCALL_INFORMATION */
    {
        const ULONG delta = sizeof(THREAD_LAST_SYSCALL_INFORMATION) - sizeof(THREAD_LAST_SYSCALL_INFORMATION32);
        THREAD_LAST_SYSCALL_INFORMATION *info;
        THREAD_LAST_SYSCALL_INFORMATION32 info32;

        ULONG size = 0;

        if (!(info = Wow64AllocateTemp( (SIZE_T)len + delta ))) return STATUS_NO_MEMORY;
        if (!(status = NtQueryInformationThread( handle, class, info, len + delta, &size )))
        {
            info32.FirstArgument = PtrToUlong( info->FirstArgument );
            info32.SystemCallNumber = info->SystemCallNumber;
            info32.Pad[0] = 0;
            info32.WaitTime = len == sizeof(info32) ? info->WaitTime : 0;
            memcpy( ptr, &info32, len );
        }
        if (retlen) *retlen = size - delta;
        return status;
    }

    case ThreadAffinityMask:  /* query unsupported */
        return NtQueryInformationThread( handle, class, ptr, len, retlen );

    case ThreadTebInformation:  /* THREAD_TEB_INFORMATION */
    {
        THREAD_TEB_INFORMATION32 info32;
        THREAD_BASIC_INFORMATION basic;
        const void *teb32;

        memcpy( &info32, ptr, sizeof(info32) );
        probe_write32( ULongToPtr( info32.TebInformation ), info32.BytesToRead );
        if (!info32.BytesToRead || info32.TebOffset >= TEB32_SIZE || info32.BytesToRead > TEB32_SIZE - info32.TebOffset)
            return STATUS_INVALID_PARAMETER;
        if ((status = NtQueryInformationThread( handle, ThreadBasicInformation, &basic, sizeof(basic), NULL )))
            return status;
        if (!basic.TebBaseAddress || !is_process_id_wow64( &basic.ClientId )) return STATUS_INVALID_PARAMETER;
        teb32 = (const char *)basic.TebBaseAddress + 0x2000 + info32.TebOffset;
        if (HandleToULong( basic.ClientId.UniqueProcess ) == GetCurrentProcessId())
            memcpy( ULongToPtr( info32.TebInformation ), teb32, info32.BytesToRead );
        else
        {
            /* FIXME: another process's thread needs PROCESS_VM_READ on that process, not only the thread handle */
            OBJECT_ATTRIBUTES attr;
            HANDLE process;
            SIZE_T copied;

            InitializeObjectAttributes( &attr, NULL, 0, NULL, NULL );
            if ((status = NtOpenProcess( &process, PROCESS_VM_READ, &attr, &basic.ClientId ))) return status;
            status = NtReadVirtualMemory( process, teb32, ULongToPtr( info32.TebInformation ), info32.BytesToRead, &copied );
            NtClose( process );
            if (status) return status;
        }
        if (retlen) *retlen = info32.BytesToRead;
        return STATUS_SUCCESS;
    }
#endif

#ifndef __LIBERNT__
    case ThreadTimes:  /* KERNEL_USER_TIMES */
#endif
    case ThreadEnableAlignmentFaultFixup:  /* set only */
    case ThreadAmILastThread:  /* ULONG */
    case ThreadIsIoPending:  /* ULONG */
    case ThreadIsTerminated: /* ULONG */
    case ThreadHideFromDebugger:  /* BOOLEAN */
    case ThreadSuspendCount:  /* ULONG */
    case ThreadPriorityBoost:   /* ULONG */
    case ThreadIdealProcessorEx: /* PROCESSOR_NUMBER */
#ifndef __LIBERNT__
    case ThreadCycleTime:  /* THREAD_CYCLE_TIME_INFORMATION */
#endif
#ifdef __LIBERNT__
    case ThreadBreakOnTermination:  /* ULONG */
    case ThreadIoPriority:  /* ULONG */
    case ThreadPagePriority:  /* PAGE_PRIORITY_INFORMATION */
    case ThreadActualBasePriority:  /* LONG */
    case ThreadCSwitchPmu:  /* not supported */
    case ThreadCounterProfiling:  /* BOOLEAN */
    case ThreadCpuAccountingInformation:  /* BOOLEAN */
    case ThreadContainerId:  /* GUID */
    case ThreadSelectedCpuSets:  /* ULONG64[] */
    case ThreadDynamicCodePolicyInfo:  /* ULONG */
    case ThreadWorkOnBehalfTicket:  /* RTL_WORK_ON_BEHALF_TICKET_EX */
    case ThreadEffectiveIoPriority:  /* ULONG */
    case ThreadEffectivePagePriority:  /* ULONG */
#endif
        /* FIXME: check buffer alignment */
        return NtQueryInformationThread( handle, class, ptr, len, retlen );

#ifdef __LIBERNT__
    case ThreadSystemThreadInformation:  /* SYSTEM_THREAD_INFORMATION */
    {
        SYSTEM_THREAD_INFORMATION info;
        SYSTEM_THREAD_INFORMATION32 *info32 = ptr;

        if (len != sizeof(*info32))
        {
            if (retlen) *retlen = sizeof(*info32);
            return STATUS_INFO_LENGTH_MISMATCH;
        }
        status = NtQueryInformationThread( handle, class, &info, sizeof(info), NULL );
        if (!status && info32)
        {
            info32->KernelTime        = info.KernelTime;
            info32->UserTime          = info.UserTime;
            info32->CreateTime        = info.CreateTime;
            info32->dwTickCount       = info.dwTickCount;
            info32->StartAddress      = PtrToUlong( info.StartAddress );
            info32->ClientId.UniqueProcess = HandleToULong( info.ClientId.UniqueProcess );
            info32->ClientId.UniqueThread = HandleToULong( info.ClientId.UniqueThread );
            info32->dwCurrentPriority = info.dwCurrentPriority;
            info32->dwBasePriority    = info.dwBasePriority;
            info32->dwContextSwitches = info.dwContextSwitches;
            info32->dwThreadState     = info.dwThreadState;
            info32->dwWaitReason      = info.dwWaitReason;
            info32->dwUnknown         = 0;
        }
        if (retlen) *retlen = sizeof(*info32);
        return status;
    }
#endif

#ifndef __LIBERNT__
    case ThreadAffinityMask:  /* ULONG_PTR */
#endif
    case ThreadQuerySetWin32StartAddress:  /* PRTL_THREAD_START_ROUTINE */
    {
        ULONG_PTR data;

#ifdef __LIBERNT__
        const ULONG delta = sizeof(ULONG_PTR) - sizeof(ULONG);
        ULONG size = 0;

        status = STATUS_INFO_LENGTH_MISMATCH;
        if ((SIZE_T)len + delta <= sizeof(data))
            status = NtQueryInformationThread( handle, class, ptr ? &data : NULL, len + delta, &size );
        if (!status) *(ULONG *)ptr = data;
        if (retlen) *retlen = size - delta;
        return status;
#else
        status = NtQueryInformationThread( handle, class, &data, sizeof(data), NULL );
        if (!status)
        {
            memcpy( ptr, &data, min( len, sizeof(ULONG) ));
            if (retlen) *retlen = min( len, sizeof(ULONG) );
        }
        return status;
#endif
    }

    case ThreadDescriptorTableEntry:  /* THREAD_DESCRIPTOR_INFORMATION */
#if defined(_M_ALPHA64) || defined(__alpha__)
        return STATUS_NOT_IMPLEMENTED;
#else
        return RtlWow64GetThreadSelectorEntry( handle, ptr, len, retlen );
#endif

    case ThreadWow64Context:  /* WOW64_CONTEXT* */
        return STATUS_INVALID_INFO_CLASS;

    case ThreadGroupInformation:  /* GROUP_AFFINITY */
    {
        GROUP_AFFINITY info;

#ifdef __LIBERNT__
        if (!ptr) return STATUS_INVALID_PARAMETER;
        if (len != sizeof(GROUP_AFFINITY32)) return STATUS_INFO_LENGTH_MISMATCH;
        if (!(status = NtQueryInformationThread( handle, class, &info, sizeof(info), NULL )))
        {
            GROUP_AFFINITY32 info32 = { info.Mask, info.Group };
            memcpy( ptr, &info32, sizeof(info32) );
        }
        return status;
#else
        status = NtQueryInformationThread( handle, class, &info, sizeof(info), NULL );
        if (!status)
        {
            GROUP_AFFINITY32 info32 = { info.Mask, info.Group };
            memcpy( ptr, &info32, min( len, sizeof(info32) ));
            if (retlen) *retlen = min( len, sizeof(info32) );
        }
        return status;
#endif
    }

    case ThreadNameInformation:  /* THREAD_NAME_INFORMATION */
    {
        THREAD_NAME_INFORMATION *info;
        THREAD_NAME_INFORMATION32 *info32 = ptr;
        ULONG size, ret_size;

        if (len >= sizeof(*info32))
        {
            size = sizeof(*info) + len - sizeof(*info32);
            info = Wow64AllocateTemp( size );
            status = NtQueryInformationThread( handle, class, info, size, &ret_size );
            if (!status)
            {
                info32->ThreadName.Length = info->ThreadName.Length;
                info32->ThreadName.MaximumLength = info->ThreadName.MaximumLength;
                info32->ThreadName.Buffer = PtrToUlong( info32 + 1 );
                memcpy( info32 + 1, info + 1, min( len, info->ThreadName.MaximumLength ));
            }
        }
        else status = NtQueryInformationThread( handle, class, NULL, 0, &ret_size );

        if (retlen && (status == STATUS_SUCCESS || status == STATUS_BUFFER_TOO_SMALL))
            *retlen = sizeof(*info32) + ret_size - sizeof(*info);
        return status;
    }

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtQueryInformationThread: unsupported class %u\n", class );
#else
        FIXME( "unsupported class %u\n", class );
#endif
        return STATUS_INVALID_INFO_CLASS;
    }
}


/**********************************************************************
 *           wow64_NtQueueApcThread
 */
NTSTATUS WINAPI wow64_NtQueueApcThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    ULONG func = get_ulong( &args );
    ULONG arg1 = get_ulong( &args );
    ULONG arg2 = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtQueueApcThread( handle, apc_32to64( func ), (ULONG_PTR)apc_param_32to64( func, arg1 ), arg2, arg3 );
}


/**********************************************************************
 *           wow64_NtQueueApcThreadEx
 */
NTSTATUS WINAPI wow64_NtQueueApcThreadEx( UINT *args )
{
    HANDLE handle = get_handle( &args );
    HANDLE reserve_handle = get_handle( &args );
    ULONG func = get_ulong( &args );
    ULONG arg1 = get_ulong( &args );
    ULONG arg2 = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtQueueApcThreadEx2( handle, reserve_handle, 0, apc_32to64( func ), (ULONG_PTR)apc_param_32to64( func, arg1 ), arg2, arg3 );
}


/**********************************************************************
 *           wow64_NtQueueApcThreadEx
 */
NTSTATUS WINAPI wow64_NtQueueApcThreadEx2( UINT *args )
{
    HANDLE handle = get_handle( &args );
    HANDLE reserve_handle = get_handle( &args );
    ULONG flags = get_ulong( &args );
    ULONG func = get_ulong( &args );
    ULONG arg1 = get_ulong( &args );
    ULONG arg2 = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtQueueApcThreadEx2( handle, reserve_handle, flags, apc_32to64( func ), (ULONG_PTR)apc_param_32to64( func, arg1 ), arg2, arg3 );
}


/**********************************************************************
 *           wow64_NtRemoveProcessDebug
 */
NTSTATUS WINAPI wow64_NtRemoveProcessDebug( UINT *args )
{
    HANDLE process = get_handle( &args );
    HANDLE debug = get_handle( &args );

    return NtRemoveProcessDebug( process, debug );
}


/**********************************************************************
 *           wow64_NtResumeProcess
 */
NTSTATUS WINAPI wow64_NtResumeProcess( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtResumeProcess( handle );
}


/**********************************************************************
 *           wow64_NtResumeThread
 */
NTSTATUS WINAPI wow64_NtResumeThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    ULONG *count = get_ptr( &args );

    return NtResumeThread( handle, count );
}


/**********************************************************************
 *           wow64_NtSetInformationProcess
 */
NTSTATUS WINAPI wow64_NtSetInformationProcess( UINT *args )
{
    HANDLE handle = get_handle( &args );
    PROCESSINFOCLASS class = get_ulong( &args );
    void *ptr = get_ptr( &args );
    ULONG len = get_ulong( &args );

    NTSTATUS status;

    switch (class)
    {
    case ProcessDefaultHardErrorMode:   /* ULONG */
    case ProcessPriorityClass:   /* PROCESS_PRIORITY_CLASS */
    case ProcessBasePriority:   /* ULONG */
    case ProcessPriorityBoost:  /* ULONG */
    case ProcessPagePriority:   /* MEMORY_PRIORITY_INFORMATION */
    case ProcessPowerThrottlingState:   /* PROCESS_POWER_THROTTLING_STATE */
    case ProcessLeapSecondInformation:   /* PROCESS_LEAP_SECOND_INFO */
    case ProcessWineGrantAdminToken:   /* NULL */
#ifdef __LIBERNT__
    case ProcessHandleCheckingMode:  /* ULONG */
    case ProcessRaisePriority:  /* ULONG */
    case ProcessLdtInformation:  /* PROCESS_LDT_INFORMATION */
    case ProcessLdtSize:  /* PROCESS_LDT_SIZE */
    case ProcessIoPortHandlers:  /* not supported */
    case ProcessWorkingSetWatch:  /* void */
    case ProcessWx86Information:  /* ULONG */
    case ProcessSessionInformation:  /* PROCESS_SESSION_INFORMATION */
    case ProcessForegroundInformation:  /* PROCESS_FOREGROUND_BACKGROUND */
    case ProcessBreakOnTermination:  /* ULONG */
    case ProcessDebugFlags:  /* ULONG */
    case ProcessHandleTracing:  /* PROCESS_HANDLE_TRACING_ENABLE(_EX) */
    case ProcessCheckStackExtentsMode:  /* ULONG */
#endif
        return NtSetInformationProcess( handle, class, ptr, len );

#ifdef __LIBERNT__
    case ProcessQuotaLimits:  /* QUOTA_LIMITS or QUOTA_LIMITS_EX */
        if (len != sizeof(QUOTA_LIMITS32) && len != sizeof(QUOTA_LIMITS_EX32)) return STATUS_INFO_LENGTH_MISMATCH;
        {
            QUOTA_LIMITS_EX info;

            get_quota_limits( &info, ptr, len );
            return NtSetInformationProcess( handle, class, &info,
                                            len == sizeof(QUOTA_LIMITS32) ? sizeof(QUOTA_LIMITS) : sizeof(QUOTA_LIMITS_EX) );
        }

    case ProcessExceptionPort:  /* HANDLE */
        if (len < sizeof(ULONG)) return STATUS_INFO_LENGTH_MISMATCH;
        {
            HANDLE value = LongToHandle( *(LONG *)ptr );

            return NtSetInformationProcess( handle, class, &value, sizeof(value) );
        }

    case ProcessDeviceMap:  /* PROCESS_DEVICEMAP_INFORMATION */
        if (len < sizeof(PROCESS_DEVICEMAP_INFORMATION32)) return STATUS_INFO_LENGTH_MISMATCH;
        {
            PROCESS_DEVICEMAP_INFORMATION32 info32;
            PROCESS_DEVICEMAP_INFORMATION info;

            memcpy( &info32, ptr, sizeof(info32) );
            info.Set.DirectoryHandle = LongToHandle( info32.Set.DirectoryHandle );
            return NtSetInformationProcess( handle, class, &info, sizeof(info) );
        }

    case ProcessEnableAlignmentFaultFixup:  /* BOOLEAN */
        if (!ptr) return STATUS_INVALID_PARAMETER;
        if (len != sizeof(BOOLEAN)) return STATUS_INFO_LENGTH_MISMATCH;
        {
            BOOLEAN value = FALSE;

            return NtSetInformationProcess( handle, class, &value, sizeof(value) );
        }

    case ProcessMitigationPolicy:  /* ULONG policy, ULONG flags */
        if (len == sizeof(ULONG) * 2)
        {
            ULONG value[2];

            memcpy( value, ptr, sizeof(value) );
            return NtSetInformationProcess( handle, class, value, sizeof(value) );
        }
        return NtSetInformationProcess( handle, class, ptr, len );
#endif

    case ProcessExecuteFlags:   /* ULONG */
        status = NtSetInformationProcess( handle, class, ptr, len );
        if (!status && pBTCpuNotifyProcessExecuteFlagsChange)
            pBTCpuNotifyProcessExecuteFlagsChange(*(ULONG *)ptr);
        return status;

    case ProcessAccessToken: /* PROCESS_ACCESS_TOKEN */
        if (len == sizeof(PROCESS_ACCESS_TOKEN32))
        {
            PROCESS_ACCESS_TOKEN32 *stack = ptr;
            PROCESS_ACCESS_TOKEN info;

            info.Thread = ULongToHandle( stack->Thread );
            info.Token = ULongToHandle( stack->Token );
            return NtSetInformationProcess( handle, class, &info, sizeof(info) );
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    case ProcessAffinityMask:   /* ULONG_PTR */
#ifdef __LIBERNT__
        {
            if (!ptr) return STATUS_ACCESS_VIOLATION;
            if (len == sizeof(ULONG))
            {
                ULONG_PTR mask = *(ULONG *)ptr;
                return NtSetInformationProcess( handle, class, &mask, sizeof(mask) );
            }
            if (len == sizeof(GROUP_AFFINITY32))
            {
                GROUP_AFFINITY32 info32;
                GROUP_AFFINITY info = { 0 };

                memcpy( &info32, ptr, sizeof(info32) );
                info.Mask = info32.Mask;
                info.Group = info32.Group;
                return NtSetInformationProcess( handle, class, &info, sizeof(info) );
            }
            return STATUS_INFO_LENGTH_MISMATCH;
        }
#endif
        if (len == sizeof(ULONG))
        {
            ULONG_PTR mask = *(ULONG *)ptr;
            return NtSetInformationProcess( handle, class, &mask, sizeof(mask) );
        }
        else return STATUS_INVALID_PARAMETER;

    case ProcessInstrumentationCallback:   /* PROCESS_INSTRUMENTATION_CALLBACK_INFORMATION */
        if (len >= sizeof(ULONG))
        {
            FIXME( "ProcessInstrumentationCallback stub\n" );
            return STATUS_SUCCESS;
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    case ProcessThreadStackAllocation:   /* PROCESS_STACK_ALLOCATION_INFORMATION(_EX) */
        if (len == sizeof(PROCESS_STACK_ALLOCATION_INFORMATION_EX32))
        {
            PROCESS_STACK_ALLOCATION_INFORMATION_EX32 *stack = ptr;
            PROCESS_STACK_ALLOCATION_INFORMATION_EX info;

            info.PreferredNode = stack->PreferredNode;
            info.Reserved0 = stack->Reserved0;
            info.Reserved1 = stack->Reserved1;
            info.Reserved2 = stack->Reserved2;
            info.AllocInfo.ReserveSize = stack->AllocInfo.ReserveSize;
            info.AllocInfo.ZeroBits = get_zero_bits( stack->AllocInfo.ZeroBits );
            if (!(status = NtSetInformationProcess( handle, class, &info, sizeof(info) )))
                stack->AllocInfo.StackBase = PtrToUlong( info.AllocInfo.StackBase );
            return status;
        }
        else if (len == sizeof(PROCESS_STACK_ALLOCATION_INFORMATION32))
        {
            PROCESS_STACK_ALLOCATION_INFORMATION32 *stack = ptr;
            PROCESS_STACK_ALLOCATION_INFORMATION info;

            info.ReserveSize = stack->ReserveSize;
            info.ZeroBits = get_zero_bits( stack->ZeroBits );
            if (!(status = NtSetInformationProcess( handle, class, &info, sizeof(info) )))
                stack->StackBase = PtrToUlong( info.StackBase );
            return status;
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    case ProcessManageWritesToExecutableMemory: /* MANAGE_WRITES_TO_EXECUTABLE_MEMORY */
        return STATUS_INVALID_INFO_CLASS;

    case ProcessWineMakeProcessSystem:   /* HANDLE* */
        if (len == sizeof(ULONG))
        {
            HANDLE event = 0;
            status = NtSetInformationProcess( handle, class, &event, sizeof(HANDLE *) );
            put_handle( ptr, event );
            return status;
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtSetInformationProcess: unsupported class %u\n", class );
#else
        FIXME( "unsupported class %u\n", class );
#endif
        return STATUS_INVALID_INFO_CLASS;
    }
}


/**********************************************************************
 *           wow64_NtSetInformationThread
 */
NTSTATUS WINAPI wow64_NtSetInformationThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    THREADINFOCLASS class = get_ulong( &args );
    void *ptr = get_ptr( &args );
    ULONG len = get_ulong( &args );

    switch (class)
    {
    case ThreadZeroTlsCell:   /* ULONG */
    case ThreadPriority:   /* ULONG */
    case ThreadBasePriority:   /* ULONG */
    case ThreadHideFromDebugger:   /* void */
    case ThreadEnableAlignmentFaultFixup:   /* BOOLEAN */
    case ThreadPowerThrottlingState:  /* THREAD_POWER_THROTTLING_STATE */
    case ThreadIdealProcessor:   /* ULONG */
    case ThreadPriorityBoost:   /* ULONG */
#ifdef __LIBERNT__
    case ThreadBreakOnTermination:  /* ULONG */
    case ThreadSwitchLegacyState:  /* ULONG */
    case ThreadCSwitchPmu:  /* not supported */
    case ThreadCounterProfiling:  /* query only */
    case ThreadIdealProcessorEx:  /* PROCESSOR_NUMBER */
    case ThreadHeterogeneousCpuPolicy:  /* ULONG */
    case ThreadSelectedCpuSets:  /* ULONG64[] */
    case ThreadDynamicCodePolicyInfo:  /* ULONG */
    case ThreadWorkOnBehalfTicket:  /* ALPC_WORK_ON_BEHALF_TICKET */
    case ThreadDbgkWerReportActive:  /* ULONG */
    case ThreadWorkloadClass:  /* ULONG */
    case ThreadIoPriority:  /* ULONG */
    case ThreadPagePriority:  /* PAGE_PRIORITY_INFORMATION */
    case ThreadActualBasePriority:  /* LONG */
#endif
        return NtSetInformationThread( handle, class, ptr, len );

#ifdef __LIBERNT__
    case ThreadSetTlsArrayAddress:  /* PVOID */
    case ThreadAttachContainer:  /* HANDLE */
    {
        NTSTATUS status;
        ULONG_PTR value;

        if ((status = check_info_buffer32( ptr, len, sizeof(ULONG), sizeof(ULONG) ))) return status;
        value = class == ThreadAttachContainer ? (ULONG_PTR)LongToHandle( *(LONG *)ptr ) : *(ULONG *)ptr;
        return NtSetInformationThread( handle, class, &value, sizeof(value) );
    }
#endif

    case ThreadImpersonationToken:   /* HANDLE */
#ifdef __LIBERNT__
        if (len != sizeof(ULONG)) return STATUS_INFO_LENGTH_MISMATCH;
        if ((ULONG_PTR)ptr & (sizeof(ULONG) - 1)) return STATUS_DATATYPE_MISALIGNMENT;
#endif
        if (len == sizeof(ULONG))
        {
            HANDLE token = LongToHandle( *(ULONG *)ptr );
            return NtSetInformationThread( handle, class, &token, sizeof(token) );
        }
        else return STATUS_INVALID_PARAMETER;

    case ThreadAffinityMask:  /* ULONG_PTR */
    case ThreadQuerySetWin32StartAddress:   /* PRTL_THREAD_START_ROUTINE */
#ifdef __LIBERNT__
        if (len != sizeof(ULONG)) return STATUS_INFO_LENGTH_MISMATCH;
        if ((ULONG_PTR)ptr & (sizeof(ULONG) - 1)) return STATUS_DATATYPE_MISALIGNMENT;
#endif
        if (len == sizeof(ULONG))
        {
            ULONG_PTR mask = *(ULONG *)ptr;
            return NtSetInformationThread( handle, class, &mask, sizeof(mask) );
        }
        else return STATUS_INVALID_PARAMETER;

    case ThreadWow64Context:  /* WOW64_CONTEXT* */
    case ThreadManageWritesToExecutableMemory: /* MANAGE_WRITES_TO_EXECUTABLE_MEMORY */
        return STATUS_INVALID_INFO_CLASS;

    case ThreadGroupInformation:   /* GROUP_AFFINITY */
#ifdef __LIBERNT__
        if (len != sizeof(GROUP_AFFINITY32)) return STATUS_INFO_LENGTH_MISMATCH;
        if ((ULONG_PTR)ptr & (sizeof(ULONG) - 1)) return STATUS_DATATYPE_MISALIGNMENT;
#endif
        if (len == sizeof(GROUP_AFFINITY32))
        {
            GROUP_AFFINITY32 *info32 = ptr;
            GROUP_AFFINITY info = { info32->Mask, info32->Group };

            return NtSetInformationThread( handle, class, &info, sizeof(info) );
        }
        else return STATUS_INVALID_PARAMETER;

    case ThreadNameInformation:   /* THREAD_NAME_INFORMATION */
    case ThreadWineNativeThreadName:
        if (len == sizeof(THREAD_NAME_INFORMATION32))
        {
            THREAD_NAME_INFORMATION32 *info32 = ptr;
            THREAD_NAME_INFORMATION info;

            if (!unicode_str_32to64( &info.ThreadName, &info32->ThreadName ))
                return STATUS_ACCESS_VIOLATION;
            return NtSetInformationThread( handle, class, &info, sizeof(info) );
        }
        else return STATUS_INFO_LENGTH_MISMATCH;

    default:
#ifdef __LIBERNT__
        FIXME( "wow64_NtSetInformationThread: unsupported class %u\n", class );
#else
        FIXME( "unsupported class %u\n", class );
#endif
        return STATUS_INVALID_INFO_CLASS;
    }
}


/**********************************************************************
 *           wow64_NtSetThreadExecutionState
 */
NTSTATUS WINAPI wow64_NtSetThreadExecutionState( UINT *args )
{
    EXECUTION_STATE new_state = get_ulong( &args );
    EXECUTION_STATE *old_state = get_ptr( &args );

    return NtSetThreadExecutionState( new_state, old_state );
}


/**********************************************************************
 *           wow64_NtSuspendProcess
 */
NTSTATUS WINAPI wow64_NtSuspendProcess( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtSuspendProcess( handle );
}


/**********************************************************************
 *           wow64_NtSuspendThread
 */
NTSTATUS WINAPI wow64_NtSuspendThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    ULONG *count = get_ptr( &args );

#ifdef __LIBERNT__
    return Wow64SuspendLocalThread( handle, count );
#else
    return NtSuspendThread( handle, count );
#endif
}


#ifdef __LIBERNT__
static void wait_other_threads(void)
{
    THREAD_BASIC_INFORMATION info;
    HANDLE thread = NULL, next;
    LARGE_INTEGER timeout;

    timeout.QuadPart = -20000000;
    while (!NtGetNextThread( GetCurrentProcess(), thread, SYNCHRONIZE | THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &next ))
    {
        if (thread) NtClose( thread );
        thread = next;
        if (NtQueryInformationThread( thread, ThreadBasicInformation, &info, sizeof(info), NULL )) continue;
        if (info.ClientId.UniqueThread == NtCurrentTeb()->ClientId.UniqueThread) continue;
        NtWaitForSingleObject( thread, FALSE, &timeout );
    }
    if (thread) NtClose( thread );
}
#endif


/**********************************************************************
 *           wow64_NtTerminateProcess
 */
NTSTATUS WINAPI wow64_NtTerminateProcess( UINT *args )
{
    HANDLE handle = get_handle( &args );
    LONG exit_code = get_ulong( &args );

    NTSTATUS status;

    if (!handle && pBTCpuProcessTerm) pBTCpuProcessTerm( handle, FALSE, 0 );
    status = NtTerminateProcess( handle, exit_code );
#ifdef __LIBERNT__
    if (!handle && !status) wait_other_threads();
#endif
    if (!handle && pBTCpuProcessTerm) pBTCpuProcessTerm( handle, TRUE, status );
    return status;
}


/**********************************************************************
 *           wow64_NtTerminateThread
 */
NTSTATUS WINAPI wow64_NtTerminateThread( UINT *args )
{
    HANDLE handle = get_handle( &args );
    LONG exit_code = get_ulong( &args );

#ifdef __LIBERNT__
    if (pBTCpuThreadTerm) pBTCpuThreadTerm( handle ? handle : GetCurrentThread(), exit_code );
#else
    if (pBTCpuThreadTerm) pBTCpuThreadTerm( handle, exit_code );
#endif

    return NtTerminateThread( handle, exit_code );
}


/**********************************************************************
 *           wow64_NtTerminateThread
 */
NTSTATUS WINAPI wow64_NtWorkerFactoryWorkerReady( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtWorkerFactoryWorkerReady( handle );
}


/**********************************************************************
 *           wow64_NtWow64QueryInformationProcess64
 */
NTSTATUS WINAPI wow64_NtWow64QueryInformationProcess64( UINT *args )
{
    HANDLE handle = get_handle( &args );
    PROCESSINFOCLASS class = get_ulong( &args );
    void *info = get_ptr( &args );
    ULONG size = get_ulong( &args );
    ULONG *ret_len = get_ptr( &args );

    switch (class)
    {
    case ProcessBasicInformation:
        return NtQueryInformationProcess( handle, class, info, size, ret_len );
    default:
        return STATUS_NOT_IMPLEMENTED;
    }
}
