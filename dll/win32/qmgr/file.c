/*
 * Queue Manager (BITS) File
 *
 * Copyright 2007, 2008 Google (Roy Shea, Dan Hipschman)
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

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winreg.h"
#include "winhttp.h"
#define COBJMACROS
#include "qmgr.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(qmgr);

static inline BackgroundCopyFileImpl *impl_from_IBackgroundCopyFile2(
    IBackgroundCopyFile2 *iface)
{
    return CONTAINING_RECORD(iface, BackgroundCopyFileImpl, IBackgroundCopyFile2_iface);
}

static HRESULT WINAPI BackgroundCopyFile_QueryInterface(
    IBackgroundCopyFile2 *iface,
    REFIID riid,
    void **obj)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);

    TRACE("(%p)->(%s %p)\n", file, debugstr_guid(riid), obj);

    if (IsEqualGUID(riid, &IID_IUnknown) ||
        IsEqualGUID(riid, &IID_IBackgroundCopyFile) ||
        IsEqualGUID(riid, &IID_IBackgroundCopyFile2))
    {
        *obj = iface;
    }
    else
    {
        *obj = NULL;
        return E_NOINTERFACE;
    }

    IBackgroundCopyFile2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI BackgroundCopyFile_AddRef(
    IBackgroundCopyFile2 *iface)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);
    ULONG ref = InterlockedIncrement(&file->ref);
    TRACE("(%p)->(%ld)\n", file, ref);
    return ref;
}

static ULONG WINAPI BackgroundCopyFile_Release(
    IBackgroundCopyFile2 *iface)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);
    ULONG ref = InterlockedDecrement(&file->ref);

    TRACE("(%p)->(%ld)\n", file, ref);

    if (ref == 0)
    {
        IBackgroundCopyJob4_Release(&file->owner->IBackgroundCopyJob4_iface);
        free(file->info.LocalName);
        free(file->info.RemoteName);
        free(file);
    }

    return ref;
}

/* Get the remote name of a background copy file */
static HRESULT WINAPI BackgroundCopyFile_GetRemoteName(
    IBackgroundCopyFile2 *iface,
    LPWSTR *pVal)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);

    TRACE("(%p)->(%p)\n", file, pVal);

    return return_strval(file->info.RemoteName, pVal);
}

static HRESULT WINAPI BackgroundCopyFile_GetLocalName(
    IBackgroundCopyFile2 *iface,
    LPWSTR *pVal)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);

    TRACE("(%p)->(%p)\n", file, pVal);

    return return_strval(file->info.LocalName, pVal);
}

static HRESULT WINAPI BackgroundCopyFile_GetProgress(
    IBackgroundCopyFile2 *iface,
    BG_FILE_PROGRESS *pVal)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);

    TRACE("(%p)->(%p)\n", file, pVal);

    EnterCriticalSection(&file->owner->cs);
    *pVal = file->fileProgress;
    LeaveCriticalSection(&file->owner->cs);

    return S_OK;
}

static HRESULT WINAPI BackgroundCopyFile_GetFileRanges(
    IBackgroundCopyFile2 *iface,
    DWORD *RangeCount,
    BG_FILE_RANGE **Ranges)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);
    FIXME("(%p)->(%p %p)\n", file, RangeCount, Ranges);
    return E_NOTIMPL;
}

static HRESULT WINAPI BackgroundCopyFile_SetRemoteName(
    IBackgroundCopyFile2 *iface,
    LPCWSTR Val)
{
    BackgroundCopyFileImpl *file = impl_from_IBackgroundCopyFile2(iface);
    FIXME("(%p)->(%s)\n", file, debugstr_w(Val));
    return E_NOTIMPL;
}

static const IBackgroundCopyFile2Vtbl BackgroundCopyFile2Vtbl =
{
    BackgroundCopyFile_QueryInterface,
    BackgroundCopyFile_AddRef,
    BackgroundCopyFile_Release,
    BackgroundCopyFile_GetRemoteName,
    BackgroundCopyFile_GetLocalName,
    BackgroundCopyFile_GetProgress,
    BackgroundCopyFile_GetFileRanges,
    BackgroundCopyFile_SetRemoteName
};

HRESULT BackgroundCopyFileConstructor(BackgroundCopyJobImpl *owner,
                                      LPCWSTR remoteName, LPCWSTR localName,
                                      BackgroundCopyFileImpl **file)
{
    BackgroundCopyFileImpl *This;
#ifdef __LIBERNT__
    WCHAR directory[MAX_PATH + 1], *end;
#endif

    TRACE("(%s, %s, %p)\n", debugstr_w(remoteName), debugstr_w(localName), file);

    This = calloc(1, sizeof(*This));
    if (!This)
        return E_OUTOFMEMORY;

    This->info.RemoteName = wcsdup(remoteName);
    if (!This->info.RemoteName)
    {
        free(This);
        return E_OUTOFMEMORY;
    }

    This->info.LocalName = wcsdup(localName);
    if (!This->info.LocalName)
    {
        free(This->info.RemoteName);
        free(This);
        return E_OUTOFMEMORY;
    }

#ifdef __LIBERNT__
    lstrcpynW(directory, localName, ARRAY_SIZE(directory));
    for (end = directory + lstrlenW(directory); end > directory && end[-1] != '\\' && end[-1] != '/'; end--);
    *end = 0;
    if (!GetTempFileNameW(directory, L"BIT", 0, This->tempFileName))
    {
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());

        WARN("Couldn't create temp file in %s: %#lx\n", debugstr_w(directory), hr);
        free(This->info.LocalName);
        free(This->info.RemoteName);
        free(This);
        return hr;
    }

#endif
    This->IBackgroundCopyFile2_iface.lpVtbl = &BackgroundCopyFile2Vtbl;
    This->ref = 1;
    This->fileProgress.BytesTotal = BG_SIZE_UNKNOWN;
    This->owner = owner;
    IBackgroundCopyJob4_AddRef(&owner->IBackgroundCopyJob4_iface);

    *file = This;
    return S_OK;
}

static HRESULT hresult_from_http_response(DWORD code)
{
    switch (code)
    {
    case 200: return S_OK;
    case 400: return BG_E_HTTP_ERROR_400;
    case 401: return BG_E_HTTP_ERROR_401;
    case 404: return BG_E_HTTP_ERROR_404;
    case 407: return BG_E_HTTP_ERROR_407;
    case 414: return BG_E_HTTP_ERROR_414;
    case 501: return BG_E_HTTP_ERROR_501;
    case 503: return BG_E_HTTP_ERROR_503;
    case 504: return BG_E_HTTP_ERROR_504;
    case 505: return BG_E_HTTP_ERROR_505;
    default:
        FIXME("unhandled response code %lu\n", code);
        return S_OK;
    }
}

#ifdef __LIBERNT__
static void update_job_bytes_total(BackgroundCopyJobImpl *job)
{
    BackgroundCopyFileImpl *file;
    UINT64 total = 0;

    LIST_FOR_EACH_ENTRY(file, &job->files, BackgroundCopyFileImpl, entryFromJob)
    {
        if (file->fileProgress.BytesTotal == BG_SIZE_UNKNOWN)
        {
            total = BG_SIZE_UNKNOWN;
            break;
        }
        total += file->fileProgress.BytesTotal;
    }
    job->jobProgress.BytesTotal = total;
}

static void set_remote_file_error(BackgroundCopyJobImpl *job, BackgroundCopyFileImpl *file, HRESULT code)
{
    EnterCriticalSection(&job->cs);
    job->error.code = code;
    job->error.context = BG_ERROR_CONTEXT_REMOTE_FILE;
    if (job->error.file) IBackgroundCopyFile2_Release(job->error.file);
    job->error.file = &file->IBackgroundCopyFile2_iface;
    IBackgroundCopyFile2_AddRef(job->error.file);
    LeaveCriticalSection(&job->cs);
}

static BOOL is_transient_error(HRESULT code)
{
    if (code == BG_E_HTTP_ERROR_503 || code == BG_E_HTTP_ERROR_504)
        return TRUE;
    if (HRESULT_FACILITY(code) != FACILITY_WIN32)
        return FALSE;

    switch (HRESULT_CODE(code))
    {
    case ERROR_WINHTTP_TIMEOUT:
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
    case ERROR_WINHTTP_CANNOT_CONNECT:
    case ERROR_WINHTTP_CONNECTION_ERROR:
    case ERROR_WINHTTP_INVALID_SERVER_RESPONSE:
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
    case WSAENETDOWN:
    case WSAENETUNREACH:
    case WSAECONNABORTED:
    case WSAECONNRESET:
    case WSAETIMEDOUT:
    case WSAECONNREFUSED:
    case WSAEHOSTUNREACH:
        return TRUE;
    default:
        return FALSE;
    }
}

static void fail_transfer(BackgroundCopyJobImpl *job)
{
    BG_JOB_STATE state = is_transient_error(job->error.code) ? BG_JOB_STATE_TRANSIENT_ERROR : BG_JOB_STATE_ERROR;

    EnterCriticalSection(&globalMgr.cs);
    if (job->state == BG_JOB_STATE_CONNECTING || job->state == BG_JOB_STATE_TRANSFERRING)
    {
        job->state = state;
        job->error_count++;
        if (state == BG_JOB_STATE_TRANSIENT_ERROR)
        {
            job->retry_time = GetTickCount64();
            if (!job->transient_since)
                job->transient_since = job->retry_time;
        }
        notify_job_state(job, state);
    }
    LeaveCriticalSection(&globalMgr.cs);
}

/* WinHTTP can still write to the buffer after the job was cancelled, until it closes the request handle */
struct http_transfer
{
    BackgroundCopyFileImpl *file;
    char buf[4096];
};

static struct http_transfer *create_http_transfer(BackgroundCopyFileImpl *file)
{
    struct http_transfer *transfer;

    if (!(transfer = malloc(sizeof(*transfer))))
        return NULL;
    transfer->file = file;
    IBackgroundCopyFile2_AddRef(&file->IBackgroundCopyFile2_iface);
    return transfer;
}

static void free_http_transfer(struct http_transfer *transfer)
{
    IBackgroundCopyFile2_Release(&transfer->file->IBackgroundCopyFile2_iface);
    free(transfer);
}

#endif
static void CALLBACK progress_callback_http(HINTERNET handle, DWORD_PTR context, DWORD status,
                                            LPVOID buf, DWORD buflen)
{
#ifdef __LIBERNT__
    struct http_transfer *transfer = (struct http_transfer *)context;
    BackgroundCopyFileImpl *file = transfer->file;
#else
    BackgroundCopyFileImpl *file = (BackgroundCopyFileImpl *)context;
#endif
    BackgroundCopyJobImpl *job = file->owner;

    TRACE("%p, %p, %lx, %p, %lu\n", handle, file, status, buf, buflen);

    switch (status)
    {
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
    {
        DWORD code, len, size;

        size = sizeof(code);
        if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                                NULL, &code, &size, NULL))
        {
            if ((job->error.code = hresult_from_http_response(code)))
            {
                EnterCriticalSection(&job->cs);

                job->error.context = BG_ERROR_CONTEXT_REMOTE_FILE;
                if (job->error.file) IBackgroundCopyFile2_Release(job->error.file);
                job->error.file = &file->IBackgroundCopyFile2_iface;
                IBackgroundCopyFile2_AddRef(job->error.file);

                LeaveCriticalSection(&job->cs);
                transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_ERROR);
            }
            else
            {
                EnterCriticalSection(&job->cs);

                job->error.context = 0;
                if (job->error.file)
                {
                    IBackgroundCopyFile2_Release(job->error.file);
                    job->error.file = NULL;
                }

                LeaveCriticalSection(&job->cs);
            }
        }
        size = sizeof(len);
        if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,
                                NULL, &len, &size, NULL))
        {
#ifdef __LIBERNT__
            EnterCriticalSection(&job->cs);
            file->fileProgress.BytesTotal = len;
            update_job_bytes_total(job);
            LeaveCriticalSection(&job->cs);
#else
            file->fileProgress.BytesTotal = len;
#endif
        }
        break;
    }
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
    {
        file->read_size = buflen;
        break;
    }
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
    {
        WINHTTP_ASYNC_RESULT *result = (WINHTTP_ASYNC_RESULT *)buf;
#ifdef __LIBERNT__
        set_remote_file_error(job, file, HRESULT_FROM_WIN32(result->dwError));
#else
        job->error.code = HRESULT_FROM_WIN32(result->dwError);
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_ERROR);
#endif
        break;
    }
#ifdef __LIBERNT__
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        free_http_transfer(transfer);
        return;
#endif
    default: break;
    }

    SetEvent(job->wait);
}

static DWORD wait_for_completion(BackgroundCopyJobImpl *job)
{
    HANDLE handles[2] = {job->wait, job->cancel};
    DWORD error = ERROR_SUCCESS;

    switch (WaitForMultipleObjects(2, handles, FALSE, INFINITE))
    {
    case WAIT_OBJECT_0:
        break;

    case WAIT_OBJECT_0 + 1:
        error = ERROR_CANCELLED;
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_CANCELLED);
        break;

    default:
        error = GetLastError();
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_ERROR);
        break;
    }

    return error;
}

static UINT target_from_index(UINT index)
{
    switch (index)
    {
    case 0: return WINHTTP_AUTH_TARGET_SERVER;
    case 1: return WINHTTP_AUTH_TARGET_PROXY;
    default:
        ERR("unhandled index %u\n", index);
        break;
    }
    return 0;
}

static UINT scheme_from_index(UINT index)
{
    switch (index)
    {
    case 0: return WINHTTP_AUTH_SCHEME_BASIC;
    case 1: return WINHTTP_AUTH_SCHEME_NTLM;
    case 2: return WINHTTP_AUTH_SCHEME_PASSPORT;
    case 3: return WINHTTP_AUTH_SCHEME_DIGEST;
    case 4: return WINHTTP_AUTH_SCHEME_NEGOTIATE;
    default:
        ERR("unhandled index %u\n", index);
        break;
    }
    return 0;
}

static BOOL set_request_credentials(HINTERNET req, BackgroundCopyJobImpl *job)
{
    UINT i, j;

    for (i = 0; i < BG_AUTH_TARGET_PROXY; i++)
    {
        UINT target = target_from_index(i);
        for (j = 0; j < BG_AUTH_SCHEME_PASSPORT; j++)
        {
            UINT scheme = scheme_from_index(j);
            const WCHAR *username = job->http_options.creds[i][j].Credentials.Basic.UserName;
            const WCHAR *password = job->http_options.creds[i][j].Credentials.Basic.Password;

            if (!username) continue;
            if (!WinHttpSetCredentials(req, target, scheme, username, password, NULL)) return FALSE;
        }
    }
    return TRUE;
}

#ifdef __LIBERNT__
static BOOL claim_transfer(BackgroundCopyJobImpl *job, BG_JOB_STATE state)
{
    BOOL ret;

    EnterCriticalSection(&globalMgr.cs);
    EnterCriticalSection(&job->cs);
    if ((ret = job->state == BG_JOB_STATE_QUEUED))
    {
        job->state = state;
        notify_job_state(job, state);
    }
    LeaveCriticalSection(&job->cs);
    LeaveCriticalSection(&globalMgr.cs);
    return ret;
}

static HANDLE open_temp_file(BackgroundCopyJobImpl *job, const WCHAR *tmpfile)
{
    HRESULT hr = impersonate_job_owner(job);
    HANDLE handle;
    DWORD error;

    if (FAILED(hr))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    handle = CreateFileW(tmpfile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    error = GetLastError();
    stop_impersonation();
    SetLastError(error);
    return handle;
}
#endif

static BOOL transfer_file_http(BackgroundCopyFileImpl *file, URL_COMPONENTSW *uc,
                               const WCHAR *tmpfile)
{
    BackgroundCopyJobImpl *job = file->owner;
    HANDLE handle;
    HINTERNET ses, con = NULL, req = NULL;
    DWORD flags = (uc->nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
#ifdef __LIBERNT__
    struct http_transfer *transfer;
    DWORD_PTR context;
#else
    char buf[4096];
#endif
    BOOL ret = FALSE;
    DWORD written;

#ifdef __LIBERNT__
    if (!(ses = WinHttpOpen(NULL, 0, NULL, NULL, WINHTTP_FLAG_ASYNC))) goto done;
#else
    transitionJobState(job, BG_JOB_STATE_QUEUED, BG_JOB_STATE_CONNECTING);

    if (!(ses = WinHttpOpen(NULL, 0, NULL, NULL, WINHTTP_FLAG_ASYNC))) return FALSE;
#endif
#ifndef __LIBERNT__
    WinHttpSetStatusCallback(ses, progress_callback_http, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS, 0);
    if (!WinHttpSetOption(ses, WINHTTP_OPTION_CONTEXT_VALUE, &file, sizeof(file))) goto done;
#endif

    if (!(con = WinHttpConnect(ses, uc->lpszHostName, uc->nPort, 0))) goto done;
    if (!(req = WinHttpOpenRequest(con, NULL, uc->lpszUrlPath, NULL, NULL, NULL, flags))) goto done;
#ifdef __LIBERNT__
    if (!(transfer = create_http_transfer(file)))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        goto done;
    }
    context = (DWORD_PTR)transfer;
    if (!WinHttpSetOption(req, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) ||
        WinHttpSetStatusCallback(req, progress_callback_http,
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES,
                                 0) == WINHTTP_INVALID_STATUS_CALLBACK)
    {
        DWORD error = GetLastError();
        free_http_transfer(transfer);
        SetLastError(error);
        goto done;
    }
#endif
    if (!set_request_credentials(req, job)) goto done;

#ifdef __LIBERNT__
    if (!(WinHttpSendRequest(req, job->http_options.headers, ~0u, NULL, 0, 0, context))) goto done;
#else
    if (!(WinHttpSendRequest(req, job->http_options.headers, ~0u, NULL, 0, 0, (DWORD_PTR)file))) goto done;
#endif
    if (wait_for_completion(job) || FAILED(job->error.code)) goto done;

    if (!(WinHttpReceiveResponse(req, NULL))) goto done;
    if (wait_for_completion(job) || FAILED(job->error.code)) goto done;

    transitionJobState(job, BG_JOB_STATE_CONNECTING, BG_JOB_STATE_TRANSFERRING);

#ifdef __LIBERNT__
    handle = open_temp_file(job, tmpfile);
#else
    handle = CreateFileW(tmpfile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
#endif
    if (handle == INVALID_HANDLE_VALUE) goto done;

    for (;;)
    {
        file->read_size = 0;
#ifdef __LIBERNT__
        if (!(ret = WinHttpReadData(req, transfer->buf, sizeof(transfer->buf), NULL))) break;
#else
        if (!(ret = WinHttpReadData(req, buf, sizeof(buf), NULL))) break;
#endif
        if (wait_for_completion(job) || FAILED(job->error.code))
        {
            ret = FALSE;
            break;
        }
        if (!file->read_size) break;
#ifdef __LIBERNT__
        if (!(ret = WriteFile(handle, transfer->buf, file->read_size, &written, NULL))) break;
#else
        if (!(ret = WriteFile(handle, buf, file->read_size, &written, NULL))) break;
#endif

        EnterCriticalSection(&job->cs);
        file->fileProgress.BytesTransferred += file->read_size;
        job->jobProgress.BytesTransferred += file->read_size;
#ifdef __LIBERNT__
        job->transient_since = 0;
#endif
        LeaveCriticalSection(&job->cs);
#ifdef __LIBERNT__
        notify_job(job, BG_NOTIFY_JOB_MODIFICATION);
#endif
    }

    CloseHandle(handle);

done:
#ifdef __LIBERNT__
    if (!ret && !FAILED(job->error.code))
    {
        DWORD error = GetLastError();
        set_remote_file_error(job, file, HRESULT_FROM_WIN32(error ? error : ERROR_GEN_FAILURE));
    }
#endif
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
#ifdef __LIBERNT__
    if (!ret)
        fail_transfer(job);
#else
    if (!ret && !transitionJobState(job, BG_JOB_STATE_CONNECTING, BG_JOB_STATE_ERROR))
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_ERROR);
#endif

    SetEvent(job->done);
    return ret;
}

static DWORD CALLBACK progress_callback_local(LARGE_INTEGER totalSize, LARGE_INTEGER totalTransferred,
                                              LARGE_INTEGER streamSize, LARGE_INTEGER streamTransferred,
                                              DWORD streamNum, DWORD reason, HANDLE srcFile,
                                              HANDLE dstFile, LPVOID obj)
{
    BackgroundCopyFileImpl *file = obj;
    BackgroundCopyJobImpl *job = file->owner;
    ULONG64 diff;

    EnterCriticalSection(&job->cs);
    diff = (file->fileProgress.BytesTotal == BG_SIZE_UNKNOWN
            ? totalTransferred.QuadPart
            : totalTransferred.QuadPart - file->fileProgress.BytesTransferred);
    file->fileProgress.BytesTotal = totalSize.QuadPart;
    file->fileProgress.BytesTransferred = totalTransferred.QuadPart;
    job->jobProgress.BytesTransferred += diff;
#ifdef __LIBERNT__
    update_job_bytes_total(job);
#endif
    LeaveCriticalSection(&job->cs);
#ifdef __LIBERNT__
    notify_job(job, BG_NOTIFY_JOB_MODIFICATION);
#endif

    return (job->state == BG_JOB_STATE_TRANSFERRING
            ? PROGRESS_CONTINUE
            : PROGRESS_CANCEL);
}

static BOOL transfer_file_local(BackgroundCopyFileImpl *file, const WCHAR *tmpname)
{
    BackgroundCopyJobImpl *job = file->owner;
    const WCHAR *ptr;
    BOOL ret;
#ifdef __LIBERNT__
    DWORD error;
#endif

#ifndef __LIBERNT__
    transitionJobState(job, BG_JOB_STATE_QUEUED, BG_JOB_STATE_TRANSFERRING);
#endif

    if (lstrlenW(file->info.RemoteName) > 7 && !wcsnicmp(file->info.RemoteName, L"file://", 7))
        ptr = file->info.RemoteName + 7;
    else
        ptr = file->info.RemoteName;

#ifdef __LIBERNT__
    if ((ret = SUCCEEDED(impersonate_job_owner(job))))
    {
        ret = CopyFileExW(ptr, tmpname, progress_callback_local, file, NULL, 0);
        error = GetLastError();
        stop_impersonation();
        SetLastError(error);
    }
    else
        SetLastError(ERROR_ACCESS_DENIED);
    if (!ret)
#else
    if (!(ret = CopyFileExW(ptr, tmpname, progress_callback_local, file, NULL, 0)))
#endif
    {
#ifdef __LIBERNT__
        DWORD error = GetLastError();

        WARN("Local file copy failed: error %lu\n", error);
        if (job->state == BG_JOB_STATE_TRANSFERRING)
            set_remote_file_error(job, file, HRESULT_FROM_WIN32(error));
#else
        WARN("Local file copy failed: error %lu\n", GetLastError());
#endif
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_ERROR);
    }

    SetEvent(job->done);
    return ret;
}

BOOL processFile(BackgroundCopyFileImpl *file, BackgroundCopyJobImpl *job)
{
#ifdef __LIBERNT__
    WCHAR tmpName[MAX_PATH];
#else
    WCHAR tmpDir[MAX_PATH], tmpName[MAX_PATH];
#endif
    WCHAR host[MAX_PATH];
    URL_COMPONENTSW uc;
    BOOL ret;

#ifdef __LIBERNT__
    BOOL transferred;

    EnterCriticalSection(&job->cs);
    tmpName[0] = 0;
    if (job->state != BG_JOB_STATE_CANCELLED && job->state != BG_JOB_STATE_ACKNOWLEDGED)
    {
        lstrcpyW(tmpName, file->tempFileName);
        ResetEvent(job->done);
    }
    LeaveCriticalSection(&job->cs);
    if (!tmpName[0]) return FALSE;
#else
    if (!GetTempPathW(MAX_PATH, tmpDir))
    {
        ERR("Couldn't create temp file name: %ld\n", GetLastError());
        /* Guessing on what state this should give us */
        transitionJobState(job, BG_JOB_STATE_QUEUED, BG_JOB_STATE_TRANSIENT_ERROR);
        return FALSE;
    }

    if (!GetTempFileNameW(tmpDir, L"BIT", 0, tmpName))
    {
        ERR("Couldn't create temp file: %ld\n", GetLastError());
        /* Guessing on what state this should give us */
        transitionJobState(job, BG_JOB_STATE_QUEUED, BG_JOB_STATE_TRANSIENT_ERROR);
        return FALSE;
    }
#endif

    EnterCriticalSection(&job->cs);
#ifdef __LIBERNT__
    job->jobProgress.BytesTransferred -= file->fileProgress.BytesTransferred;
#endif
    file->fileProgress.BytesTotal = BG_SIZE_UNKNOWN;
    file->fileProgress.BytesTransferred = 0;
    file->fileProgress.Completed = FALSE;
    LeaveCriticalSection(&job->cs);

    TRACE("Transferring: %s -> %s -> %s\n",
          debugstr_w(file->info.RemoteName),
          debugstr_w(tmpName),
          debugstr_w(file->info.LocalName));

    uc.dwStructSize      = sizeof(uc);
    uc.nScheme           = 0;
    uc.lpszScheme        = NULL;
    uc.dwSchemeLength    = 0;
    uc.lpszUserName      = NULL;
    uc.dwUserNameLength  = 0;
    uc.lpszPassword      = NULL;
    uc.dwPasswordLength  = 0;
    uc.lpszHostName      = host;
    uc.dwHostNameLength  = ARRAY_SIZE(host);
    uc.nPort             = 0;
    uc.lpszUrlPath       = NULL;
    uc.dwUrlPathLength   = ~0u;
    uc.lpszExtraInfo     = NULL;
    uc.dwExtraInfoLength = 0;
    ret = WinHttpCrackUrl(file->info.RemoteName, 0, 0, &uc);
#ifdef __LIBERNT__
    if (!claim_transfer(job, ret ? BG_JOB_STATE_CONNECTING : BG_JOB_STATE_TRANSFERRING))
        return FALSE;

    if (!ret)
    {
        TRACE("WinHttpCrackUrl failed, trying local file copy\n");
        if (!(transferred = transfer_file_local(file, tmpName))) WARN("local transfer failed\n");
    }
    else if (!(transferred = transfer_file_http(file, &uc, tmpName))) WARN("HTTP transfer failed\n");

    if (transferred && (transitionJobState(job, BG_JOB_STATE_CONNECTING, BG_JOB_STATE_QUEUED) ||
                        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_QUEUED)))
    {
#else
    if (!ret)
    {
        TRACE("WinHttpCrackUrl failed, trying local file copy\n");
        if (!transfer_file_local(file, tmpName)) WARN("local transfer failed\n");
    }
    else if (!transfer_file_http(file, &uc, tmpName)) WARN("HTTP transfer failed\n");

    if (transitionJobState(job, BG_JOB_STATE_CONNECTING, BG_JOB_STATE_QUEUED) ||
        transitionJobState(job, BG_JOB_STATE_TRANSFERRING, BG_JOB_STATE_QUEUED))
    {
        lstrcpyW(file->tempFileName, tmpName);
#endif
        EnterCriticalSection(&job->cs);
        file->fileProgress.Completed = TRUE;
        job->jobProgress.FilesTransferred++;
        LeaveCriticalSection(&job->cs);

        return TRUE;
    }
    else
    {
#ifdef __LIBERNT__
        EnterCriticalSection(&job->cs);
        if ((job->state == BG_JOB_STATE_CANCELLED || job->state == BG_JOB_STATE_ACKNOWLEDGED) &&
            SUCCEEDED(impersonate_job_owner(job)))
        {
            DeleteFileW(tmpName);
            stop_impersonation();
        }
        LeaveCriticalSection(&job->cs);
#else
        DeleteFileW(tmpName);
#endif
        return FALSE;
    }
}
