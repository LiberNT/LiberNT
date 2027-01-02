/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Text form of IPv4, IPv6 and Ethernet addresses, synced to Wine-11.14
 * COPYRIGHT:   Copyright 1996-1998 Marcus Meissner
 *              Copyright 2000 Alexandre Julliard
 *              Copyright 2003 Thomas Mertes
 *              Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define ARRAY_SIZE(x) RTL_NUMBER_OF(x)
#define htons(x) RtlUshortByteSwap(x)
#define ntohs(x) RtlUshortByteSwap(x)

static const signed char hex_table[] =
{
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 0x00-0x0F */
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 0x10-0x1F */
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 0x20-0x2F */
     0,  1,  2,  3,  4,  5,  6,  7,  8,  9, -1, -1, -1, -1, -1, -1, /* 0x30-0x3F */
    -1, 10, 11, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 0x40-0x4F */
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, /* 0x50-0x5F */
    -1, 10, 11, 12, 13, 14, 15                                      /* 0x60-0x66 */
};

static int hex_digit(WCHAR c)
{
    return c < ARRAY_SIZE(hex_table) ? hex_table[c] : -1;
}

static BOOL parse_ipv4_component(const WCHAR **str, BOOL strict, ULONG *value)
{
    int base = 10, d;
    WCHAR c;
    ULONG cur_value, prev_value = 0;
    BOOL success = FALSE;

    if ((*str)[0] == '0')
    {
        if ((*str)[1] == 'x' || (*str)[1] == 'X')
        {
            *str += 2;
            if (strict) return FALSE;
            base = 16;
        }
        else if ((*str)[1] >= '0' && (*str)[1] <= '9')
        {
            *str += 1;
            if (strict) return FALSE;
            base = 8;
        }
    }

    for (cur_value = 0; **str; *str += 1)
    {
        c = **str;
        if (c >= ARRAY_SIZE(hex_table)) break;
        d = hex_table[c];
        if (d == -1 || d >= base) break;
        cur_value = cur_value * base + d;
        success = TRUE;
        if (cur_value < prev_value) return FALSE; /* overflow */
        prev_value = cur_value;
    }

    if (success) *value = cur_value;
    return success;
}

/* With need_digit, "00" is a port and "0" is not: a radix prefix alone is no number. */
static BOOL parse_port(const WCHAR **str, BOOL need_digit, ULONG *value)
{
    const WCHAR *start;
    ULONG port = 0;
    int base = 10, d;

    if (**str == '0')
    {
        *str += 1;
        base = 8;
        if (**str == 'x' || **str == 'X')
        {
            *str += 1;
            base = 16;
        }
    }

    for (start = *str; (d = hex_digit(**str)) != -1 && d < base; *str += 1)
    {
        port = port * base + d;
        if (port > 0xFFFF) return FALSE;
    }

    if (need_digit && *str == start) return FALSE;
    *value = port;
    return TRUE;
}

static NTSTATUS ipv4_string_to_address(const WCHAR *str, BOOL strict,
                                       const WCHAR **terminator, IN_ADDR *address, USHORT *port)
{
    ULONG fields[4];
    int n = 0;

    for (;;)
    {
        const WCHAR *start = str;

        if (!parse_ipv4_component(&str, strict, &fields[n]))
        {
            if ((!strict || str == start) && n < 3 && *str == '.') str++;
            goto error;
        }
        n++;
        if (*str != '.')
            break;
        if (n == 4)
            goto error;
        str++;
    }

    if (strict && n < 4)
        goto error;

    switch (n)
    {
        case 4:
            if (fields[0] > 0xFF || fields[1] > 0xFF || fields[2] > 0xFF || fields[3] > 0xFF)
                goto error;
            address->S_un.S_un_b.s_b1 = fields[0];
            address->S_un.S_un_b.s_b2 = fields[1];
            address->S_un.S_un_b.s_b3 = fields[2];
            address->S_un.S_un_b.s_b4 = fields[3];
            break;
        case 3:
            if (fields[0] > 0xFF || fields[1] > 0xFF || fields[2] > 0xFFFF)
                goto error;
            address->S_un.S_un_b.s_b1 = fields[0];
            address->S_un.S_un_b.s_b2 = fields[1];
            address->S_un.S_un_b.s_b3 = (fields[2] & 0xFF00) >> 8;
            address->S_un.S_un_b.s_b4 = (fields[2] & 0x00FF);
            break;
        case 2:
            if (fields[0] > 0xFF || fields[1] > 0xFFFFFF)
                goto error;
            address->S_un.S_un_b.s_b1 = fields[0];
            address->S_un.S_un_b.s_b2 = (fields[1] & 0xFF0000) >> 16;
            address->S_un.S_un_b.s_b3 = (fields[1] & 0x00FF00) >> 8;
            address->S_un.S_un_b.s_b4 = (fields[1] & 0x0000FF);
            break;
        case 1:
            address->S_un.S_un_b.s_b1 = (fields[0] & 0xFF000000) >> 24;
            address->S_un.S_un_b.s_b2 = (fields[0] & 0x00FF0000) >> 16;
            address->S_un.S_un_b.s_b3 = (fields[0] & 0x0000FF00) >> 8;
            address->S_un.S_un_b.s_b4 = (fields[0] & 0x000000FF);
            break;
        default:
            goto error;
    }

    if (terminator) *terminator = str;

    if (!port)
        return STATUS_SUCCESS;

    fields[0] = 0;
    if (*str == ':')
    {
        str++;
        if (!parse_port(&str, TRUE, &fields[0]))
            return STATUS_INVALID_PARAMETER;
    }
    if (*str)
        return STATUS_INVALID_PARAMETER;

    *port = htons(fields[0]);
    return STATUS_SUCCESS;

error:
    if (terminator) *terminator = str;
    return STATUS_INVALID_PARAMETER;
}

/* Addresses are ASCII, so widening each byte keeps the offsets and the meaning. */
static WCHAR *widen_address(const char *str, WCHAR *buffer, ULONG count)
{
    SIZE_T len = strlen(str) + 1, i;
    WCHAR *wide = buffer;

    if (len > count)
    {
        wide = RtlpAllocateMemory(len * sizeof(WCHAR), TAG_USTR);
        if (!wide) return NULL;
    }

    for (i = 0; i < len; i++) wide[i] = (UCHAR)str[i];
    return wide;
}

static void free_address(WCHAR *wide, WCHAR *buffer)
{
    if (wide != buffer) RtlpFreeMemory(wide, TAG_USTR);
}

/***********************************************************************
 * RtlIpv4StringToAddressExW [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4StringToAddressExW(const WCHAR *str, BOOLEAN strict, IN_ADDR *address, USHORT *port)
{
    if (!str || !address || !port) return STATUS_INVALID_PARAMETER;
    return ipv4_string_to_address(str, strict, NULL, address, port);
}

/***********************************************************************
 * RtlIpv4StringToAddressW [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4StringToAddressW(const WCHAR *str, BOOLEAN strict, const WCHAR **terminator, IN_ADDR *address)
{
    return ipv4_string_to_address(str, strict, terminator, address, NULL);
}

/***********************************************************************
 * RtlIpv4StringToAddressExA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4StringToAddressExA(const char *str, BOOLEAN strict, IN_ADDR *address, USHORT *port)
{
    WCHAR wstr[128], *wide;
    NTSTATUS ret;

    if (!str) return STATUS_INVALID_PARAMETER;
    if (!(wide = widen_address(str, wstr, ARRAY_SIZE(wstr)))) return STATUS_NO_MEMORY;
    ret = RtlIpv4StringToAddressExW(wide, strict, address, port);
    free_address(wide, wstr);
    return ret;
}

/***********************************************************************
 * RtlIpv4StringToAddressA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4StringToAddressA(const char *str, BOOLEAN strict, const char **terminator, IN_ADDR *address)
{
    WCHAR wstr[128], *wide;
    const WCHAR *wterminator;
    NTSTATUS ret;

    if (!(wide = widen_address(str, wstr, ARRAY_SIZE(wstr)))) return STATUS_NO_MEMORY;
    ret = RtlIpv4StringToAddressW(wide, strict, &wterminator, address);
    if (terminator) *terminator = str + (wterminator - wide);
    free_address(wide, wstr);
    return ret;
}

static BOOL parse_ipv6_component(const WCHAR **str, int base, ULONG *value)
{
    WCHAR *terminator;
    if (**str >= ARRAY_SIZE(hex_table) || hex_table[**str] == -1) return FALSE;
    *value = min(wcstoul(*str, &terminator, base), 0x7FFFFFFF);
    if (*terminator == '0') terminator++; /* "0x" but nothing valid after */
    else if (terminator == *str) return FALSE;
    *str = terminator;
    return TRUE;
}

static BOOL parse_scope(const WCHAR **str, ULONG *value)
{
    ULONGLONG scope = 0;

    if (**str < '0' || **str > '9') return FALSE;
    for (; **str >= '0' && **str <= '9'; *str += 1)
    {
        scope = scope * 10 + (**str - '0');
        if (scope > MAXULONG) return FALSE;
    }

    *value = (ULONG)scope;
    return TRUE;
}

static NTSTATUS ipv6_string_to_address(const WCHAR *str, BOOL ex,
                                       const WCHAR **terminator, IN6_ADDR *address, ULONG *scope, USHORT *port)
{
    BOOL expecting_port = FALSE, has_0x = FALSE, too_big = FALSE;
    int n_bytes = 0, n_ipv4_bytes = 0, gap = -1;
    ULONG ip_component, scope_component = 0, port_component = 0;
    const WCHAR *prev_str;

    if (str[0] == '[')
    {
        if (!ex) goto error;
        expecting_port = TRUE;
        str++;
    }

    if (str[0] == ':')
    {
        if (str[1] != ':') goto error;
        str++;
        address->u.Word[0] = 0;
    }

    for (;;)
    {
        if (!n_ipv4_bytes && *str == ':')
        {
            /* double colon */
            if (gap != -1) goto error;
            str++;
            prev_str = str;
            gap = n_bytes;
            if (n_bytes == 14 || !parse_ipv6_component(&str, 16, &ip_component)) break;
            str = prev_str;
        }
        else
        {
            prev_str = str;
        }

        if (!n_ipv4_bytes && n_bytes <= (gap != -1 ? 10 : 12))
        {
            if (parse_ipv6_component(&str, 10, &ip_component) && *str == '.')
                n_ipv4_bytes = 1;
            str = prev_str;
        }

        if (n_ipv4_bytes)
        {
            /* IPv4 component */
            if (!parse_ipv6_component(&str, 10, &ip_component)) goto error;
            if (str - prev_str > 3 || ip_component > 255)
            {
                too_big = TRUE;
            }
            else
            {
                if (*str != '.' && (n_ipv4_bytes < 4 || (n_bytes < 15 && gap == -1))) goto error;
                address->u.Byte[n_bytes] = ip_component;
                n_bytes++;
            }
            if (n_ipv4_bytes == 4 || *str != '.') break;
            n_ipv4_bytes++;
        }
        else
        {
            /* IPv6 component */
            if (!parse_ipv6_component(&str, 16, &ip_component)) goto error;
            if (prev_str[0] == '0' && (prev_str[1] == 'x' || prev_str[1] == 'X'))
            {
                /* Windows "feature": the last IPv6 component can start with "0x" and be longer than 4 digits */
                if (terminator) *terminator = prev_str + 1; /* Windows says that the "x" is the terminator */
                if (n_bytes < 14 && gap == -1) return STATUS_INVALID_PARAMETER;
                address->u.Word[n_bytes/2] = htons(ip_component);
                n_bytes += 2;
                has_0x = TRUE;
                goto fill_gap;
            }
            if (*str != ':' && n_bytes < 14 && gap == -1) goto error;
            if (str - prev_str > 4)
                too_big = TRUE;
            else
                address->u.Word[n_bytes/2] = htons(ip_component);
            n_bytes += 2;
            if (*str != ':' || (gap != -1 && str[1] == ':')) break;
        }
        if (n_bytes == (gap != -1 ? 14 : 16)) break;
        if (too_big) return STATUS_INVALID_PARAMETER;
        str++;
    }

    if (terminator) *terminator = str;
    if (too_big) return STATUS_INVALID_PARAMETER;

fill_gap:
    if (gap == -1)
    {
        if (n_bytes < 16) goto error;
    }
    else
    {
        memmove(address->u.Byte + 16 - (n_bytes - gap), address->u.Byte + gap, n_bytes - gap);
        memset(address->u.Byte + gap, 0, 16 - n_bytes);
    }

    if (ex)
    {
        if (has_0x) goto error;

        if (*str == '%')
        {
            str++;
            if (!parse_scope(&str, &scope_component)) goto error;
        }

        if (expecting_port)
        {
            if (*str != ']') goto error;
            str++;
            if (*str == ':')
            {
                str++;
                if (!parse_port(&str, FALSE, &port_component) || *str) goto error;
                port_component = htons(port_component);
            }
        }
    }

    if (!terminator && *str) return STATUS_INVALID_PARAMETER;

    if (scope) *scope = scope_component;
    if (port) *port = port_component;

    return STATUS_SUCCESS;

error:
    if (terminator) *terminator = str;
    return STATUS_INVALID_PARAMETER;
}

/***********************************************************************
 * RtlIpv6StringToAddressExW [NTDLL.@]
 */
NTSTATUS NTAPI RtlIpv6StringToAddressExW(const WCHAR *str, IN6_ADDR *address, ULONG *scope, USHORT *port)
{
    if (!str || !address || !scope || !port) return STATUS_INVALID_PARAMETER;
    return ipv6_string_to_address(str, TRUE, NULL, address, scope, port);
}

/***********************************************************************
 * RtlIpv6StringToAddressW [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv6StringToAddressW(const WCHAR *str, const WCHAR **terminator, IN6_ADDR *address)
{
    return ipv6_string_to_address(str, FALSE, terminator, address, NULL, NULL);
}

/***********************************************************************
 * RtlIpv6StringToAddressExA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv6StringToAddressExA(const char *str, IN6_ADDR *address, ULONG *scope, USHORT *port)
{
    WCHAR wstr[128], *wide;
    NTSTATUS ret;

    if (!str) return STATUS_INVALID_PARAMETER;
    if (!(wide = widen_address(str, wstr, ARRAY_SIZE(wstr)))) return STATUS_NO_MEMORY;
    ret = RtlIpv6StringToAddressExW(wide, address, scope, port);
    free_address(wide, wstr);
    return ret;
}

/***********************************************************************
 * RtlIpv6StringToAddressA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv6StringToAddressA(const char *str, const char **terminator, IN6_ADDR *address)
{
    WCHAR wstr[128], *wide;
    const WCHAR *wterminator = NULL;
    NTSTATUS ret;

    if (!(wide = widen_address(str, wstr, ARRAY_SIZE(wstr)))) return STATUS_NO_MEMORY;
    ret = RtlIpv6StringToAddressW(wide, &wterminator, address);
    if (terminator && wterminator) *terminator = str + (wterminator - wide);
    free_address(wide, wstr);
    return ret;
}

/***********************************************************************
 * RtlIpv4AddressToStringExW [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4AddressToStringExW(const IN_ADDR *pin, USHORT port, LPWSTR buffer, PULONG psize)
{
    WCHAR tmp_ip[32];
    ULONG needed;

    if (!pin || !buffer || !psize)
        return STATUS_INVALID_PARAMETER;

    needed = swprintf(tmp_ip, ARRAY_SIZE(tmp_ip), L"%u.%u.%u.%u",
                      pin->S_un.S_un_b.s_b1, pin->S_un.S_un_b.s_b2,
                      pin->S_un.S_un_b.s_b3, pin->S_un.S_un_b.s_b4);

    if (port) needed += swprintf(tmp_ip + needed, ARRAY_SIZE(tmp_ip) - needed, L":%u", ntohs(port));

    if (*psize > needed) {
        *psize = needed + 1;
        wcscpy(buffer, tmp_ip);
        return STATUS_SUCCESS;
    }

    *psize = needed + 1;
    return STATUS_INVALID_PARAMETER;
}

/***********************************************************************
 * RtlIpv4AddressToStringExA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv4AddressToStringExA(const IN_ADDR *pin, USHORT port, LPSTR buffer, PULONG psize)
{
    CHAR tmp_ip[32];
    ULONG needed;

    if (!pin || !buffer || !psize)
        return STATUS_INVALID_PARAMETER;

    needed = sprintf(tmp_ip, "%u.%u.%u.%u",
                     pin->S_un.S_un_b.s_b1, pin->S_un.S_un_b.s_b2,
                     pin->S_un.S_un_b.s_b3, pin->S_un.S_un_b.s_b4);

    if (port) needed += sprintf(tmp_ip + needed, ":%u", ntohs(port));

    if (*psize > needed) {
        *psize = needed + 1;
        strcpy(buffer, tmp_ip);
        return STATUS_SUCCESS;
    }

    *psize = needed + 1;
    return STATUS_INVALID_PARAMETER;
}

/***********************************************************************
 * RtlIpv4AddressToStringW [NTDLL.@]
 */
WCHAR * WINAPI RtlIpv4AddressToStringW(const IN_ADDR *pin, LPWSTR buffer)
{
    ULONG size = 16;

    if (RtlIpv4AddressToStringExW(pin, 0, buffer, &size)) size = 0;
    return buffer + size - 1;
}

/***********************************************************************
 * RtlIpv4AddressToStringA [NTDLL.@]
 */
CHAR * WINAPI RtlIpv4AddressToStringA(const IN_ADDR *pin, LPSTR buffer)
{
    ULONG size = 16;

    if (RtlIpv4AddressToStringExA(pin, 0, buffer, &size)) size = 0;
    return buffer + size - 1;
}

static BOOL is_ipv4_in_ipv6(const IN6_ADDR *address)
{
    if (address->s6_words[5] == htons(0x5efe) && (address->s6_words[4] & ~htons(0x200)) == 0)
        return TRUE;
    if (*(UINT64 *)address != 0)
        return FALSE;
    if (address->s6_words[4] != 0 && address->s6_words[4] != 0xffff)
        return FALSE;
    if (address->s6_words[4] == 0 && address->s6_words[5] != 0 && address->s6_words[5] != 0xffff)
        return FALSE;
    if (address->s6_words[4] == 0xffff && address->s6_words[5] != 0)
        return FALSE;
    if (address->s6_words[6] == 0)
        return FALSE;
    return TRUE;
}

/***********************************************************************
 * RtlIpv6AddressToStringExA [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv6AddressToStringExA(const IN6_ADDR *address, ULONG scope, USHORT port,
                                          char *str, ULONG *size)
{
    char buffer[64], *p = buffer;
    int i, len, gap = -1, gap_len = 1, ipv6_end = 8;
    ULONG needed;
    NTSTATUS ret;

    if (!address || !str || !size)
        return STATUS_INVALID_PARAMETER;

    if (is_ipv4_in_ipv6(address))
        ipv6_end = 6;

    for (i = 0; i < ipv6_end; i++)
    {
        len = 0;
        while (i < ipv6_end && !address->s6_words[i])
        {
            i++;
            len++;
        }
        if (len > gap_len)
        {
            gap = i - len;
            gap_len = len;
        }
    }

    if (port) p += sprintf(p, "[");

    i = 0;
    while (i < ipv6_end)
    {
        if (i == gap)
        {
            p += sprintf(p, ":");
            i += gap_len;
            if (i == ipv6_end) p += sprintf(p, ":");
            continue;
        }
        if (i > 0) p += sprintf(p, ":");
        p += sprintf(p, "%x", ntohs(address->s6_words[i]));
        i++;
    }

    if (ipv6_end == 6)
    {
        if (p[-1] != ':') p += sprintf(p, ":");
        p = RtlIpv4AddressToStringA((IN_ADDR *)(address->s6_words + 6), p);
    }

    if (scope) p += sprintf(p, "%%%lu", scope);

    if (port) p += sprintf(p, "]:%u", ntohs(port));

    needed = p - buffer + 1;

    if (*size >= needed)
    {
        strcpy(str, buffer);
        ret = STATUS_SUCCESS;
    }
    else
    {
        ret = STATUS_INVALID_PARAMETER;
    }

    *size = needed;
    return ret;
}

/***********************************************************************
 * RtlIpv6AddressToStringA [NTDLL.@]
 */
char * WINAPI RtlIpv6AddressToStringA(const IN6_ADDR *address, char *str)
{
    ULONG size = 46;
    if (!address || !str) return str - 1;
    str[45] = 0; /* this byte is set even though the string is always shorter */
    RtlIpv6AddressToStringExA(address, 0, 0, str, &size);
    return str + size - 1;
}

/***********************************************************************
 * RtlIpv6AddressToStringExW [NTDLL.@]
 */
NTSTATUS WINAPI RtlIpv6AddressToStringExW(const IN6_ADDR *address, ULONG scope, USHORT port,
                                          WCHAR *str, ULONG *size)
{
    char cstr[64];
    NTSTATUS ret = RtlIpv6AddressToStringExA(address, scope, port, cstr, size);
    if (ret == STATUS_SUCCESS) RtlMultiByteToUnicodeN(str, *size * sizeof(WCHAR), NULL, cstr, *size);
    return ret;
}

/***********************************************************************
 * RtlIpv6AddressToStringW [NTDLL.@]
 */
WCHAR * WINAPI RtlIpv6AddressToStringW(const IN6_ADDR *address, WCHAR *str)
{
    ULONG size = 46;
    if (!address || !str) return str;
    str[45] = 0; /* this word is set even though the string is always shorter */
    if (RtlIpv6AddressToStringExW(address, 0, 0, str, &size) != STATUS_SUCCESS)
        return str;
    return str + size - 1;
}

#define ETHERNET_OCTETS 6

static BOOL is_ethernet_separator(WCHAR c)
{
    return c == '-' || c == ':';
}

/***********************************************************************
 * RtlEthernetStringToAddressW [NTDLL.@]
 */
NTSTATUS NTAPI RtlEthernetStringToAddressW(PCWSTR str, PCWSTR *terminator, union _DL_EUI48 *address)
{
    UCHAR octets[ETHERNET_OCTETS];
    NTSTATUS status = STATUS_INVALID_PARAMETER;
    int i, digit;

    for (i = 0; i < ETHERNET_OCTETS * 2; i++)
    {
        if (i && !(i & 1))
        {
            if (!is_ethernet_separator(*str)) goto done;
            str++;
        }
        if ((digit = hex_digit(*str)) == -1)
        {
            if (i / 2 < ETHERNET_OCTETS - 1 && is_ethernet_separator(*str)) str++;
            goto done;
        }
        str++;
        octets[i / 2] = i & 1 ? octets[i / 2] << 4 | digit : digit;
    }

    if (!is_ethernet_separator(*str) && hex_digit(*str) == -1)
    {
        memcpy(address, octets, sizeof(octets));
        status = STATUS_SUCCESS;
    }

done:
    *terminator = str;
    return status;
}

/***********************************************************************
 * RtlEthernetStringToAddressA [NTDLL.@]
 */
NTSTATUS NTAPI RtlEthernetStringToAddressA(PCSTR str, PCSTR *terminator, union _DL_EUI48 *address)
{
    WCHAR wstr[ETHERNET_OCTETS * 3 + 1];
    const WCHAR *end;
    NTSTATUS status;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(wstr) - 1 && str[i]; i++) wstr[i] = (UCHAR)str[i];
    wstr[i] = 0;

    status = RtlEthernetStringToAddressW(wstr, &end, address);
    *terminator = str + (end - wstr);
    return status;
}

/***********************************************************************
 * RtlEthernetAddressToStringA [NTDLL.@]
 */
PSTR NTAPI RtlEthernetAddressToStringA(const union _DL_EUI48 *address, PSTR str)
{
    const UCHAR *octets = (const UCHAR *)address;

    return str + sprintf(str, "%02X-%02X-%02X-%02X-%02X-%02X",
                         octets[0], octets[1], octets[2], octets[3], octets[4], octets[5]);
}

/***********************************************************************
 * RtlEthernetAddressToStringW [NTDLL.@]
 */
PWSTR NTAPI RtlEthernetAddressToStringW(const union _DL_EUI48 *address, PWSTR str)
{
    char ansi[ETHERNET_OCTETS * 3];
    ULONG i;

    RtlEthernetAddressToStringA(address, ansi);
    for (i = 0; i < ARRAY_SIZE(ansi); i++) str[i] = ansi[i];
    return str + ARRAY_SIZE(ansi) - 1;
}
