/*
 * PROJECT:     LiberNT Security Support Provider Interface
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     NTLM between a client and a server on the same machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winnls.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <ndk/lpctypes.h>
#include <ndk/lpcfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <psdk/ntsecapi.h>
#include <lsass/lsass.h>

#include "wine/ntlm.h"

static NTSTATUS NtlmConnectLsa(PHANDLE Port)
{
    SECURITY_QUALITY_OF_SERVICE Qos;
    LSA_CONNECTION_INFO ConnectInfo;
    NTSTATUS Status;

    /* The connection keeps the token that the caller has now. */
    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = SecurityImpersonation;
    Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
    Qos.EffectiveOnly = FALSE;

    RtlZeroMemory(&ConnectInfo, sizeof(ConnectInfo));
    ConnectInfo.CreateContext = TRUE;
    ConnectInfo.TrustedCaller = NO;
    Status = LsapClientConnectWithQos(Port, &ConnectInfo, &Qos);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ConnectInfo.Status))
    {
        NtClose(*Port);
        Status = ConnectInfo.Status;
    }
    return Status;
}

static NTSTATUS NtlmCallLsa(HANDLE Port, PLSA_LOCAL_CALL_MSG Message)
{
    LSA_API_MSG ApiMessage;
    NTSTATUS Status;

    RtlZeroMemory(&ApiMessage, sizeof(ApiMessage));
    ApiMessage.ApiNumber = LSASS_REQUEST_LOCAL_CALL;
    ApiMessage.h.u1.s1.DataLength = LSA_PORT_DATA_SIZE(ApiMessage.LocalCall);
    ApiMessage.LocalCall = *Message;
    Status = LsapClientCall(Port, &ApiMessage);
    if (NT_SUCCESS(Status))
        Status = ApiMessage.Status;
    *Message = ApiMessage.LocalCall;
    RtlSecureZeroMemory(&ApiMessage, sizeof(ApiMessage));
    return Status;
}

static PTOKEN_USER NtlmQueryUser(HANDLE Token)
{
    PTOKEN_USER User;
    DWORD Length = 0;

    GetTokenInformation(Token, TokenUser, NULL, 0, &Length);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    User = HeapAlloc(GetProcessHeap(), 0, Length);
    if (User && !GetTokenInformation(Token, TokenUser, User, Length, &Length))
    {
        HeapFree(GetProcessHeap(), 0, User);
        User = NULL;
    }
    return User;
}

/* Whether the caller wears a token that only tells who somebody is. */
BOOL NtlmCallerOnlyIdentified(void)
{
    SECURITY_IMPERSONATION_LEVEL Level = SecurityImpersonation;
    HANDLE Token;
    DWORD Length;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
        return FALSE;
    GetTokenInformation(Token, TokenImpersonationLevel, &Level, sizeof(Level), &Length);
    CloseHandle(Token);
    return Level < SecurityImpersonation;
}

PNtlmIdentity NtlmCaptureIdentity(void)
{
    PNtlmIdentity Identity;
    HANDLE Token;

    Identity = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Identity));
    if (!Identity)
        return NULL;

    Identity->references = 1;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token) ||
        OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        Identity->user = NtlmQueryUser(Token);
        CloseHandle(Token);
    }
    if (!Identity->user || !NT_SUCCESS(NtlmConnectLsa(&Identity->port)))
    {
        Identity->port = NULL;
        NtlmReleaseIdentity(Identity);
        return NULL;
    }
    return Identity;
}

PNtlmIdentity NtlmReferenceIdentity(PNtlmIdentity Identity)
{
    if (Identity)
        InterlockedIncrement(&Identity->references);
    return Identity;
}

void NtlmReleaseIdentity(PNtlmIdentity Identity)
{
    if (!Identity || InterlockedDecrement(&Identity->references))
        return;
    if (Identity->port)
        NtClose(Identity->port);
    HeapFree(GetProcessHeap(), 0, Identity->user);
    HeapFree(GetProcessHeap(), 0, Identity);
}

ULONG NtlmLocalNames(char *Domain, ULONG DomainSize, char *Machine, ULONG MachineSize, ULONG *MachineLength)
{
    LSA_OBJECT_ATTRIBUTES Attributes;
    PPOLICY_PRIMARY_DOMAIN_INFO Info = NULL;
    LSA_HANDLE Policy;
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAY_SIZE(Name);
    ULONG DomainLength = 0;

    *MachineLength = 0;
    if (!GetComputerNameW(Name, &Length))
        return 0;
    *MachineLength = WideCharToMultiByte(CP_OEMCP, 0, Name, Length, Machine, MachineSize, NULL, NULL);

    ZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Length = sizeof(Attributes);
    if (LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION, &Policy))
        return 0;
    if (!LsaQueryInformationPolicy(Policy, PolicyPrimaryDomainInformation, (PVOID *)&Info) && Info)
    {
        if (Info->Name.Length)
            DomainLength = WideCharToMultiByte(CP_OEMCP, 0, Info->Name.Buffer, Info->Name.Length / sizeof(WCHAR),
                                               Domain, DomainSize, NULL, NULL);
        LsaFreeMemory(Info);
    }
    LsaClose(Policy);
    return DomainLength;
}

BOOL NtlmCreateLocalCall(PNegoHelper Context)
{
    LSA_LOCAL_CALL_MSG Message;

    if (!NT_SUCCESS(NtlmConnectLsa(&Context->local_port)))
    {
        Context->local_port = NULL;
        return FALSE;
    }

    RtlZeroMemory(&Message, sizeof(Message));
    Message.Operation = LsaLocalCallCreate;
    if (!NT_SUCCESS(NtlmCallLsa(Context->local_port, &Message)))
    {
        NtClose(Context->local_port);
        Context->local_port = NULL;
        return FALSE;
    }
    Context->local_id = Message.ContextId;
    return TRUE;
}

BOOL NtlmAnswerLocalCall(PNegoHelper Context, ULONGLONG ContextId, BYTE *SessionKey)
{
    LSA_LOCAL_CALL_MSG Message;
    NTSTATUS Status;

    RtlZeroMemory(&Message, sizeof(Message));
    Message.Operation = LsaLocalCallAnswer;
    Message.ContextId = ContextId;
    Message.Refuse = !Context->target_local;
    Message.ImpersonationLevel = (Context->want_flags & NTLMSSP_NEGOTIATE_IDENTIFY) ? SecurityIdentification :
                                                                                      SecurityImpersonation;
    Status = NtlmCallLsa(Context->identity->port, &Message);
    if (NT_SUCCESS(Status))
        memcpy(SessionKey, Message.SessionKey, sizeof(Message.SessionKey));
    RtlSecureZeroMemory(&Message, sizeof(Message));
    return NT_SUCCESS(Status);
}

BOOL NtlmCompleteLocalCall(PNegoHelper Context, BYTE *SessionKey)
{
    LSA_LOCAL_CALL_MSG Message;
    NTSTATUS Status;

    if (!Context->local_port)
        return FALSE;

    RtlZeroMemory(&Message, sizeof(Message));
    Message.Operation = LsaLocalCallComplete;
    Message.ContextId = Context->local_id;
    Status = NtlmCallLsa(Context->local_port, &Message);
    NtClose(Context->local_port);
    Context->local_port = NULL;
    if (NT_SUCCESS(Status))
    {
        Context->token = (HANDLE)(ULONG_PTR)Message.Token;
        memcpy(SessionKey, Message.SessionKey, sizeof(Message.SessionKey));
    }
    RtlSecureZeroMemory(&Message, sizeof(Message));
    return NT_SUCCESS(Status);
}

static BOOL NtlmIsOwnAddress(const SOCKADDR *Address)
{
    ULONG (WINAPI *GetAddresses)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
    PIP_ADAPTER_ADDRESSES Adapters = NULL, Adapter;
    PIP_ADAPTER_UNICAST_ADDRESS Unicast;
    ULONG Size = 0x4000, Error = ERROR_BUFFER_OVERFLOW;
    HMODULE Module;
    BOOL Found = FALSE;

    Module = LoadLibraryExW(L"iphlpapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!Module)
        return FALSE;
    GetAddresses = (void *)GetProcAddress(Module, "GetAdaptersAddresses");
    while (GetAddresses && Error == ERROR_BUFFER_OVERFLOW)
    {
        HeapFree(GetProcessHeap(), 0, Adapters);
        Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Adapters)
            break;
        Error = GetAddresses(Address->sa_family, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                             GAA_FLAG_SKIP_DNS_SERVER, NULL, Adapters, &Size);
    }
    for (Adapter = Error ? NULL : Adapters; Adapter && !Found; Adapter = Adapter->Next)
    {
        for (Unicast = Adapter->FirstUnicastAddress; Unicast && !Found; Unicast = Unicast->Next)
        {
            const SOCKADDR *Own = Unicast->Address.lpSockaddr;

            if (Own->sa_family != Address->sa_family)
                continue;
            if (Own->sa_family == AF_INET)
                Found = ((const SOCKADDR_IN *)Own)->sin_addr.s_addr == ((const SOCKADDR_IN *)Address)->sin_addr.s_addr;
            else
                Found = !memcmp(&((const SOCKADDR_IN6 *)Own)->sin6_addr,
                                &((const SOCKADDR_IN6 *)Address)->sin6_addr, sizeof(IN6_ADDR));
        }
    }
    HeapFree(GetProcessHeap(), 0, Adapters);
    FreeLibrary(Module);
    return Found;
}

/*
 * A client that wants to reach another machine must not give its token to a server on this one: somebody could have
 * passed the messages on. Only a service principal name tells the machine.
 */
BOOL NtlmIsLocalTarget(LPCWSTR Target)
{
    static const COMPUTER_NAME_FORMAT Formats[] =
    {
        ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNameDnsFullyQualified,
        ComputerNamePhysicalNetBIOS, ComputerNamePhysicalDnsHostname, ComputerNamePhysicalDnsFullyQualified
    };
    WCHAR Host[NI_MAXHOST], Name[NI_MAXHOST];
    LPCWSTR Start, End, Rest;
    SOCKADDR_IN V4;
    SOCKADDR_IN6 V6;
    DWORD Length;
    ULONG i;

    Start = Target ? wcschr(Target, L'/') : NULL;
    if (!Start)
        return TRUE;
    Start++;

    if (*Start == L'[')
    {
        Start++;
        End = wcspbrk(Start, L"]/");
    }
    else
    {
        End = wcspbrk(Start, L":/");
        if (End && *End == L':' && wcschr(End + 1, L':'))
            End = wcschr(Start, L'/');
    }
    Length = End ? (DWORD)(End - Start) : (DWORD)wcslen(Start);
    if (!Length || Length >= ARRAY_SIZE(Host))
        return FALSE;
    memcpy(Host, Start, Length * sizeof(WCHAR));
    Host[Length] = 0;

    if (!_wcsicmp(Host, L"localhost"))
        return TRUE;
    for (i = 0; i < ARRAY_SIZE(Formats); i++)
    {
        Length = ARRAY_SIZE(Name);
        if (GetComputerNameExW(Formats[i], Name, &Length) && Length && !_wcsicmp(Host, Name))
            return TRUE;
    }

    ZeroMemory(&V4, sizeof(V4));
    V4.sin_family = AF_INET;
    if (NT_SUCCESS(RtlIpv4StringToAddressW(Host, TRUE, &Rest, &V4.sin_addr)) && !*Rest)
        return V4.sin_addr.S_un.S_un_b.s_b1 == 127 || NtlmIsOwnAddress((SOCKADDR *)&V4);
    ZeroMemory(&V6, sizeof(V6));
    V6.sin6_family = AF_INET6;
    if (NT_SUCCESS(RtlIpv6StringToAddressW(Host, &Rest, &V6.sin6_addr)) && !*Rest)
        return IN6_IS_ADDR_LOOPBACK(&V6.sin6_addr) || NtlmIsOwnAddress((SOCKADDR *)&V6);
    return FALSE;
}

HANDLE NtlmAnonymousToken(void)
{
    HANDLE Thread = GetCurrentThread(), Previous = NULL, Token = NULL;

    if (!OpenThreadToken(Thread, TOKEN_IMPERSONATE, TRUE, &Previous) && GetLastError() != ERROR_NO_TOKEN)
        return NULL;
    if (ImpersonateAnonymousToken(Thread))
    {
        if (!OpenThreadToken(Thread, TOKEN_ALL_ACCESS, TRUE, &Token))
            Token = NULL;
        if (!SetThreadToken(NULL, Previous))
        {
            if (Token) CloseHandle(Token);
            Token = NULL;
        }
    }
    if (Previous)
        CloseHandle(Previous);
    return Token;
}

static WCHAR *NtlmAccountName(PSID Sid)
{
    WCHAR User[256], Domain[256], *Name;
    DWORD UserLength = ARRAY_SIZE(User), DomainLength = ARRAY_SIZE(Domain);
    SID_NAME_USE Use;

    if (!LookupAccountSidW(NULL, Sid, User, &UserLength, Domain, &DomainLength, &Use))
        return NULL;
    Name = HeapAlloc(GetProcessHeap(), 0, (UserLength + DomainLength + 2) * sizeof(WCHAR));
    if (Name)
    {
        memcpy(Name, Domain, DomainLength * sizeof(WCHAR));
        if (DomainLength)
            Name[DomainLength++] = L'\\';
        memcpy(Name + DomainLength, User, (UserLength + 1) * sizeof(WCHAR));
    }
    return Name;
}

/* The account of the client, on both sides. The caller frees the name from the process heap. */
WCHAR *NtlmContextUserName(PNegoHelper Context)
{
    static SID AnonymousSid = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_ANONYMOUS_LOGON_RID } };
    PTOKEN_USER User;
    WCHAR *Name;
    ULONG Length;

    if (Context->mode == NTLM_CLIENT && Context->have_credentials)
    {
        Length = Context->domain_len ? Context->domain_len + 1 : 0;
        Name = HeapAlloc(GetProcessHeap(), 0, (Length + Context->user_len + 1) * sizeof(WCHAR));
        if (!Name)
            return NULL;
        if (Length)
        {
            memcpy(Name, Context->domain, Context->domain_len * sizeof(WCHAR));
            Name[Length - 1] = L'\\';
        }
        memcpy(Name + Length, Context->user, Context->user_len * sizeof(WCHAR));
        Name[Length + Context->user_len] = 0;
        return Name;
    }

    if (Context->mode == NTLM_CLIENT && Context->identity)
        return NtlmAccountName(Context->identity->user->User.Sid);
    if (Context->mode == NTLM_SERVER && Context->token)
    {
        User = NtlmQueryUser(Context->token);
        Name = User ? NtlmAccountName(User->User.Sid) : NULL;
        HeapFree(GetProcessHeap(), 0, User);
        return Name;
    }
    return NtlmAccountName(&AnonymousSid);
}
