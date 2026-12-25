/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the system texts of the event log errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winerror.h>

static const struct
{
    DWORD Code;
    PCWSTR Text;
} Messages[] =
{
    { ERROR_EVT_INVALID_CHANNEL_PATH, L"The specified channel path is invalid." },
    { ERROR_EVT_INVALID_QUERY, L"The specified query is invalid." },
    { ERROR_EVT_PUBLISHER_METADATA_NOT_FOUND, L"The publisher metadata cannot be found in the resource." },
    { ERROR_EVT_EVENT_TEMPLATE_NOT_FOUND, L"The template for an event definition cannot be found in the resource (error = %1)." },
    { ERROR_EVT_INVALID_PUBLISHER_NAME, L"The specified publisher name is invalid." },
    { ERROR_EVT_INVALID_EVENT_DATA, L"The event data raised by the publisher is not compatible with the event template definition in the publisher's manifest." },
    { ERROR_EVT_CHANNEL_NOT_FOUND, L"The specified channel could not be found." },
    { ERROR_EVT_MALFORMED_XML_TEXT, L"The specified XML text was not well-formed. See Extended Error for more details." },
    { ERROR_EVT_SUBSCRIPTION_TO_DIRECT_CHANNEL, L"The events for a direct channel go directly to a log file and cannot be subscribed to." },
    { ERROR_EVT_CONFIGURATION_ERROR, L"Configuration error." },
    { ERROR_EVT_QUERY_RESULT_STALE, L"The query result is stale or invalid and must be recreated. This may be due to the log being cleared or rolling over after the query result was created." },
    { ERROR_EVT_QUERY_RESULT_INVALID_POSITION, L"The query result is currently at an invalid position." },
    { ERROR_EVT_NON_VALIDATING_MSXML, L"Registered MSXML doesn't support validation." },
    { ERROR_EVT_FILTER_ALREADYSCOPED, L"An expression can only be followed by a change-of-scope operation if the expression evaluates to a node set and is not already part of another change-of-scope operation." },
    { ERROR_EVT_FILTER_NOTELTSET, L"Cannot perform a step operation from a term that does not represent an element set." },
    { ERROR_EVT_FILTER_INVARG, L"Left-hand side arguments to binary operators must be either attributes, nodes or variables. Right-hand side arguments must be constants." },
    { ERROR_EVT_FILTER_INVTEST, L"A step operation must involve a node test or, in the case of a predicate, an algebraic expression against which to test each node in the preceeding node set." },
    { ERROR_EVT_FILTER_INVTYPE, L"This data type is currently unsupported." },
    { ERROR_EVT_FILTER_PARSEERR, L"A syntax error occurred at position %1!d!" },
    { ERROR_EVT_FILTER_UNSUPPORTEDOP, L"This operator is unsupported by this implementation of the filter." },
    { ERROR_EVT_FILTER_UNEXPECTEDTOKEN, L"An unexpected token was encountered." },
    { ERROR_EVT_INVALID_OPERATION_OVER_ENABLED_DIRECT_CHANNEL, L"The requested operation cannot be performed over an enabled direct channel. The channel must first be disabled." },
    { ERROR_EVT_INVALID_CHANNEL_PROPERTY_VALUE, L"Channel property %1 contains an invalid value. The value has an invalid type, is outside of its valid range, cannot be changed, or is not supported by this type of channel." },
    { ERROR_EVT_INVALID_PUBLISHER_PROPERTY_VALUE, L"Publisher property %1 contains an invalid value. The value has an invalid type, is outside of its valid range, cannot be changed, or is not supported by this type of publisher." },
    { ERROR_EVT_CHANNEL_CANNOT_ACTIVATE, L"The channel failed to activate." },
    { ERROR_EVT_FILTER_TOO_COMPLEX, L"The XPath expression exceeded the supported complexity. Simplify the expression or split it into multiple expressions." },
    { ERROR_EVT_MESSAGE_NOT_FOUND, L"The message resource is present but the message was not found in the message table." },
    { ERROR_EVT_MESSAGE_ID_NOT_FOUND, L"The message ID for the desired message could not be found." },
    { ERROR_EVT_UNRESOLVED_VALUE_INSERT, L"The substitution string for insert index (%1) could not be found." },
    { ERROR_EVT_UNRESOLVED_PARAMETER_INSERT, L"The description string for parameter reference (%1) could not be found." },
    { ERROR_EVT_MAX_INSERTS_REACHED, L"The maximum number of replacements has been reached." },
    { ERROR_EVT_EVENT_DEFINITION_NOT_FOUND, L"The event definition could not be found for event ID (%1)." },
    { ERROR_EVT_MESSAGE_LOCALE_NOT_FOUND, L"The locale specific resource for the desired message is not present." },
    { ERROR_EVT_VERSION_TOO_OLD, L"The resource is too old and is not supported." },
    { ERROR_EVT_VERSION_TOO_NEW, L"The resource is too new and is not supported." },
    { ERROR_EVT_CANNOT_OPEN_CHANNEL_OF_QUERY, L"The channel at index %1!d! of the query can't be opened." },
    { ERROR_EVT_PUBLISHER_DISABLED, L"The publisher has been disabled and its resource is not available. This usually occurs when the publisher is in the process of being uninstalled or upgraded." },
    { ERROR_EVT_FILTER_OUT_OF_RANGE, L"Attempted to create a numeric type that is outside of its valid range." },
};

START_TEST(EventLogMessages)
{
    const DWORD Flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    WCHAR Text[512];
    DWORD Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Messages); i++)
    {
        Text[0] = UNICODE_NULL;
        Length = FormatMessageW(Flags, NULL, Messages[i].Code, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), Text,
                                ARRAYSIZE(Text), NULL);
        ok(Length == wcslen(Messages[i].Text) + 2, "%lu: length %lu\n", Messages[i].Code, Length);
        ok(wcsncmp(Text, Messages[i].Text, wcslen(Messages[i].Text)) == 0, "%lu: got %ls\n", Messages[i].Code, Text);
    }
    Length = FormatMessageW(Flags, NULL, 15006, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), Text, ARRAYSIZE(Text), NULL);
    ok(Length == 0 && GetLastError() == ERROR_MR_MID_NOT_FOUND, "Got %lu, error %lu\n", Length, GetLastError());
}
