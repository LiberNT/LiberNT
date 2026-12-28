/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS NDIS library
 * FILE:        ndis/main.c
 * PURPOSE:     Driver entry point
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Vizzini (vizzini@plasmic.com)
 * REVISIONS:
 *   CSH 01/08-2000 Created
 *   20 Aug 2003 Vizzini - NDIS4/5 revisions
 *   3  Oct 2003 Vizzini - formatting and minor bugfixing
 */

#include "ndissys.h"
#include "ndis6_internal.h"

#if DBG

/* See debug.h for debug/trace constants */
ULONG DebugTraceLevel = MIN_TRACE;

#endif /* DBG */

#define NDIS_EVENT_LOG_HEADER_SIZE (sizeof(IO_ERROR_LOG_PACKET) - sizeof(ULONG))

PDRIVER_OBJECT NdisDriverObject;
LONG CancelId;


VOID NTAPI MainUnload(
    PDRIVER_OBJECT DriverObject)
/*
 * FUNCTION: Unloads the driver
 * ARGUMENTS:
 *     DriverObject = Pointer to driver object created by the system
 */
{
  Ndis6RxDeleteLookasides();
  Ndis6DeleteNblLookasides();
  NDIS_DbgPrint(MAX_TRACE, ("Leaving.\n"));
}


NTSTATUS
NTAPI
DriverEntry(
    PDRIVER_OBJECT DriverObject,
    PUNICODE_STRING RegistryPath)
/*
 * FUNCTION: Main driver entry point
 * ARGUMENTS:
 *     DriverObject = Pointer to a driver object for this driver
 *     RegistryPath = Registry node for configuration parameters
 * RETURNS:
 *     Status of driver initialization
 */
{
  NDIS_DbgPrint(MAX_TRACE, ("Called.\n"));

  InitializeListHead(&ProtocolListHead);
  KeInitializeSpinLock(&ProtocolListLock);

  InitializeListHead(&MiniportListHead);
  KeInitializeSpinLock(&MiniportListLock);

  InitializeListHead(&AdapterListHead);
  KeInitializeSpinLock(&AdapterListLock);
  ExInitializeResourceLite(&AdapterListResource);

  Ndis6InitializeNblLookasides();
  Ndis6RxInitializeLookasides();

  DriverObject->DriverUnload = MainUnload;
  NdisDriverObject = DriverObject;

  CancelId = 0;

  return STATUS_SUCCESS;
}


/*
 * @implemented
 */
VOID
_cdecl
NdisWriteErrorLogEntry(
    IN  NDIS_HANDLE     NdisAdapterHandle,
    IN  NDIS_ERROR_CODE ErrorCode,
    IN  ULONG           NumberOfErrorValues,
    ...)
/*
 * FUNCTION: Write a syslog error
 * ARGUMENTS:
 *     NdisAdapterHandle:  Handle passed into MiniportInitialize
 *     ErrorCode:  32-bit error code to be logged
 *     NumberOfErrorValues: number of errors to log
 *     Variable: list of log items
 * NOTES:
 *     - THIS IS >CDECL<
 */
{
  PLOGICAL_ADAPTER Adapter = GET_LOGICAL_ADAPTER(NdisAdapterHandle);
  PIO_ERROR_LOG_PACKET Packet = NULL;
  ULONG MaximumValues;
  ULONG Value;
  ULONG i;
  va_list Values;

  NDIS_DbgPrint(MIN_TRACE, ("ERROR: ErrorCode 0x%x\n", ErrorCode));
  /* ASSERT(0); */

  MaximumValues = (ERROR_LOG_MAXIMUM_SIZE - FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData)) / sizeof(ULONG);
  if (NumberOfErrorValues > MaximumValues)
      NumberOfErrorValues = MaximumValues;

  if (Adapter != NULL && Adapter->NdisMiniportBlock.DeviceObject != NULL)
  {
      Packet = IoAllocateErrorLogEntry(Adapter->NdisMiniportBlock.DeviceObject,
                                       (UCHAR)(FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData) +
                                               NumberOfErrorValues * sizeof(ULONG)));
  }

  if (Packet != NULL)
  {
      RtlZeroMemory(Packet, FIELD_OFFSET(IO_ERROR_LOG_PACKET, DumpData));
      Packet->ErrorCode = ErrorCode;
      Packet->DumpDataSize = (USHORT)(NumberOfErrorValues * sizeof(ULONG));
  }

  va_start(Values, NumberOfErrorValues);
  for (i = 0; i < NumberOfErrorValues; i++)
  {
      Value = va_arg(Values, ULONG);
      NDIS_DbgPrint(MIN_TRACE, ("ERROR: ErrorValue[%lu] 0x%lx\n", i, Value));
      if (Packet != NULL)
          Packet->DumpData[i] = Value;
  }
  va_end(Values);

  if (Packet != NULL)
      IoWriteErrorLogEntry(Packet);
}


/*
 * @implemented
 */
NDIS_STATUS
EXPORT
NdisWriteEventLogEntry(
    IN  PVOID       LogHandle,
    IN  NDIS_STATUS EventCode,
    IN  ULONG       UniqueEventValue,
    IN  USHORT      NumStrings,
    IN  PVOID       StringsList OPTIONAL,
    IN  ULONG       DataSize,
    IN  PVOID       Data        OPTIONAL)
/*
 * FUNCTION: Log an event in the system event log
 * ARGUMENTS:
 *     LogHandle: pointer to the driver object of the protocol logging the event
 *     EventCode: NDIS_STATUS_XXX describing the event
 *     UniqueEventValue: identifies this instance of the error value
 *     NumStrings: number of strings in StringList
 *     StringList: list of strings to log
 *     DataSize: number of bytes in Data
 *     Data: binary dump data to help analyzing the event
 */
{
  PCWSTR *Strings = StringsList;
  PIO_ERROR_LOG_PACKET Packet;
  SIZE_T StringLength;
  ULONG StringsSize = 0;
  ULONG DumpSize;
  ULONG EntrySize;
  PUCHAR Buffer;
  USHORT i;

  C_ASSERT(NDIS_EVENT_LOG_HEADER_SIZE + NDIS_MAX_EVENT_LOG_DATA_SIZE <= ERROR_LOG_MAXIMUM_SIZE);

  ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
  ASSERT(LogHandle != NULL);
  ASSERT(NumStrings == 0 || StringsList != NULL);
  ASSERT(DataSize == 0 || Data != NULL);

  NDIS_DbgPrint(MIN_TRACE, ("ERROR: EventCode 0x%x UniqueEventValue 0x%x\n", EventCode, UniqueEventValue));

  if (DataSize > NDIS_MAX_EVENT_LOG_DATA_SIZE)
      return NDIS_STATUS_BUFFER_TOO_SHORT;
  DumpSize = ALIGN_UP_BY(DataSize, sizeof(ULONG));

  for (i = 0; i < NumStrings; i++)
  {
      if (KeGetCurrentIrql() == PASSIVE_LEVEL)
      {
          NDIS_DbgPrint(MIN_TRACE, ("ERROR: String[%u] %S\n", i, Strings[i]));
      }
      StringLength = wcslen(Strings[i]) + 1;
      if (StringLength > (NDIS_MAX_EVENT_LOG_DATA_SIZE - StringsSize) / sizeof(WCHAR))
          return NDIS_STATUS_BUFFER_TOO_SHORT;
      StringsSize += (ULONG)(StringLength * sizeof(WCHAR));
  }

  if (DumpSize + StringsSize > NDIS_MAX_EVENT_LOG_DATA_SIZE)
      return NDIS_STATUS_BUFFER_TOO_SHORT;

  EntrySize = max(NDIS_EVENT_LOG_HEADER_SIZE + DumpSize + StringsSize, sizeof(IO_ERROR_LOG_PACKET));
  Packet = IoAllocateErrorLogEntry(LogHandle, (UCHAR)EntrySize);
  if (Packet == NULL)
      return NDIS_STATUS_RESOURCES;

  RtlZeroMemory(Packet, EntrySize);
  Packet->ErrorCode = EventCode;
  Packet->UniqueErrorValue = UniqueEventValue;
  Packet->DumpDataSize = (USHORT)DumpSize;
  Packet->NumberOfStrings = NumStrings;
  Packet->StringOffset = (USHORT)(NDIS_EVENT_LOG_HEADER_SIZE + DumpSize);

  if (DataSize != 0)
      RtlCopyMemory(Packet->DumpData, Data, DataSize);
  for (i = 0; i < DumpSize / sizeof(ULONG); i++)
      NDIS_DbgPrint(MIN_TRACE, ("ERROR: Data[%u] 0x%lx\n", i, Packet->DumpData[i]));

  Buffer = (PUCHAR)Packet + Packet->StringOffset;
  for (i = 0; i < NumStrings; i++)
  {
      StringLength = (wcslen(Strings[i]) + 1) * sizeof(WCHAR);
      RtlCopyMemory(Buffer, Strings[i], StringLength);
      Buffer += StringLength;
  }
  ASSERT(Buffer <= (PUCHAR)Packet + EntrySize);

  IoWriteErrorLogEntry(Packet);
  return NDIS_STATUS_SUCCESS;
}

/* EOF */
