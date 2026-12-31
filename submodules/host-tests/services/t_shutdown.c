/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The service database lock stays usable after the database was shut down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/services/services.h"
#define NDEBUG
#include <debug.h>
#include <stdio.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%d: %s\n", __LINE__, #e); } } while (0)

static RTL_RESOURCE DatabaseLock;
static unsigned Checks, Failures, Deletions;
static BOOL Alive;
static int Owners;

BOOLEAN NTAPI RtlAcquireResourceExclusive(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    CHECK(Resource == &DatabaseLock);
    CHECK(Alive);
    CHECK(Owners == 0);
    CHECK(Wait);
    Owners = -1;
    return TRUE;
}

BOOLEAN NTAPI RtlAcquireResourceShared(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    CHECK(Resource == &DatabaseLock);
    CHECK(Alive);
    CHECK(Owners >= 0);
    CHECK(Wait);
    Owners++;
    return TRUE;
}

VOID NTAPI RtlReleaseResource(PRTL_RESOURCE Resource)
{
    CHECK(Resource == &DatabaseLock);
    CHECK(Alive);
    CHECK(Owners != 0);
    Owners += Owners < 0 ? 1 : -1;
}

VOID NTAPI RtlDeleteResource(PRTL_RESOURCE Resource)
{
    CHECK(Resource == &DatabaseLock);
    Alive = FALSE;
}

VOID ScmDeleteMarkedServices(VOID)
{
    CHECK(Alive);
    CHECK(Owners == -1);
    Deletions++;
}

#include "services_shutdown_code.h"

int main(void)
{
    Alive = TRUE;

    ScmShutdownServiceDatabase();
    CHECK(Deletions == 1);
    CHECK(Owners == 0);

    CHECK(ScmLockDatabaseShared());
    CHECK(ScmLockDatabaseShared());
    ScmUnlockDatabase();
    ScmUnlockDatabase();
    CHECK(Owners == 0);

    CHECK(ScmLockDatabaseExclusive());
    ScmUnlockDatabase();
    CHECK(Owners == 0);

    printf("%u checks, %u failed\n", Checks, Failures);
    return Failures != 0;
}
