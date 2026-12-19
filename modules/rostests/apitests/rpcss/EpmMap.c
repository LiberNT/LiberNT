/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests endpoint-mapper object UUID matching in ept_map, including a NULL object
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <windows.h>
#include <rpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "epm_c.h"

void __RPC_FAR * __RPC_USER MIDL_user_allocate(SIZE_T len)
{
    return malloc(len);
}

void __RPC_USER MIDL_user_free(void __RPC_FAR * ptr)
{
    free(ptr);
}

/* C706 appendix L/I tower encoding: floor count and the per-floor LHS/RHS
 * counts are little-endian u16, the TCP port and IPv4 address are in network order */
#define EPM_PROTO_UUID   0x0d
#define EPM_PROTO_NCACN  0x0b
#define EPM_PROTO_TCP    0x07
#define EPM_PROTO_IP     0x09

static const GUID TestIfaceGuid =
    { 0x9f3c1d2e, 0x5a4b, 0x4c6d, { 0x8e, 0x7f, 0x0a, 0x1b, 0x2c, 0x3d, 0x4e, 0x5f } };
static const GUID NilGuid =
    { 0, 0, 0, { 0, 0, 0, 0, 0, 0, 0, 0 } };
static const GUID ObjectOne =
    { 0x11111111, 0x2222, 0x3333, { 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb } };
static const GUID ObjectTwo =
    { 0xcccccccc, 0xdddd, 0xeeee, { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77 } };
static const GUID NdrSyntax =
    { 0x8a885d04, 0x1ceb, 0x11c9, { 0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60 } };

static void PutLe16(unsigned char **p, unsigned short v)
{
    (*p)[0] = (unsigned char)(v & 0xff);
    (*p)[1] = (unsigned char)((v >> 8) & 0xff);
    *p += 2;
}

static void PutUuidFloor(unsigned char **p, const GUID *uuid, unsigned short major, unsigned short minor)
{
    PutLe16(p, 1 + 16 + 2);
    **p = EPM_PROTO_UUID;
    *p += 1;
    memcpy(*p, uuid, sizeof(*uuid));
    *p += 16;
    memcpy(*p, &major, sizeof(major));
    *p += 2;
    PutLe16(p, 2);
    memcpy(*p, &minor, sizeof(minor));
    *p += 2;
}

static void PutEmptyFloor(unsigned char **p, unsigned char protid)
{
    PutLe16(p, 1);
    **p = protid;
    *p += 1;
    PutLe16(p, 0);
}

static void PutTcpFloor(unsigned char **p, unsigned short port)
{
    PutLe16(p, 1);
    **p = EPM_PROTO_TCP;
    *p += 1;
    PutLe16(p, 2);
    (*p)[0] = (unsigned char)((port >> 8) & 0xff);
    (*p)[1] = (unsigned char)(port & 0xff);
    *p += 2;
}

static void PutIpv4Floor(unsigned char **p, unsigned long addr)
{
    PutLe16(p, 1);
    **p = EPM_PROTO_IP;
    *p += 1;
    PutLe16(p, 4);
    memcpy(*p, &addr, sizeof(addr));
    *p += 4;
}

#define TOWER_SIZE (2 + 25 + 25 + 5 + 7 + 9)

static twr_t *BuildTcpTower(unsigned short port)
{
    twr_t *tower;
    unsigned char *p;

    tower = malloc(sizeof(tower->tower_length) + TOWER_SIZE);
    if (!tower)
        return NULL;

    tower->tower_length = TOWER_SIZE;
    p = tower->tower_octet_string;
    PutLe16(&p, 5);
    PutUuidFloor(&p, &TestIfaceGuid, 1, 0);
    PutUuidFloor(&p, &NdrSyntax, 2, 0);
    PutEmptyFloor(&p, EPM_PROTO_NCACN);
    PutTcpFloor(&p, port);
    PutIpv4Floor(&p, 0x7f000001);
    return tower;
}

static int TowerPort(const twr_t *tower)
{
    const unsigned char *p;
    unsigned int remaining;
    unsigned int floors;
    unsigned int lhs;
    unsigned char protid = 0;
    unsigned int i;

    if (!tower)
        return -1;

    p = tower->tower_octet_string;
    remaining = tower->tower_length;
    if (remaining < 2)
        return -1;

    floors = p[0] | (p[1] << 8);
    p += 2;
    remaining -= 2;
    for (i = 0; i < floors; i++)
    {
        if (remaining < 2)
            return -1;
        lhs = p[0] | (p[1] << 8);
        if (remaining < 2 + lhs + 2)
            return -1;
        protid = p[2];
        p += 2;
        remaining -= 2;
        if (protid == EPM_PROTO_TCP)
        {
            unsigned int rhs = p[lhs] | (p[lhs + 1] << 8);
            if (rhs == 2 && remaining >= lhs + 2 + 2)
                return (p[lhs + 2] << 8) | p[lhs + 3];
            return -1;
        }
        if (remaining < lhs + 2)
            return -1;
        p += lhs;
        remaining -= lhs;
        {
            unsigned int rhs = p[0] | (p[1] << 8);
            p += 2;
            remaining -= 2;
            if (remaining < rhs)
                return -1;
            p += rhs;
            remaining -= rhs;
        }
    }
    return -1;
}

#define ENTRY_PORT_NIL 15001
#define ENTRY_PORT_OBJ 15002

typedef struct
{
    const char *name;
    const GUID *object;
} QUERY_CASE;

static void FreeTowers(twr_p_t *towers, unsigned32 count)
{
    unsigned32 i;

    for (i = 0; i < count; i++)
    {
        if (towers[i])
            midl_user_free(towers[i]);
    }
}

START_TEST(EpmMap)
{
    RPC_BINDING_HANDLE binding = NULL;
    RPC_STATUS status;
    error_status_t status2;
    twr_t *towerNil = NULL;
    twr_t *towerObj = NULL;
    twr_t *towerMap = NULL;
    ept_entry_t entries[2];
    unsigned int c;
    int insertOk = 0;

    status = RpcBindingFromStringBindingW((RPC_WSTR)L"ncalrpc:[epmapper]", &binding);
    trace("ncalrpc binding status %lu\n", (unsigned long)status);
    if (status != RPC_S_OK)
        status = RpcBindingFromStringBindingW((RPC_WSTR)L"ncacn_ip_tcp:127.0.0.1[135]", &binding);
    ok(status == RPC_S_OK, "RpcBindingFromStringBindingW returned %ld\n", status);
    if (status != RPC_S_OK)
    {
        skip("no binding to the endpoint mapper\n");
        return;
    }

    /* MS-RPCE ept_map obj: "A value of NULL indicates that no object UUID is
     * specified. Interfaces registered with a NULL object UUID will match any
     * object UUID supplied here." The controlled matrix inserts one nil-object
     * and one object-UUID endpoint and checks every query case exactly.
     * ept_insert is a documented no-op on Windows 2003+ (EPT_S_CANT_PERFORM_OP),
     * so on Windows this phase skips and the natural-map phase provides the
     * reference results instead. */
    towerNil = BuildTcpTower(ENTRY_PORT_NIL);
    towerObj = BuildTcpTower(ENTRY_PORT_OBJ);
    towerMap = BuildTcpTower(ENTRY_PORT_NIL);
    ok(towerNil != NULL && towerObj != NULL && towerMap != NULL, "tower allocation failed\n");
    if (!towerNil || !towerObj || !towerMap)
        goto cleanup;

    memset(entries, 0, sizeof(entries));
    entries[0].object = NilGuid;
    entries[0].tower = towerNil;
    entries[1].object = ObjectOne;
    entries[1].tower = towerObj;

    status2 = RPC_S_OK;
    RpcTryExcept
    {
        ept_insert(binding, 2, entries, TRUE, &status2);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        status2 = RpcExceptionCode();
    }
    RpcEndExcept;
    trace("ept_insert status %lu\n", status2);
    insertOk = (status2 == RPC_S_OK);
    if (!insertOk)
        skip("ept_insert not usable here (status %lu); controlled matrix skipped\n", status2);

    if (insertOk)
    {
        static const struct
        {
            const char *name;
            const GUID *object;
            unsigned int expectCount;
            int expectNil;
            int expectObj;
        } controlled[4] =
        {
            /* nil object in the query is a supplied object: matches only the
             * entries registered with the nil object UUID */
            { "nil",  &NilGuid,   1, 1, 0 },
            /* obj1: the obj1 entry matches itself and the nil registration
             * matches any supplied object */
            { "obj1", &ObjectOne, 2, 1, 1 },
            /* obj2: unregistered object, only the nil registration matches */
            { "obj2", &ObjectTwo, 1, 1, 0 },
            /* NULL: no object specified, so the object UUID is not a filter */
            { "null", NULL,       2, 1, 1 },
        };

        for (c = 0; c < 4; c++)
        {
            ept_lookup_handle_t entryHandle = NULL;
            twr_p_t towers[8];
            unsigned32 numTowers = 0xdead;
            int ports[8];
            int sawNil = 0;
            int sawObj = 0;
            unsigned int i;

            memset(towers, 0, sizeof(towers));
            memset(ports, 0, sizeof(ports));
            status2 = RPC_S_OK;
            RpcTryExcept
            {
                ept_map(binding, (uuid_p_t)controlled[c].object, towerMap, &entryHandle, 8, &numTowers, towers, &status2);
            }
            RpcExcept(EXCEPTION_EXECUTE_HANDLER)
            {
                status2 = RpcExceptionCode();
            }
            RpcEndExcept;

            for (i = 0; i < 8 && i < numTowers; i++)
            {
                ports[i] = TowerPort(towers[i]);
                if (ports[i] == ENTRY_PORT_NIL)
                    sawNil = 1;
                if (ports[i] == ENTRY_PORT_OBJ)
                    sawObj = 1;
            }

            printf("EPMMAP case=%s status=%lu count=%lu nil=%d obj=%d\n",
                   controlled[c].name, (unsigned long)status2, (unsigned long)numTowers, sawNil, sawObj);
            ok(status2 == RPC_S_OK, "case %s: ept_map status %lu\n", controlled[c].name, status2);
            ok(numTowers == controlled[c].expectCount,
               "case %s: count %lu, expected %u\n", controlled[c].name, numTowers, controlled[c].expectCount);
            ok(sawNil == controlled[c].expectNil && sawObj == controlled[c].expectObj,
               "case %s: nil=%d obj=%d, expected nil=%d obj=%d\n",
               controlled[c].name, sawNil, sawObj, controlled[c].expectNil, controlled[c].expectObj);

            if (entryHandle)
            {
                error_status_t freeStatus = RPC_S_OK;
                RpcTryExcept
                {
                    ept_lookup_handle_free(binding, &entryHandle, &freeStatus);
                }
                RpcExcept(EXCEPTION_EXECUTE_HANDLER)
                {
                    freeStatus = RpcExceptionCode();
                }
                RpcEndExcept;
            }
            FreeTowers(towers, 8);
        }

        status2 = RPC_S_OK;
        RpcTryExcept
        {
            ept_delete(binding, 2, entries, &status2);
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            status2 = RpcExceptionCode();
        }
        RpcEndExcept;
        trace("ept_delete status %lu\n", status2);
        ok(status2 == RPC_S_OK, "ept_delete returned %lu\n", status2);
    }

    /* natural-map phase: enumerate real entries and check the MS-RPCE object
     * invariants against them. Works on Windows (ept_lookup is implemented);
     * on LiberNT the lookup is a stub and this phase skips. For every entry E:
     * the NULL-object query is not a filter, so E always matches it, and a
     * random object UUID matches exactly the same entries because nil-object
     * registrations match any object. Hence nullQ(E) >= 1 and
     * randQ(E) == nullQ(E) for the same query tower. */
    {
        ept_lookup_handle_t enumHandle = NULL;
        ept_entry_t enumEntries[32];
        unsigned32 enumNum = 0;
        unsigned int probed = 0;

        memset(enumEntries, 0, sizeof(enumEntries));
        status2 = RPC_S_OK;
        RpcTryExcept
        {
            ept_lookup(binding, 0, NULL, NULL, 0, &enumHandle, 32, &enumNum, enumEntries, &status2);
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            status2 = RpcExceptionCode();
        }
        RpcEndExcept;
        printf("EPMENUM status=%lu count=%lu\n", (unsigned long)status2, (unsigned long)enumNum);

        if (status2 == RPC_S_OK && enumNum > 0)
        {
            unsigned int ei;

            for (ei = 0; ei < enumNum && ei < 32 && probed < 4; ei++)
            {
                unsigned int q;
                unsigned32 counts[3] = { 0xdead, 0xdead, 0xdead };
                error_status_t qstatus[3] = { RPC_S_OK, RPC_S_OK, RPC_S_OK };
                static const GUID randomObj =
                    { 0x7d5e1a3f, 0xbbbb, 0x4c4c, { 0x91, 0x92, 0x83, 0x74, 0x65, 0x56, 0x47, 0x38 } };
                const GUID *qobj[3];

                if (!enumEntries[ei].tower)
                    continue;

                qobj[0] = &enumEntries[ei].object;
                qobj[1] = &randomObj;
                qobj[2] = NULL;

                for (q = 0; q < 3; q++)
                {
                    ept_lookup_handle_t entryHandle = NULL;
                    twr_p_t towers[8];
                    unsigned32 numTowers = 0;

                    memset(towers, 0, sizeof(towers));
                    RpcTryExcept
                    {
                        ept_map(binding, (uuid_p_t)qobj[q], enumEntries[ei].tower,
                                &entryHandle, 8, &numTowers, towers, &qstatus[q]);
                    }
                    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
                    {
                        qstatus[q] = RpcExceptionCode();
                    }
                    RpcEndExcept;
                    counts[q] = numTowers;

                    if (entryHandle)
                    {
                        error_status_t freeStatus = RPC_S_OK;
                        RpcTryExcept
                        {
                            ept_lookup_handle_free(binding, &entryHandle, &freeStatus);
                        }
                        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
                        {
                            freeStatus = RpcExceptionCode();
                        }
                        RpcEndExcept;
                    }
                    FreeTowers(towers, 8);
                }

                printf("EPMNAT entry=%u objnil=%d self=%lu rand=%lu null=%lu st=%lu,%lu,%lu\n",
                       ei, IsEqualGUID(&enumEntries[ei].object, &NilGuid) ? 1 : 0,
                       (unsigned long)counts[0], (unsigned long)counts[1], (unsigned long)counts[2],
                       (unsigned long)qstatus[0], (unsigned long)qstatus[1], (unsigned long)qstatus[2]);
                ok(qstatus[0] == RPC_S_OK || counts[0] == 0, "entry %u self query status %lu\n", ei, qstatus[0]);
                ok(counts[0] >= 1, "entry %u: self object query found %lu towers, expected at least its own\n",
                   ei, counts[0]);
                ok(counts[2] >= 1, "entry %u: NULL object query found %lu towers, expected at least its own\n",
                   ei, counts[2]);
                ok(counts[1] == counts[2],
                   "entry %u: random object count %lu differs from NULL object count %lu\n",
                   ei, counts[1], counts[2]);
                probed++;
            }
            if (probed == 0)
                skip("no enumerable entries with towers\n");
        }
        else
        {
            skip("ept_lookup not usable here (status %lu); natural matrix skipped\n", status2);
        }

        {
            unsigned int ei;
            for (ei = 0; ei < enumNum && ei < 32; ei++)
            {
                if (enumEntries[ei].tower)
                    midl_user_free(enumEntries[ei].tower);
            }
        }
        if (enumHandle)
        {
            error_status_t freeStatus = RPC_S_OK;
            RpcTryExcept
            {
                ept_lookup_handle_free(binding, &enumHandle, &freeStatus);
            }
            RpcExcept(EXCEPTION_EXECUTE_HANDLER)
            {
                freeStatus = RpcExceptionCode();
            }
            RpcEndExcept;
        }
    }

    /* health: the mapper must still answer after the matrix, in particular
     * after the NULL object query */
    {
        ept_lookup_handle_t entryHandle = NULL;
        twr_p_t towers[8];
        unsigned32 numTowers = 0;

        memset(towers, 0, sizeof(towers));
        status2 = RPC_S_OK;
        RpcTryExcept
        {
            ept_map(binding, NULL, towerMap, &entryHandle, 8, &numTowers, towers, &status2);
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            status2 = RpcExceptionCode();
        }
        RpcEndExcept;
        printf("EPMMAP health-null status=%lu count=%lu\n", (unsigned long)status2, (unsigned long)numTowers);
        /* the query tower uses the test interface, so a documented no-match
         * answer (EPT_S_NOT_REGISTERED, 0x16c9a0d6) is a healthy response too;
         * what matters is that the mapper still answers at all after the NULL
         * object queries */
        ok(status2 == RPC_S_OK || status2 == 0x16c9a0d6,
           "endpoint mapper not usable after the matrix: %lu\n", status2);
        FreeTowers(towers, 8);
    }

cleanup:
    free(towerNil);
    free(towerObj);
    free(towerMap);
    RpcBindingFree(&binding);
}
