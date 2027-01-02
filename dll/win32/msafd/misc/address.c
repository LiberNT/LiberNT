/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Socket addresses as strings, and strings as socket addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

static INT
FormatAddress(
    _In_ const SOCKADDR *Address,
    _Out_writes_to_(INET6_ADDRSTRLEN, *Length) PWSTR String,
    _Out_ PULONG Length)
{
    const SOCKADDR_IN *Address4 = (const SOCKADDR_IN *)Address;
    const SOCKADDR_IN6 *Address6 = (const SOCKADDR_IN6 *)Address;
    NTSTATUS Status;

    *Length = INET6_ADDRSTRLEN;
    if (Address->sa_family == AF_INET)
        Status = RtlIpv4AddressToStringExW(&Address4->sin_addr, Address4->sin_port, String, Length);
    else
        Status = RtlIpv6AddressToStringExW(&Address6->sin6_addr, Address6->sin6_scope_id, Address6->sin6_port, String, Length);
    return NT_SUCCESS(Status) ? NO_ERROR : WSAEFAULT;
}

INT
WSPAPI
WSPAddressToString(
    _In_reads_bytes_(dwAddressLength) LPSOCKADDR lpsaAddress,
    _In_ DWORD dwAddressLength,
    _In_opt_ LPWSAPROTOCOL_INFOW lpProtocolInfo,
    _Out_writes_to_opt_(*lpdwAddressStringLength, *lpdwAddressStringLength) LPWSTR lpszAddressString,
    _Inout_ LPDWORD lpdwAddressStringLength,
    _Out_ LPINT lpErrno)
{
    WCHAR String[INET6_ADDRSTRLEN];
    PHELPER_DATA HelperData;
    ULONG Length, Room;
    INT Error;

    if (!lpsaAddress || !lpdwAddressStringLength || dwAddressLength < sizeof(lpsaAddress->sa_family) ||
        (!lpszAddressString && *lpdwAddressStringLength))
        return MsafdReturn(WSAEFAULT, lpErrno);

    if (lpsaAddress->sa_family != AF_INET && lpsaAddress->sa_family != AF_INET6)
    {
        Error = SockGetHelperForFamily(lpsaAddress->sa_family, &HelperData);
        if (Error == NO_ERROR)
            Error = HelperData->WSHAddressToString ?
                    HelperData->WSHAddressToString(lpsaAddress, dwAddressLength, lpProtocolInfo, lpszAddressString,
                                                   lpdwAddressStringLength) :
                    WSAEINVAL;
        return MsafdReturn(Error, lpErrno);
    }

    if (dwAddressLength < (lpsaAddress->sa_family == AF_INET ? sizeof(SOCKADDR_IN) : sizeof(SOCKADDR_IN6)))
        return MsafdReturn(WSAEFAULT, lpErrno);
    Error = FormatAddress(lpsaAddress, String, &Length);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    Room = *lpdwAddressStringLength;
    *lpdwAddressStringLength = Length;
    if (Room < Length)
        return MsafdReturn(WSAEFAULT, lpErrno);
    RtlCopyMemory(lpszAddressString, String, Length * sizeof(WCHAR));
    return MsafdReturn(NO_ERROR, lpErrno);
}

INT
WSPAPI
WSPStringToAddress(
    _In_ LPWSTR AddressString,
    _In_ INT AddressFamily,
    _In_opt_ LPWSAPROTOCOL_INFOW lpProtocolInfo,
    _Out_writes_bytes_to_(*lpAddressLength, *lpAddressLength) LPSOCKADDR lpAddress,
    _Inout_ LPINT lpAddressLength,
    _Out_ LPINT lpErrno)
{
    SOCKADDR_IN Address4 = { AF_INET };
    SOCKADDR_IN6 Address6 = { AF_INET6 };
    PHELPER_DATA HelperData;
    const VOID *Address;
    NTSTATUS Status;
    DWORD Length;
    INT Error, Needed;

    if (!AddressString || !lpAddress || !lpAddressLength)
        return MsafdReturn(WSAEFAULT, lpErrno);

    if (AddressFamily != AF_INET && AddressFamily != AF_INET6)
    {
        Error = SockGetHelperForFamily(AddressFamily, &HelperData);
        if (Error == NO_ERROR)
        {
            Length = *lpAddressLength;
            Error = HelperData->WSHStringToAddress ?
                    HelperData->WSHStringToAddress(AddressString, AddressFamily, lpProtocolInfo, lpAddress, &Length) :
                    WSAEINVAL;
            *lpAddressLength = Length;
        }
        return MsafdReturn(Error, lpErrno);
    }

    Needed = AddressFamily == AF_INET ? sizeof(Address4) : sizeof(Address6);
    if (*lpAddressLength < Needed)
    {
        *lpAddressLength = Needed;
        return MsafdReturn(WSAEFAULT, lpErrno);
    }

    if (AddressFamily == AF_INET)
    {
        Address = &Address4;
        Status = RtlIpv4StringToAddressExW(AddressString, FALSE, &Address4.sin_addr, &Address4.sin_port);
    }
    else
    {
        Address = &Address6;
        Status = RtlIpv6StringToAddressExW(AddressString, &Address6.sin6_addr, &Address6.sin6_scope_id, &Address6.sin6_port);
    }
    if (!NT_SUCCESS(Status))
        return MsafdReturn(WSAEINVAL, lpErrno);

    RtlCopyMemory(lpAddress, Address, Needed);
    *lpAddressLength = Needed;
    return MsafdReturn(NO_ERROR, lpErrno);
}
