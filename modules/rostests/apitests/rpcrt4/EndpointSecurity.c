/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a named pipe endpoint takes the security descriptor its server supplies
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <rpc.h>
#include <aclapi.h>
#include <sddl.h>

START_TEST(EndpointSecurity)
{
    PSECURITY_DESCRIPTOR Supplied = NULL, Applied = NULL;
    PACL Dacl = NULL, Sacl = NULL;
    ACCESS_ALLOWED_ACE *Allowed;
    SYSTEM_MANDATORY_LABEL_ACE *Label;
    PSID Everyone = NULL, Admins = NULL, Untrusted = NULL;
    RPC_STATUS Status;
    HANDLE Pipe;
    DWORD Error;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(
           L"O:BAD:(A;;0x12019b;;;WD)(A;;FA;;;BA)S:(ML;;NW;;;S-1-16-0)", SDDL_REVISION_1, &Supplied, NULL),
       "ConvertStringSecurityDescriptorToSecurityDescriptor failed with %lu\n", GetLastError());
    ok(ConvertStringSidToSidW(L"WD", &Everyone) && ConvertStringSidToSidW(L"BA", &Admins) &&
       ConvertStringSidToSidW(L"S-1-16-0", &Untrusted), "ConvertStringSidToSid failed with %lu\n", GetLastError());
    if (!Supplied || !Everyone || !Admins || !Untrusted)
        return;

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncacn_np", RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                                    (RPC_WSTR)L"\\pipe\\LiberNTEndpointSecurity", Supplied);
    ok(Status == RPC_S_OK, "RpcServerUseProtseqEp returned %ld\n", Status);
    if (Status != RPC_S_OK)
        return;

    Pipe = CreateFileW(L"\\\\.\\pipe\\LiberNTEndpointSecurity", READ_CONTROL, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Pipe != INVALID_HANDLE_VALUE, "Opening the endpoint pipe failed with %lu\n", GetLastError());
    if (Pipe == INVALID_HANDLE_VALUE)
        return;
    Error = GetSecurityInfo(Pipe, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
                            NULL, NULL, &Dacl, &Sacl, &Applied);
    ok(Error == ERROR_SUCCESS, "GetSecurityInfo failed with %lu\n", Error);
    CloseHandle(Pipe);
    if (Error != ERROR_SUCCESS)
        return;

    ok(Dacl && Dacl->AceCount == 2, "The pipe DACL has %u entries, expected 2\n", Dacl ? Dacl->AceCount : 0);
    if (Dacl && Dacl->AceCount == 2 && GetAce(Dacl, 0, (void **)&Allowed))
    {
        ok(Allowed->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && Allowed->Mask == 0x12019b &&
           EqualSid((PSID)&Allowed->SidStart, Everyone), "First entry is type %u mask %#lx\n",
           Allowed->Header.AceType, Allowed->Mask);
        ok(GetAce(Dacl, 1, (void **)&Allowed) && Allowed->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
           Allowed->Mask == FILE_ALL_ACCESS && EqualSid((PSID)&Allowed->SidStart, Admins),
           "Second entry is type %u mask %#lx\n", Allowed->Header.AceType, Allowed->Mask);
    }
    ok(Sacl && Sacl->AceCount == 1, "The pipe has %u label entries, expected 1\n", Sacl ? Sacl->AceCount : 0);
    if (Sacl && Sacl->AceCount == 1 && GetAce(Sacl, 0, (void **)&Label))
    {
        ok(Label->Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE && Label->Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP &&
           EqualSid((PSID)&Label->SidStart, Untrusted), "The label entry is type %u mask %#lx\n",
           Label->Header.AceType, Label->Mask);
    }

    LocalFree(Applied);
    LocalFree(Supplied);
    LocalFree(Everyone);
    LocalFree(Admins);
    LocalFree(Untrusted);
}
