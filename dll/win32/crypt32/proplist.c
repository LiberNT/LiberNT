/*
 * Copyright 2004-2006 Juan Lang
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
#include <stdio.h>
#include "windef.h"
#include "winbase.h"
#include "wincrypt.h"
#include "wine/debug.h"
#include "wine/list.h"
#include "crypt32_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

struct _CONTEXT_PROPERTY_LIST
{
    CRITICAL_SECTION cs;
    struct list      properties;
};

typedef struct _CONTEXT_PROPERTY
{
    DWORD       propID;
    DWORD       cbData;
    LPBYTE      pbData;
    struct list entry;
} CONTEXT_PROPERTY;

CONTEXT_PROPERTY_LIST *ContextPropertyList_Create(void)
{
    CONTEXT_PROPERTY_LIST *list = CryptMemAlloc(sizeof(CONTEXT_PROPERTY_LIST));

    if (list)
    {
        InitializeCriticalSectionEx(&list->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
        list->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": PCONTEXT_PROPERTY_LIST->cs");
        list_init(&list->properties);
    }
    return list;
}

void ContextPropertyList_Free(CONTEXT_PROPERTY_LIST *list)
{
    CONTEXT_PROPERTY *prop, *next;

    LIST_FOR_EACH_ENTRY_SAFE(prop, next, &list->properties, CONTEXT_PROPERTY,
     entry)
    {
        list_remove(&prop->entry);
        CryptMemFree(prop->pbData);
        CryptMemFree(prop);
    }
    list->cs.DebugInfo->Spare[0] = 0;
    DeleteCriticalSection(&list->cs);
    CryptMemFree(list);
}

BOOL ContextPropertyList_FindProperty(CONTEXT_PROPERTY_LIST *list, DWORD id,
 PCRYPT_DATA_BLOB blob)
{
    CONTEXT_PROPERTY *prop;
    BOOL ret = FALSE;

    TRACE("(%p, %ld, %p)\n", list, id, blob);

    EnterCriticalSection(&list->cs);
    LIST_FOR_EACH_ENTRY(prop, &list->properties, CONTEXT_PROPERTY, entry)
    {
        if (prop->propID == id)
        {
            blob->cbData = prop->cbData;
            blob->pbData = prop->pbData;
            ret = TRUE;
            break;
        }
    }
    LeaveCriticalSection(&list->cs);
    return ret;
}

BOOL ContextPropertyList_SetProperty(CONTEXT_PROPERTY_LIST *list, DWORD id,
 const BYTE *pbData, size_t cbData)
{
    LPBYTE data;
    BOOL ret = FALSE;

    if (cbData)
    {
        data = CryptMemAlloc(cbData);
        if (data)
            memcpy(data, pbData, cbData);
    }
    else
        data = NULL;
    if (!cbData || data)
    {
        CONTEXT_PROPERTY *prop;
        BOOL found = FALSE;

        EnterCriticalSection(&list->cs);
        LIST_FOR_EACH_ENTRY(prop, &list->properties, CONTEXT_PROPERTY, entry)
        {
            if (prop->propID == id)
            {
                found = TRUE;
                break;
            }
        }
        if (found)
        {
            CryptMemFree(prop->pbData);
            prop->cbData = cbData;
            prop->pbData = data;
            ret = TRUE;
        }
        else
        {
            prop = CryptMemAlloc(sizeof(CONTEXT_PROPERTY));
            if (prop)
            {
                prop->propID = id;
                prop->cbData = cbData;
                prop->pbData = data;
                list_add_tail(&list->properties, &prop->entry);
                ret = TRUE;
            }
            else
                CryptMemFree(data);
        }
        LeaveCriticalSection(&list->cs);
    }
    return ret;
}

void ContextPropertyList_RemoveProperty(CONTEXT_PROPERTY_LIST *list, DWORD id)
{
    CONTEXT_PROPERTY *prop;

    EnterCriticalSection(&list->cs);
    LIST_FOR_EACH_ENTRY(prop, &list->properties, CONTEXT_PROPERTY, entry)
    {
        if (prop->propID == id)
        {
            list_remove(&prop->entry);
            CryptMemFree(prop->pbData);
            CryptMemFree(prop);
            break;
        }
    }
    LeaveCriticalSection(&list->cs);
}

/* Since the properties are stored in a list, this is a tad inefficient
 * (O(n^2)) since I have to find the previous position every time.
 */
DWORD ContextPropertyList_EnumPropIDs(CONTEXT_PROPERTY_LIST *list, DWORD id)
{
    DWORD ret;

    EnterCriticalSection(&list->cs);
    if (id)
    {
        CONTEXT_PROPERTY *cursor = NULL, *prop;

        LIST_FOR_EACH_ENTRY(prop, &list->properties, CONTEXT_PROPERTY, entry)
        {
            if (prop->propID == id)
            {
                cursor = prop;
                break;
            }
        }
        if (cursor)
        {
            if (cursor->entry.next != &list->properties)
                ret = LIST_ENTRY(cursor->entry.next, CONTEXT_PROPERTY,
                 entry)->propID;
            else
                ret = 0;
        }
        else
            ret = 0;
    }
    else if (!list_empty(&list->properties))
        ret = LIST_ENTRY(list->properties.next, CONTEXT_PROPERTY,
         entry)->propID;
    else
        ret = 0;
    LeaveCriticalSection(&list->cs);
    return ret;
}

void ContextPropertyList_Copy(CONTEXT_PROPERTY_LIST *to, CONTEXT_PROPERTY_LIST *from)
{
    CONTEXT_PROPERTY *prop;

    EnterCriticalSection(&from->cs);
    LIST_FOR_EACH_ENTRY(prop, &from->properties, CONTEXT_PROPERTY, entry)
    {
        ContextPropertyList_SetProperty(to, prop->propID, prop->pbData,
         prop->cbData);
    }
    LeaveCriticalSection(&from->cs);
}

static BOOL create_ctl_entry(CONTEXT_PROPERTY_LIST *list, const CRYPT_DATA_BLOB *hash,
    DWORD count, const CRYPT_ATTRIBUTE *extra, PCTL_ENTRY entry, DWORD *size)
{
    char oid[sizeof(szOID_CERT_PROP_ID_PREFIX) + 10];
    ULONGLONG total = sizeof(*entry) + (ULONGLONG)hash->cbData + (ULONGLONG)count * sizeof(CRYPT_ATTRIBUTE);
    DWORD i, j, attributes = count, values = 0;
    CRYPT_ATTRIBUTE *attr;
    CRYPT_ATTR_BLOB *value;
    CONTEXT_PROPERTY *prop;
    BYTE *data;

    if (total > MAXDWORD) goto overflow;
    for (i = 0; i < count; ++i)
    {
        if (!extra[i].pszObjId || (extra[i].cValue && !extra[i].rgValue)) goto invalid;
        total += (ULONGLONG)extra[i].cValue * sizeof(*value) + strlen(extra[i].pszObjId) + 1;
        if (total > MAXDWORD) goto overflow;
        values += extra[i].cValue;
        for (j = 0; j < extra[i].cValue; ++j)
        {
            const CRYPT_ATTR_BLOB *blob = &extra[i].rgValue[j];
            if (blob->cbData && !blob->pbData) goto invalid;
            total += blob->cbData;
            if (total > MAXDWORD) goto overflow;
        }
    }

    LIST_FOR_EACH_ENTRY_REV(prop, &list->properties, CONTEXT_PROPERTY, entry)
    {
        DWORD len;
        if (prop->propID == CERT_SHA1_HASH_PROP_ID) continue;
        CRYPT_EncodeLen(prop->cbData, NULL, &len);
        total += sizeof(*attr) + sizeof(*value) + sizeof(szOID_CERT_PROP_ID_PREFIX) +
            snprintf(oid, sizeof(oid), "%lu", prop->propID) + 1 + len + (ULONGLONG)prop->cbData;
        if (total > MAXDWORD) goto overflow;
        ++attributes;
        ++values;
    }

    if (entry && *size < total)
    {
        *size = total;
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    *size = total;
    if (!entry) return TRUE;
    entry->cAttribute = attributes;
    entry->rgAttribute = attr = (CRYPT_ATTRIBUTE *)(entry + 1);
    value = (CRYPT_ATTR_BLOB *)(attr + attributes);
    data = (BYTE *)(value + values);
    entry->SubjectIdentifier.cbData = hash->cbData;
    entry->SubjectIdentifier.pbData = data;
    memcpy(data, hash->pbData, hash->cbData);
    data += hash->cbData;

    for (i = 0; i < count; ++i, ++attr)
    {
        size_t len = strlen(extra[i].pszObjId) + 1;
        attr->pszObjId = (char *)data;
        memcpy(data, extra[i].pszObjId, len);
        data += len;
        attr->cValue = extra[i].cValue;
        attr->rgValue = value;
        for (j = 0; j < attr->cValue; ++j, ++value)
        {
            value->cbData = extra[i].rgValue[j].cbData;
            value->pbData = data;
            if (value->cbData) memcpy(data, extra[i].rgValue[j].pbData, value->cbData);
            data += value->cbData;
        }
    }
    LIST_FOR_EACH_ENTRY_REV(prop, &list->properties, CONTEXT_PROPERTY, entry)
    {
        CRYPT_DATA_BLOB blob = { prop->cbData, prop->pbData };
        size_t len;
        if (prop->propID == CERT_SHA1_HASH_PROP_ID) continue;
        len = snprintf(oid, sizeof(oid), szOID_CERT_PROP_ID_PREFIX "%lu", prop->propID) + 1;
        attr->pszObjId = (char *)data;
        memcpy(data, oid, len);
        data += len;
        attr->cValue = 1;
        attr->rgValue = value;
        value->pbData = data;
        value->cbData = *size - (data - (BYTE *)entry);
        if (!CRYPT_AsnEncodeOctets(X509_ASN_ENCODING, X509_OCTET_STRING, &blob, 0, NULL, data, &value->cbData))
            return FALSE;
        data += value->cbData;
        ++attr;
        ++value;
    }
    assert(data == (BYTE *)entry + *size);
    return TRUE;

invalid:
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
overflow:
    SetLastError(ERROR_ARITHMETIC_OVERFLOW);
    return FALSE;
}

BOOL WINAPI CertCreateCTLEntryFromCertificateContextProperties(PCCERT_CONTEXT cert, DWORD count,
    PCRYPT_ATTRIBUTE extra, DWORD flags, void *reserved, PCTL_ENTRY entry, DWORD *size)
{
    BYTE sha1[20], md5[16];
    CRYPT_DATA_BLOB hash = { sizeof(sha1), sha1 };
    CONTEXT_PROPERTY_LIST *list;
    BOOL ret;

    if (!cert || !size || (count && !extra) || reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!CertGetCertificateContextProperty(cert, CERT_SHA1_HASH_PROP_ID, sha1, &hash.cbData))
        return FALSE;
    if (flags & CTL_ENTRY_FROM_PROP_CHAIN_FLAG)
    {
        DWORD key_size = 0, name_size = sizeof(md5);
        if (!CertGetCertificateContextProperty(cert, CERT_KEY_IDENTIFIER_PROP_ID, NULL, &key_size) ||
            !CertGetCertificateContextProperty(cert, CERT_SUBJECT_NAME_MD5_HASH_PROP_ID, md5, &name_size))
            return FALSE;
    }
    list = cert_from_ptr(cert)->base.properties;
    EnterCriticalSection(&list->cs);
    ret = create_ctl_entry(list, &hash, count, extra, entry, size);
    LeaveCriticalSection(&list->cs);
    return ret;
}
