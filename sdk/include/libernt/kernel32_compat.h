#ifndef _LIBERNT_KERNEL32_COMPAT_H_
#define _LIBERNT_KERNEL32_COMPAT_H_

#pragma once

#if (NTDDI_VERSION < NTDDI_WIN7SP1) && (defined(_AMD64_) || defined(_X86_))
WINBASEAPI DWORD64 WINAPI GetEnabledXStateFeatures(VOID);
#endif

#if (WINVER < _WIN32_WINNT_WIN7)
WINBASEAPI BOOL WINAPI GetLogicalProcessorInformationEx(_In_ LOGICAL_PROCESSOR_RELATIONSHIP RelationshipType, _Out_writes_bytes_to_opt_(*ReturnedLength, *ReturnedLength) PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Buffer, _Inout_ PDWORD ReturnedLength);
#endif

#endif /* _LIBERNT_KERNEL32_COMPAT_H_ */
