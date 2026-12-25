/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the security functions split, map and mark inheritable ACEs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

WINADVAPI BOOL WINAPI CreatePrivateObjectSecurityEx(PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR *,
                                                    GUID *, BOOL, ULONG, HANDLE, PGENERIC_MAPPING);

#define OWNER_GROUP "O:BAG:SY"

typedef struct _OBJECT_CASE
{
    PCSTR Parent;
    PCSTR Creator;
    BOOL Container;
    PCSTR Expected;
} OBJECT_CASE;

typedef struct _FILE_CASE
{
    PCSTR Dacl;
    BOOL Directory;
    SECURITY_INFORMATION Protection;
    PCSTR Expected;
} FILE_CASE;

static GENERIC_MAPPING FileMapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };

static const OBJECT_CASE ConvertCases[] =
{
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)", FALSE, "D:AI(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;0x1200a9;;;AU)", FALSE, "D:AI(A;;WP;;;AU)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;0x1200a9;;;AU)(A;;FA;;;WD)", FALSE, "D:AI(A;;WP;;;AU)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(D;;FW;;;AU)(A;;FA;;;WD)(A;;FR;;;AU)", FALSE, "D:AI(D;;FW;;;AU)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)(D;;FW;;;AU)", FALSE, "D:PAI(A;;FA;;;WD)(A;;FR;;;AU)(D;;FW;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FR;;;AU)(A;;FA;;;WD)", FALSE, "D:AI(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;GR;;;AU)", FALSE, "D:AI(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FX;;;AN)(A;;FR;;;AU)(A;;FA;;;WD)", FALSE, "D:AI(A;;FX;;;AN)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FW;;;AU)", FALSE, "D:PAI(A;;FA;;;WD)(A;;FW;;;AU)" },
    { "D:P(A;OICI;FR;;;AU)", "D:(A;;0x1200a9;;;AU)", FALSE, "D:AI(A;;WP;;;AU)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FR;;;AU)", "D:(A;;0x1200a9;;;AU)(A;;FR;;;AN)", FALSE, "D:AI(A;;WP;;;AU)(A;;FR;;;AN)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FR;;;AU)", "D:(A;OICI;0x1200a9;;;AU)", TRUE, "D:AI(A;OICI;WP;;;AU)(A;OICIID;FR;;;AU)" },
    { "D:P(D;OICI;FW;;;AU)(A;OICI;FA;;;WD)", "D:(D;;FA;;;AU)(A;;FA;;;WD)", FALSE, "D:AI(D;;CCSWWPDTLOSDWDWO;;;AU)(D;ID;FW;;;AU)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;BU)(A;OICI;FA;;;WD)", "D:(A;;FA;;;WD)(A;;FA;;;BU)", FALSE, "D:AI(A;ID;FA;;;BU)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;GRGX;;;AU)", "D:(A;;0x1200a9;;;AU)(A;OICIIO;GRGX;;;AU)", TRUE, "D:AI(A;ID;0x1200a9;;;AU)(A;OICIIOID;GXGR;;;AU)" },
    { "D:P(A;OICI;FA;;;CO)(A;OICI;FA;;;WD)", "D:(A;;FA;;;BA)(A;OICIIO;FA;;;CO)(A;OICI;FA;;;WD)", TRUE, "D:AI(A;ID;FA;;;BA)(A;OICIIOID;FA;;;CO)(A;OICIID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;BU)", "D:P(A;;FA;;;WD)(A;;FA;;;BU)", FALSE, "D:PAI(A;;FA;;;WD)(A;;FA;;;BU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;GR;;;AN)", FALSE, "D:PAI(A;;GR;;;AN)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)(A;;GX;;;AN)", FALSE, "D:AI(A;;GX;;;AN)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)", "D:(A;;FR;;;WD)(A;;0x1f01ff;;;WD)", FALSE, "D:AI(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)", "D:(A;OICI;FA;;;WD)(A;OICIIO;GA;;;AU)", TRUE, "D:AI(A;OICIIO;GA;;;AU)(A;OICIID;FA;;;WD)" },
};

static const OBJECT_CASE CreateCases[] =
{
    { NULL, "D:(A;OICI;FA;;;WD)", TRUE, "D:AI(A;OICI;FA;;;WD)" },
    { NULL, "D:(A;OICI;GRGX;;;AU)", TRUE, "D:AI(A;;0x1200a9;;;AU)(A;OICIIO;GXGR;;;AU)" },
    { NULL, "D:(A;OICI;FA;;;CO)", TRUE, "D:AI(A;;FA;;;BA)(A;OICIIO;FA;;;CO)" },
    { NULL, "D:(A;CI;GW;;;AN)", TRUE, "D:AI(A;;FW;;;AN)(A;CIIO;GW;;;AN)" },
    { NULL, "D:(D;OICINP;GR;;;BU)", TRUE, "D:AI(D;;FR;;;BU)(D;OICINPIO;GR;;;BU)" },
    { NULL, "D:(A;OICIIO;GA;;;SY)", TRUE, "D:AI(A;OICIIO;GA;;;SY)" },
    { NULL, "D:(A;;GX;;;BU)", TRUE, "D:AI(A;;FX;;;BU)" },
    { NULL, "D:(A;OICIID;GR;;;AU)", TRUE, "D:AI" },
    { "D:(A;OICI;GR;;;AU)(A;OICI;FA;;;CO)(A;OICINP;FR;;;BU)", "D:(A;OICI;GX;;;AN)", TRUE, "D:AI(A;;FX;;;AN)(A;OICIIO;GX;;;AN)(A;ID;FR;;;AU)(A;OICIIOID;GR;;;AU)(A;ID;FA;;;BA)(A;OICIIOID;FA;;;CO)(A;ID;FR;;;BU)" },
    { NULL, "D:P(A;OICI;GR;;;AU)(A;OICIID;FR;;;BU)", TRUE, "D:PAI(A;;FR;;;AU)(A;OICIIO;GR;;;AU)(A;OICI;FR;;;BU)" },
    { NULL, "D:(A;IO;FR;;;BU)(A;NP;FR;;;AU)(A;OICINP;FA;;;WD)", TRUE, "D:AI(A;;FR;;;AU)(A;OICINP;FA;;;WD)" },
    { NULL, "D:(A;OICI;FA;;;WD)", FALSE, "D:AI(A;;FA;;;WD)" },
    { NULL, "D:(A;OICI;GRGX;;;AU)", FALSE, "D:AI(A;;0x1200a9;;;AU)" },
    { NULL, "D:(A;OICI;FA;;;CO)", FALSE, "D:AI(A;;FA;;;BA)" },
    { NULL, "D:(A;CI;GW;;;AN)", FALSE, "D:AI(A;;FW;;;AN)" },
    { NULL, "D:(D;OICINP;GR;;;BU)", FALSE, "D:AI(D;;FR;;;BU)" },
    { NULL, "D:(A;OICIIO;GA;;;SY)", FALSE, "D:AI" },
    { NULL, "D:(A;;GX;;;BU)", FALSE, "D:AI(A;;FX;;;BU)" },
    { NULL, "D:(A;OICIID;GR;;;AU)", FALSE, "D:AI" },
    { "D:(A;OICI;GR;;;AU)(A;OICI;FA;;;CO)(A;OICINP;FR;;;BU)", "D:(A;OICI;GX;;;AN)", FALSE, "D:AI(A;;FX;;;AN)(A;ID;FR;;;AU)(A;ID;FA;;;BA)(A;ID;FR;;;BU)" },
    { NULL, "D:P(A;OICI;GR;;;AU)(A;OICIID;FR;;;BU)", FALSE, "D:PAI(A;;FR;;;AU)(A;;FR;;;BU)" },
    { NULL, "D:(A;IO;FR;;;BU)(A;NP;FR;;;AU)(A;OICINP;FA;;;WD)", FALSE, "D:AI(A;;FR;;;AU)(A;;FA;;;WD)" },
};

static const FILE_CASE SetCases[] =
{
    { "D:(A;OICI;FA;;;BU)(A;;FR;;;AN)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;OICI;FA;;;BU)(A;;FR;;;AN)" },
    { "D:(A;OICI;GRGX;;;AU)(A;CI;GW;;;AN)(A;OI;GX;;;BU)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;0x1200a9;;;AU)(A;OICIIO;GXGR;;;AU)(A;;FW;;;AN)(A;CIIO;GW;;;AN)(A;;FX;;;BU)(A;OIIO;GX;;;BU)" },
    { "D:(A;OICI;FA;;;CO)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FA;;;@)(A;OICIIO;FA;;;CO)" },
    { "D:(D;OICINP;GR;;;BU)(A;OICINP;FR;;;AU)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(D;;FR;;;BU)(D;OICINPIO;GR;;;BU)(A;OICINP;FR;;;AU)" },
    { "D:(A;OICIIO;GA;;;AU)(A;IO;FR;;;BU)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;OICIIO;GA;;;AU)" },
    { "D:(A;OICIID;GR;;;AU)(A;ID;FR;;;BU)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FR;;;AU)(A;OICIIO;GR;;;AU)(A;;FR;;;BU)" },
    { "D:(A;ID;FA;;;WD)(A;;FR;;;AU)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FA;;;WD)(A;;FR;;;AU)" },
    { "D:(A;;GX;;;BU)(A;;FR;;;CO)", TRUE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FX;;;BU)(A;;FR;;;@)" },
    { "D:(A;OICI;FA;;;BU)(A;;FR;;;AN)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;OICI;FA;;;BU)(A;;FR;;;AN)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICI;GRGX;;;AU)(A;CI;GW;;;AN)(A;OI;GX;;;BU)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;0x1200a9;;;AU)(A;OICIIO;GXGR;;;AU)(A;;FW;;;AN)(A;CIIO;GW;;;AN)(A;;FX;;;BU)(A;OIIO;GX;;;BU)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICI;FA;;;CO)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FA;;;@)(A;OICIIO;FA;;;CO)(A;OICIID;FA;;;WD)" },
    { "D:(D;OICINP;GR;;;BU)(A;OICINP;FR;;;AU)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(D;;FR;;;BU)(D;OICINPIO;GR;;;BU)(A;OICINP;FR;;;AU)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICIIO;GA;;;AU)(A;IO;FR;;;BU)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;OICIIO;GA;;;AU)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICIID;GR;;;AU)(A;ID;FR;;;BU)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;OICIID;FA;;;WD)" },
    { "D:(A;ID;FA;;;WD)(A;;FR;;;AU)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FR;;;AU)(A;OICIID;FA;;;WD)" },
    { "D:(A;;GX;;;BU)(A;;FR;;;CO)", TRUE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FX;;;BU)(A;;FR;;;@)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICI;GR;;;AU)", TRUE, 0, "D:AI(A;;FR;;;AU)(A;OICIIO;GR;;;AU)(A;OICIID;FA;;;WD)" },
    { "D:(A;OICI;FA;;;BU)(A;;FR;;;AN)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FA;;;BU)(A;;FR;;;AN)" },
    { "D:(A;OICI;GRGX;;;AU)(A;CI;GW;;;AN)(A;OI;GX;;;BU)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;0x1200a9;;;AU)(A;;FW;;;AN)(A;;FX;;;BU)" },
    { "D:(A;OICI;FA;;;CO)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FA;;;@)" },
    { "D:(D;OICINP;GR;;;BU)(A;OICINP;FR;;;AU)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(D;;FR;;;BU)(A;;FR;;;AU)" },
    { "D:(A;OICIIO;GA;;;AU)(A;IO;FR;;;BU)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI" },
    { "D:(A;OICIID;GR;;;AU)(A;ID;FR;;;BU)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FR;;;AU)(A;;FR;;;BU)" },
    { "D:(A;ID;FA;;;WD)(A;;FR;;;AU)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FA;;;WD)(A;;FR;;;AU)" },
    { "D:(A;;GX;;;BU)(A;;FR;;;CO)", FALSE, PROTECTED_DACL_SECURITY_INFORMATION, "D:PAI(A;;FX;;;BU)(A;;FR;;;@)" },
    { "D:(A;OICI;FA;;;BU)(A;;FR;;;AN)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FA;;;BU)(A;;FR;;;AN)(A;ID;FA;;;WD)" },
    { "D:(A;OICI;GRGX;;;AU)(A;CI;GW;;;AN)(A;OI;GX;;;BU)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;0x1200a9;;;AU)(A;;FW;;;AN)(A;;FX;;;BU)(A;ID;FA;;;WD)" },
    { "D:(A;OICI;FA;;;CO)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FA;;;@)(A;ID;FA;;;WD)" },
    { "D:(D;OICINP;GR;;;BU)(A;OICINP;FR;;;AU)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(D;;FR;;;BU)(A;;FR;;;AU)(A;ID;FA;;;WD)" },
    { "D:(A;OICIIO;GA;;;AU)(A;IO;FR;;;BU)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;ID;FA;;;WD)" },
    { "D:(A;OICIID;GR;;;AU)(A;ID;FR;;;BU)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;ID;FA;;;WD)" },
    { "D:(A;ID;FA;;;WD)(A;;FR;;;AU)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FR;;;AU)(A;ID;FA;;;WD)" },
    { "D:(A;;GX;;;BU)(A;;FR;;;CO)", FALSE, UNPROTECTED_DACL_SECURITY_INFORMATION, "D:AI(A;;FX;;;BU)(A;;FR;;;@)(A;ID;FA;;;WD)" },
    { "D:(A;OICI;GR;;;AU)", FALSE, 0, "D:AI(A;;FR;;;AU)(A;ID;FA;;;WD)" },
};

static const OBJECT_CASE ReadCases[] =
{
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;BU)", "D:(A;;FA;;;BU)(A;;FA;;;WD)(A;;FR;;;AN)", FALSE, "D:(A;;FR;;;AN)(A;ID;FA;;;BU)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;BU)", "D:(A;;FR;;;AN)(A;;FA;;;WD)(A;;FA;;;BU)", FALSE, "D:(A;;FR;;;AN)(A;ID;FA;;;WD)(A;ID;FA;;;BU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;BU)", "D:(A;;FA;;;WD)", FALSE, "D:P(A;;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;0x1200a9;;;AU)", FALSE, "D:P(A;;FA;;;WD)(A;;0x1200a9;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;0x1200a9;;;AU)(A;;FA;;;WD)", FALSE, "D:P(A;;0x1200a9;;;AU)(A;;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(D;;FW;;;AU)(A;;FA;;;WD)(A;;FR;;;AU)", FALSE, "D:(D;;FW;;;AU)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)(D;;FW;;;AU)", FALSE, "D:P(A;;FA;;;WD)(A;;FR;;;AU)(D;;FW;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(D;;FW;;;AN)(A;;FR;;;AU)", FALSE, "D:P(A;;FA;;;WD)(D;;FW;;;AN)(A;;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)(A;;FX;;;AU)", FALSE, "D:(A;;FX;;;AU)(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)(A;;FR;;;AU)", FALSE, "D:(A;ID;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)(A;OICI;FX;;;BU)", TRUE, "D:(A;OICI;FX;;;BU)(A;OICIID;FA;;;WD)(A;OICIID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;OICI;FA;;;WD)(A;;FR;;;AU)", TRUE, "D:P(A;OICI;FA;;;WD)(A;;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;OICI;FA;;;WD)(A;OICI;0x1200a9;;;AU)", TRUE, "D:P(A;OICI;FA;;;WD)(A;OICI;0x1200a9;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;OICI;FR;;;AU)(A;OICIIO;FA;;;WD)", TRUE, "D:P(A;;FA;;;WD)(A;OICI;FR;;;AU)(A;OICIIO;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:", FALSE, "D:P" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FA;;;WD)(A;ID;FR;;;AU)", FALSE, "D:(A;;FA;;;WD)(A;ID;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(A;;FA;;;WD)(D;;FW;;;AN)", FALSE, "D:P(A;;FA;;;WD)(D;;FW;;;AN)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FW;;;AN)(A;;FA;;;WD)", FALSE, "D:(D;ID;FW;;;AN)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICIIO;GRGX;;;AU)", "D:(A;OICI;FA;;;WD)(A;;0x1200a9;;;AU)(A;OICIIO;GRGX;;;AU)", TRUE, "D:(A;OICIID;FA;;;WD)(A;ID;0x1200a9;;;AU)(A;OICIIOID;GXGR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICIIO;GRGX;;;AU)", "D:(A;;0x1200a9;;;AU)(A;;FA;;;WD)", FALSE, "D:(A;ID;0x1200a9;;;AU)(A;ID;FA;;;WD)" },
    { "D:P(A;;FA;;;WD)", "D:(A;;FA;;;WD)", FALSE, "D:(A;;FA;;;WD)" },
    { "D:P(A;;FA;;;WD)(A;CI;FR;;;AU)", "D:(A;;FA;;;WD)(A;;FR;;;AU)", FALSE, "D:(A;;FA;;;WD)(A;;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(A;;FX;;;BU)(D;;FW;;;AN)(A;;FA;;;WD)", FALSE, "D:P(A;;FX;;;BU)(D;;FW;;;AN)(A;;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FW;;;AN)(A;;FA;;;WD)(A;;FX;;;BU)", FALSE, "D:P(D;;FW;;;AN)(A;;FA;;;WD)(A;;FX;;;BU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)(D;OICIIO;FW;;;AN)", TRUE, "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)(D;OICIIO;FW;;;AN)" },
    { NULL, "D:(A;;FA;;;WD)", FALSE, "D:(A;;FA;;;WD)" },
    { "D:P(A;;FA;;;WD)", "D:(A;;FA;;;WD)(D;;FW;;;AN)", FALSE, "D:(A;;FA;;;WD)(D;;FW;;;AN)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;AU)", "D:(A;;FX;;;AN)(D;;FW;;;AN)(A;;FA;;;WD)(A;;FR;;;AU)", FALSE, "D:P(A;;FX;;;AN)(D;;FW;;;AN)(A;;FA;;;WD)(A;;FR;;;AU)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;@)(A;OICIIO;GA;;;CO)", NULL, TRUE, "D:(A;;FA;;;@)(A;OICIID;FA;;;WD)(A;OICIID;FA;;;@)(A;OICIIOID;GA;;;CO)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;@)(A;OICIIO;GA;;;CO)", NULL, FALSE, "D:(A;ID;FA;;;WD)(A;ID;FA;;;@)" },
    { "D:P(A;OICIIO;GA;;;CO)(A;OICI;FA;;;@)(A;OICI;FA;;;WD)", NULL, TRUE, "D:P(A;;FA;;;@)(A;OICIIO;GA;;;CO)(A;OICI;FA;;;@)(A;OICI;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;@)", "D:(A;;FA;;;WD)(A;;FA;;;@)(A;;FA;;;@)", FALSE, "D:(A;ID;FA;;;WD)(A;ID;FA;;;@)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;WD)", "D:(A;;FA;;;WD)", FALSE, "D:(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OI;FA;;;WD)", "D:(A;OICI;FA;;;WD)", TRUE, "D:(A;OICIID;FA;;;WD)" },
    { "D:P(A;OI;FA;;;WD)(A;OICI;FA;;;WD)", NULL, TRUE, "D:(A;OIIOID;FA;;;WD)(A;OICIID;FA;;;WD)" },
    { "D:P(A;CI;FA;;;WD)(A;OICI;FA;;;WD)", NULL, TRUE, "D:P(A;CI;FA;;;WD)(A;OICI;FA;;;WD)" },
    { "D:P(A;OICI;FR;;;WD)(A;OICI;FA;;;WD)", NULL, TRUE, "D:(A;OICIID;FR;;;WD)(A;OICIID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FR;;;WD)", NULL, TRUE, "D:(A;OICI;FR;;;WD)(A;OICIID;FA;;;WD)" },
    { "D:P(A;OICI;FR;;;WD)(A;OICI;FA;;;WD)", NULL, FALSE, "D:(A;ID;FR;;;WD)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FW;;;AU)(A;OICI;FR;;;AU)(A;OICI;FA;;;WD)", NULL, FALSE, "D:(A;ID;FW;;;AU)(A;ID;FR;;;AU)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(A;OICI;FX;;;@)(A;OICIIO;GA;;;CO)", NULL, TRUE, "D:(A;OICIID;FA;;;WD)(A;OICIID;FX;;;@)(A;ID;FA;;;@)(A;OICIIOID;GA;;;CO)" },
    { "D:P(A;OICINP;FA;;;WD)(A;OICI;FA;;;WD)", NULL, TRUE, "D:P(A;;FA;;;WD)(A;OICI;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FW;;;AN)(A;;FX;;;BU)(A;;FA;;;WD)", FALSE, "D:P(D;;FW;;;AN)(A;;FX;;;BU)(A;;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FX;;;BU)(D;;FW;;;AN)(A;;FA;;;WD)", FALSE, "D:(D;;FX;;;BU)(D;ID;FW;;;AN)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FW;;;AN)(D;;FX;;;BU)(A;;FA;;;WD)", FALSE, "D:(D;;FX;;;BU)(D;ID;FW;;;AN)(A;ID;FA;;;WD)" },
    { "D:P(A;OICI;FA;;;WD)(D;OICI;FW;;;AN)", "D:(D;;FW;;;AN)(A;;FA;;;WD)(D;;FX;;;BU)", FALSE, "D:P(D;;FW;;;AN)(A;;FA;;;WD)(D;;FX;;;BU)" },
};

static CHAR OwnerSid[192];

static void SubstituteText(PSTR Target, SIZE_T Size, PCSTR Source, PCSTR Old, PCSTR New)
{
    PCSTR Found;

    Target[0] = 0;
    while ((Found = strstr(Source, Old)))
    {
        StringCchCatNA(Target, Size, Source, Found - Source);
        StringCchCatA(Target, Size, New);
        Source = Found + strlen(Old);
    }
    StringCchCatA(Target, Size, Source);
}

static PSECURITY_DESCRIPTOR FromText(PCSTR Prefix, PCSTR Text)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    CHAR Source[512], Buffer[1024];
    BOOL Ret;

    StringCchPrintfA(Source, _countof(Source), "%s%s", Prefix, Text);
    SubstituteText(Buffer, _countof(Buffer), Source, "@", OwnerSid);
    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorA(Buffer, SDDL_REVISION_1, &Descriptor, NULL);
    ok(Ret, "%s: error %lu\n", Buffer, GetLastError());
    return Descriptor;
}

static BOOL QueryOwnerSid(void)
{
    BYTE Buffer[sizeof(TOKEN_OWNER) + SECURITY_MAX_SID_SIZE];
    SECURITY_DESCRIPTOR Descriptor;
    PSTR Text = NULL;
    HANDLE Token;
    DWORD Length;
    BOOL Ret;

    Ret = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    Ret = GetTokenInformation(Token, TokenOwner, Buffer, sizeof(Buffer), &Length);
    ok(Ret, "error %lu\n", GetLastError());
    CloseHandle(Token);
    if (!Ret)
        return FALSE;
    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorOwner(&Descriptor, ((PTOKEN_OWNER)Buffer)->Owner, FALSE);
    Ret = ConvertSecurityDescriptorToStringSecurityDescriptorA(&Descriptor, SDDL_REVISION_1, OWNER_SECURITY_INFORMATION,
                                                               &Text, NULL);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    StringCchCopyA(OwnerSid, _countof(OwnerSid), Text + 2);
    LocalFree(Text);
    return TRUE;
}

static void CheckDacl(PSECURITY_DESCRIPTOR Descriptor, BOOL ReplaceOwner, PCSTR Expected, PCSTR Name)
{
    CHAR Buffer[1024], Old[256];
    PSTR Text = NULL;
    BOOL Ret;

    Ret = ConvertSecurityDescriptorToStringSecurityDescriptorA(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                                               &Text, NULL);
    ok(Ret, "%s: error %lu\n", Name, GetLastError());
    if (!Ret)
        return;
    StringCchPrintfA(Old, _countof(Old), ";;;%s)", OwnerSid);
    SubstituteText(Buffer, _countof(Buffer), Text, ReplaceOwner ? Old : ";;;@)", ";;;@)");
    ok(!strcmp(Buffer, Expected), "%s: %s, expected %s\n", Name, Buffer, Expected);
    LocalFree(Text);
}

static void Test_Convert(void)
{
    PSECURITY_DESCRIPTOR Parent, Current, Result;
    CHAR Name[64];
    ULONG i;
    BOOL Ret;

    for (i = 0; i < _countof(ConvertCases); i++)
    {
        const OBJECT_CASE *Case = &ConvertCases[i];

        StringCchPrintfA(Name, _countof(Name), "convert %lu", i);
        Parent = FromText(OWNER_GROUP, Case->Parent);
        Current = FromText(OWNER_GROUP, Case->Creator);
        Result = NULL;
        Ret = ConvertToAutoInheritPrivateObjectSecurity(Parent, Current, &Result, NULL, (BOOLEAN)Case->Container, &FileMapping);
        ok(Ret, "%s: error %lu\n", Name, GetLastError());
        if (Ret)
        {
            CheckDacl(Result, FALSE, Case->Expected, Name);
            DestroyPrivateObjectSecurity(&Result);
        }
        LocalFree(Parent);
        LocalFree(Current);
    }
}

static void Test_Create(void)
{
    PSECURITY_DESCRIPTOR Parent, Creator, Result;
    CHAR Name[64];
    ULONG i;
    BOOL Ret;

    for (i = 0; i < _countof(CreateCases); i++)
    {
        const OBJECT_CASE *Case = &CreateCases[i];

        StringCchPrintfA(Name, _countof(Name), "create %lu", i);
        Parent = Case->Parent ? FromText(OWNER_GROUP, Case->Parent) : NULL;
        Creator = FromText(OWNER_GROUP, Case->Creator);
        Result = NULL;
        Ret = CreatePrivateObjectSecurityEx(Parent, Creator, &Result, NULL, Case->Container,
                                            SEF_DACL_AUTO_INHERIT | SEF_AVOID_OWNER_CHECK | SEF_AVOID_PRIVILEGE_CHECK |
                                            SEF_AVOID_OWNER_RESTRICTION, NULL, &FileMapping);
        ok(Ret, "%s: error %lu\n", Name, GetLastError());
        if (Ret)
        {
            CheckDacl(Result, FALSE, Case->Expected, Name);
            DestroyPrivateObjectSecurity(&Result);
        }
        LocalFree(Parent);
        LocalFree(Creator);
    }
}

static void Test_ReadFile(void)
{
    CHAR Base[MAX_PATH], Path[MAX_PATH], Name[64];
    PSECURITY_DESCRIPTOR Descriptor;
    HANDLE File;
    DWORD Error;
    ULONG i;

    GetTempPathA(_countof(Base), Base);
    StringCchPrintfA(Base + strlen(Base), _countof(Base) - strlen(Base), "secread%lu", GetCurrentProcessId());
    StringCchPrintfA(Path, _countof(Path), "%s\\child", Base);
    for (i = 0; i < _countof(ReadCases); i++)
    {
        const OBJECT_CASE *Case = &ReadCases[i];

        StringCchPrintfA(Name, _countof(Name), "read %lu", i);
        ok(CreateDirectoryA(Base, NULL), "%s: error %lu\n", Name, GetLastError());
        if (Case->Parent)
        {
            Descriptor = FromText("", Case->Parent);
            ok(SetFileSecurityA(Base, DACL_SECURITY_INFORMATION, Descriptor), "%s: error %lu\n", Name, GetLastError());
            LocalFree(Descriptor);
        }
        else
        {
            SECURITY_DESCRIPTOR NullDacl;

            InitializeSecurityDescriptor(&NullDacl, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&NullDacl, TRUE, NULL, FALSE);
            ok(SetFileSecurityA(Base, DACL_SECURITY_INFORMATION, &NullDacl), "%s: error %lu\n", Name, GetLastError());
        }
        if (Case->Container)
        {
            ok(CreateDirectoryA(Path, NULL), "%s: error %lu\n", Name, GetLastError());
        }
        else
        {
            File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
            ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Name, GetLastError());
            CloseHandle(File);
        }
        if (Case->Creator)
        {
            Descriptor = FromText("", Case->Creator);
            ok(SetFileSecurityA(Path, DACL_SECURITY_INFORMATION, Descriptor), "%s: error %lu\n", Name, GetLastError());
            LocalFree(Descriptor);
        }

        Error = GetNamedSecurityInfoA(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &Descriptor);
        ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            CheckDacl(Descriptor, TRUE, Case->Expected, Name);
            LocalFree(Descriptor);
        }

        if (Case->Container)
            RemoveDirectoryA(Path);
        else
            DeleteFileA(Path);
        ok(RemoveDirectoryA(Base), "%s: error %lu\n", Name, GetLastError());
    }
}

static void Test_SetFile(void)
{
    WCHAR Base[MAX_PATH], Path[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    PSECURITY_DESCRIPTOR Descriptor;
    CHAR Name[64];
    BOOL Present, Defaulted, Ret;
    HANDLE File;
    DWORD Error;
    PACL Dacl;
    ULONG i;

    GetTempPathW(_countof(Base), Base);
    StringCchPrintfW(Base + wcslen(Base), _countof(Base) - wcslen(Base), L"secinh%lu", GetCurrentProcessId());
    Attributes.lpSecurityDescriptor = FromText("", "D:P(A;OICI;FA;;;WD)");
    Ret = CreateDirectoryW(Base, &Attributes);
    ok(Ret, "error %lu\n", GetLastError());
    LocalFree(Attributes.lpSecurityDescriptor);
    if (!Ret)
        return;

    for (i = 0; i < _countof(SetCases); i++)
    {
        const FILE_CASE *Case = &SetCases[i];

        StringCchPrintfA(Name, _countof(Name), "set %lu", i);
        StringCchPrintfW(Path, _countof(Path), L"%s\\%lu", Base, i);
        if (Case->Directory)
        {
            ok(CreateDirectoryW(Path, NULL), "%s: error %lu\n", Name, GetLastError());
        }
        else
        {
            File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
            ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Name, GetLastError());
            CloseHandle(File);
        }

        Descriptor = FromText("", Case->Dacl);
        GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted);
        Error = SetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | Case->Protection,
                                      NULL, NULL, Dacl, NULL);
        ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Name, Error);
        if (Case->Protection == PROTECTED_DACL_SECURITY_INFORMATION)
        {
            Error = SetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, Dacl, NULL);
            ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Name, Error);
        }
        LocalFree(Descriptor);

        Error = GetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &Descriptor);
        ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            CheckDacl(Descriptor, TRUE, Case->Expected, Name);
            LocalFree(Descriptor);
        }

        if (Case->Directory)
            RemoveDirectoryW(Path);
        else
            DeleteFileW(Path);
    }
    RemoveDirectoryW(Base);
}

START_TEST(SecurityInheritance)
{
    if (!QueryOwnerSid())
        return;
    Test_Convert();
    Test_Create();
    Test_ReadFile();
    Test_SetFile();
}
