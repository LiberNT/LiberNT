/*
 * PROJECT:     LiberNT RPC runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Extended error information records
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "rpc.h"
#include "rpcndr.h"
#include "rpcasync.h"

#include "wine/debug.h"

#include "rpcss_alloc.h"

WINE_DEFAULT_DEBUG_CHANNEL(rpc);

#define EE_ENUM_SIGNATURE 0x45454e55
#define EE_BLOB_SIGNATURE 0x424f4c42

struct ee_record
{
    struct ee_record *next;
    RPC_EXTENDED_ERROR_INFO info;
};

static DWORD ee_tls = TLS_OUT_OF_INDEXES;

void RPCRT4_EeProcessAttach(void)
{
    ee_tls = TlsAlloc();
}

static void ee_free_strings(RPC_EXTENDED_ERROR_INFO *info)
{
    int i;

    HeapFree(GetProcessHeap(), 0, info->ComputerName);
    for (i = 0; i < info->NumberOfParameters && i < MaxNumberOfEEInfoParams; i++)
    {
        switch (info->Parameters[i].ParameterType)
        {
        case eeptAnsiString:
            HeapFree(GetProcessHeap(), 0, info->Parameters[i].u.AnsiString);
            break;
        case eeptUnicodeString:
            HeapFree(GetProcessHeap(), 0, info->Parameters[i].u.UnicodeString);
            break;
        case eeptBinary:
            HeapFree(GetProcessHeap(), 0, info->Parameters[i].u.BVal.Buffer);
            break;
        default:
            break;
        }
    }
}

static void ee_free_chain(struct ee_record *record)
{
    while (record)
    {
        struct ee_record *next = record->next;
        ee_free_strings(&record->info);
        HeapFree(GetProcessHeap(), 0, record);
        record = next;
    }
}

static void *ee_dup(const void *src, SIZE_T size, BOOL *ok)
{
    void *dst;

    if (!src) return NULL;
    if (!(dst = HeapAlloc(GetProcessHeap(), 0, size ? size : 1)))
    {
        *ok = FALSE;
        return NULL;
    }
    memcpy(dst, src, size);
    return dst;
}

static RPC_STATUS ee_copy_info(RPC_EXTENDED_ERROR_INFO *dst, const RPC_EXTENDED_ERROR_INFO *src)
{
    BOOL ok = TRUE;
    int i;

    *dst = *src;
    dst->ComputerName = src->ComputerName ? ee_dup(src->ComputerName, (lstrlenW(src->ComputerName) + 1) * sizeof(WCHAR), &ok) : NULL;
    for (i = 0; i < src->NumberOfParameters; i++)
    {
        const RPC_EE_INFO_PARAM *in = &src->Parameters[i];
        RPC_EE_INFO_PARAM *out = &dst->Parameters[i];

        switch (in->ParameterType)
        {
        case eeptAnsiString:
            out->u.AnsiString = in->u.AnsiString ? ee_dup(in->u.AnsiString, lstrlenA(in->u.AnsiString) + 1, &ok) : NULL;
            break;
        case eeptUnicodeString:
            out->u.UnicodeString = in->u.UnicodeString ? ee_dup(in->u.UnicodeString, (lstrlenW(in->u.UnicodeString) + 1) * sizeof(WCHAR), &ok) : NULL;
            break;
        case eeptBinary:
            out->u.BVal.Buffer = in->u.BVal.Buffer ? ee_dup(in->u.BVal.Buffer, in->u.BVal.Size, &ok) : NULL;
            break;
        default:
            break;
        }
    }
    if (!ok)
    {
        ee_free_strings(dst);
        memset(dst, 0, sizeof(*dst));
        return RPC_S_OUT_OF_MEMORY;
    }
    return RPC_S_OK;
}

static RPC_STATUS ee_validate(const RPC_EXTENDED_ERROR_INFO *info)
{
    int i;

    if (info->Version != RPC_EEINFO_VERSION || info->ComputerName || info->ProcessID || info->Flags)
        return RPC_S_INVALID_ARG;
    if ((ULONG)info->NumberOfParameters > MaxNumberOfEEInfoParams) return RPC_S_INVALID_ARG;
    if (info->GeneratingComponent != 0 && info->GeneratingComponent < 0x80000000) return RPC_S_INVALID_ARG;
    for (i = 0; i < info->NumberOfParameters; i++)
    {
        const RPC_EE_INFO_PARAM *param = &info->Parameters[i];

        if (param->ParameterType < eeptAnsiString || param->ParameterType > eeptBinary) return RPC_S_INVALID_ARG;
        if (param->ParameterType == eeptBinary && param->u.BVal.Size < 0) return RPC_S_INVALID_ARG;
        if (param->ParameterType == eeptBinary && param->u.BVal.Size && !param->u.BVal.Buffer) return RPC_S_INVALID_ARG;
    }
    return RPC_S_OK;
}

static struct ee_record *ee_copy_chain(const struct ee_record *src, RPC_STATUS *status)
{
    struct ee_record *head = NULL, **tail = &head, *copy;

    *status = RPC_S_OK;
    for (; src; src = src->next)
    {
        if (!(copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*copy))) ||
            (*status = ee_copy_info(&copy->info, &src->info)))
        {
            HeapFree(GetProcessHeap(), 0, copy);
            ee_free_chain(head);
            if (*status == RPC_S_OK) *status = RPC_S_OUT_OF_MEMORY;
            return NULL;
        }
        *tail = copy;
        tail = &copy->next;
    }
    return head;
}

void RPCRT4_EeThreadDetach(void)
{
    if (ee_tls == TLS_OUT_OF_INDEXES) return;
    ee_free_chain(TlsGetValue(ee_tls));
    TlsSetValue(ee_tls, NULL);
}

/* TODO: free the records of the other threads */
void RPCRT4_EeProcessDetach(void)
{
    if (ee_tls == TLS_OUT_OF_INDEXES) return;
    RPCRT4_EeThreadDetach();
    TlsFree(ee_tls);
    ee_tls = TLS_OUT_OF_INDEXES;
}

RPC_STATUS RPC_ENTRY RpcErrorAddRecord(RPC_EXTENDED_ERROR_INFO *ErrorInfo)
{
    struct ee_record *record;
    RPC_STATUS status;

    TRACE("%p\n", ErrorInfo);

    if (!ErrorInfo) return RPC_S_INVALID_ARG;
    if ((status = ee_validate(ErrorInfo))) return status;
    if (ee_tls == TLS_OUT_OF_INDEXES) return RPC_S_OUT_OF_MEMORY;
    if (!(record = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*record)))) return RPC_S_OUT_OF_MEMORY;
    if ((status = ee_copy_info(&record->info, ErrorInfo)))
    {
        HeapFree(GetProcessHeap(), 0, record);
        return status;
    }
    if (!record->info.ProcessID) record->info.ProcessID = GetCurrentProcessId();
    if (record->info.Flags & EEInfoUseFileTime)
    {
        if (!record->info.u.FileTime.dwLowDateTime && !record->info.u.FileTime.dwHighDateTime)
            GetSystemTimeAsFileTime(&record->info.u.FileTime);
    }
    else if (!record->info.u.SystemTime.wYear)
        GetSystemTime(&record->info.u.SystemTime);

    record->next = TlsGetValue(ee_tls);
    TlsSetValue(ee_tls, record);
    return RPC_S_OK;
}

void RPC_ENTRY RpcErrorClearInformation(void)
{
    TRACE("\n");
    RPCRT4_EeThreadDetach();
}

static BOOL ee_enum_valid(const RPC_ERROR_ENUM_HANDLE *handle)
{
    return handle && handle->Signature == EE_ENUM_SIGNATURE;
}

RPC_STATUS RPC_ENTRY RpcErrorStartEnumeration(RPC_ERROR_ENUM_HANDLE *EnumHandle)
{
    struct ee_record *head;
    RPC_STATUS status;

    TRACE("%p\n", EnumHandle);

    if (!EnumHandle) return RPC_S_INVALID_ARG;
    if (ee_tls == TLS_OUT_OF_INDEXES || !TlsGetValue(ee_tls)) return RPC_S_ENTRY_NOT_FOUND;
    if (!(head = ee_copy_chain(TlsGetValue(ee_tls), &status))) return status;
    EnumHandle->Signature = EE_ENUM_SIGNATURE;
    EnumHandle->Head = head;
    EnumHandle->CurrentPos = head;
    return RPC_S_OK;
}

RPC_STATUS RPC_ENTRY RpcErrorGetNextRecord(RPC_ERROR_ENUM_HANDLE *EnumHandle, BOOL CopyStrings, RPC_EXTENDED_ERROR_INFO *ErrorInfo)
{
    struct ee_record *record;
    RPC_STATUS status;

    TRACE("%p %d %p\n", EnumHandle, CopyStrings, ErrorInfo);

    if (!ee_enum_valid(EnumHandle) || !ErrorInfo) return RPC_S_INVALID_ARG;
    if (ErrorInfo->Version != RPC_EEINFO_VERSION) return RPC_S_INVALID_LEVEL;
    if (!(record = EnumHandle->CurrentPos)) return RPC_S_ENTRY_NOT_FOUND;
    if (ErrorInfo->NumberOfParameters < record->info.NumberOfParameters) return ERROR_INSUFFICIENT_BUFFER;

    if (CopyStrings)
    {
        if ((status = ee_copy_info(ErrorInfo, &record->info))) return status;
    }
    else
        *ErrorInfo = record->info;
    ErrorInfo->Version = RPC_EEINFO_VERSION;
    EnumHandle->CurrentPos = record->next;
    return RPC_S_OK;
}

RPC_STATUS RPC_ENTRY RpcErrorEndEnumeration(RPC_ERROR_ENUM_HANDLE *EnumHandle)
{
    TRACE("%p\n", EnumHandle);

    if (!ee_enum_valid(EnumHandle)) return RPC_S_INVALID_ARG;
    ee_free_chain(EnumHandle->Head);
    EnumHandle->Signature = 0;
    EnumHandle->Head = NULL;
    EnumHandle->CurrentPos = NULL;
    return RPC_S_OK;
}

RPC_STATUS RPC_ENTRY RpcErrorResetEnumeration(RPC_ERROR_ENUM_HANDLE *EnumHandle)
{
    TRACE("%p\n", EnumHandle);

    if (!ee_enum_valid(EnumHandle)) return RPC_S_INVALID_ARG;
    EnumHandle->CurrentPos = EnumHandle->Head;
    return RPC_S_OK;
}

RPC_STATUS RPC_ENTRY RpcErrorGetNumberOfRecords(RPC_ERROR_ENUM_HANDLE *EnumHandle, int *Records)
{
    const struct ee_record *record;
    int count = 0;

    TRACE("%p %p\n", EnumHandle, Records);

    if (!ee_enum_valid(EnumHandle) || !Records) return RPC_S_INVALID_ARG;
    for (record = EnumHandle->Head; record; record = record->next) count++;
    *Records = count;
    return RPC_S_OK;
}

struct ee_writer
{
    BYTE *buffer;
    SIZE_T size;
    SIZE_T pos;
};

static void ee_put(struct ee_writer *w, const void *data, SIZE_T size)
{
    if (w->buffer && w->pos + size <= w->size) memcpy(w->buffer + w->pos, data, size);
    w->pos += size;
}

static void ee_put_ulong(struct ee_writer *w, ULONG value)
{
    ee_put(w, &value, sizeof(value));
}

static void ee_put_bytes(struct ee_writer *w, const void *data, ULONG size)
{
    ee_put_ulong(w, data ? size : ~0u);
    if (data) ee_put(w, data, size);
}

static void ee_serialize(struct ee_writer *w, const struct ee_record *head)
{
    const struct ee_record *record;
    ULONG count = 0;
    int i;

    for (record = head; record; record = record->next) count++;
    ee_put_ulong(w, EE_BLOB_SIGNATURE);
    ee_put_ulong(w, count);
    for (record = head; record; record = record->next)
    {
        const RPC_EXTENDED_ERROR_INFO *info = &record->info;

        ee_put_bytes(w, info->ComputerName, info->ComputerName ? (lstrlenW(info->ComputerName) + 1) * sizeof(WCHAR) : 0);
        ee_put_ulong(w, info->ProcessID);
        ee_put(w, &info->u, sizeof(info->u));
        ee_put_ulong(w, info->GeneratingComponent);
        ee_put_ulong(w, info->Status);
        ee_put_ulong(w, info->DetectionLocation);
        ee_put_ulong(w, info->Flags);
        ee_put_ulong(w, info->NumberOfParameters);
        for (i = 0; i < info->NumberOfParameters; i++)
        {
            const RPC_EE_INFO_PARAM *param = &info->Parameters[i];

            ee_put_ulong(w, param->ParameterType);
            switch (param->ParameterType)
            {
            case eeptAnsiString:
                ee_put_bytes(w, param->u.AnsiString, param->u.AnsiString ? lstrlenA(param->u.AnsiString) + 1 : 0);
                break;
            case eeptUnicodeString:
                ee_put_bytes(w, param->u.UnicodeString, param->u.UnicodeString ? (lstrlenW(param->u.UnicodeString) + 1) * sizeof(WCHAR) : 0);
                break;
            case eeptBinary:
                ee_put_bytes(w, param->u.BVal.Buffer, param->u.BVal.Size);
                break;
            case eeptLongVal:
                ee_put_ulong(w, param->u.LVal);
                break;
            case eeptShortVal:
                ee_put_ulong(w, (USHORT)param->u.SVal);
                break;
            case eeptPointerVal:
                ee_put(w, &param->u.PVal, sizeof(param->u.PVal));
                break;
            default:
                break;
            }
        }
    }
}

RPC_STATUS RPC_ENTRY RpcErrorSaveErrorInfo(RPC_ERROR_ENUM_HANDLE *EnumHandle, void **ErrorBlob, SIZE_T *BlobSize)
{
    struct ee_writer w = { NULL, 0, 0 };

    TRACE("%p %p %p\n", EnumHandle, ErrorBlob, BlobSize);

    if (!ee_enum_valid(EnumHandle) || !ErrorBlob || !BlobSize) return RPC_S_INVALID_ARG;
    ee_serialize(&w, EnumHandle->Head);
    w.size = w.pos;
    w.pos = 0;
    if (!(w.buffer = HeapAlloc(GetProcessHeap(), 0, w.size))) return RPC_S_OUT_OF_MEMORY;
    ee_serialize(&w, EnumHandle->Head);
    *ErrorBlob = w.buffer;
    *BlobSize = w.size;
    return RPC_S_OK;
}

struct ee_reader
{
    const BYTE *buffer;
    SIZE_T size;
    SIZE_T pos;
};

static BOOL ee_get(struct ee_reader *r, void *data, SIZE_T size)
{
    if (size > r->size - r->pos) return FALSE;
    memcpy(data, r->buffer + r->pos, size);
    r->pos += size;
    return TRUE;
}

static BOOL ee_get_ulong(struct ee_reader *r, ULONG *value)
{
    return ee_get(r, value, sizeof(*value));
}

static BOOL ee_get_bytes(struct ee_reader *r, void **data, ULONG *size, SIZE_T unit, BOOL terminated)
{
    ULONG length;

    *data = NULL;
    if (!ee_get_ulong(r, &length)) return FALSE;
    if (size) *size = 0;
    if (length == ~0u) return TRUE;
    if (length > r->size - r->pos || length % unit) return FALSE;
    if (terminated && (length < unit || memcmp(r->buffer + r->pos + length - unit, L"\0", unit))) return FALSE;
    if (!(*data = HeapAlloc(GetProcessHeap(), 0, length ? length : 1))) return FALSE;
    memcpy(*data, r->buffer + r->pos, length);
    r->pos += length;
    if (size) *size = length;
    return TRUE;
}

static RPC_STATUS ee_deserialize(struct ee_reader *r, struct ee_record **ret)
{
    struct ee_record *head = NULL, **tail = &head, *record;
    ULONG signature, count, value, i;
    int p;

    if (!ee_get_ulong(r, &signature) || signature != EE_BLOB_SIGNATURE || !ee_get_ulong(r, &count))
        return RPC_S_INVALID_ARG;
    for (i = 0; i < count; i++)
    {
        RPC_EXTENDED_ERROR_INFO *info;
        BOOL ok;

        if (!(record = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*record)))) goto fail_memory;
        *tail = record;
        tail = &record->next;
        info = &record->info;
        info->Version = RPC_EEINFO_VERSION;

        ok = ee_get_bytes(r, (void **)&info->ComputerName, NULL, sizeof(WCHAR), TRUE) &&
             ee_get_ulong(r, &info->ProcessID) && ee_get(r, &info->u, sizeof(info->u)) &&
             ee_get_ulong(r, &info->GeneratingComponent) && ee_get_ulong(r, &info->Status) &&
             ee_get_ulong(r, &value);
        if (!ok) goto fail;
        info->DetectionLocation = (USHORT)value;
        if (!ee_get_ulong(r, &value)) goto fail;
        info->Flags = (USHORT)value;
        if (!ee_get_ulong(r, &value) || value > MaxNumberOfEEInfoParams) goto fail;
        for (p = 0; p < (int)value; p++)
        {
            RPC_EE_INFO_PARAM *param = &info->Parameters[p];
            ULONG type, size;

            if (!ee_get_ulong(r, &type)) goto fail;
            param->ParameterType = type;
            info->NumberOfParameters = p + 1;
            switch (type)
            {
            case eeptAnsiString:
                ok = ee_get_bytes(r, (void **)&param->u.AnsiString, NULL, 1, TRUE);
                break;
            case eeptUnicodeString:
                ok = ee_get_bytes(r, (void **)&param->u.UnicodeString, NULL, sizeof(WCHAR), TRUE);
                break;
            case eeptBinary:
                ok = ee_get_bytes(r, &param->u.BVal.Buffer, &size, 1, FALSE) && size <= 0x7fff;
                param->u.BVal.Size = (short)size;
                break;
            case eeptLongVal:
                ok = ee_get_ulong(r, (ULONG *)&param->u.LVal);
                break;
            case eeptShortVal:
                ok = ee_get_ulong(r, &size);
                param->u.SVal = (short)size;
                break;
            case eeptPointerVal:
                ok = ee_get(r, &param->u.PVal, sizeof(param->u.PVal));
                break;
            case eeptNone:
                ok = TRUE;
                break;
            default:
                ok = FALSE;
                break;
            }
            if (!ok) goto fail;
        }
    }
    if (r->pos != r->size) goto fail;
    *ret = head;
    return RPC_S_OK;

fail:
    ee_free_chain(head);
    return RPC_S_INVALID_ARG;
fail_memory:
    ee_free_chain(head);
    return RPC_S_OUT_OF_MEMORY;
}

RPC_STATUS RPC_ENTRY RpcErrorLoadErrorInfo(void *ErrorBlob, SIZE_T BlobSize, RPC_ERROR_ENUM_HANDLE *EnumHandle)
{
    struct ee_reader r = { ErrorBlob, BlobSize, 0 };
    struct ee_record *head;
    RPC_STATUS status;

    TRACE("%p %Iu %p\n", ErrorBlob, BlobSize, EnumHandle);

    if (!ErrorBlob || !EnumHandle) return RPC_S_INVALID_ARG;
    if ((status = ee_deserialize(&r, &head))) return status;
    EnumHandle->Signature = EE_ENUM_SIGNATURE;
    EnumHandle->Head = head;
    EnumHandle->CurrentPos = head;
    return RPC_S_OK;
}
