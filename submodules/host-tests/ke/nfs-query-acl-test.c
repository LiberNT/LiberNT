/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check cached ACL and upcall buffer limits and ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#define STATUS_SUCCESS 0
#define STATUS_BUFFER_TOO_SMALL 1
#define STATUS_BUFFER_OVERFLOW 2
#define BOOLEAN int
#define PSECURITY_DESCRIPTOR void *
#define RtlCopyMemory memcpy
typedef struct
{
    long QuadPart;
} LARGE_INTEGER;
#define KeQuerySystemTime(t) ((t)->QuadPart = 30000)
struct cache
{
    char *acl;
    unsigned acl_len;
    LARGE_INTEGER time;
};
struct irp
{
    struct
    {
        struct
        {
            unsigned Length;
        } QuerySecurity;
    } Parameters;
    char *UserBuffer;
};
struct ctx
{
    struct irp *CurrentIrpSp, *CurrentIrp;
    unsigned InformationToReturn;
    struct
    {
        unsigned Information, Status;
    } IoStatusBlock;
};
struct msg
{
    unsigned buf_len, status;
    char *buf;
    struct
    {
        struct
        {
            int query;
        } Acl;
    } u;
};
static int calls, freed, small;
static void *allocate(size_t size)
{
    void *buffer = calloc(1, size);
    if (!buffer)
        abort();
    return buffer;
}

static char *copy_acl(const char *value)
{
    char *buffer = allocate(4);
    memcpy(buffer, value, 4);
    return buffer;
}

#define RxFreePool(x) (free(x), freed++)
#define nfs41_UpcallCreate(a, b, c, d, e, f, g) (calls++, *(g) = allocate(sizeof(struct msg)), 0)
#define nfs41_UpcallWaitForReply(e, t)                                                             \
    ((e)->buf_len = 4, (e)->buf = copy_acl("live"), (e)->status = small, 0)
#define map_query_acl_error(s) 99
static int query(struct ctx *RxContext, struct cache *nfs41_fobx)
{
    struct msg *entry = NULL;
    int info_class = 0, status = 0;
#include "query.inc"
out:
    return status;
}
int main(void)
{
    enum
    {
        MISS,
        FRESH,
        EXPIRED,
        SERVER_SHORT
    };
    for (int mode = MISS; mode <= SERVER_SHORT; mode++)
        for (int shortbuf = 0; shortbuf <= 1; shortbuf++)
        {
            char buf[6] = "abcde";
            struct cache c = {0};
            struct irp irp = {0};
            struct ctx ctx = {0};
            calls = freed = 0;
            small = mode == SERVER_SHORT && shortbuf;
            if (mode == FRESH || mode == EXPIRED)
            {
                c.acl = copy_acl("old!");
                c.acl_len = 4;
                c.time.QuadPart = mode == FRESH ? 29999 : 0;
            }
            irp.UserBuffer = buf;
            irp.Parameters.QuerySecurity.Length = shortbuf ? 3 : 4;
            ctx.CurrentIrpSp = ctx.CurrentIrp = &irp;
            int status = query(&ctx, &c);
            assert(status == (shortbuf ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS));
            assert(ctx.InformationToReturn == 4 && calls == (mode != FRESH));
            assert(!memcmp(buf, shortbuf ? "abcde" : mode == FRESH ? "old!e" : "livee", 6));
            assert((c.acl != NULL) == (shortbuf && mode != FRESH));
            assert(freed == ((mode == FRESH || mode == EXPIRED) + calls * (2 - shortbuf)));
            if (c.acl)
            {
                assert(c.acl_len == 4);
                assert(!memcmp(c.acl, "live", 4));
            }
            else
                assert(c.acl_len == 0);
            free(c.acl);
        }
}
