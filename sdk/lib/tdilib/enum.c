/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TDI interface
 * FILE:        enum.c
 * PURPOSE:     TDI entity enumeration
 */

#include "precomp.h"

#include "tdilib.h"

/* A generic thing-getting function which interacts in the right way with
 * TDI.  This may seem oblique, but I'm using it to reduce code and hopefully
 * make this thing easier to debug.
 *
 * The things returned can be any of:
 *   TDIEntityID
 *   TDIObjectID
 *   IFEntry
 *   IPSNMPInfo
 *   IPAddrEntry
 *   IPInterfaceInfo
 */
static NTSTATUS tdiGetSetOfThingsSized( HANDLE tcpFile,
                                        DWORD toiClass,
                                        DWORD toiType,
                                        DWORD toiId,
                                        DWORD teiEntity,
                                        DWORD teiInstance,
                                        DWORD fixedPart,
                                        DWORD entrySize,
                                        DWORD initialEntries,
                                        PVOID *tdiEntitySet,
                                        PDWORD numEntries ) {
    TCP_REQUEST_QUERY_INFORMATION_EX req = TCP_REQUEST_QUERY_INFORMATION_INIT;
    PVOID entitySet = 0;
    NTSTATUS status = STATUS_SUCCESS;
    DWORD allocationSizeForEntityArray = fixedPart + entrySize * initialEntries;
    DWORD maxAllocationSize = fixedPart + entrySize * MAX_TDI_ENTITIES;
    IO_STATUS_BLOCK Iosb;

    req.ID.toi_class                = toiClass;
    req.ID.toi_type                 = toiType;
    req.ID.toi_id                   = toiId;
    req.ID.toi_entity.tei_entity    = teiEntity;
    req.ID.toi_entity.tei_instance  = teiInstance;

    /* There's a subtle problem here...
     * If an interface is added at this exact instant, (as if by a PCMCIA
     * card insertion), the array will still not have enough entries after
     * have allocated it after the first DeviceIoControl call.
     *
     * We'll get around this by repeating until the number of interfaces
     * stabilizes.
     */
    do {
        entitySet = HeapAlloc( GetProcessHeap(), 0, allocationSizeForEntityArray );

        if( !entitySet ) {
            status = STATUS_INSUFFICIENT_RESOURCES;
            return status;
        }

        Iosb.Information = 0;
        status = NtDeviceIoControlFile( tcpFile,
                                        NULL,
                                        NULL,
                                        NULL,
                                        &Iosb,
                                        IOCTL_TCP_QUERY_INFORMATION_EX,
                                        &req,
                                        sizeof(req),
                                        entitySet,
                                        allocationSizeForEntityArray);
        if (status == STATUS_PENDING)
        {
            status = NtWaitForSingleObject(tcpFile, FALSE, NULL);
            if (NT_SUCCESS(status)) status = Iosb.Status;
        }

        /* This is why we have the loop -- we might have added an adapter */
        if( NT_SUCCESS(status) && Iosb.Information <= allocationSizeForEntityArray )
            break;

        HeapFree( GetProcessHeap(), 0, entitySet );
        entitySet = 0;

        if( status != STATUS_BUFFER_TOO_SMALL &&
            status != STATUS_BUFFER_OVERFLOW &&
            !NT_SUCCESS(status) )
            return status;

        if( allocationSizeForEntityArray >= maxAllocationSize )
            return STATUS_BUFFER_TOO_SMALL;

        if( NT_SUCCESS(status) && Iosb.Information > maxAllocationSize )
            return STATUS_BUFFER_TOO_SMALL;

        if( allocationSizeForEntityArray > maxAllocationSize / 2 )
            allocationSizeForEntityArray = maxAllocationSize;
        else if( NT_SUCCESS(status) && Iosb.Information > allocationSizeForEntityArray * 2 )
            allocationSizeForEntityArray = (DWORD)Iosb.Information;
        else
            allocationSizeForEntityArray *= 2;
    } while( TRUE ); /* We break if the array we received was the size we
                      * expected.  Therefore, we got here because it wasn't */

    *numEntries = Iosb.Information > fixedPart ?
                  (DWORD)(Iosb.Information - fixedPart) / entrySize : 0;
    *tdiEntitySet = entitySet;

    return STATUS_SUCCESS;
}

NTSTATUS tdiGetSetOfThings( HANDLE tcpFile,
                            DWORD toiClass,
                            DWORD toiType,
                            DWORD toiId,
                            DWORD teiEntity,
                            DWORD teiInstance,
                            DWORD fixedPart,
                            DWORD entrySize,
                            PVOID *tdiEntitySet,
                            PDWORD numEntries ) {
    return tdiGetSetOfThingsSized( tcpFile, toiClass, toiType, toiId, teiEntity, teiInstance, fixedPart, entrySize,
                                   16, tdiEntitySet, numEntries );
}

VOID tdiFreeThingSet( PVOID things ) {
    HeapFree( GetProcessHeap(), 0, things );
}

static LONG entityListHint;

NTSTATUS tdiGetEntityIDSet( HANDLE tcpFile,
                            TDIEntityID **entitySet,
                            PDWORD numEntities ) {
    DWORD hint = (DWORD)InterlockedCompareExchange( &entityListHint, 0, 0 );
    DWORD initial = hint + hint / 8 + 4;
    NTSTATUS status;

    if( initial < 16 )
        initial = 16;
    if( initial > MAX_TDI_ENTITIES )
        initial = MAX_TDI_ENTITIES;
    status = tdiGetSetOfThingsSized( tcpFile,
                                     INFO_CLASS_GENERIC,
                                     INFO_TYPE_PROVIDER,
                                     ENTITY_LIST_ID,
                                     GENERIC_ENTITY,
                                     0,
                                     0,
                                     sizeof(TDIEntityID),
                                     initial,
                                     (PVOID *)entitySet,
                                     numEntities );
    if( NT_SUCCESS(status) )
        InterlockedExchange( &entityListHint, (LONG)*numEntities );

    return status;
}

