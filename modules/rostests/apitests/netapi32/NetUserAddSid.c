/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the SID that NetUserAdd gives to a new user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <lmapibuf.h>
#include <lmerr.h>
#include <stdio.h>

static DWORD
AddUser(LPWSTR User, PSID DomainSid)
{
    WCHAR Password[] = L"Account-Sid!2026", Domain[DNLEN + 1];
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD SidLength = sizeof(Sid), DomainLength = ARRAYSIZE(Domain), Rid = 0;
    USER_INFO_1 Info = {0};
    USER_INFO_3 *Info3 = NULL;
    USER_INFO_4 *Info4 = NULL;
    SID_NAME_USE Use = SidTypeUnknown;
    NET_API_STATUS Error;
    UCHAR Count;
    BOOL Ret;

    Info.usri1_name = User;
    Info.usri1_password = Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Error = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Error != NERR_Success)
    {
        skip("NetUserAdd failed with %lu\n", Error);
        return 0;
    }

    Ret = LookupAccountNameW(NULL, User, Sid, &SidLength, Domain, &DomainLength, &Use);
    ok(Ret, "%ls has no SID: %lu\n", User, GetLastError());
    if (Ret)
    {
        Count = *GetSidSubAuthorityCount(Sid);
        ok(Use == SidTypeUser, "%ls has type %d\n", User, Use);
        ok(Count == *GetSidSubAuthorityCount(DomainSid) + 1, "%ls: %u subauthorities\n", User, Count);
        Rid = *GetSidSubAuthority(Sid, Count - 1);
        ok(Rid >= 1000, "%ls has the RID %lu\n", User, Rid);
        --*GetSidSubAuthorityCount(Sid);
        ok(EqualSid(Sid, DomainSid), "%ls is in another domain\n", User);
        ++*GetSidSubAuthorityCount(Sid);

        Error = NetUserGetInfo(NULL, User, 3, (LPBYTE *)&Info3);
        ok(Error == NERR_Success, "Level 3 failed with %lu\n", Error);
        if (Error == NERR_Success)
        {
            ok(Info3->usri3_user_id == Rid, "Level 3 gives the RID %lu, not %lu\n", Info3->usri3_user_id, Rid);
            NetApiBufferFree(Info3);
        }

        Error = NetUserGetInfo(NULL, User, 4, (LPBYTE *)&Info4);
        ok(Error == NERR_Success, "Level 4 failed with %lu\n", Error);
        if (Error == NERR_Success)
        {
            ok(EqualSid(Info4->usri4_user_sid, Sid), "Level 4 gives another SID\n");
            NetApiBufferFree(Info4);
        }
    }

    Error = NetUserDel(NULL, User);
    ok(Error == NERR_Success, "NetUserDel failed with %lu\n", Error);
    return Rid;
}

START_TEST(NetUserAddSid)
{
    USER_MODALS_INFO_2 *Modals = NULL;
    WCHAR User[16];
    NET_API_STATUS Error;
    DWORD First, Second;

    Error = NetUserModalsGet(NULL, 2, (LPBYTE *)&Modals);
    ok(Error == NERR_Success, "NetUserModalsGet failed with %lu\n", Error);
    if (Error != NERR_Success)
        return;

    _snwprintf(User, ARRAYSIZE(User), L"as%06lx", GetTickCount() & 0xffffff);
    First = AddUser(User, Modals->usrmod2_domain_id);
    if (First)
    {
        Second = AddUser(User, Modals->usrmod2_domain_id);
        ok(Second > First, "The RID %lu is used again after %lu\n", Second, First);
    }
    NetApiBufferFree(Modals);
}
