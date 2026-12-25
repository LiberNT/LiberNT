/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Texts of the WMI status codes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "ole2.h"
#include "wbemcli.h"

#include "wmiutils_private.h"

typedef struct _WMI_STATUS_TEXT
{
    DWORD Status;
    const WCHAR *Text;
} WMI_STATUS_TEXT;

/* TODO: texts of the MOF compiler, 0x80044001 and up */
static const WMI_STATUS_TEXT StatusTexts[] =
{
    { 0x00040001, L"Already exists" },
    { 0x00040002, L"Reset to default" },
    { 0x00040003, L"Different" },
    { 0x00040004, L"Timed out" },
    { 0x00040005, L"No more data" },
    { 0x00040006, L"Operation cancelled" },
    { 0x00040007, L"Operation Pending" },
    { 0x00040008, L"Duplicate objects" },
    { 0x00040009, L"Access Denied" },
    { 0x00040010, L"Partial Results" },
    { 0x80041001, L"Generic failure" },
    { 0x80041002, L"Not found" },
    { 0x80041003, L"Access denied" },
    { 0x80041004, L"Provider failure" },
    { 0x80041005, L"Type mismatch" },
    { 0x80041006, L"Out of memory" },
    { 0x80041007, L"Invalid context" },
    { 0x80041008, L"Invalid parameter" },
    { 0x80041009, L"Not available" },
    { 0x8004100a, L"Critical error" },
    { 0x8004100b, L"Invalid stream" },
    { 0x8004100c, L"Not supported" },
    { 0x8004100d, L"Invalid superclass" },
    { 0x8004100e, L"Invalid namespace" },
    { 0x8004100f, L"Invalid object" },
    { 0x80041010, L"Invalid class" },
    { 0x80041011, L"Provider not found" },
    { 0x80041012, L"Invalid provider registration" },
    { 0x80041013, L"Provider load failure" },
    { 0x80041014, L"Initialization failure" },
    { 0x80041015, L"Transport failure" },
    { 0x80041016, L"Invalid operation" },
    { 0x80041017, L"Invalid query" },
    { 0x80041018, L"Invalid query type" },
    { 0x80041019, L"Object or property already exists" },
    { 0x8004101a, L"Override not allowed" },
    { 0x8004101b, L"Propagated qualifier" },
    { 0x8004101c, L"Propagated property" },
    { 0x8004101d, L"Unexpected error" },
    { 0x8004101e, L"Illegal operation" },
    { 0x8004101f, L"Property can not be key" },
    { 0x80041020, L"Incomplete class" },
    { 0x80041021, L"Invalid syntax" },
    { 0x80041022, L"Non-decorated object" },
    { 0x80041023, L"Attempt to modify read-only object or property failed" },
    { 0x80041024, L"Provider is not capable of the attempted operation" },
    { 0x80041025, L"Class has children" },
    { 0x80041026, L"Class has instances" },
    { 0x80041027, L"Query not implemented" },
    { 0x80041028, L"Illegal null value" },
    { 0x80041029, L"Invalid qualifier type" },
    { 0x8004102a, L"Invalid property type" },
    { 0x8004102b, L"Value out of range" },
    { 0x8004102c, L"Cannot be singleton" },
    { 0x8004102d, L"Invalid CimType" },
    { 0x8004102e, L"Invalid method" },
    { 0x8004102f, L"Invalid method Parameter(s)" },
    { 0x80041030, L"System property" },
    { 0x80041031, L"Invalid property" },
    { 0x80041032, L"Call cancelled" },
    { 0x80041033, L"Shutting down" },
    { 0x80041034, L"Propagated method" },
    { 0x80041035, L"Unsupported parameter" },
    { 0x80041036, L"Missing parameter id." },
    { 0x80041037, L"Invalid parameter id." },
    { 0x80041038, L"Non-consecutive parameter ids." },
    { 0x80041039, L"Return Value has a parameter id." },
    { 0x8004103a, L"Invalid object path" },
    { 0x8004103b, L"Out of disk space" },
    { 0x8004103c, L"The supplied buffer was too small" },
    { 0x8004103d, L"Provider does not support put extensions" },
    { 0x8004103e, L"The marshaling packet identifies an unknown object." },
    { 0x8004103f, L"The marshaling packet type is unknown." },
    { 0x80041040, L"Marshaling packet version mismatch." },
    { 0x80041041, L"Marshaling packet signature is invalid." },
    { 0x80041042, L"Invalid qualifier." },
    { 0x80041043, L"Invalid Duplicate Parameter." },
    { 0x80041044, L"Server buffers are full and data cannot be accepted" },
    { 0x80041045, L"Server buffers are full and data cannot be accepted" },
    { 0x80041046, L"Invalid flavor" },
    { 0x80041047, L"Class derivation caused circular reference." },
    { 0x80041048, L"Unsupported class update." },
    { 0x80041049, L"Cannot change class key inheritance." },
    { 0x80041050, L"Cannot change class index inheritance." },
    { 0x80041051, L"Class object already contains the maximum number of properties." },
    { 0x80041052, L"A property was redefined with a conflicting type in a derived class." },
    { 0x80041053, L"A non-overrideable qualifier was overridden in a derived class." },
    { 0x80041054, L"A method was redeclared with a conflicting signature in a derived class." },
    { 0x80041055, L"This method is not implemented in any class" },
    { 0x80041056, L"This method is disabled for this class" },
    { 0x80041057, L"The refresher is busy" },
    { 0x80041058, L"Unparsable query." },
    { 0x80041059, L"Class is not an event class." },
    { 0x8004105a, L"'BY' cannot be used without 'GROUP WITHIN'." },
    { 0x8004105b, L"Aggregation on all properties is not supported." },
    { 0x8004105c, L"'Dot' notation cannot be used on a property that is not an embedded object." },
    { 0x8004105d, L"Aggregation on a property that is an embedded object is not supported." },
    { 0x8004105f, L"Intrinsic event provider registration uses illegal query." },
    { 0x80041060, L"A backup or restore was requested while WinMgmt is already running." },
    { 0x80041061, L"Event queue overflowed." },
    { 0x80041062, L"Privilege not held." },
    { 0x80041063, L"This operator is not valid for this property type." },
    { 0x80041064, L"User credentials cannot be used for local connections" },
    { 0x80041065, L"A class cannot be abstract if its superclass is not also abstract" },
    { 0x80041066, L"An amended object cannot be put unless WBEM_FLAG_USE_AMENDED_QUALIFIERS is specified" },
    { 0x80041067, L"The client was not retrieving objects quickly enough from an enumeration" },
    { 0x80041068, L"Null security descriptor used" },
    { 0x80041069, L"Operation times out" },
    { 0x8004106a, L"Invalid association" },
    { 0x8004106b, L"Ambiguous operation" },
    { 0x8004106c, L"Quota violation" },
    { 0x8004106d, L"Transaction conflict" },
    { 0x8004106e, L"Transaction forced rollback" },
    { 0x8004106f, L"Unsupported locale" },
    { 0x80041070, L"Handle out of date" },
    { 0x80041071, L"Connection failed" },
    { 0x80041072, L"Invalid handle request" },
    { 0x80041073, L"Property name too wide" },
    { 0x80041074, L"Class name too wide" },
    { 0x80041075, L"Method name too wide" },
    { 0x80041076, L"Qualifier name too wide" },
    { 0x80041077, L"Rerun command" },
    { 0x80041078, L"Database version mismatch" },
    { 0x80041079, L"Veto delete" },
    { 0x8004107a, L"Veto put" },
    { 0x80041080, L"The specified locale id was not valid for the operation." },
    { 0x80041081, L"Provider suspended" },
    { 0x80041082, L"The object must be committed and retrieved again before the requested operation can succeed" },
    { 0x80041083, L"Schema required to complete the operation is not available" },
    { 0x80041084, L"Provider already registered" },
    { 0x80041085, L"Provider not registered" },
    { 0x80041086, L"Fatal transport error, other transport will not be tried" },
    { 0x80041087,
      L"Client connection to WINMGMT needs to be encrypted for this operation. "
      L"Please adjust your IWbemServices proxy security settings and retry." },
    { 0x80041088, L"A provider failed to report results within the specified timeout." },
    { 0x80041089, L"Attempt to put an instance with no defined key." },
    { 0x80042001, L"Provider registration overlaps with system event domain" },
    { 0x80042002, L"'WITHIN' clause must be used in this query due to lack of event providers" },
    { 0x80042003,
      L"This computer does not have the necessary domain permissions to support the security functions relating to the "
      L"created "
      L"subscription instance.  Contact the Domain Administrator to get this computer added "
      L"to the Windows Authorization Access Group. " }
};

static const WCHAR *
WmiFindStatusText(DWORD Status)
{
    ULONG First = 0, Last = ARRAYSIZE(StatusTexts);

    while (First < Last)
    {
        ULONG Middle = First + (Last - First) / 2;

        if (StatusTexts[Middle].Status == Status)
            return StatusTexts[Middle].Text;
        if (StatusTexts[Middle].Status < Status)
            First = Middle + 1;
        else
            Last = Middle;
    }
    return NULL;
}

static HRESULT
WmiCheckTextRequest(LCID Locale, LONG Flags, BSTR *Text)
{
    if (!Text)
        return WBEM_E_INVALID_PARAMETER;
    *Text = NULL;
    if (Locale || (Flags & ~WBEMSTATUS_FORMAT_NO_NEWLINE))
        return WBEM_E_INVALID_PARAMETER;
    return WBEM_S_NO_ERROR;
}

static HRESULT
WmiFormatText(const WCHAR *Source, LONG Flags, BSTR *Text)
{
    const WCHAR *End = (Flags & WBEMSTATUS_FORMAT_NO_NEWLINE) ? L" " : L"\r\n";
    ULONG Length = lstrlenW(Source);

    *Text = SysAllocStringLen(NULL, Length + lstrlenW(End));
    if (!*Text)
        return WBEM_E_OUT_OF_MEMORY;
    lstrcpyW(*Text, Source);
    lstrcpyW(*Text + Length, End);
    return WBEM_S_NO_ERROR;
}

HRESULT
WmiStatusText(HRESULT Status, LCID Locale, LONG Flags, BSTR *Text)
{
    const WCHAR *Known;
    WCHAR *System;
    ULONG Length;
    HRESULT hr;

    hr = WmiCheckTextRequest(Locale, Flags, Text);
    if (FAILED(hr))
        return hr;
    Known = WmiFindStatusText(Status);
    if (Known)
        return WmiFormatText(Known, Flags, Text);
    Length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                            NULL, Status, 0, (WCHAR *)&System, 0, NULL);
    if (!Length)
        return WBEM_E_FAILED;
    while (Length && (System[Length - 1] == '\r' || System[Length - 1] == '\n'))
        System[--Length] = 0;
    hr = WmiFormatText(System, Flags, Text);
    LocalFree(System);
    return hr;
}

HRESULT
WmiFacilityText(HRESULT Status, LCID Locale, LONG Flags, BSTR *Text)
{
    const WCHAR *Name = L"<Null>";
    HRESULT hr;

    hr = WmiCheckTextRequest(Locale, Flags, Text);
    if (FAILED(hr))
        return hr;
    if (WmiFindStatusText(Status))
        Name = L"WMI";
    else if (HRESULT_FACILITY(Status) == FACILITY_ITF)
        Name = L"Interface";
    else if (HRESULT_FACILITY(Status) == FACILITY_WIN32)
        Name = L"Win32";
    *Text = SysAllocString(Name);
    return *Text ? WBEM_S_NO_ERROR : WBEM_E_OUT_OF_MEMORY;
}
