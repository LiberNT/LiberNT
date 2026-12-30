/*
 * Copyright 2004-2007 Juan Lang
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
#include <assert.h>
#include <stdarg.h>
#include "windef.h"
#include "winbase.h"
#include "wincrypt.h"
#include "winreg.h"
#include "winuser.h"
#include "wine/debug.h"
#include "crypt32_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

typedef struct _WINE_HASH_TO_DELETE
{
    BYTE        hash[20];
    struct list entry;
} WINE_HASH_TO_DELETE;

typedef struct _WINE_REGSTOREINFO
{
    DWORD            dwOpenFlags;
    HCERTSTORE       memStore;
    HKEY             key;
    BOOL             dirty;
    CRITICAL_SECTION cs;
    struct list      certsToDelete;
    struct list      crlsToDelete;
    struct list      ctlsToDelete;
    HANDLE           key_modified_event;
#ifdef __LIBERNT__
    BOOL             reread;
    LONG             auto_resync;
    struct list      notify_events;
    WCHAR           *roaming_dir;
#endif
} WINE_REGSTOREINFO;

#ifdef __LIBERNT__
#define REG_READ_ENTRY_FAILED 0x1
#define REG_READ_LIST_FAILED  0x2

typedef struct _WINE_REGSTORE_NOTIFY
{
    struct list entry;
    HANDLE      caller_event;
    HANDLE      event;
    BOOL        duplicated;
    HANDLE      key_event;
    HANDLE      wait;
    HKEY        key;
} WINE_REGSTORE_NOTIFY;

static void CALLBACK CRYPT_RegNotifyCallback(PVOID context, BOOLEAN timed_out)
{
    WINE_REGSTORE_NOTIFY *notify = context;

    SetEvent(notify->event);
}

static void CRYPT_RegFreeNotify(WINE_REGSTORE_NOTIFY *notify)
{
    list_remove(&notify->entry);
    if (notify->wait)
        UnregisterWaitEx(notify->wait, INVALID_HANDLE_VALUE);
    if (notify->key)
        RegCloseKey(notify->key);
    if (notify->key_event)
        CloseHandle(notify->key_event);
    if (notify->duplicated)
        CloseHandle(notify->event);
    CryptMemFree(notify);
}

static WINE_REGSTORE_NOTIFY *CRYPT_RegFindNotify(WINE_REGSTOREINFO *store, HANDLE event)
{
    WINE_REGSTORE_NOTIFY *notify;

    LIST_FOR_EACH_ENTRY(notify, &store->notify_events, WINE_REGSTORE_NOTIFY, entry)
    {
        if (notify->caller_event == event)
            return notify;
    }
    return NULL;
}

static BOOL CRYPT_RegArmNotify(WINE_REGSTORE_NOTIFY *notify)
{
    LSTATUS status = RegNotifyChangeKeyValue(notify->key, TRUE,
     REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, notify->key_event, TRUE);

    if (status)
    {
        SetLastError(status);
        return FALSE;
    }
    return TRUE;
}

static BOOL CRYPT_RegAddNotify(WINE_REGSTOREINFO *store, HANDLE event, DWORD dwFlags)
{
    WINE_REGSTORE_NOTIFY *notify;
    LSTATUS status;
    DWORD error;

    if (!(notify = CryptMemAlloc(sizeof(*notify))))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    notify->caller_event = event;
    notify->event = event;
    notify->duplicated = FALSE;
    notify->key_event = NULL;
    notify->wait = NULL;
    notify->key = NULL;
    list_add_tail(&store->notify_events, &notify->entry);
    if ((status = RegOpenKeyExW(store->key, NULL, 0, KEY_NOTIFY, &notify->key)))
    {
        notify->key = NULL;
        SetLastError(status);
        goto fail;
    }
    if (!(dwFlags & CERT_STORE_CTRL_INHIBIT_DUPLICATE_HANDLE_FLAG))
    {
        if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &notify->event,
         0, FALSE, DUPLICATE_SAME_ACCESS))
        {
            notify->event = event;
            goto fail;
        }
        notify->duplicated = TRUE;
    }
    if (!(notify->key_event = CreateEventW(NULL, FALSE, FALSE, NULL)))
        goto fail;
    if (!RegisterWaitForSingleObject(&notify->wait, notify->key_event, CRYPT_RegNotifyCallback,
     notify, INFINITE, WT_EXECUTEDEFAULT))
    {
        notify->wait = NULL;
        goto fail;
    }
    if (CRYPT_RegArmNotify(notify))
        return TRUE;

fail:
    error = GetLastError();
    CRYPT_RegFreeNotify(notify);
    SetLastError(error);
    return FALSE;
}
#endif

void CRYPT_HashToStr(const BYTE *hash, LPWSTR asciiHash)
{
    DWORD i;

    assert(hash);
    assert(asciiHash);

    for (i = 0; i < 20; i++)
        wsprintfW(asciiHash + i * 2, L"%02X", hash[i]);
}

static void CRYPT_AddSerializedContext(const BYTE *buf, DWORD size, DWORD contextType,
 LPCWSTR name, HCERTSTORE store, DWORD disposition)
{
    const void *context;
    DWORD addedType;

    TRACE("Adding cert with hash %s\n", debugstr_w(name));
    context = CRYPT_ReadSerializedElement(buf, size, contextType, &addedType);
    if (context)
    {
        const WINE_CONTEXT_INTERFACE *contextInterface;
        BYTE hash[20];

        switch (addedType)
        {
        case CERT_STORE_CERTIFICATE_CONTEXT:
            contextInterface = pCertInterface;
            break;
        case CERT_STORE_CRL_CONTEXT:
            contextInterface = pCRLInterface;
            break;
        case CERT_STORE_CTL_CONTEXT:
            contextInterface = pCTLInterface;
            break;
        default:
            contextInterface = NULL;
        }
        if (contextInterface)
        {
            size = sizeof(hash);
            if (contextInterface->getProp(context, CERT_HASH_PROP_ID, hash, &size))
            {
                WCHAR asciiHash[20 * 2 + 1];

                CRYPT_HashToStr(hash, asciiHash);
                TRACE("comparing %s\n", debugstr_w(asciiHash));
                TRACE("with %s\n", debugstr_w(name));
                if (!wcscmp(asciiHash, name))
                {
                    TRACE("hash matches, adding\n");
                    contextInterface->addContextToStore(store, context, disposition, NULL);
                }
                else
                    TRACE("hash doesn't match, ignoring\n");
            }
            Context_Release(context_from_ptr(context));
        }
    }
}

#ifdef __LIBERNT__
DWORD CRYPT_RegReadSerializedFromReg(HKEY key, DWORD contextType, HCERTSTORE store, DWORD disposition)
#else
void CRYPT_RegReadSerializedFromReg(HKEY key, DWORD contextType, HCERTSTORE store, DWORD disposition)
#endif
{
    LONG rc;
    DWORD index = 0;
    WCHAR subKeyName[MAX_PATH];
#ifdef __LIBERNT__
    DWORD failed = 0;
#endif

    do {
        DWORD size = ARRAY_SIZE(subKeyName);

        rc = RegEnumKeyExW(key, index++, subKeyName, &size, NULL, NULL, NULL,
         NULL);
        if (!rc)
        {
            HKEY subKey;

            rc = RegOpenKeyExW(key, subKeyName, 0, KEY_READ, &subKey);
            if (!rc)
            {
                LPBYTE buf = NULL;

                size = 0;
                rc = RegQueryValueExW(subKey, L"Blob", NULL, NULL, NULL, &size);
                if (!rc)
                    buf = CryptMemAlloc(size);
#ifdef __LIBERNT__
                if (!rc && !buf)
                    rc = ERROR_OUTOFMEMORY;
#endif
                if (buf)
                {
                    rc = RegQueryValueExW(subKey, L"Blob", NULL, NULL, buf,
                     &size);
                    if (!rc)
                        CRYPT_AddSerializedContext(buf, size, contextType, subKeyName, store, disposition);
                    CryptMemFree(buf);
                }
                RegCloseKey(subKey);
            }
#ifdef __LIBERNT__
            if (rc && rc != ERROR_FILE_NOT_FOUND && rc != ERROR_KEY_DELETED)
                failed = REG_READ_ENTRY_FAILED;
#endif
            /* Ignore intermediate errors, continue enumerating */
            rc = ERROR_SUCCESS;
        }
    } while (!rc);
#ifdef __LIBERNT__
    if (rc != ERROR_NO_MORE_ITEMS && rc != ERROR_KEY_DELETED)
        failed |= REG_READ_LIST_FAILED;
    return failed;
#endif
}

#ifdef __LIBERNT__
static DWORD CRYPT_RegReadFromReg(HKEY key, HCERTSTORE store, DWORD disposition)
#else
static void CRYPT_RegReadFromReg(HKEY key, HCERTSTORE store, DWORD disposition)
#endif
{
    static const WCHAR * const subKeys[] = { L"Certificates", L"CRLs", L"CTLs" };
    static const DWORD contextFlags[] = { CERT_STORE_CERTIFICATE_CONTEXT_FLAG,
     CERT_STORE_CRL_CONTEXT_FLAG, CERT_STORE_CTL_CONTEXT_FLAG };
    DWORD i;
#ifdef __LIBERNT__
    DWORD failed = 0;
#endif

    for (i = 0; i < ARRAY_SIZE(subKeys); i++)
    {
        HKEY hKey;
        LONG rc;

        rc = RegCreateKeyExW(key, subKeys[i], 0, NULL, 0, KEY_READ, NULL,
         &hKey, NULL);
#ifdef __LIBERNT__
        /* A read-only caller cannot create a missing key, which only means that it is empty */
        if (rc)
            rc = RegOpenKeyExW(key, subKeys[i], 0, KEY_READ, &hKey);
#endif
        if (!rc)
        {
#ifdef __LIBERNT__
            failed |= CRYPT_RegReadSerializedFromReg(hKey, contextFlags[i], store, disposition);
#else
            CRYPT_RegReadSerializedFromReg(hKey, contextFlags[i], store, disposition);
#endif
            RegCloseKey(hKey);
        }
#ifdef __LIBERNT__
        else if (rc != ERROR_FILE_NOT_FOUND && rc != ERROR_KEY_DELETED)
            failed |= REG_READ_LIST_FAILED;
#endif
    }
#ifdef __LIBERNT__
    return failed;
#endif
}

#ifdef __LIBERNT__
static const WCHAR * const CRYPT_RoamingSubDirs[] = { L"Certificates", L"CRLs", L"CTLs" };

static WCHAR *CRYPT_RoamingPath(LPCWSTR dir, LPCWSTR sub, LPCWSTR name)
{
    WCHAR *path;
    DWORD len = lstrlenW(dir) + 1 + lstrlenW(sub) + 1 + (name ? lstrlenW(name) + 1 : 0);

    if (!(path = CryptMemAlloc(len * sizeof(WCHAR))))
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }
    lstrcpyW(path, dir);
    lstrcatW(path, L"\\");
    lstrcatW(path, sub);
    if (name)
    {
        lstrcatW(path, L"\\");
        lstrcatW(path, name);
    }
    assert(lstrlenW(path) < len);
    return path;
}

static void CRYPT_RoamingReadFromDir(LPCWSTR dir, HCERTSTORE store, DWORD disposition)
{
    static const DWORD contextFlags[] = { CERT_STORE_CERTIFICATE_CONTEXT_FLAG,
     CERT_STORE_CRL_CONTEXT_FLAG, CERT_STORE_CTL_CONTEXT_FLAG };
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(CRYPT_RoamingSubDirs); i++)
    {
        WIN32_FIND_DATAW fd;
        WCHAR *pattern = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[i], L"*");
        HANDLE find;

        if (!pattern)
            continue;
        find = FindFirstFileW(pattern, &fd);
        CryptMemFree(pattern);
        if (find == INVALID_HANDLE_VALUE)
            continue;
        do {
            WCHAR *path;
            HANDLE file;
            DWORD size, read;
            BYTE *buf;

            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if (!(path = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[i], fd.cFileName)))
                continue;
            file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            CryptMemFree(path);
            if (file == INVALID_HANDLE_VALUE)
                continue;
            size = GetFileSize(file, NULL);
            if (size && size != INVALID_FILE_SIZE && (buf = CryptMemAlloc(size)))
            {
                if (ReadFile(file, buf, size, &read, NULL) && read == size)
                    CRYPT_AddSerializedContext(buf, size, contextFlags[i], fd.cFileName, store, disposition);
                CryptMemFree(buf);
            }
            CloseHandle(file);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
}

static BOOL CRYPT_RoamingCreateDir(LPWSTR path)
{
    WCHAR *p;

    for (p = path; *p; p++)
    {
        if (*p != '\\' || p == path || p[-1] == ':' || p[-1] == '\\')
            continue;
        *p = 0;
        CreateDirectoryW(path, NULL);
        *p = '\\';
    }
    return CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static BOOL CRYPT_SerializeContextToFile(LPCWSTR dir, DWORD index,
 const WINE_CONTEXT_INTERFACE *context_iface, const void *context)
{
    BYTE hash[20];
    WCHAR asciiHash[20 * 2 + 1];
    DWORD hash_size = sizeof(hash), size = 0, written;
    WCHAR *path;
    HANDLE file;
    BYTE *buf;
    BOOL ret;

    assert(index < ARRAY_SIZE(CRYPT_RoamingSubDirs));
    if (!context_iface->getProp(context, CERT_HASH_PROP_ID, hash, &hash_size))
        return FALSE;
    context_iface->serialize(context, 0, NULL, &size);
    if (!size)
        return FALSE;
    if (!(buf = CryptMemAlloc(size)))
        return FALSE;
    if (!context_iface->serialize(context, 0, buf, &size))
    {
        CryptMemFree(buf);
        return FALSE;
    }
    ret = FALSE;
    if ((path = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[index], NULL)))
    {
        if (CRYPT_RoamingCreateDir(path))
        {
            CryptMemFree(path);
            CRYPT_HashToStr(hash, asciiHash);
            if ((path = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[index], asciiHash)))
            {
                file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_SYSTEM, NULL);
                if (file != INVALID_HANDLE_VALUE)
                {
                    ret = WriteFile(file, buf, size, &written, NULL) && written == size;
                    CloseHandle(file);
                }
            }
        }
        CryptMemFree(path);
    }
    CryptMemFree(buf);
    return ret;
}

static void CRYPT_RoamingDeleteFile(LPCWSTR dir, DWORD index, const BYTE *sha1_hash)
{
    WCHAR asciiHash[20 * 2 + 1];
    WCHAR *path;

    assert(index < ARRAY_SIZE(CRYPT_RoamingSubDirs));
    CRYPT_HashToStr(sha1_hash, asciiHash);
    if ((path = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[index], asciiHash)))
    {
        TRACE("Removing %s\n", debugstr_w(path));
        DeleteFileW(path);
        CryptMemFree(path);
    }
}

static void CRYPT_RoamingDeleteAll(LPCWSTR dir)
{
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(CRYPT_RoamingSubDirs); i++)
    {
        WIN32_FIND_DATAW fd;
        WCHAR *pattern = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[i], L"*");
        HANDLE find;

        if (!pattern)
            continue;
        find = FindFirstFileW(pattern, &fd);
        CryptMemFree(pattern);
        if (find == INVALID_HANDLE_VALUE)
            continue;
        do {
            WCHAR *path;

            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if ((path = CRYPT_RoamingPath(dir, CRYPT_RoamingSubDirs[i], fd.cFileName)))
            {
                SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(path);
                CryptMemFree(path);
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
}
#endif

/* Hash is assumed to be 20 bytes in length (a SHA-1 hash) */
static BOOL CRYPT_WriteSerializedToReg(HKEY key, DWORD flags, const BYTE *hash, const BYTE *buf,
 DWORD len)
{
    WCHAR asciiHash[20 * 2 + 1];
    LONG rc;
    HKEY subKey;
    BOOL ret;

    CRYPT_HashToStr(hash, asciiHash);
    rc = RegCreateKeyExW(key, asciiHash, 0, NULL, flags, KEY_ALL_ACCESS, NULL,
     &subKey, NULL);
    if (!rc)
    {
        rc = RegSetValueExW(subKey, L"Blob", 0, REG_BINARY, buf, len);
        RegCloseKey(subKey);
    }
    if (!rc)
        ret = TRUE;
    else
    {
        SetLastError(rc);
        ret = FALSE;
    }
    return ret;
}

BOOL CRYPT_SerializeContextToReg(HKEY key, DWORD flags, const WINE_CONTEXT_INTERFACE *context_iface,
 const void *context)
{
    BYTE hash[20];
    DWORD hash_size = sizeof(hash);
    DWORD size = 0;
    BYTE *buf;
    BOOL ret;

    if (!context_iface->getProp(context, CERT_HASH_PROP_ID, hash,  &hash_size))
        return FALSE;

    context_iface->serialize(context, 0, NULL, &size);
    if (!size)
        return FALSE;

    if (!(buf = CryptMemAlloc(size)))
        return FALSE;

    if (!(context_iface->serialize(context, 0, buf, &size)))
    {
        CryptMemFree(buf);
        return FALSE;
    }
    ret = CRYPT_WriteSerializedToReg(key, flags, hash, buf, size);
    CryptMemFree(buf);
    return ret;
}

static BOOL CRYPT_SerializeContextsToReg(HKEY key, DWORD flags,
 const WINE_CONTEXT_INTERFACE *contextInterface, HCERTSTORE memStore)
{
    const void *context = NULL;
    BOOL ret;

    do {
        context = contextInterface->enumContextsInStore(memStore, context);
        ret = !context || CRYPT_SerializeContextToReg(key, flags, contextInterface, context);
    } while (ret && context != NULL);
    if (context)
        Context_Release(context_from_ptr(context));
    return ret;
}

void CRYPT_RegDeleteFromReg(HKEY key, const BYTE *sha1_hash)
{
    WCHAR hash[20 * 2 + 1];

    CRYPT_HashToStr(sha1_hash, hash);
    TRACE("Removing %s\n", debugstr_w(hash));
    RegDeleteKeyW(key, hash);
}

#ifdef __LIBERNT__
static BOOL CRYPT_RoamingWriteToDir(WINE_REGSTOREINFO *store)
{
    const WINE_CONTEXT_INTERFACE * const interfaces[] = { pCertInterface,
     pCRLInterface, pCTLInterface };
    struct list *listToDelete[] = { &store->certsToDelete, &store->crlsToDelete,
     &store->ctlsToDelete };
    BOOL ret = TRUE;
    DWORD i;

    assert(store->roaming_dir);
    for (i = 0; ret && i < ARRAY_SIZE(interfaces); i++)
    {
        WINE_HASH_TO_DELETE *toDelete, *next;
        const void *context = NULL;

        EnterCriticalSection(&store->cs);
        LIST_FOR_EACH_ENTRY_SAFE(toDelete, next, listToDelete[i], WINE_HASH_TO_DELETE, entry)
        {
            CRYPT_RoamingDeleteFile(store->roaming_dir, i, toDelete->hash);
            list_remove(&toDelete->entry);
            CryptMemFree(toDelete);
        }
        LeaveCriticalSection(&store->cs);

        do {
            context = interfaces[i]->enumContextsInStore(store->memStore, context);
            ret = !context || CRYPT_SerializeContextToFile(store->roaming_dir, i, interfaces[i], context);
        } while (ret && context != NULL);
        if (context)
            Context_Release(context_from_ptr(context));
    }
    return ret;
}
#endif

static BOOL CRYPT_RegWriteToReg(WINE_REGSTOREINFO *store)
{
    static const WCHAR * const subKeys[] = { L"Certificates", L"CRLs", L"CTLs" };
    const WINE_CONTEXT_INTERFACE * const interfaces[] = { pCertInterface,
     pCRLInterface, pCTLInterface };
    struct list *listToDelete[] = { &store->certsToDelete, &store->crlsToDelete,
     &store->ctlsToDelete };
    BOOL ret = TRUE;
    DWORD i;

#ifdef __LIBERNT__
    if (store->roaming_dir)
        return CRYPT_RoamingWriteToDir(store);
#endif
    for (i = 0; ret && i < ARRAY_SIZE(subKeys); i++)
    {
        HKEY key;
        LONG rc = RegCreateKeyExW(store->key, subKeys[i], 0, NULL, 0,
         KEY_ALL_ACCESS, NULL, &key, NULL);

        if (!rc)
        {
            if (listToDelete[i])
            {
                WINE_HASH_TO_DELETE *toDelete, *next;

                EnterCriticalSection(&store->cs);
                LIST_FOR_EACH_ENTRY_SAFE(toDelete, next, listToDelete[i],
                 WINE_HASH_TO_DELETE, entry)
                {
                    CRYPT_RegDeleteFromReg(key, toDelete->hash);
                    list_remove(&toDelete->entry);
                    CryptMemFree(toDelete);
                }
                LeaveCriticalSection(&store->cs);
            }
            ret = CRYPT_SerializeContextsToReg(key, 0, interfaces[i], store->memStore);
            RegCloseKey(key);
        }
        else
        {
            SetLastError(rc);
            ret = FALSE;
        }
    }
    return ret;
}

/* If force is true or the registry store is dirty, writes the contents of the
 * store to the registry.
 */
static BOOL CRYPT_RegFlushStore(WINE_REGSTOREINFO *store, BOOL force)
{
    BOOL ret;

    TRACE("(%p, %d)\n", store, force);

    if (store->dirty || force)
    {
        ret = CRYPT_RegWriteToReg(store);
        if (ret)
            store->dirty = FALSE;
    }
    else
        ret = TRUE;
    return ret;
}

static void WINAPI CRYPT_RegCloseStore(HCERTSTORE hCertStore, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %08lx)\n", store, dwFlags);
    if (dwFlags & ~CERT_CLOSE_STORE_FORCE_FLAG)
        FIXME("Unimplemented flags: %08lx\n", dwFlags);

    CRYPT_RegFlushStore(store, dwFlags & CERT_CLOSE_STORE_FORCE_FLAG);
#ifdef __LIBERNT__
    while (!list_empty(&store->notify_events))
        CRYPT_RegFreeNotify(LIST_ENTRY(list_head(&store->notify_events), WINE_REGSTORE_NOTIFY, entry));
#endif
#ifdef __LIBERNT__
    if (store->key)
        RegCloseKey(store->key);
    CryptMemFree(store->roaming_dir);
#else
    RegCloseKey(store->key);
#endif
    CloseHandle(store->key_modified_event);
    store->cs.DebugInfo->Spare[0] = 0;
    DeleteCriticalSection(&store->cs);
    CryptMemFree(store);
}

static BOOL CRYPT_RegWriteContext(WINE_REGSTOREINFO *store,
 const void *context, DWORD dwFlags)
{
    BOOL ret;

    if (dwFlags & CERT_STORE_PROV_WRITE_ADD_FLAG)
    {
        store->dirty = TRUE;
        ret = TRUE;
    }
    else
        ret = FALSE;
    return ret;
}

static BOOL CRYPT_RegDeleteContext(WINE_REGSTOREINFO *store,
 struct list *deleteList, const void *context,
 const WINE_CONTEXT_INTERFACE *contextInterface)
{
    BOOL ret;

    if (store->dwOpenFlags & CERT_STORE_READONLY_FLAG)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        ret = FALSE;
    }
    else
    {
        WINE_HASH_TO_DELETE *toDelete = CryptMemAlloc(sizeof(WINE_HASH_TO_DELETE));

        if (toDelete)
        {
            DWORD size = sizeof(toDelete->hash);

            ret = contextInterface->getProp(context, CERT_HASH_PROP_ID,
             toDelete->hash, &size);
            if (ret)
            {
                EnterCriticalSection(&store->cs);
                list_add_tail(deleteList, &toDelete->entry);
                LeaveCriticalSection(&store->cs);
            }
            else
            {
                CryptMemFree(toDelete);
                ret = FALSE;
            }
        }
        else
            ret = FALSE;
        if (ret)
            store->dirty = TRUE;
    }
    return ret;
}

static BOOL WINAPI CRYPT_RegWriteCert(HCERTSTORE hCertStore,
 PCCERT_CONTEXT cert, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %ld)\n", hCertStore, cert, dwFlags);

    return CRYPT_RegWriteContext(store, cert, dwFlags);
}

static BOOL WINAPI CRYPT_RegDeleteCert(HCERTSTORE hCertStore,
 PCCERT_CONTEXT pCertContext, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %08lx)\n", store, pCertContext, dwFlags);

    return CRYPT_RegDeleteContext(store, &store->certsToDelete, pCertContext,
     pCertInterface);
}

static BOOL WINAPI CRYPT_RegWriteCRL(HCERTSTORE hCertStore,
 PCCRL_CONTEXT crl, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %ld)\n", hCertStore, crl, dwFlags);

    return CRYPT_RegWriteContext(store, crl, dwFlags);
}

static BOOL WINAPI CRYPT_RegDeleteCRL(HCERTSTORE hCertStore,
 PCCRL_CONTEXT pCrlContext, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %08lx)\n", store, pCrlContext, dwFlags);

    return CRYPT_RegDeleteContext(store, &store->crlsToDelete, pCrlContext,
     pCRLInterface);
}

static BOOL WINAPI CRYPT_RegWriteCTL(HCERTSTORE hCertStore,
 PCCTL_CONTEXT ctl, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %ld)\n", hCertStore, ctl, dwFlags);

    return CRYPT_RegWriteContext(store, ctl, dwFlags);
}

static BOOL WINAPI CRYPT_RegDeleteCTL(HCERTSTORE hCertStore,
 PCCTL_CONTEXT pCtlContext, DWORD dwFlags)
{
    WINE_REGSTOREINFO *store = hCertStore;

    TRACE("(%p, %p, %08lx)\n", store, pCtlContext, dwFlags);

    return CRYPT_RegDeleteContext(store, &store->ctlsToDelete, pCtlContext,
     pCTLInterface);
}

static BOOL WINAPI CRYPT_RegControl(HCERTSTORE hCertStore, DWORD dwFlags,
 DWORD dwCtrlType, void const *pvCtrlPara)
{
    WINE_REGSTOREINFO *store = hCertStore;
    BOOL ret = TRUE;

    TRACE("(%p, %08lx, %ld, %p)\n", hCertStore, dwFlags, dwCtrlType,
     pvCtrlPara);

    switch (dwCtrlType)
    {
    case CERT_STORE_CTRL_RESYNC:
    {
        HCERTSTORE memStore;
        DWORD ret;
#ifdef __LIBERNT__
        DWORD failed = 0;
#endif

        EnterCriticalSection(&store->cs);
        CRYPT_RegFlushStore(store, FALSE);
#ifdef __LIBERNT__
        if (store->roaming_dir)
            SetEvent(store->key_modified_event);
        ret = WaitForSingleObject(store->key_modified_event, 0);
        if (ret != WAIT_TIMEOUT || store->reread)
#else
        if ((ret = WaitForSingleObject(store->key_modified_event, 0)) != WAIT_TIMEOUT)
#endif
        {
            memStore = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, NULL);
#ifdef __LIBERNT__
            if (!store->key)
                SetEvent(store->key_modified_event);
            else if (ret != WAIT_TIMEOUT)
#endif
            if (RegNotifyChangeKeyValue(store->key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                store->key_modified_event, TRUE))
            {
                ERR("RegNotifyChangeKeyValue failed.\n");
#ifdef __LIBERNT__
                SetEvent(store->key_modified_event);
#endif
            }
#ifdef __LIBERNT__
            if (store->roaming_dir)
                CRYPT_RoamingReadFromDir(store->roaming_dir, memStore, CERT_STORE_ADD_REPLACE_EXISTING);
            else
                failed = CRYPT_RegReadFromReg(store->key, memStore, CERT_STORE_ADD_REPLACE_EXISTING);
            /* FIXME: Windows 11 also fails the resync with ERROR_ACCESS_DENIED when the registry cannot be read */
            if (!(failed & REG_READ_LIST_FAILED) && memStore)
                I_CertUpdateStore(store->memStore, memStore, 0, 0);
            store->reread = failed || !memStore;
#else
            CRYPT_RegReadFromReg(store->key, memStore, CERT_STORE_ADD_REPLACE_EXISTING);
            I_CertUpdateStore(store->memStore, memStore, 0, 0);
#endif
            CertCloseStore(memStore, 0);
        }
#ifdef __LIBERNT__
        if (pvCtrlPara)
        {
            HANDLE event = *(const HANDLE *)pvCtrlPara;
            WINE_REGSTORE_NOTIFY *notify = CRYPT_RegFindNotify(store, event);

            if (notify)
                ret = CRYPT_RegArmNotify(notify);
            else
                ret = CRYPT_RegAddNotify(store, event, dwFlags);
        }
#endif
        LeaveCriticalSection(&store->cs);
        break;
    }
    case CERT_STORE_CTRL_COMMIT:
        ret = CRYPT_RegFlushStore(store,
         dwFlags & CERT_STORE_CTRL_COMMIT_FORCE_FLAG);
        break;
    case CERT_STORE_CTRL_AUTO_RESYNC:
#ifdef __LIBERNT__
        return CRYPT_EnableAutoResync(&store->auto_resync);
#else
        FIXME("CERT_STORE_CTRL_AUTO_RESYNC: stub\n");
        break;
#endif
    case CERT_STORE_CTRL_NOTIFY_CHANGE:
#ifdef __LIBERNT__
        if (pvCtrlPara)
        {
            EnterCriticalSection(&store->cs);
            ret = CRYPT_RegAddNotify(store, *(const HANDLE *)pvCtrlPara, dwFlags);
            LeaveCriticalSection(&store->cs);
        }
#else
        FIXME("CERT_STORE_CTRL_NOTIFY_CHANGE: stub\n");
#endif
        break;
#ifdef __LIBERNT__
    case CERT_STORE_CTRL_CANCEL_NOTIFY:
    {
        WINE_REGSTORE_NOTIFY *notify;

        if (!pvCtrlPara)
        {
            SetLastError(E_INVALIDARG);
            ret = FALSE;
            break;
        }
        EnterCriticalSection(&store->cs);
        if ((notify = CRYPT_RegFindNotify(store, *(const HANDLE *)pvCtrlPara)))
            CRYPT_RegFreeNotify(notify);
        LeaveCriticalSection(&store->cs);
        break;
    }
#endif
    default:
        FIXME("%lu: stub\n", dwCtrlType);
        ret = FALSE;
    }
    return ret;
}

#ifdef __LIBERNT__
BOOL CRYPT_RegStartEnum(PFN_CERT_STORE_PROV_CONTROL control, HCERTSTOREPROV provider, const context_t *prev)
{
    WINE_REGSTOREINFO *store = provider;

    return prev || control != CRYPT_RegControl || CRYPT_AutoResync(&store->auto_resync, control, provider);
}
#endif

static void *regProvFuncs[] = {
    CRYPT_RegCloseStore,
    NULL, /* CERT_STORE_PROV_READ_CERT_FUNC */
    CRYPT_RegWriteCert,
    CRYPT_RegDeleteCert,
    NULL, /* CERT_STORE_PROV_SET_CERT_PROPERTY_FUNC */
    NULL, /* CERT_STORE_PROV_READ_CRL_FUNC */
    CRYPT_RegWriteCRL,
    CRYPT_RegDeleteCRL,
    NULL, /* CERT_STORE_PROV_SET_CRL_PROPERTY_FUNC */
    NULL, /* CERT_STORE_PROV_READ_CTL_FUNC */
    CRYPT_RegWriteCTL,
    CRYPT_RegDeleteCTL,
    NULL, /* CERT_STORE_PROV_SET_CTL_PROPERTY_FUNC */
    CRYPT_RegControl,
};

#ifdef __LIBERNT__
static BOOL CRYPT_RegHasContexts(HKEY key)
{
    static const WCHAR * const subKeys[] = { L"Certificates", L"CRLs", L"CTLs" };
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(subKeys); i++)
    {
        DWORD count = 0;
        HKEY subKey;

        if (RegOpenKeyExW(key, subKeys[i], 0, KEY_READ, &subKey))
            continue;
        if (RegQueryInfoKeyW(subKey, NULL, NULL, NULL, &count, NULL, NULL, NULL, NULL, NULL, NULL, NULL))
            count = 0;
        RegCloseKey(subKey);
        if (count)
            return TRUE;
    }
    return FALSE;
}

/* A roaming store keeps its contexts in files and takes over those of its registry key */
static void CRYPT_RoamingReadStore(WINE_REGSTOREINFO *store)
{
    static const WCHAR * const subKeys[] = { L"Certificates", L"CRLs", L"CTLs" };
    DWORD i;

    assert(store->roaming_dir);
    CRYPT_RoamingReadFromDir(store->roaming_dir, store->memStore, CERT_STORE_ADD_ALWAYS);
    if (!store->key || !CRYPT_RegHasContexts(store->key))
        return;
    CRYPT_RegReadFromReg(store->key, store->memStore, CERT_STORE_ADD_REPLACE_EXISTING);
    if (store->dwOpenFlags & CERT_STORE_READONLY_FLAG)
        return;
    if (!CRYPT_RoamingWriteToDir(store))
        return;
    for (i = 0; i < ARRAY_SIZE(subKeys); i++)
        RegDeleteTreeW(store->key, subKeys[i]);
}
#endif

WINECRYPT_CERTSTORE *CRYPT_RegOpenStore(HCRYPTPROV hCryptProv, DWORD dwFlags,
 const void *pvPara)
{
    WINECRYPT_CERTSTORE *store = NULL;
#ifdef __LIBERNT__
    const CERT_REGISTRY_STORE_ROAMING_PARA *roaming = NULL;
#endif

    TRACE("(%Id, %08lx, %p)\n", hCryptProv, dwFlags, pvPara);

#ifdef __LIBERNT__
    if (dwFlags & CERT_REGISTRY_STORE_ROAMING_FLAG)
    {
        roaming = pvPara;
        if (!roaming || !roaming->pwszStoreDirectory || !*roaming->pwszStoreDirectory)
        {
            SetLastError(E_INVALIDARG);
            return NULL;
        }
        pvPara = roaming->hKey;
        if (dwFlags & CERT_STORE_DELETE_FLAG)
        {
            CRYPT_RoamingDeleteAll(roaming->pwszStoreDirectory);
            if (!pvPara)
            {
                SetLastError(ERROR_SUCCESS);
                return NULL;
            }
        }
    }
#endif

    if (dwFlags & CERT_STORE_DELETE_FLAG)
    {
        DWORD rc = RegDeleteTreeW((HKEY)pvPara, L"Certificates");

        if (rc == ERROR_SUCCESS || rc == ERROR_NO_MORE_ITEMS)
            rc = RegDeleteTreeW((HKEY)pvPara, L"CRLs");
        if (rc == ERROR_SUCCESS || rc == ERROR_NO_MORE_ITEMS)
            rc = RegDeleteTreeW((HKEY)pvPara, L"CTLs");
        if (rc == ERROR_NO_MORE_ITEMS)
            rc = ERROR_SUCCESS;
        SetLastError(rc);
    }
    else
    {
        HKEY key;

#ifdef __LIBERNT__
        BOOL opened;

        if (roaming && !pvPara)
        {
            key = NULL;
            opened = TRUE;
        }
        else if ((ULONG_PTR)pvPara >= (ULONG_PTR)HKEY_CLASSES_ROOT &&
            (ULONG_PTR)pvPara <= (ULONG_PTR)HKEY_DYN_DATA)
        {
            LONG rc = RegOpenKeyExW((HKEY)pvPara, NULL, 0,
             dwFlags & CERT_STORE_READONLY_FLAG ? KEY_READ : KEY_ALL_ACCESS, &key);

            if (rc == ERROR_ACCESS_DENIED && !(dwFlags & CERT_STORE_READONLY_FLAG))
                rc = RegOpenKeyExW((HKEY)pvPara, NULL, 0, KEY_READ, &key);
            opened = rc == ERROR_SUCCESS;
            if (!opened) SetLastError(rc);
        }
        else
        {
            opened = DuplicateHandle(GetCurrentProcess(), (HANDLE)pvPara,
             GetCurrentProcess(), (LPHANDLE)&key,
             dwFlags & CERT_STORE_READONLY_FLAG ? KEY_READ : 0,
             TRUE, dwFlags & CERT_STORE_READONLY_FLAG ? 0 : DUPLICATE_SAME_ACCESS);
        }
        if (opened)
#else
        if (DuplicateHandle(GetCurrentProcess(), (HANDLE)pvPara,
         GetCurrentProcess(), (LPHANDLE)&key,
         dwFlags & CERT_STORE_READONLY_FLAG ? KEY_READ : KEY_ALL_ACCESS,
         TRUE, 0))
#endif
        {
            WINECRYPT_CERTSTORE *memStore;

            memStore = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, hCryptProv,
             CERT_STORE_CREATE_NEW_FLAG, NULL);
            if (memStore)
            {
                WINE_REGSTOREINFO *regInfo = CryptMemAlloc(
                 sizeof(WINE_REGSTOREINFO));

                if (regInfo)
                {
                    CERT_STORE_PROV_INFO provInfo = { 0 };

                    regInfo->dwOpenFlags = dwFlags;
                    regInfo->memStore = memStore;
                    regInfo->key = key;
                    InitializeCriticalSectionEx(&regInfo->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
                    regInfo->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": PWINE_REGSTOREINFO->cs");
                    list_init(&regInfo->certsToDelete);
                    list_init(&regInfo->crlsToDelete);
                    list_init(&regInfo->ctlsToDelete);
#ifdef __LIBERNT__
                    regInfo->reread = FALSE;
                    regInfo->auto_resync = FALSE;
                    list_init(&regInfo->notify_events);
                    regInfo->roaming_dir = NULL;
                    if (roaming && (regInfo->roaming_dir = CryptMemAlloc(
                     (lstrlenW(roaming->pwszStoreDirectory) + 1) * sizeof(WCHAR))))
                        lstrcpyW(regInfo->roaming_dir, roaming->pwszStoreDirectory);
                    if (roaming && !regInfo->roaming_dir)
                    {
                        if (key)
                            RegCloseKey(key);
                        CertCloseStore(memStore, 0);
                        regInfo->cs.DebugInfo->Spare[0] = 0;
                        DeleteCriticalSection(&regInfo->cs);
                        CryptMemFree(regInfo);
                        SetLastError(ERROR_OUTOFMEMORY);
                        return NULL;
                    }
#endif
                    regInfo->key_modified_event = CreateEventW(NULL, FALSE, FALSE, NULL);
#ifdef __LIBERNT__
                    /* TODO: change notification of the files of a roaming store; a resync always rereads them */
                    if (!regInfo->key || RegNotifyChangeKeyValue(regInfo->key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                        regInfo->key_modified_event, TRUE))
                    {
                        if (regInfo->key)
                            ERR("RegNotifyChangeKeyValue failed.\n");
                        SetEvent(regInfo->key_modified_event);
                    }
                    if (regInfo->roaming_dir)
                        CRYPT_RoamingReadStore(regInfo);
                    else
                        regInfo->reread = CRYPT_RegReadFromReg(regInfo->key, regInfo->memStore, CERT_STORE_ADD_ALWAYS) != 0;
#else
                    if (RegNotifyChangeKeyValue(regInfo->key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET,
                        regInfo->key_modified_event, TRUE))
                    {
                        ERR("RegNotifyChangeKeyValue failed.\n");
                    }
                    CRYPT_RegReadFromReg(regInfo->key, regInfo->memStore, CERT_STORE_ADD_ALWAYS);
#endif
                    regInfo->dirty = FALSE;
                    provInfo.cbSize = sizeof(provInfo);
                    provInfo.cStoreProvFunc = ARRAY_SIZE(regProvFuncs);
                    provInfo.rgpvStoreProvFunc = regProvFuncs;
                    provInfo.hStoreProv = regInfo;
                    store = CRYPT_ProvCreateStore(dwFlags, memStore, &provInfo);
                    /* Reg store doesn't need crypto provider, so close it */
                    if (hCryptProv &&
                     !(dwFlags & CERT_STORE_NO_CRYPT_RELEASE_FLAG))
                        CryptReleaseContext(hCryptProv, 0);
                }
            }
        }
    }
    TRACE("returning %p\n", store);
    return store;
}
