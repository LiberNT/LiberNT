/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NTDLL virtual-memory compatibility exports
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#if defined(_WIN64)

NTSTATUS
RtlpGetExtendedParameterZeroBits(PMEM_EXTENDED_PARAMETER ExtendedParameters,
                                 ULONG ExtendedParameterCount,
                                 PULONG_PTR ZeroBits,
                                 PBOOLEAN EcCode,
                                 PUSHORT ImageMachine)
{
    ULONG Index, Present = 0;

    if (ZeroBits)
        *ZeroBits = 0;
    *EcCode = FALSE;
    if (ImageMachine)
        *ImageMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    if (ExtendedParameterCount && !ExtendedParameters)
        return STATUS_INVALID_PARAMETER;
    if (ExtendedParameterCount > MemExtendedParameterMax)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        for (Index = 0; Index < ExtendedParameterCount; ++Index)
        {
            ULONG Type = ExtendedParameters[Index].Type;

            if (ExtendedParameters[Index].Reserved || Type == MemExtendedParameterInvalidType ||
                Type >= MemExtendedParameterMax || (Present & (1u << Type)))
                _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
            Present |= 1u << Type;

            switch (Type)
            {
                case MemExtendedParameterAddressRequirements:
                {
                    PMEM_ADDRESS_REQUIREMENTS Requirements = ExtendedParameters[Index].Pointer;

                    if (!ZeroBits)
                        break;
                    if (!Requirements)
                        _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
                    if (Requirements->Alignment)
                        _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
                    if (Requirements->LowestStartingAddress)
                        _SEH2_YIELD(return STATUS_NOT_SUPPORTED);
                    if (Requirements->HighestEndingAddress)
                    {
                        SYSTEM_BASIC_INFORMATION BasicInfo;
                        ULONG_PTR Highest = (ULONG_PTR)Requirements->HighestEndingAddress;

                        if (!NT_SUCCESS(NtQuerySystemInformation(SystemBasicInformation,
                                                                 &BasicInfo,
                                                                 sizeof(BasicInfo),
                                                                 NULL)))
                        {
                            _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
                        }
                        if (((Highest + 1) & (BasicInfo.PageSize - 1)) != 0 || Highest > BasicInfo.MaximumUserModeAddress)
                            _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
                        *ZeroBits = Highest;
                    }
                    break;
                }

                case MemExtendedParameterAttributeFlags:
                    if (ExtendedParameters[Index].ULong64 & ~MEM_EXTENDED_PARAMETER_EC_CODE)
                        _SEH2_YIELD(return STATUS_NOT_SUPPORTED);
                    *EcCode = !!(ExtendedParameters[Index].ULong64 & MEM_EXTENDED_PARAMETER_EC_CODE);
                    break;

                case MemExtendedParameterNumaNode:
                    break;

                case MemExtendedParameterImageMachine:
                    if (ImageMachine)
                        *ImageMachine = (USHORT)ExtendedParameters[Index].ULong;
                    break;

                default:
                    _SEH2_YIELD(return STATUS_NOT_SUPPORTED);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtCreateSectionEx(PHANDLE SectionHandle,
                  ACCESS_MASK DesiredAccess,
                  POBJECT_ATTRIBUTES ObjectAttributes,
                  PLARGE_INTEGER MaximumSize,
                  ULONG SectionPageProtection,
                  ULONG AllocationAttributes,
                  HANDLE FileHandle,
                  PMEM_EXTENDED_PARAMETER ExtendedParameters,
                  ULONG ExtendedParameterCount)
{
    if (ExtendedParameterCount && !ExtendedParameters)
        return STATUS_INVALID_PARAMETER;
    if (ExtendedParameterCount)
        return STATUS_NOT_SUPPORTED;
    return NtCreateSection(SectionHandle, DesiredAccess, ObjectAttributes, MaximumSize, SectionPageProtection, AllocationAttributes, FileHandle);
}

#endif /* _WIN64 */
