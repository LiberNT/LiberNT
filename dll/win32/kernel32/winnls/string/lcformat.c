/*
 * Locale-dependent format handling
 *
 * Copyright 1995 Martin von Loewis
 * Copyright 1998 David Lee Lambert
 * Copyright 2000 Julio César Gázquez
 * Copyright 2003 Jon Griffiths
 * Copyright 2005 Dmitry Timoshkov
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifdef __REACTOS__

#include <k32.h>
#include "japanese.h"   /* Japanese eras */

#include "lcformat_private.h"

#define NDEBUG
#include <debug.h>
DEBUG_CHANNEL(nls);

#undef _WIN32_WINNT
#undef WINVER
#define _WIN32_WINNT DLL_EXPORT_VERSION
#define WINVER DLL_EXPORT_VERSION

LCID WINAPI LocaleNameToLCID(_In_ LPCWSTR, _In_ DWORD);
#define LOCALE_SSHORTESTDAYNAME1 96
#define LOCALE_SSHORTESTDAYNAME2 97
#define LOCALE_SSHORTESTDAYNAME3 98
#define LOCALE_SSHORTESTDAYNAME4 99
#define LOCALE_SSHORTESTDAYNAME5 100
#define LOCALE_SSHORTESTDAYNAME6 101
#define LOCALE_SSHORTESTDAYNAME7 102

#define CRITICAL_SECTION RTL_CRITICAL_SECTION
#define CRITICAL_SECTION_DEBUG RTL_CRITICAL_SECTION_DEBUG
#define CALINFO_MAX_YEAR 2029

#define IS_LCID_JAPANESE(lcid) PRIMARYLANGID(LANGIDFROMLCID(lcid)) == LANG_JAPANESE

#ifndef CAL_SABBREVERASTRING
    #define CAL_SABBREVERASTRING 0x00000039
#endif

#else /* __REACTOS__ */

#include "config.h"
#include "wine/port.h"

#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "wine/unicode.h"
#include "wine/debug.h"
#include "winternl.h"

#include "kernel_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(nls);

#endif /* __REACTOS__ */

#define DATE_DATEVARSONLY 0x0100  /* only date stuff: yMdg */
#define TIME_TIMEVARSONLY 0x0200  /* only time stuff: hHmst */

/* Since calculating the formatting data for each locale is time-consuming,
 * we get the format data for each locale only once and cache it in memory.
 * We cache both the system default and user overridden data, after converting
 * them into the formats that the functions here expect. Since these functions
 * will typically be called with only a small number of the total locales
 * installed, the memory overhead is minimal while the speedup is significant.
 *
 * Our cache takes the form of a singly linked list, whose node is below:
 */
#define NLS_NUM_CACHED_STRINGS 57

typedef struct _NLS_FORMAT_NODE
{
  LCID  lcid;         /* Locale Id */
  DWORD dwFlags;      /* 0 or LOCALE_NOUSEROVERRIDE */
  WCHAR LocaleName[LOCALE_NAME_MAX_LENGTH];
  DWORD dwCodePage;   /* Default code page (if LOCALE_USE_ANSI_CP not given) */
  NUMBERFMTW   fmt;   /* Default format for numbers */
  CURRENCYFMTW cyfmt; /* Default format for currencies */
  LPWSTR lppszStrings[NLS_NUM_CACHED_STRINGS]; /* Default formats,day/month names */
  struct _NLS_FORMAT_NODE *next;
} NLS_FORMAT_NODE;

/* Macros to get particular data strings from a format node */
#define GetNegative(fmt)  fmt->lppszStrings[0]
#define GetLongDate(fmt)  fmt->lppszStrings[1]
#define GetShortDate(fmt) fmt->lppszStrings[2]
#define GetTime(fmt)      fmt->lppszStrings[3]
#define GetAM(fmt)        fmt->lppszStrings[54]
#define GetPM(fmt)        fmt->lppszStrings[55]
#define GetYearMonth(fmt) fmt->lppszStrings[56]

#define GetLongDay(fmt,day)       fmt->lppszStrings[4 + day]
#define GetShortDay(fmt,day)      fmt->lppszStrings[11 + day]
#define GetLongMonth(fmt,mth)     fmt->lppszStrings[18 + mth]
#define GetGenitiveMonth(fmt,mth) fmt->lppszStrings[30 + mth]
#define GetShortMonth(fmt,mth)    fmt->lppszStrings[42 + mth]

/* Write access to the cache is protected by this critical section */
static CRITICAL_SECTION NLS_FormatsCS;
static CRITICAL_SECTION_DEBUG NLS_FormatsCS_debug =
{
    0, 0, &NLS_FormatsCS,
    { &NLS_FormatsCS_debug.ProcessLocksList,
      &NLS_FormatsCS_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": NLS_Formats") }
};
static CRITICAL_SECTION NLS_FormatsCS = { &NLS_FormatsCS_debug, -1, 0, 0, 0, 0 };

static BOOL NLS_GetFormatLocaleName(LCID lcid, LPCWSTR requested,
                                    WCHAR name[LOCALE_NAME_MAX_LENGTH])
{
  name[0] = 0;
  if (lcid != LOCALE_CUSTOM_UNSPECIFIED)
    return TRUE;

  if (requested)
    return GetLocaleInfoEx(requested, LOCALE_SNAME, name, LOCALE_NAME_MAX_LENGTH) != 0;
  return LCIDToLocaleName(lcid, name, LOCALE_NAME_MAX_LENGTH, 0) != 0;
}

static INT NLS_QueryFormatField(LCID lcid, LPCWSTR name, LCTYPE type,
                                LPWSTR value, INT size)
{
  if (name[0])
    return GetLocaleInfoEx(name, type, value, size);
  return GetLocaleInfoW(lcid, type, value, size);
}

#ifdef __REACTOS__
static INT NLS_QueryCalendarField(LCID lcid, LPCWSTR name, CALID calendar, CALTYPE type,
                                  LPWSTR value, INT size, LPDWORD number)
{
  if (name[0])
  {
    DWORD error = GetLastError();
    INT length = GetCalendarInfoEx(name, calendar, NULL, type, value, size, number);

    if (!length && (calendar == CAL_GREGORIAN || calendar == CAL_HIJRI || calendar == CAL_HEBREW ||
                    calendar == CAL_PERSIAN || calendar == CAL_UMALQURA) &&
        lcid == LOCALE_CUSTOM_UNSPECIFIED &&
        GetLastError() == ERROR_INVALID_PARAMETER)
    {
      WCHAR resolved[LOCALE_NAME_MAX_LENGTH];

      if (ResolveLocaleName(name, resolved, ARRAY_SIZE(resolved)) > 1 &&
          strcmpW(name, resolved))
      {
        SetLastError(error);
        return GetCalendarInfoEx(resolved, calendar, NULL, type, value, size, number);
      }
      SetLastError(ERROR_INVALID_PARAMETER);
    }
    return length;
  }
  return GetCalendarInfoW(lcid, calendar, type, value, size, number);
}

static void NLS_FormatHebrewNumber(WCHAR *buffer, unsigned int value)
{
  static const WCHAR ones[] = L"\x05d0\x05d1\x05d2\x05d3\x05d4\x05d5\x05d6\x05d7\x05d8";
  static const WCHAR tens[] = L"\x05d9\x05db\x05dc\x05de\x05e0\x05e1\x05e2\x05e4\x05e6";
  static const WCHAR hundreds[] = L"\x05e7\x05e8\x05e9\x05ea";
  WCHAR *end = buffer;

  while (value >= 400)
  {
    *end++ = hundreds[3];
    value -= 400;
  }
  if (value >= 100)
  {
    *end++ = hundreds[value / 100 - 1];
    value %= 100;
  }
  if (value == 15 || value == 16)
  {
    *end++ = ones[8];
    *end++ = ones[value - 10];
  }
  else
  {
    if (value >= 10)
    {
      *end++ = tens[value / 10 - 1];
      value %= 10;
    }
    if (value)
      *end++ = ones[value - 1];
  }

  if (end == buffer)
    *end++ = '0';
  else if (end == buffer + 1)
    *end++ = '\'';
  else
  {
    end[0] = end[-1];
    end[-1] = '"';
    ++end;
  }
  *end = 0;
}
#endif

static NLS_FORMAT_NODE *NLS_FindFormats(NLS_FORMAT_NODE *node, LCID lcid,
                                        DWORD flags, LPCWSTR name)
{
  for (; node; node = node->next)
  {
    if (node->lcid == lcid && node->dwFlags == flags && !strcmpW(node->LocaleName, name))
      return node;
  }
  return NULL;
}

static void NLS_FreeFormats(NLS_FORMAT_NODE *node)
{
  DWORD i;
  for (i = 0; i < ARRAY_SIZE(node->lppszStrings); i++)
    HeapFree(GetProcessHeap(), 0, node->lppszStrings[i]);
  HeapFree(GetProcessHeap(), 0, node->fmt.lpDecimalSep);
  HeapFree(GetProcessHeap(), 0, node->fmt.lpThousandSep);
  HeapFree(GetProcessHeap(), 0, node->cyfmt.lpDecimalSep);
  HeapFree(GetProcessHeap(), 0, node->cyfmt.lpThousandSep);
  HeapFree(GetProcessHeap(), 0, node->cyfmt.lpCurrencySymbol);
  HeapFree(GetProcessHeap(), 0, node);
}

/**************************************************************************
 * NLS_GetLocaleNumber <internal>
 *
 * Get a numeric locale format value.
 */
static DWORD NLS_GetLocaleNumber(LCID lcid, LPCWSTR name, DWORD dwFlags)
{
  WCHAR szBuff[80];
  DWORD dwVal = 0;

  szBuff[0] = '\0';
  NLS_QueryFormatField(lcid, name, dwFlags, szBuff, ARRAY_SIZE(szBuff));

  if (szBuff[0] && szBuff[1] == ';' && szBuff[2] != '0')
    dwVal = (szBuff[0] - '0') * 10 + (szBuff[2] - '0');
  else
  {
    const WCHAR* iter = szBuff;
    dwVal = 0;
    while(*iter >= '0' && *iter <= '9')
      dwVal = dwVal * 10 + (*iter++ - '0');
  }
  return dwVal;
}

/**************************************************************************
 * NLS_GetLocaleString <internal>
 *
 * Get a string locale format value.
 */
static WCHAR* NLS_GetLocaleString(LCID lcid, LPCWSTR name, DWORD dwFlags)
{
  WCHAR szBuff[80], *str;
  DWORD dwLen;

  szBuff[0] = '\0';
  NLS_QueryFormatField(lcid, name, dwFlags, szBuff, ARRAY_SIZE(szBuff));
  dwLen = strlenW(szBuff) + 1;
  str = HeapAlloc(GetProcessHeap(), 0, dwLen * sizeof(WCHAR));
  if (str)
    memcpy(str, szBuff, dwLen * sizeof(WCHAR));
  return str;
}

#define GET_LOCALE_NUMBER(num, type) num = NLS_GetLocaleNumber(lcid, name, type|dwFlags); \
  TRACE( #type ": %d (%08x)\n", (DWORD)num, (DWORD)num)

#define GET_LOCALE_STRING(str, type) str = NLS_GetLocaleString(lcid, name, type|dwFlags); \
  TRACE( #type ": %s\n", debugstr_w(str))

/**************************************************************************
 * NLS_GetFormats <internal>
 *
 * Calculate (and cache) the number formats for a locale.
 */
static const NLS_FORMAT_NODE *NLS_GetFormats(LCID lcid, DWORD dwFlags, LPCWSTR name)
{
  /* GetLocaleInfo() identifiers for cached formatting strings */
  static const LCTYPE NLS_LocaleIndices[] = {
    LOCALE_SNEGATIVESIGN,
    LOCALE_SLONGDATE,   LOCALE_SSHORTDATE,
    LOCALE_STIMEFORMAT,
    LOCALE_SDAYNAME1, LOCALE_SDAYNAME2, LOCALE_SDAYNAME3,
    LOCALE_SDAYNAME4, LOCALE_SDAYNAME5, LOCALE_SDAYNAME6, LOCALE_SDAYNAME7,
    LOCALE_SABBREVDAYNAME1, LOCALE_SABBREVDAYNAME2, LOCALE_SABBREVDAYNAME3,
    LOCALE_SABBREVDAYNAME4, LOCALE_SABBREVDAYNAME5, LOCALE_SABBREVDAYNAME6,
    LOCALE_SABBREVDAYNAME7,
    LOCALE_SMONTHNAME1, LOCALE_SMONTHNAME2, LOCALE_SMONTHNAME3,
    LOCALE_SMONTHNAME4, LOCALE_SMONTHNAME5, LOCALE_SMONTHNAME6,
    LOCALE_SMONTHNAME7, LOCALE_SMONTHNAME8, LOCALE_SMONTHNAME9,
    LOCALE_SMONTHNAME10, LOCALE_SMONTHNAME11, LOCALE_SMONTHNAME12,
    LOCALE_SMONTHNAME1  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME2  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME3  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME4  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME5  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME6  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME7  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME8  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME9  | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME10 | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME11 | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SMONTHNAME12 | LOCALE_RETURN_GENITIVE_NAMES,
    LOCALE_SABBREVMONTHNAME1, LOCALE_SABBREVMONTHNAME2, LOCALE_SABBREVMONTHNAME3,
    LOCALE_SABBREVMONTHNAME4, LOCALE_SABBREVMONTHNAME5, LOCALE_SABBREVMONTHNAME6,
    LOCALE_SABBREVMONTHNAME7, LOCALE_SABBREVMONTHNAME8, LOCALE_SABBREVMONTHNAME9,
    LOCALE_SABBREVMONTHNAME10, LOCALE_SABBREVMONTHNAME11, LOCALE_SABBREVMONTHNAME12,
    LOCALE_S1159, LOCALE_S2359,
    LOCALE_SYEARMONTH
  };
  static NLS_FORMAT_NODE *NLS_CachedFormats = NULL;
  NLS_FORMAT_NODE *node;

  dwFlags &= LOCALE_NOUSEROVERRIDE;

  TRACE("(0x%04x,0x%08x)\n", lcid, dwFlags);

  /* See if we have already cached the locales number format */
  RtlEnterCriticalSection(&NLS_FormatsCS);
  node = NLS_FindFormats(NLS_CachedFormats, lcid, dwFlags, name);
  RtlLeaveCriticalSection(&NLS_FormatsCS);

  if (!node)
  {
    NLS_FORMAT_NODE *new_node;
    DWORD i;

    TRACE("Creating new cache entry\n");

    if (!(new_node = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NLS_FORMAT_NODE))))
      return NULL;

    GET_LOCALE_NUMBER(new_node->dwCodePage, LOCALE_IDEFAULTANSICODEPAGE);

    /* Number Format */
    new_node->lcid = lcid;
    new_node->dwFlags = dwFlags;
    strcpyW(new_node->LocaleName, name);

    GET_LOCALE_NUMBER(new_node->fmt.NumDigits, LOCALE_IDIGITS);
    GET_LOCALE_NUMBER(new_node->fmt.LeadingZero, LOCALE_ILZERO);
    GET_LOCALE_NUMBER(new_node->fmt.NegativeOrder, LOCALE_INEGNUMBER);

    GET_LOCALE_NUMBER(new_node->fmt.Grouping, LOCALE_SGROUPING);
    if (new_node->fmt.Grouping > 9 && new_node->fmt.Grouping != 32)
    {
      WARN("LOCALE_SGROUPING (%d) unhandled, please report!\n",
           new_node->fmt.Grouping);
      new_node->fmt.Grouping = 0;
    }

    GET_LOCALE_STRING(new_node->fmt.lpDecimalSep, LOCALE_SDECIMAL);
    GET_LOCALE_STRING(new_node->fmt.lpThousandSep, LOCALE_STHOUSAND);

    /* Currency Format */
    new_node->cyfmt.NumDigits = new_node->fmt.NumDigits;
    new_node->cyfmt.LeadingZero = new_node->fmt.LeadingZero;

    GET_LOCALE_NUMBER(new_node->cyfmt.Grouping, LOCALE_SGROUPING);

    if (new_node->cyfmt.Grouping > 9)
    {
      WARN("LOCALE_SMONGROUPING (%d) unhandled, please report!\n",
           new_node->cyfmt.Grouping);
      new_node->cyfmt.Grouping = 0;
    }

    GET_LOCALE_NUMBER(new_node->cyfmt.NegativeOrder, LOCALE_INEGCURR);
    if (new_node->cyfmt.NegativeOrder > 15)
    {
      WARN("LOCALE_INEGCURR (%d) unhandled, please report!\n",
           new_node->cyfmt.NegativeOrder);
      new_node->cyfmt.NegativeOrder = 0;
    }
    GET_LOCALE_NUMBER(new_node->cyfmt.PositiveOrder, LOCALE_ICURRENCY);
    if (new_node->cyfmt.PositiveOrder > 3)
    {
      WARN("LOCALE_IPOSCURR (%d) unhandled,please report!\n",
           new_node->cyfmt.PositiveOrder);
      new_node->cyfmt.PositiveOrder = 0;
    }
    GET_LOCALE_STRING(new_node->cyfmt.lpDecimalSep, LOCALE_SMONDECIMALSEP);
    GET_LOCALE_STRING(new_node->cyfmt.lpThousandSep, LOCALE_SMONTHOUSANDSEP);
    GET_LOCALE_STRING(new_node->cyfmt.lpCurrencySymbol, LOCALE_SCURRENCY);

    /* Date/Time Format info, negative character, etc */
    for (i = 0; i < ARRAY_SIZE(NLS_LocaleIndices); i++)
    {
      GET_LOCALE_STRING(new_node->lppszStrings[i], NLS_LocaleIndices[i]);
      if (!new_node->lppszStrings[i])
        break;
    }
    if (i != ARRAY_SIZE(NLS_LocaleIndices) || !new_node->fmt.lpDecimalSep ||
        !new_node->fmt.lpThousandSep || !new_node->cyfmt.lpDecimalSep ||
        !new_node->cyfmt.lpThousandSep || !new_node->cyfmt.lpCurrencySymbol)
    {
      NLS_FreeFormats(new_node);
      return NULL;
    }
    /* Save some memory if month genitive name is the same or not present */
    for (i = 0; i < 12; i++)
    {
      if (strcmpW(GetLongMonth(new_node, i), GetGenitiveMonth(new_node, i)) == 0)
      {
        HeapFree(GetProcessHeap(), 0, GetGenitiveMonth(new_node, i));
        GetGenitiveMonth(new_node, i) = NULL;
      }
    }

    /* Now add the computed format to the cache */
    RtlEnterCriticalSection(&NLS_FormatsCS);

    /* Search again: We may have raced to add the node */
    node = NLS_FindFormats(NLS_CachedFormats, lcid, dwFlags, name);
    if (!node)
    {
      new_node->next = NLS_CachedFormats;
      node = NLS_CachedFormats = new_node;
      new_node = NULL;
    }

    RtlLeaveCriticalSection(&NLS_FormatsCS);

    if (new_node)
      NLS_FreeFormats(new_node);
  }
  return node;
}

/*
 * NLS_GetAnsiCodePage <internal>
 * Helper used by ANSI entrypoints to determine the locale codepage.
 */
DWORD NLS_GetAnsiCodePage(LCID lcid, DWORD dwFlags)
{
    WCHAR name[LOCALE_NAME_MAX_LENGTH];
    const NLS_FORMAT_NODE *node;

    if (!NLS_GetFormatLocaleName(lcid, NULL, name))
        return 0;
    node = NLS_GetFormats(lcid, dwFlags, name);
    return node ? node->dwCodePage : 0;
}

/**************************************************************************
 * NLS_IsUnicodeOnlyLcid <internal>
 *
 * Determine if a locale is Unicode only, and thus invalid in ASCII calls.
 */
BOOL NLS_IsUnicodeOnlyLcid(LCID lcid)
{
  lcid = ConvertDefaultLocale(lcid);

  switch (PRIMARYLANGID(lcid))
  {
  case LANG_ARMENIAN:
  case LANG_DIVEHI:
  case LANG_GEORGIAN:
  case LANG_GUJARATI:
  case LANG_HINDI:
  case LANG_KANNADA:
  case LANG_KONKANI:
  case LANG_MARATHI:
  case LANG_PUNJABI:
  case LANG_SANSKRIT:
    TRACE("lcid 0x%08x: langid 0x%4x is Unicode Only\n", lcid, PRIMARYLANGID(lcid));
    return TRUE;
  default:
    return FALSE;
  }
}

/*
 * Formatting of dates, times, numbers and currencies.
 */

#define IsLiteralMarker(p) (p == '\'')
#define IsDateFmtChar(p)   (p == 'd'||p == 'M'||p == 'y'||p == 'g')
#define IsTimeFmtChar(p)   (p == 'H'||p == 'h'||p == 'm'||p == 's'||p == 't')

#define DATE_READING_FLAGS (DATE_LTRREADING | DATE_RTLREADING | DATE_AUTOLAYOUT)
#define DATE_KIND_FLAGS    (DATE_SHORTDATE | DATE_LONGDATE | DATE_YEARMONTH)
#define DATE_PUBLIC_FLAGS  (DATE_KIND_FLAGS | DATE_USE_ALT_CALENDAR | DATE_READING_FLAGS | \
                            LOCALE_USE_CP_ACP | LOCALE_NOUSEROVERRIDE)
#define TIME_PUBLIC_FLAGS  (TIME_NOMINUTESORSECONDS | TIME_NOSECONDS | TIME_NOTIMEMARKER | \
                            TIME_FORCE24HOURFORMAT | LOCALE_USE_CP_ACP | LOCALE_NOUSEROVERRIDE)

static LPCWSTR NLS_NextDayContext(LPCWSTR format)
{
  BOOL literal = FALSE;

  for (; *format; ++format)
  {
    if (IsLiteralMarker(*format))
      literal = !literal;
    else if (!literal && *format != 'M' && IsDateFmtChar(*format))
      break;
  }
  return format;
}

static INT NLS_GetDateTimeFormatW(LCID lcid, LPCWSTR name, DWORD dwFlags, DWORD dwKind,
                                  const SYSTEMTIME* lpTime, LPCWSTR lpFormat,
                                  LPWSTR lpStr, INT cchOut);

/* The caller's flags, checked before the internal DATE_DATEVARSONLY or TIME_TIMEVARSONLY kind is added */
static BOOL NLS_IsValidDateTimeFlags(DWORD dwFlags, DWORD dwKind, BOOL bFormat)
{
  DWORD dwReading = dwFlags & DATE_READING_FLAGS;
  DWORD dwDateKind = dwFlags & DATE_KIND_FLAGS;

  ASSERT(dwKind == DATE_DATEVARSONLY || dwKind == TIME_TIMEVARSONLY);

  if (bFormat && (dwFlags & LOCALE_NOUSEROVERRIDE))
    return FALSE;
  if (dwKind == TIME_TIMEVARSONLY)
    return !(dwFlags & ~TIME_PUBLIC_FLAGS);
  if (dwFlags & ~DATE_PUBLIC_FLAGS)
    return FALSE;
  if ((dwReading & (dwReading - 1)) || (dwDateKind & (dwDateKind - 1)))
    return FALSE;
  return !(bFormat && dwDateKind);
}

static BOOL NLS_ContainsRtlText(LPCWSTR lpStr, BOOL hebrew_only)
{
  for (; *lpStr; lpStr++)
  {
    if ((*lpStr >= 0x0590 && *lpStr <= 0x05FF) ||
        (*lpStr >= 0xFB1D && *lpStr <= 0xFB4F) ||
        (!hebrew_only && ((*lpStr >= 0x0600 && *lpStr <= 0x08FF) ||
                          (*lpStr >= 0xFB50 && *lpStr <= 0xFDFF) ||
                          (*lpStr >= 0xFE70 && *lpStr <= 0xFEFE))))
      return TRUE;
  }
  return FALSE;
}

/* The reading flag DATE_AUTOLAYOUT stands for, 0 with the last error set on failure */
static DWORD NLS_GetAutoLayoutReading(LCID lcid, LPCWSTR name, DWORD dwFlags,
                                      const SYSTEMTIME* lpTime, LPCWSTR lpFormat)
{
  DWORD dwLayout = 0;
  LPWSTR lpPlain;
  INT cchPlain;
  BOOL bRtlText;
  BOOL hebrew_name = name[0] == 'h' && name[1] == 'e' && name[2] == '-';

  ASSERT(dwFlags & DATE_AUTOLAYOUT);

  if (hebrew_name)
  {
    if (dwFlags & DATE_USE_ALT_CALENDAR)
      return DATE_RTLREADING;
  }
  else
  {
    if (!name[0])
      lcid = ConvertDefaultLocale(lcid);
    if (!NLS_QueryFormatField(lcid, name, LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER,
                              (LPWSTR)&dwLayout, sizeof(dwLayout) / sizeof(WCHAR)) || dwLayout != 1)
      return DATE_LTRREADING;
    if (PRIMARYLANGID(LANGIDFROMLCID(lcid)) != LANG_HEBREW)
      return DATE_RTLREADING;
  }

  /* Windows 11 marks a Hebrew date right-to-left only when it shows Hebrew text */
  dwFlags &= ~DATE_READING_FLAGS;
  cchPlain = NLS_GetDateTimeFormatW(lcid, name, dwFlags, DATE_DATEVARSONLY, lpTime, lpFormat, NULL, 0);
  if (!cchPlain)
    return 0;
  lpPlain = HeapAlloc(GetProcessHeap(), 0, cchPlain * sizeof(WCHAR));
  if (!lpPlain)
  {
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return 0;
  }
  if (NLS_GetDateTimeFormatW(lcid, name, dwFlags, DATE_DATEVARSONLY, lpTime, lpFormat, lpPlain, cchPlain) != cchPlain)
  {
    HeapFree(GetProcessHeap(), 0, lpPlain);
    return 0;
  }
  ASSERT(lpPlain[cchPlain - 1] == '\0');
  bRtlText = NLS_ContainsRtlText(lpPlain, hebrew_name);
  HeapFree(GetProcessHeap(), 0, lpPlain);
  return bRtlText ? DATE_RTLREADING : DATE_LTRREADING;
}

static LPCWSTR NLS_FindTerminalTimeLiteral(LPCWSTR format, DWORD flags)
{
  LPCWSTR gap = format, suffix = NULL;
  BOOL quoted = FALSE, has_quote = FALSE;

  while (*format)
  {
    WCHAR field = *format++;

    if (IsLiteralMarker(field))
    {
      quoted = !quoted;
      has_quote = TRUE;
    }
    else if (!quoted && IsTimeFmtChar(field))
    {
      if (suffix || (field == 't' && (flags & TIME_NOTIMEMARKER)))
        return NULL;

      if ((field == 'm' && (flags & TIME_NOMINUTESORSECONDS)) ||
          (field == 's' && (flags & (TIME_NOSECONDS | TIME_NOMINUTESORSECONDS))))
      {
        if (!has_quote)
          return NULL;
        suffix = gap;
      }
      while (*format == field)
        format++;
      gap = format;
      has_quote = FALSE;
    }
  }
  return suffix;
}

/******************************************************************************
 * NLS_GetDateTimeFormatW <internal>
 *
 * Performs the formatting for GetDateFormatW/GetTimeFormatW.
 *
 * FIXME
 * DATE_USE_ALT_CALENDAR           - Requires GetCalendarInfo to work first.
 */
/* TODO: serve GetDateFormat and GetTimeFormat from kernelbase as Windows 11 does, once its get_date_format handles DATE_USE_ALT_CALENDAR and Japanese era years */
static INT NLS_GetDateTimeFormatW(LCID lcid, LPCWSTR name, DWORD dwFlags, DWORD dwKind,
                                  const SYSTEMTIME* lpTime, LPCWSTR lpFormat,
                                  LPWSTR lpStr, INT cchOut)
{
  const NLS_FORMAT_NODE *node;
  LPCWSTR time_marker = NULL, shortest_time_marker = NULL, terminal_time_literal = NULL;
  WCHAR time_marker_buffer[80], shortest_time_marker_buffer[80];
  WCHAR genitive_month_buffer[80];
  LPCWSTR next_day_context = NULL;
  DWORD time_locale_flags = dwFlags & LOCALE_NOUSEROVERRIDE;
  SYSTEMTIME st;
  INT cchWritten = 0;
  INT lastFormatPos = 0;
  WCHAR skipped_time_field = 0;
  BOOL d_dd_formatted = FALSE; /* previous formatted part was for d or dd */
  WCHAR wcMark = 0; /* reading-order mark before each date field and quoted literal */
  DWORD dwReading;
  BOOL defer_time_overrun = dwKind == TIME_TIMEVARSONLY && cchOut > 0 &&
      (dwFlags & (TIME_NOMINUTESORSECONDS | TIME_NOSECONDS | TIME_NOTIMEMARKER));
  WCHAR builtin_format[80];
#ifdef __REACTOS__
  LCID calendar_lcid = dwKind == DATE_DATEVARSONLY ? ConvertDefaultLocale(lcid) : lcid;
  BOOL thai_locale = dwKind == DATE_DATEVARSONLY && PRIMARYLANGID(LANGIDFROMLCID(calendar_lcid)) == LANG_THAI;
  BOOL arabic_locale = PRIMARYLANGID(LANGIDFROMLCID(calendar_lcid)) == LANG_ARABIC ||
                       (name[0] == 'a' && name[1] == 'r' && name[2] == '-');
  BOOL thai_alternate_picture = thai_locale && lpFormat && (dwFlags & DATE_USE_ALT_CALENDAR);
  BOOL korean_locale = PRIMARYLANGID(LANGIDFROMLCID(calendar_lcid)) == LANG_KOREAN ||
                       (name[0] == 'k' && name[1] == 'o' && name[2] == '-');
  LANGID calendar_language = LANGIDFROMLCID(calendar_lcid);
  BOOL malaysian_hijri_locale = calendar_language == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_MALAYSIA) ||
                               calendar_language == MAKELANGID(LANG_MALAY, SUBLANG_MALAY_MALAYSIA);
  BOOL lunar_date, persian_date, hebrew_date;
  BOOL gregorian_alternate = FALSE, us_gregorian_alternate = FALSE;
  BOOL japanese_locale = IS_LCID_JAPANESE(calendar_lcid), japanese_era;
  PCJAPANESE_ERA era = NULL;
  DWORD calendar = 0, korean_year_offset = 0;
  WORD calendar_month;
#endif

  ASSERT(dwKind == DATE_DATEVARSONLY || dwKind == TIME_TIMEVARSONLY);

  /* Verify our arguments */
  if ((cchOut && !lpStr) || !(node = NLS_GetFormats(lcid, dwFlags, name)))
    goto invalid_parameter;

  if (!NLS_IsValidDateTimeFlags(dwFlags, dwKind, lpFormat != NULL))
    goto invalid_flags;

  if (dwKind == TIME_TIMEVARSONLY && name[0] && !time_locale_flags)
  {
    WCHAR user_name[LOCALE_NAME_MAX_LENGTH];
    DWORD error = GetLastError();

    if (!GetUserDefaultLocaleName(user_name, ARRAY_SIZE(user_name)) || strcmpiW(name, user_name))
      time_locale_flags = LOCALE_NOUSEROVERRIDE;
    SetLastError(error);
  }

#ifdef __REACTOS__
  if (dwKind == DATE_DATEVARSONLY && (dwFlags & DATE_USE_ALT_CALENDAR))
  {
    DWORD error = GetLastError();
    DWORD optional_calendar = 0;

    if (NLS_QueryFormatField(lcid, name, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                             (LPWSTR)&optional_calendar, sizeof(optional_calendar) / sizeof(WCHAR)))
    {
      if (optional_calendar == CAL_GREGORIAN_US)
      {
        calendar = CAL_GREGORIAN_US;
        us_gregorian_alternate = TRUE;
      }
      else if (korean_locale)
        calendar = optional_calendar == CAL_KOREA ? CAL_KOREA : CAL_GREGORIAN;
      else if (optional_calendar == CAL_JAPAN)
        japanese_locale = TRUE;
      else if (optional_calendar == CAL_GREGORIAN && !thai_locale)
      {
        DWORD default_calendar;

        if (NLS_QueryFormatField(lcid, name, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                                 (LPWSTR)&default_calendar, sizeof(default_calendar) / sizeof(WCHAR)) &&
            default_calendar == CAL_PERSIAN)
        {
          calendar = CAL_GREGORIAN;
          gregorian_alternate = TRUE;
        }
      }
      else if (optional_calendar == CAL_HIJRI || optional_calendar == CAL_HEBREW ||
               optional_calendar == CAL_UMALQURA)
        calendar = optional_calendar;
      else if (!optional_calendar)
      {
        DWORD active_calendar;

        if (NLS_QueryFormatField(lcid, name, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER |
                                 (dwFlags & LOCALE_NOUSEROVERRIDE), (LPWSTR)&active_calendar,
                                 sizeof(active_calendar) / sizeof(WCHAR)) &&
            active_calendar == CAL_GREGORIAN)
          calendar = CAL_GREGORIAN;
      }
    }
    SetLastError(error);
  }
#endif

  if (dwFlags & DATE_AUTOLAYOUT)
  {
    ASSERT(dwKind == DATE_DATEVARSONLY);
#ifdef __REACTOS__
    if (us_gregorian_alternate)
      dwReading = DATE_LTRREADING;
    else if (calendar == CAL_HEBREW && (dwFlags & DATE_USE_ALT_CALENDAR))
      dwReading = DATE_RTLREADING;
    else
#endif
      dwReading = NLS_GetAutoLayoutReading(lcid, name, dwFlags, lpTime, lpFormat);
    if (!dwReading)
      return 0;
    dwFlags = (dwFlags & ~DATE_AUTOLAYOUT) | dwReading;
  }
  if (dwKind == DATE_DATEVARSONLY && (dwFlags & DATE_LTRREADING))
    wcMark = 0x200E;
  else if (dwKind == DATE_DATEVARSONLY && (dwFlags & DATE_RTLREADING))
    wcMark = 0x200F;
  dwFlags |= dwKind;

#ifdef __REACTOS__
  if (dwKind == DATE_DATEVARSONLY && (!(dwFlags & DATE_USE_ALT_CALENDAR) || thai_alternate_picture))
  {
    DWORD error = GetLastError();

    if (!NLS_QueryFormatField(lcid, name,
                              LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER | (dwFlags & LOCALE_NOUSEROVERRIDE),
                              (LPWSTR)&calendar, sizeof(calendar) / sizeof(WCHAR)))
      calendar = 0;
    if (thai_alternate_picture)
      calendar = calendar == CAL_THAI ? CAL_GREGORIAN : 0;
    SetLastError(error);
  }

  lunar_date = (calendar == CAL_HIJRI &&
                ((dwFlags & DATE_USE_ALT_CALENDAR) || malaysian_hijri_locale || arabic_locale)) ||
               (calendar == CAL_UMALQURA && (arabic_locale || (dwFlags & DATE_USE_ALT_CALENDAR)));

  persian_date = calendar == CAL_PERSIAN;
  hebrew_date = calendar == CAL_HEBREW && (dwFlags & DATE_USE_ALT_CALENDAR);

  if (calendar == CAL_KOREA)
  {
    DWORD error = GetLastError();

    NLS_QueryCalendarField(lcid, name, calendar, CAL_IYEAROFFSETRANGE | CAL_RETURN_NUMBER,
                           NULL, 0, &korean_year_offset);
    SetLastError(error);
  }

  japanese_era = dwKind == DATE_DATEVARSONLY && japanese_locale &&
                 (calendar == CAL_JAPAN || (dwFlags & DATE_USE_ALT_CALENDAR));

  if (!lpFormat && dwKind == DATE_DATEVARSONLY)
  {
    CALID picture_calendar = 0;

    if ((dwFlags & DATE_USE_ALT_CALENDAR) && japanese_locale)
      picture_calendar = CAL_JAPAN;
    else if (lunar_date && ((dwFlags & DATE_USE_ALT_CALENDAR) ||
                            (calendar == CAL_UMALQURA && ((dwFlags & LOCALE_NOUSEROVERRIDE) ||
                                                          calendar_lcid != GetUserDefaultLCID()))))
      picture_calendar = calendar;
    else if (hebrew_date)
      picture_calendar = CAL_HEBREW;
    else if (persian_date && ((dwFlags & LOCALE_NOUSEROVERRIDE) || calendar_lcid != GetUserDefaultLCID()))
      picture_calendar = CAL_PERSIAN;
    else if (calendar == CAL_KOREA && ((dwFlags & (DATE_USE_ALT_CALENDAR | LOCALE_NOUSEROVERRIDE)) ||
                                       calendar_lcid != GetUserDefaultLCID()))
      picture_calendar = CAL_KOREA;
    else if (thai_locale)
    {
      if (dwFlags & DATE_USE_ALT_CALENDAR)
        picture_calendar = CAL_GREGORIAN;
      else if (calendar == CAL_THAI && ((dwFlags & LOCALE_NOUSEROVERRIDE) || calendar_lcid != GetUserDefaultLCID()))
        picture_calendar = CAL_THAI;
    }
    else if (gregorian_alternate)
      picture_calendar = CAL_GREGORIAN;
    else if (us_gregorian_alternate)
      picture_calendar = CAL_GREGORIAN_US;

    if (picture_calendar)
    {
      DWORD error = GetLastError();
      CALTYPE type = CAL_SSHORTDATE;

      if (dwFlags & DATE_YEARMONTH)
        type = CAL_SYEARMONTH;
      else if (dwFlags & DATE_LONGDATE)
        type = CAL_SLONGDATE;
      if (NLS_QueryCalendarField(lcid, name, picture_calendar, type | CAL_NOUSEROVERRIDE,
                                 builtin_format, ARRAY_SIZE(builtin_format), NULL) > 1)
        lpFormat = builtin_format;
      SetLastError(error);
    }
  }
#endif

  if (!lpFormat)
  {
    LCTYPE type;

    /* Use the appropriate default format */
    if (dwFlags & DATE_DATEVARSONLY)
    {
      if (dwFlags & DATE_YEARMONTH)
      {
        type = LOCALE_SYEARMONTH;
        lpFormat = GetYearMonth(node);
      }
      else if (dwFlags & DATE_LONGDATE)
      {
        type = LOCALE_SLONGDATE;
        lpFormat = GetLongDate(node);
      }
      else
      {
        type = LOCALE_SSHORTDATE;
        lpFormat = GetShortDate(node);
      }

      if (dwFlags & (DATE_USE_ALT_CALENDAR | LOCALE_NOUSEROVERRIDE))
        type = 0;
    }
    else
    {
      type = (dwFlags & (TIME_NOSECONDS | TIME_NOMINUTESORSECONDS)) ? LOCALE_SSHORTTIME : LOCALE_STIMEFORMAT;
      type |= time_locale_flags;
      lpFormat = GetTime(node);
    }

    if (type)
    {
      DWORD error = GetLastError();

      if (NLS_QueryFormatField(lcid, name, type, builtin_format, ARRAY_SIZE(builtin_format)))
        lpFormat = builtin_format;
      SetLastError(error);
    }
  }

  if (!lpTime)
  {
    GetLocalTime(&st); /* Default to current time */
    lpTime = &st;
  }
  else
  {
    if (dwFlags & DATE_DATEVARSONLY)
    {
      FILETIME ftTmp;

      /* Verify the date and correct the D.O.W. if needed */
      memset(&st, 0, sizeof(st));
      st.wYear = lpTime->wYear;
      st.wMonth = lpTime->wMonth;
      st.wDay = lpTime->wDay;

      if (st.wDay > 31 || st.wMonth > 12 || !SystemTimeToFileTime(&st, &ftTmp))
        goto invalid_parameter;

      FileTimeToSystemTime(&ftTmp, &st);
      lpTime = &st;
    }

    if (dwFlags & TIME_TIMEVARSONLY)
    {
      /* Verify the time */
      if (lpTime->wHour > 23 || lpTime->wMinute > 59 ||
          lpTime->wSecond > 60 || lpTime->wMilliseconds > 999)
        goto invalid_parameter;
    }
  }

#ifdef __REACTOS__
  calendar_month = us_gregorian_alternate ? lpTime->wMonth : 0;
  if (lunar_date || persian_date || hebrew_date)
  {
    DWORD error = GetLastError();

    if (!NLS_ConvertDateFields(&st, calendar, &calendar_month))
      goto invalid_parameter;
    SetLastError(error);
  }

  if (japanese_era)
  {
    DWORD error = GetLastError();

    era = JapaneseEra_Find(lpTime);
    SetLastError(error);
  }
#endif

  if (dwKind == TIME_TIMEVARSONLY)
  {
    BOOL morning = lpTime->wHour < 12;

    if ((dwFlags & (TIME_NOSECONDS | TIME_NOMINUTESORSECONDS)) && wcschr(lpFormat, '\''))
      terminal_time_literal = NLS_FindTerminalTimeLiteral(lpFormat, dwFlags);

    time_marker = morning ? GetAM(node) : GetPM(node);
    if (!(dwFlags & TIME_NOTIMEMARKER))
    {
      DWORD error = GetLastError();
      LCTYPE type = (morning ? LOCALE_S1159 : LOCALE_S2359) | time_locale_flags;

      if (wcsstr(lpFormat, L"ttt"))
      {
        LCTYPE shortest_type = morning ? LOCALE_SSHORTESTAM : LOCALE_SSHORTESTPM;

        shortest_time_marker = time_marker;
        if (NLS_QueryFormatField(lcid, name, shortest_type | LOCALE_NOUSEROVERRIDE,
                                 shortest_time_marker_buffer, ARRAY_SIZE(shortest_time_marker_buffer)))
          shortest_time_marker = shortest_time_marker_buffer;
      }
      if ((name[0] || (!time_locale_flags && ConvertDefaultLocale(lcid) == GetUserDefaultLCID())) &&
          NLS_QueryFormatField(lcid, name, type, time_marker_buffer, ARRAY_SIZE(time_marker_buffer)))
        time_marker = time_marker_buffer;
      SetLastError(error);
    }
    if (cchOut > 0 && !(dwFlags & TIME_NOTIMEMARKER) &&
        (!*time_marker || (shortest_time_marker && !*shortest_time_marker)))
      defer_time_overrun = TRUE;
  }

  /* Format the output */
  while (*lpFormat)
  {
    BOOL terminal_literal = terminal_time_literal && lpFormat >= terminal_time_literal;

    if (terminal_literal && IsTimeFmtChar(*lpFormat))
      break;

    if (IsLiteralMarker(*lpFormat))
    {
      if (wcMark)
      {
        if (!cchOut)
          cchWritten++;
        else if (cchWritten >= cchOut)
          goto overrun;
        else
          lpStr[cchWritten++] = wcMark;
      }

      /* Start of a literal string */
      lpFormat++;

      /* Loop until the end of the literal marker or end of the string */
      while (*lpFormat)
      {
        if (IsLiteralMarker(*lpFormat))
        {
          lpFormat++;
          if (!IsLiteralMarker(*lpFormat))
            break; /* Terminating literal marker */
        }

        if (!skipped_time_field && (!terminal_literal || !IsLiteralMarker(*lpFormat)))
        {
          if (cchOut && cchWritten < cchOut)
            lpStr[cchWritten] = *lpFormat;
          else if (cchOut && !defer_time_overrun)
            goto overrun;
          cchWritten++;
        }
        lpFormat++;
      }
    }
    else if ((dwFlags & DATE_DATEVARSONLY && IsDateFmtChar(*lpFormat)) ||
             (dwFlags & TIME_TIMEVARSONLY && IsTimeFmtChar(*lpFormat)))
    {
      WCHAR buff[32], fmtChar;
      LPCWSTR szAdd = NULL;
      DWORD dwVal = 0;
      int   count = 0, dwLen;

      skipped_time_field = 0;

      if (wcMark)
      {
        if (!cchOut)
          cchWritten++;
        else if (cchWritten >= cchOut)
          goto overrun;
        else
          lpStr[cchWritten++] = wcMark;
      }

      fmtChar = *lpFormat;
      while (*lpFormat == fmtChar)
      {
        count++;
        lpFormat++;
      }
      buff[0] = '\0';

      if (fmtChar != 'M') d_dd_formatted = FALSE;
      switch(fmtChar)
      {
      case 'd':
#ifdef __REACTOS__
        if (hebrew_date && count < 3)
        {
          NLS_FormatHebrewNumber(buff, lpTime->wDay);
          szAdd = buff;
          break;
        }
        if ((lunar_date || persian_date || hebrew_date || us_gregorian_alternate) && count >= 3)
        {
          DWORD error = GetLastError();
          CALTYPE type = count >= 4 ? CAL_SDAYNAME1 : CAL_SABBREVDAYNAME1;

          if (!NLS_QueryCalendarField(lcid, name, calendar, type + (lpTime->wDayOfWeek + 6) % 7,
                                      buff, ARRAY_SIZE(buff), NULL))
            goto invalid_parameter;
          SetLastError(error);
          szAdd = buff;
          break;
        }
#endif
        if (count >= 4)
          szAdd = GetLongDay(node, (lpTime->wDayOfWeek + 6) % 7);
        else if (count == 3)
          szAdd = GetShortDay(node, (lpTime->wDayOfWeek + 6) % 7);
        else
        {
          dwVal = lpTime->wDay;
          szAdd = buff;
          d_dd_formatted = TRUE;
        }
        break;

      case 'M':
      {
        BOOL previous_numeric_day = d_dd_formatted;

        d_dd_formatted = FALSE;
#ifdef __REACTOS__
        if (hebrew_date && count < 3)
        {
          NLS_FormatHebrewNumber(buff, lpTime->wMonth);
          szAdd = buff;
          break;
        }
        if ((lunar_date || persian_date || hebrew_date || us_gregorian_alternate) && count >= 3)
        {
          DWORD error = GetLastError();
          CALTYPE type = count >= 4 ? CAL_SMONTHNAME1 : CAL_SABBREVMONTHNAME1;

          if (!NLS_QueryCalendarField(lcid, name, calendar, type + calendar_month - 1, buff, ARRAY_SIZE(buff), NULL))
            goto invalid_parameter;
          SetLastError(error);
          szAdd = buff;
          break;
        }
#endif
        if (count >= 3)
        {
          unsigned int month = lpTime->wMonth - 1;
          BOOL use_genitive = previous_numeric_day;

          szAdd = count >= 4 ? GetLongMonth(node, month) : GetShortMonth(node, month);
          if (!use_genitive)
          {
            if (!next_day_context || next_day_context < lpFormat)
              next_day_context = NLS_NextDayContext(lpFormat);
            use_genitive = *next_day_context == 'd' &&
                           (next_day_context[1] != 'd' || next_day_context[2] != 'd');
          }
          if (use_genitive)
          {
            if (count >= 4)
            {
              LPCWSTR genitive = GetGenitiveMonth(node, month);

              if (genitive && *genitive) szAdd = genitive;
            }
            else
            {
              DWORD error = GetLastError();
              LCTYPE type = (LOCALE_SABBREVMONTHNAME1 + month) | LOCALE_RETURN_GENITIVE_NAMES |
                            (dwFlags & LOCALE_NOUSEROVERRIDE);

              if (NLS_QueryFormatField(lcid, name, type, genitive_month_buffer,
                                       ARRAY_SIZE(genitive_month_buffer)) && *genitive_month_buffer)
                szAdd = genitive_month_buffer;
              SetLastError(error);
            }
          }
        }
        else
        {
          dwVal = lpTime->wMonth;
          szAdd = buff;
        }
        break;
      }

      case 'y':
#ifdef __REACTOS__
        if (hebrew_date)
        {
          NLS_FormatHebrewNumber(buff, lpTime->wYear % 1000);
          szAdd = buff;
          break;
        }
        if (era)
        {
          if (count >= 2)
            count = 2;
          dwVal = lpTime->wYear - era->wYear + 1;
          if (dwVal == 1 && (*lpFormat == 0x5e74 || (IsLiteralMarker(*lpFormat) && lpFormat[1] == 0x5e74)) &&
              JapaneseEra_IsFirstYearGannen())
          {
            buff[0] = 0x5143;
            buff[1] = 0;
          }
          szAdd = buff;
          break;
        }
#endif
        dwVal = lpTime->wYear;
#ifdef __REACTOS__
        if (calendar == CAL_THAI)
          dwVal += NLS_THAI_YEAR_OFFSET;
        else if (calendar == CAL_KOREA)
          dwVal += korean_year_offset;
#endif
        if (count >= 3)
        {
#ifdef __REACTOS__
          count = persian_date ? 1 : 4;
#else
          count = 4;
#endif
        }
        else
        {
          count = count > 2 ? 2 : count;
          dwVal %= 100;
        }
        szAdd = buff;
        break;

      case 'g':
#ifdef __REACTOS__
        if (calendar == CAL_THAI || calendar == CAL_KOREA || lunar_date || persian_date || hebrew_date ||
            us_gregorian_alternate || calendar == CAL_GREGORIAN ||
            (IS_LCID_JAPANESE(calendar_lcid) && calendar == CAL_GREGORIAN_US) ||
            ((!calendar || calendar == CAL_GREGORIAN_US) &&
             PRIMARYLANGID(LANGIDFROMLCID(calendar_lcid)) == LANG_ENGLISH))
        {
          DWORD error = GetLastError();
          CALID era_calendar = calendar ? calendar : CAL_GREGORIAN;
          CALTYPE type = CAL_SERASTRING | (dwFlags & CAL_NOUSEROVERRIDE);
          INT size = NLS_QueryCalendarField(lcid, name, era_calendar, type, buff, ARRAY_SIZE(buff), NULL);
          SetLastError(error);
          if (size > 1)
          {
            szAdd = buff;
            break;
          }
        }
        if (japanese_era)
        {
          PCJAPANESE_ERA name_era = era;

          if (!name_era)
          {
            DWORD count, error = GetLastError();

            name_era = JapaneseEra_GetTable(&count);
            SetLastError(error);
          }
          if (!name_era)
            goto invalid_parameter;

          RtlStringCbCopyW(buff, sizeof(buff), name_era->szEraName);
          szAdd = buff;
          break;
        }
        if (IS_LCID_JAPANESE(calendar_lcid))
        {
          buff[0] = 0x897F;
          buff[1] = 0x66A6;
          buff[2] = 0;
          szAdd = buff;
          break;
        }
#endif
        if (count == 2)
        {
          /* FIXME: Our GetCalendarInfo() does not yet support CAL_SERASTRING.
           *        When it is fixed, this string should be cached in 'node'.
           */
          FIXME("Should be using GetCalendarInfo(CAL_SERASTRING), defaulting to 'AD'\n");
          buff[0] = 'A'; buff[1] = 'D'; buff[2] = '\0';
        }
        else
        {
          buff[0] = 'g'; buff[1] = '\0'; /* Add a literal 'g' */
        }
        szAdd = buff;
        break;

      case 'h':
        if (!(dwFlags & TIME_FORCE24HOURFORMAT))
        {
          count = count > 2 ? 2 : count;
          dwVal = lpTime->wHour == 0 ? 12 : (lpTime->wHour - 1) % 12 + 1;
          szAdd = buff;
          break;
        }
        /* .. fall through if we are forced to output in 24 hour format */

      case 'H':
        count = count > 2 ? 2 : count;
        dwVal = lpTime->wHour;
        szAdd = buff;
        break;

      case 'm':
        /* FIXME: dropped minute, second and marker fields remove separators differently from Windows 11 when the format quotes text */
        if (dwFlags & TIME_NOMINUTESORSECONDS)
        {
          cchWritten = lastFormatPos; /* Skip */
          skipped_time_field = fmtChar;
        }
        else
        {
          count = count > 2 ? 2 : count;
          dwVal = lpTime->wMinute;
          szAdd = buff;
        }
        break;

      case 's':
        if (dwFlags & (TIME_NOSECONDS|TIME_NOMINUTESORSECONDS))
        {
          cchWritten = lastFormatPos; /* Skip */
          skipped_time_field = fmtChar;
        }
        else
        {
          count = count > 2 ? 2 : count;
          dwVal = lpTime->wSecond;
          szAdd = buff;
        }
        break;

      case 't':
        if (dwFlags & TIME_NOTIMEMARKER)
        {
          cchWritten = lastFormatPos; /* Skip */
          skipped_time_field = fmtChar;
        }
        else if (count == 3 && shortest_time_marker && *shortest_time_marker)
          szAdd = shortest_time_marker;
        else if (count == 3 || !*time_marker)
          cchWritten = lastFormatPos;
        else if (count == 1)
        {
          buff[0] = *time_marker;
          buff[1] = 0;
          szAdd = buff;
        }
        else
          szAdd = time_marker;
        break;
      }

      if (szAdd == buff && buff[0] == '\0')
      {
        static const WCHAR fmtW[] = {'%','.','*','d',0};
        /* We have a numeric value to add */
        snprintfW(buff, ARRAY_SIZE(buff), fmtW, count, dwVal);
      }

      dwLen = szAdd ? strlenW(szAdd) : 0;

      if (cchOut && dwLen)
      {
        INT available = cchWritten < cchOut ? cchOut - cchWritten : 0;

        if (available)
          memcpy(lpStr + cchWritten, szAdd, min(dwLen, available) * sizeof(WCHAR));
        if (dwLen >= available && !defer_time_overrun)
          goto overrun;
      }
      cchWritten += dwLen;
      lastFormatPos = cchWritten; /* Save position of last output format text */
    }
    else
    {
      /* Literal character */
      if (!terminal_literal && (!skipped_time_field || (skipped_time_field != 't' && *lpFormat == ' ')))
      {
        if (cchOut && cchWritten < cchOut)
          lpStr[cchWritten] = *lpFormat;
        else if (cchOut && !defer_time_overrun)
          goto overrun;
        cchWritten++;
      }
      lpFormat++;
    }
  }

  if (skipped_time_field)
    cchWritten = lastFormatPos;

  /* Final string terminator and sanity check */
  if (cchOut)
  {
   if (cchWritten >= cchOut)
     goto overrun;
   else
     lpStr[cchWritten] = '\0';
  }
  cchWritten++; /* Include terminating NUL */

  TRACE("returning length=%d, output=%s\n", cchWritten, debugstr_w(lpStr));
  return cchWritten;

overrun:
  TRACE("returning 0, (ERROR_INSUFFICIENT_BUFFER)\n");
  SetLastError(ERROR_INSUFFICIENT_BUFFER);
  return 0;

invalid_parameter:
  SetLastError(ERROR_INVALID_PARAMETER);
  return 0;

invalid_flags:
  SetLastError(ERROR_INVALID_FLAGS);
  return 0;
}

/******************************************************************************
 * NLS_GetDateTimeFormatA <internal>
 *
 * ASCII wrapper for GetDateFormatA/GetTimeFormatA.
 */
static INT NLS_GetDateTimeFormatA(LCID lcid, DWORD dwFlags, DWORD dwKind,
                                  const SYSTEMTIME* lpTime,
                                  LPCSTR lpFormat, LPSTR lpStr, INT cchOut)
{
  DWORD cp = CP_ACP;
  WCHAR szFormat[128], szOut[128], name[LOCALE_NAME_MAX_LENGTH];
  INT iRet;

  TRACE("(0x%04x,0x%08x,%p,%s,%p,%d)\n", lcid, dwFlags, lpTime,
        debugstr_a(lpFormat), lpStr, cchOut);

  if (NLS_IsUnicodeOnlyLcid(lcid) || !NLS_GetFormatLocaleName(lcid, NULL, name))
  {
    SetLastError(ERROR_INVALID_PARAMETER);
    return 0;
  }

  if (!(dwFlags & LOCALE_USE_CP_ACP))
  {
    const NLS_FORMAT_NODE *node = NLS_GetFormats(lcid, dwFlags, name);
    if (!node)
    {
      SetLastError(ERROR_INVALID_PARAMETER);
      return 0;
    }

    cp = node->dwCodePage;
  }

  if (cchOut < 0 || (cchOut && !lpStr))
  {
    SetLastError(ERROR_INVALID_PARAMETER);
    return 0;
  }

  if (dwKind == DATE_DATEVARSONLY && (dwFlags & (DATE_LTRREADING | DATE_RTLREADING)))
  {
    DWORD error = GetLastError();
    WCHAR mark = dwFlags & DATE_RTLREADING ? 0x200F : 0x200E;
    WCHAR decoded;
    CHAR encoded[8];
    INT len = WideCharToMultiByte(cp, 0, &mark, 1, encoded, ARRAY_SIZE(encoded), NULL, NULL);

    if (!len || MultiByteToWideChar(cp, 0, encoded, len, &decoded, 1) != 1 || decoded != mark)
    {
      SetLastError(ERROR_INVALID_FLAGS);
      return 0;
    }
    SetLastError(error);
  }

  if (lpFormat)
    MultiByteToWideChar(cp, 0, lpFormat, -1, szFormat, ARRAY_SIZE(szFormat));

  iRet = NLS_GetDateTimeFormatW(lcid, name, dwFlags, dwKind, lpTime, lpFormat ? szFormat : NULL,
                                szOut, ARRAY_SIZE(szOut));
  if (iRet)
    iRet = WideCharToMultiByte(cp, 0, szOut, -1, lpStr, cchOut, 0, 0);
  return iRet;
}

static INT NLS_FormatDateTimeW(LCID lcid, LPCWSTR requested, DWORD flags, DWORD kind,
                               const SYSTEMTIME *time, LPCWSTR picture, LPWSTR output, INT count)
{
  WCHAR name[LOCALE_NAME_MAX_LENGTH];

  if (!NLS_GetFormatLocaleName(lcid, requested, name))
    return 0;
  return NLS_GetDateTimeFormatW(lcid, name, flags, kind, time, picture, output, count);
}

/******************************************************************************
 * GetDateFormatA [KERNEL32.@]
 *
 * Format a date for a given locale.
 *
 * PARAMS
 *  lcid      [I] Locale to format for
 *  dwFlags   [I] LOCALE_ and DATE_ flags from "winnls.h"
 *  lpTime    [I] Date to format
 *  lpFormat  [I] Format string, or NULL to use the system defaults
 *  lpDateStr [O] Destination for formatted string
 *  cchOut    [I] Size of lpDateStr, or 0 to calculate the resulting size
 *
 * NOTES
 *  - If lpFormat is NULL, lpDateStr will be formatted according to the format
 *    details returned by GetLocaleInfoA() and modified by dwFlags.
 *  - lpFormat is a string of characters and formatting tokens. Any characters
 *    in the string are copied verbatim to lpDateStr, with tokens being replaced
 *    by the date values they represent.
 *  - The following tokens have special meanings in a date format string:
 *|  Token  Meaning
 *|  -----  -------
 *|  d      Single digit day of the month (no leading 0)
 *|  dd     Double digit day of the month
 *|  ddd    Short name for the day of the week
 *|  dddd   Long name for the day of the week
 *|  M      Single digit month of the year (no leading 0)
 *|  MM     Double digit month of the year
 *|  MMM    Short name for the month of the year
 *|  MMMM   Long name for the month of the year
 *|  y      Double digit year number (no leading 0)
 *|  yy     Double digit year number
 *|  yyyy   Four digit year number
 *|  gg     Era string, for example 'AD'.
 *  - To output any literal character that could be misidentified as a token,
 *    enclose it in single quotes.
 *  - The Ascii version of this function fails if lcid is Unicode only.
 *
 * RETURNS
 *  Success: The number of character written to lpDateStr, or that would
 *           have been written, if cchOut is 0.
 *  Failure: 0. Use GetLastError() to determine the cause.
 */
INT WINAPI GetDateFormatA( LCID lcid, DWORD dwFlags, const SYSTEMTIME* lpTime,
                           LPCSTR lpFormat, LPSTR lpDateStr, INT cchOut)
{
  TRACE("(0x%04x,0x%08x,%p,%s,%p,%d)\n",lcid, dwFlags, lpTime,
        debugstr_a(lpFormat), lpDateStr, cchOut);

  return NLS_GetDateTimeFormatA(lcid, dwFlags, DATE_DATEVARSONLY, lpTime,
                                lpFormat, lpDateStr, cchOut);
}

/******************************************************************************
 * GetDateFormatEx [KERNEL32.@]
 *
 * Format a date for a given locale.
 *
 * PARAMS
 *  localename [I] Locale to format for
 *  flags      [I] LOCALE_ and DATE_ flags from "winnls.h"
 *  date       [I] Date to format
 *  format     [I] Format string, or NULL to use the locale defaults
 *  outbuf     [O] Destination for formatted string
 *  bufsize    [I] Size of outbuf, or 0 to calculate the resulting size
 *  calendar   [I] Reserved, must be NULL
 *
 * See GetDateFormatA for notes.
 *
 * RETURNS
 *  Success: The number of characters written to outbuf, or that would have
 *           been written if bufsize is 0.
 *  Failure: 0. Use GetLastError() to determine the cause.
 */
INT WINAPI GetDateFormatEx(LPCWSTR localename, DWORD flags,
                           const SYSTEMTIME* date, LPCWSTR format,
                           LPWSTR outbuf, INT bufsize, LPCWSTR calendar)
{
  LCID lcid;

  TRACE("(%s,0x%08x,%p,%s,%p,%d,%s)\n", debugstr_w(localename), flags,
        date, debugstr_w(format), outbuf, bufsize, debugstr_w(calendar));

  /* Parameter is currently reserved and Windows errors if set */
  if (calendar != NULL)
  {
    SetLastError(ERROR_INVALID_PARAMETER);
    return 0;
  }

  lcid = LocaleNameToLCID(localename, 0);
#ifdef __REACTOS__
  if (localename)
  {
    LANGID language = PRIMARYLANGID(LANGIDFROMLCID(lcid));
    DWORD error = GetLastError();
    DWORD active_calendar = 0;
    INT size = GetLocaleInfoEx(localename, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER |
                               (flags & LOCALE_NOUSEROVERRIDE), (LPWSTR)&active_calendar,
                               sizeof(active_calendar) / sizeof(WCHAR));

    SetLastError(error);
    if (size && active_calendar == CAL_PERSIAN)
      return NLS_GetDateTimeFormatW(lcid, localename, flags, DATE_DATEVARSONLY, date,
                                    format, outbuf, bufsize);

    if ((language == LANG_JAPANESE || language == LANG_KOREAN) &&
        LocaleNameToLCID(localename, LOCALE_ALLOW_NEUTRAL_NAMES) ==
        MAKELCID(MAKELANGID(language, SUBLANG_NEUTRAL), SORT_DEFAULT))
      return NLS_GetDateTimeFormatW(lcid, language == LANG_JAPANESE ? L"ja" : L"ko",
                                    flags, DATE_DATEVARSONLY, date, format, outbuf, bufsize);
  }
#endif
  return NLS_FormatDateTimeW(lcid, localename, flags, DATE_DATEVARSONLY, date, format, outbuf, bufsize);
}

/******************************************************************************
 * GetDateFormatW	[KERNEL32.@]
 *
 * See GetDateFormatA.
 */
INT WINAPI GetDateFormatW(LCID lcid, DWORD dwFlags, const SYSTEMTIME* lpTime,
                          LPCWSTR lpFormat, LPWSTR lpDateStr, INT cchOut)
{
  TRACE("(0x%04x,0x%08x,%p,%s,%p,%d)\n", lcid, dwFlags, lpTime,
        debugstr_w(lpFormat), lpDateStr, cchOut);

  return NLS_FormatDateTimeW(lcid, NULL, dwFlags, DATE_DATEVARSONLY, lpTime,
                                lpFormat, lpDateStr, cchOut);
}

/******************************************************************************
 *		GetTimeFormatA	[KERNEL32.@]
 *
 * Format a time for a given locale.
 *
 * PARAMS
 *  lcid      [I] Locale to format for
 *  dwFlags   [I] LOCALE_ and TIME_ flags from "winnls.h"
 *  lpTime    [I] Time to format
 *  lpFormat  [I] Formatting overrides
 *  lpTimeStr [O] Destination for formatted string
 *  cchOut    [I] Size of lpTimeStr, or 0 to calculate the resulting size
 *
 * NOTES
 *  - If lpFormat is NULL, lpszValue will be formatted according to the format
 *    details returned by GetLocaleInfoA() and modified by dwFlags.
 *  - lpFormat is a string of characters and formatting tokens. Any characters
 *    in the string are copied verbatim to lpTimeStr, with tokens being replaced
 *    by the time values they represent.
 *  - The following tokens have special meanings in a time format string:
 *|  Token  Meaning
 *|  -----  -------
 *|  h      Hours with no leading zero (12-hour clock)
 *|  hh     Hours with full two digits (12-hour clock)
 *|  H      Hours with no leading zero (24-hour clock)
 *|  HH     Hours with full two digits (24-hour clock)
 *|  m      Minutes with no leading zero
 *|  mm     Minutes with full two digits
 *|  s      Seconds with no leading zero
 *|  ss     Seconds with full two digits
 *|  t      Short time marker (e.g. "A" or "P")
 *|  tt     Long time marker (e.g. "AM", "PM")
 *  - To output any literal character that could be misidentified as a token,
 *    enclose it in single quotes.
 *  - The Ascii version of this function fails if lcid is Unicode only.
 *
 * RETURNS
 *  Success: The number of character written to lpTimeStr, or that would
 *           have been written, if cchOut is 0.
 *  Failure: 0. Use GetLastError() to determine the cause.
 */
INT WINAPI GetTimeFormatA(LCID lcid, DWORD dwFlags, const SYSTEMTIME* lpTime,
                          LPCSTR lpFormat, LPSTR lpTimeStr, INT cchOut)
{
  TRACE("(0x%04x,0x%08x,%p,%s,%p,%d)\n",lcid, dwFlags, lpTime,
        debugstr_a(lpFormat), lpTimeStr, cchOut);

  return NLS_GetDateTimeFormatA(lcid, dwFlags, TIME_TIMEVARSONLY, lpTime,
                                lpFormat, lpTimeStr, cchOut);
}

/******************************************************************************
 * GetTimeFormatEx [KERNEL32.@]
 *
 * Format a date for a given locale.
 *
 * PARAMS
 *  localename [I] Locale to format for
 *  flags      [I] LOCALE_ and TIME_ flags from "winnls.h"
 *  time       [I] Time to format
 *  format     [I] Formatting overrides
 *  outbuf     [O] Destination for formatted string
 *  bufsize    [I] Size of outbuf, or 0 to calculate the resulting size
 *
 * See GetTimeFormatA for notes.
 *
 * RETURNS
 *  Success: The number of characters written to outbuf, or that would have
 *           have been written if bufsize is 0.
 *  Failure: 0. Use GetLastError() to determine the cause.
 */
INT WINAPI GetTimeFormatEx(LPCWSTR localename, DWORD flags,
                           const SYSTEMTIME* time, LPCWSTR format,
                           LPWSTR outbuf, INT bufsize)
{
  TRACE("(%s,0x%08x,%p,%s,%p,%d)\n", debugstr_w(localename), flags, time,
        debugstr_w(format), outbuf, bufsize);

  return NLS_FormatDateTimeW(LocaleNameToLCID(localename, 0), localename,
                             flags, TIME_TIMEVARSONLY, time, format,
                                outbuf, bufsize);
}

/******************************************************************************
 *		GetTimeFormatW	[KERNEL32.@]
 *
 * See GetTimeFormatA.
 */
INT WINAPI GetTimeFormatW(LCID lcid, DWORD dwFlags, const SYSTEMTIME* lpTime,
                          LPCWSTR lpFormat, LPWSTR lpTimeStr, INT cchOut)
{
  TRACE("(0x%04x,0x%08x,%p,%s,%p,%d)\n",lcid, dwFlags, lpTime,
        debugstr_w(lpFormat), lpTimeStr, cchOut);

  return NLS_FormatDateTimeW(lcid, NULL, dwFlags, TIME_TIMEVARSONLY, lpTime,
                                lpFormat, lpTimeStr, cchOut);
}

/* Number parsing state flags */
#define NF_ISNEGATIVE 0x1  /* '-' found */
#define NF_ISREAL     0x2  /* '.' found */
#define NF_DIGITS     0x4  /* '0'-'9' found */
#define NF_DIGITS_OUT 0x8  /* Digits before the '.' found */
#define NF_ROUND      0x10 /* Number needs to be rounded */

/* Formatting options for Numbers */
#define NLS_NEG_PARENS      0 /* "(1.1)" */
#define NLS_NEG_LEFT        1 /* "-1.1"  */
#define NLS_NEG_LEFT_SPACE  2 /* "- 1.1" */
#define NLS_NEG_RIGHT       3 /* "1.1-"  */
#define NLS_NEG_RIGHT_SPACE 4 /* "1.1 -" */

/**************************************************************************
 *              GetNumberFormatW	(KERNEL32.@)
 *
 * See GetNumberFormatA.
 */
static void NLS_GroupingToString(UINT grouping, WCHAR *buffer)
{
    UINT last_digit = grouping % 10;
    WCHAR tmp[10], *p = tmp;

    if (last_digit == 0)
    {
        grouping /= 10;
        if (grouping % 10 == 0)
            last_digit = ~0;
    }

    while (grouping)
    {
        *p++ = '0' + grouping % 10;
        grouping /= 10;
    }
    while (p > tmp)
    {
        *buffer++ = *(--p);
        if (p > tmp) *buffer++ = ';';
    }
    if (last_digit != 0)
    {
        *buffer++ = ';';
        *buffer++ = '0';
        if (last_digit == ~0)
        {
            *buffer++ = ';';
            *buffer++ = '0';
        }
    }
    *buffer = 0;
}

static WCHAR *NLS_PrependStr(WCHAR *end, const WCHAR *str)
{
    UINT len = strlenW(str);
    return memcpy(end - len, str, len * sizeof(WCHAR));
}

static WCHAR *NLS_FormatNumber(WCHAR *end, const WCHAR *value, const WCHAR *decimal_sep,
                               const WCHAR *thousand_sep, const WCHAR *grouping, UINT digits, BOOL lzero)
{
    BOOL round = FALSE, repeat = FALSE;
    UINT i, len = 0, prev = ~0;
    const WCHAR *frac = NULL;

    *(--end) = 0;

    for (i = 0; value[i]; i++)
    {
        if (value[i] >= '0' && value[i] <= '9') continue;
        if (value[i] != '.') return NULL;
        if (frac) return NULL;
        frac = value + i + 1;
    }

    len = frac ? strlenW(frac) : 0;

    if (len > digits)
    {
        round = frac[digits] >= '5';
        len = digits;
    }
    while (digits > len)
    {
        (*--end) = '0';
        digits--;
    }
    while (len)
    {
        WCHAR ch = frac[--len];
        if (round)
        {
            if (ch != '9')
            {
                ch++;
                round = FALSE;
            }
            else ch = '0';
        }
        *(--end) = ch;
    }
    if (*end) end = NLS_PrependStr(end, decimal_sep);

    len = frac ? frac - value - 1 : strlenW(value);

    while (len && *value == '0')
    {
        value++;
        len--;
    }
    if (len) lzero = FALSE;

    while (grouping[0] == '0' && grouping[1] == ';')
        grouping += 2;

    while (len)
    {
        UINT limit = prev;

        if (!repeat)
        {
            limit = *grouping - '0';
            if (grouping[1] == ';')
            {
                grouping += 2;
                if (limit)
                    prev = limit;
                else
                {
                    prev = ~0;
                    if (grouping[0] == '0' && grouping[1] != ';')
                    {
                        repeat = TRUE;
                        limit = prev;
                    }
                }
            }
            else
            {
                repeat = TRUE;
                if (!limit)
                    limit = prev;
                else
                    prev = ~0;
            }
        }

        while (len && limit--)
        {
            WCHAR ch = value[--len];
            if (round)
            {
                if (ch != '9')
                {
                    ch++;
                    round = FALSE;
                }
                else ch = '0';
            }
            *(--end) = ch;
        }
        if (len) end = NLS_PrependStr(end, thousand_sep);
    }
    if (round) *(--end) = '1';
    else if (lzero) *(--end) = '0';
    return end;
}

static INT NLS_ReturnFormatted(const WCHAR *num, WCHAR *buffer, int len)
{
    INT ret = strlenW(num) + 1;

    if (!len) return ret;
    lstrcpynW(buffer, num, len);
    if (ret > len)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return ret;
}

static INT NLS_FormatNumberW(LCID lcid, LPCWSTR name, DWORD dwFlags,
                            LPCWSTR lpszValue,  const NUMBERFMTW *lpFormat,
                            LPWSTR lpNumberStr, int cchOut)
{
    WCHAR *num, fmt_decimal[4], fmt_thousand[4], fmt_neg[5], grouping[24], output[256];
    const WCHAR *decimal_sep = fmt_decimal, *thousand_sep = fmt_thousand;
    DWORD digits, lzero, order;
    BOOL negative;

    TRACE("(0x%04x,0x%08x,%s,%p,%p,%d)\n", lcid, dwFlags, debugstr_w(lpszValue),
          lpFormat, lpNumberStr, cchOut);

    if (!lpszValue || cchOut < 0 || (cchOut > 0 && !lpNumberStr) || !IsValidLocale(ConvertDefaultLocale(lcid), 0))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    negative = (*lpszValue == '-');
    dwFlags &= LOCALE_NOUSEROVERRIDE;

    if (!lpFormat)
    {
        NLS_QueryFormatField(lcid, name, LOCALE_SGROUPING | dwFlags, grouping, ARRAY_SIZE(grouping));
        NLS_QueryFormatField(lcid, name, LOCALE_SDECIMAL | dwFlags, fmt_decimal, ARRAY_SIZE(fmt_decimal));
        NLS_QueryFormatField(lcid, name, LOCALE_STHOUSAND | dwFlags, fmt_thousand, ARRAY_SIZE(fmt_thousand));
        NLS_QueryFormatField(lcid, name, LOCALE_IDIGITS | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&digits, sizeof(DWORD) / sizeof(WCHAR));
        NLS_QueryFormatField(lcid, name, LOCALE_ILZERO | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&lzero, sizeof(DWORD) / sizeof(WCHAR));
        NLS_QueryFormatField(lcid, name, LOCALE_INEGNUMBER | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&order, sizeof(DWORD) / sizeof(WCHAR));
    }
    else
    {
        if (dwFlags)
        {
            SetLastError(ERROR_INVALID_FLAGS);
            return 0;
        }
        decimal_sep = lpFormat->lpDecimalSep;
        thousand_sep = lpFormat->lpThousandSep;
        NLS_GroupingToString(lpFormat->Grouping, grouping);
        digits = lpFormat->NumDigits;
        lzero = lpFormat->LeadingZero;
        order = lpFormat->NegativeOrder;
        if (!decimal_sep || !thousand_sep)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    if (negative)
    {
        lpszValue++;
        if (strchrW(lpszValue, '0') && !lpszValue[strspnW(lpszValue, L"0.")])
            negative = FALSE;
        else
            NLS_QueryFormatField(lcid, name, LOCALE_SNEGATIVESIGN | dwFlags, fmt_neg, ARRAY_SIZE(fmt_neg));
    }

    if (!(num = NLS_FormatNumber(output + ARRAY_SIZE(output) - 6, lpszValue,
                                 decimal_sep, thousand_sep, grouping, digits, lzero)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!*num && strpbrkW(lpszValue, L"0123456789"))
        num = NLS_PrependStr(num, L"0");

    if (negative)
    {
        switch (order)
        {
        case 0:
            num = NLS_PrependStr(num, L"(");
            strcatW(num, L")");
            break;
        case 2:
            num = NLS_PrependStr(num, L" ");
        case 1:
            num = NLS_PrependStr(num, fmt_neg);
            break;
        case 4:
            strcatW(num, L" ");
        case 3:
            strcatW(num, fmt_neg);
            break;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    return NLS_ReturnFormatted(num, lpNumberStr, cchOut);
}

INT WINAPI GetNumberFormatW(LCID lcid, DWORD flags, LPCWSTR value,
                            const NUMBERFMTW *format, LPWSTR buffer, INT count)
{
  WCHAR name[LOCALE_NAME_MAX_LENGTH];

  if (!NLS_GetFormatLocaleName(lcid, NULL, name))
    return 0;
  return NLS_FormatNumberW(lcid, name, flags, value, format, buffer, count);
}

/**************************************************************************
 *              GetNumberFormatEx	(KERNEL32.@)
 */
INT WINAPI GetNumberFormatEx(LPCWSTR name, DWORD flags,
                             LPCWSTR value, const NUMBERFMTW *format,
                             LPWSTR number, int numout)
{
  LCID lcid;
  WCHAR resolved[LOCALE_NAME_MAX_LENGTH];

  TRACE("(%s,0x%08x,%s,%p,%p,%d)\n", debugstr_w(name), flags,
        debugstr_w(value), format, number, numout);

  lcid = LocaleNameToLCID(name, 0);
  if (!lcid || !NLS_GetFormatLocaleName(lcid, name, resolved))
    return 0;

  return NLS_FormatNumberW(lcid, resolved, flags, value, format, number, numout);
}

/* Formatting states for Currencies. We use flags to avoid code duplication. */
#define CF_PARENS       0x1  /* Parentheses      */
#define CF_MINUS_LEFT   0x2  /* '-' to the left  */
#define CF_MINUS_RIGHT  0x4  /* '-' to the right */
#define CF_MINUS_BEFORE 0x8  /* '-' before '$'   */
#define CF_CY_LEFT      0x10 /* '$' to the left  */
#define CF_CY_RIGHT     0x20 /* '$' to the right */
#define CF_CY_SPACE     0x40 /* ' ' by '$'       */

/**************************************************************************
 *              GetCurrencyFormatW	(KERNEL32.@)
 *
 * See GetCurrencyFormatA.
 */
INT WINAPI GetCurrencyFormatW(LCID lcid, DWORD dwFlags,
                              LPCWSTR lpszValue,  const CURRENCYFMTW *lpFormat,
                              LPWSTR lpCurrencyStr, int cchOut)
{
    WCHAR *num, fmt_decimal[4], fmt_thousand[4], fmt_symbol[13], fmt_neg[5], grouping[20], output[256];
    const WCHAR *decimal_sep = fmt_decimal, *thousand_sep = fmt_thousand, *symbol = fmt_symbol;
    DWORD digits, lzero, pos_order, neg_order;
    BOOL negative;

    TRACE("(0x%04x,0x%08x,%s,%p,%p,%d)\n", lcid, dwFlags, debugstr_w(lpszValue),
          lpFormat, lpCurrencyStr, cchOut);

    if (!lpszValue || cchOut < 0 || (cchOut > 0 && !lpCurrencyStr) || !IsValidLocale(ConvertDefaultLocale(lcid), 0))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    negative = (*lpszValue == '-');
    dwFlags &= LOCALE_NOUSEROVERRIDE;

    if (!lpFormat)
    {
        GetLocaleInfoW(lcid, LOCALE_SCURRENCY | dwFlags, fmt_symbol, ARRAY_SIZE(fmt_symbol));
        GetLocaleInfoW(lcid, LOCALE_SMONGROUPING | dwFlags, grouping, ARRAY_SIZE(grouping));
        GetLocaleInfoW(lcid, LOCALE_SMONDECIMALSEP | dwFlags, fmt_decimal, ARRAY_SIZE(fmt_decimal));
        GetLocaleInfoW(lcid, LOCALE_SMONTHOUSANDSEP | dwFlags, fmt_thousand, ARRAY_SIZE(fmt_thousand));
        GetLocaleInfoW(lcid, LOCALE_ICURRDIGITS | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&digits, sizeof(DWORD) / sizeof(WCHAR));
        GetLocaleInfoW(lcid, LOCALE_ILZERO | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&lzero, sizeof(DWORD) / sizeof(WCHAR));
        GetLocaleInfoW(lcid, LOCALE_ICURRENCY | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&pos_order, sizeof(DWORD) / sizeof(WCHAR));
        GetLocaleInfoW(lcid, LOCALE_INEGCURR | LOCALE_RETURN_NUMBER | dwFlags,
                       (WCHAR *)&neg_order, sizeof(DWORD) / sizeof(WCHAR));
    }
    else
    {
        if (dwFlags)
        {
            SetLastError(ERROR_INVALID_FLAGS);
            return 0;
        }
        decimal_sep = lpFormat->lpDecimalSep;
        thousand_sep = lpFormat->lpThousandSep;
        symbol = lpFormat->lpCurrencySymbol;
        NLS_GroupingToString(lpFormat->Grouping, grouping);
        digits = lpFormat->NumDigits;
        lzero = lpFormat->LeadingZero;
        pos_order = lpFormat->PositiveOrder;
        neg_order = lpFormat->NegativeOrder;
        if (!decimal_sep || !thousand_sep || !symbol)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    if (negative)
    {
        lpszValue++;
        GetLocaleInfoW(lcid, LOCALE_SNEGATIVESIGN | dwFlags, fmt_neg, ARRAY_SIZE(fmt_neg));
    }

    if (!(num = NLS_FormatNumber(output + ARRAY_SIZE(output) - 20, lpszValue,
                                 decimal_sep, thousand_sep, grouping, digits, lzero)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (negative)
    {
        switch (neg_order)
        {
        case 14:
            num = NLS_PrependStr(num, L" ");
        case 0:
            num = NLS_PrependStr(num, symbol);
            num = NLS_PrependStr(num, L"(");
            strcatW(num, L")");
            break;
        case 9:
            num = NLS_PrependStr(num, L" ");
        case 1:
            num = NLS_PrependStr(num, symbol);
            num = NLS_PrependStr(num, fmt_neg);
            break;
        case 2:
            num = NLS_PrependStr(num, fmt_neg);
            num = NLS_PrependStr(num, symbol);
            break;
        case 11:
            num = NLS_PrependStr(num, L" ");
        case 3:
            num = NLS_PrependStr(num, symbol);
            strcatW(num, fmt_neg);
            break;
        case 15:
            strcatW(num, L" ");
        case 4:
            strcatW(num, symbol);
            num = NLS_PrependStr(num, L"(");
            strcatW(num, L")");
            break;
        case 8:
            strcatW(num, L" ");
        case 5:
            num = NLS_PrependStr(num, fmt_neg);
            strcatW(num, symbol);
            break;
        case 6:
            strcatW(num, fmt_neg);
            strcatW(num, symbol);
            break;
        case 10:
            strcatW(num, L" ");
        case 7:
            strcatW(num, symbol);
            strcatW(num, fmt_neg);
            break;
        case 12:
            num = NLS_PrependStr(num, fmt_neg);
            num = NLS_PrependStr(num, L" ");
            num = NLS_PrependStr(num, symbol);
            break;
        case 13:
            strcatW(num, fmt_neg);
            strcatW(num, L" ");
            strcatW(num, symbol);
            break;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }
    else
    {
        switch (pos_order)
        {
        case 2:
            num = NLS_PrependStr(num, L" ");
        case 0:
            num = NLS_PrependStr(num, symbol);
            break;
        case 3:
            strcatW(num, L" ");
        case 1:
            strcatW(num, symbol);
            break;
        default:
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    return NLS_ReturnFormatted(num, lpCurrencyStr, cchOut);
}

/***********************************************************************
 *            GetCurrencyFormatEx (KERNEL32.@)
 */
int WINAPI GetCurrencyFormatEx(LPCWSTR localename, DWORD flags, LPCWSTR value,
                                const CURRENCYFMTW *format, LPWSTR str, int len)
{
    TRACE("(%s,0x%08x,%s,%p,%p,%d)\n", debugstr_w(localename), flags,
            debugstr_w(value), format, str, len);

    return GetCurrencyFormatW( LocaleNameToLCID(localename, 0), flags, value, format, str, len);
}


/* FIXME: Everything below here needs to move somewhere else along with the
 *        other EnumXXX functions, when a method for storing resources for
 *        alternate calendars is determined.
 */

/**************************************************************************
 *              EnumDateFormatsExA    (KERNEL32.@)
 *
 * FIXME: MSDN mentions only LOCALE_USE_CP_ACP, should we handle
 * LOCALE_NOUSEROVERRIDE here as well?
 */
BOOL WINAPI EnumDateFormatsExA(DATEFMT_ENUMPROCEXA proc, LCID lcid, DWORD flags)
{
    return Internal_EnumDateFormats((DATEFMT_ENUMPROCW)proc, NlsValidateLocale(&lcid, 0),
                                    flags, FALSE, TRUE, FALSE, 0);
}

#ifdef __REACTOS__
static NTSTATUS NLS_CreateTwoDigitYearMaxKey(PHANDLE KeyHandle)
{
    static const PCWSTR KeyNames[] = { L"Control Panel", L"International", L"Calendars", L"TwoDigitYearMax" };
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName;
    HANDLE ParentKey, Key;
    NTSTATUS Status;
    ULONG i;

    Status = RtlOpenCurrentUser(KEY_CREATE_SUB_KEY, &ParentKey);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < ARRAY_SIZE(KeyNames); i++)
    {
        RtlInitUnicodeString(&KeyName, KeyNames[i]);
        InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, ParentKey, NULL);
        Status = NtCreateKey(&Key,
                             (i + 1 < ARRAY_SIZE(KeyNames)) ? KEY_CREATE_SUB_KEY : KEY_SET_VALUE,
                             &ObjectAttributes,
                             0,
                             NULL,
                             REG_OPTION_NON_VOLATILE,
                             NULL);
        NtClose(ParentKey);
        if (!NT_SUCCESS(Status))
            return Status;
        ParentKey = Key;
    }

    *KeyHandle = ParentKey;
    return STATUS_SUCCESS;
}
#endif

/*********************************************************************
 *	SetCalendarInfoW				(KERNEL32.@)
 *
 *
 */
int WINAPI	SetCalendarInfoW(LCID Locale, CALID Calendar, CALTYPE CalType, LPCWSTR lpCalData)
{
#ifdef __REACTOS__
    WCHAR ValueNameBuffer[11];
    WCHAR DataBuffer[11], YearText[5];
    UNICODE_STRING ValueName;
    UNICODE_STRING Data;
    HANDLE Key;
    NTSTATUS Status;
    ULONG Value = 0;
    SIZE_T i;
    const BOOL UseBoundedYear = (Calendar >= CAL_GREGORIAN && Calendar <= CAL_GREGORIAN_US) ||
                                (Calendar >= CAL_KOREA && Calendar <= CAL_GREGORIAN_XLIT_FRENCH) ||
                                Calendar == CAL_PERSIAN || Calendar == CAL_UMALQURA;

    if ((CalType & ~CAL_USE_CP_ACP) != CAL_ITWODIGITYEARMAX)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return 0;
    }

    if (Calendar == CAL_JAPAN || Calendar == CAL_TAIWAN || !lpCalData || !lpCalData[0] ||
        !GetCalendarInfoW(Locale, Calendar, CAL_ITWODIGITYEARMAX, NULL, 0, NULL))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (UseBoundedYear)
    {
        if (!NT_SUCCESS(RtlStringCchCopyW(YearText, ARRAYSIZE(YearText), lpCalData)))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        lpCalData = YearText;
    }

    for (i = 0; lpCalData[i]; i++)
    {
        if (lpCalData[i] < L'0' || lpCalData[i] > L'9' ||
            Value > (MAXULONG - (ULONG)(lpCalData[i] - L'0')) / 10)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        Value = Value * 10 + (ULONG)(lpCalData[i] - L'0');
    }

    if (UseBoundedYear && Value < 99)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    RtlInitEmptyUnicodeString(&ValueName, ValueNameBuffer, sizeof(ValueNameBuffer));
    RtlInitEmptyUnicodeString(&Data, DataBuffer, sizeof(DataBuffer));
    Status = RtlIntegerToUnicodeString(Calendar, 10, &ValueName);
    if (NT_SUCCESS(Status))
    {
        if (UseBoundedYear)
            RtlInitUnicodeString(&Data, YearText);
        else
            Status = RtlIntegerToUnicodeString(Value, 10, &Data);
    }
    if (NT_SUCCESS(Status))
        Status = NLS_CreateTwoDigitYearMaxKey(&Key);
    if (NT_SUCCESS(Status))
    {
        Status = NtSetValueKey(Key, &ValueName, 0, REG_SZ, Data.Buffer, Data.Length + sizeof(WCHAR));
        NtClose(Key);
    }
    if (!NT_SUCCESS(Status))
    {
        SetLastError(ERROR_INTERNAL_ERROR);
        return 0;
    }

    return TRUE;
#else
    FIXME("(%08x,%08x,%08x,%s): stub\n",
	  Locale, Calendar, CalType, debugstr_w(lpCalData));
    return 0;
#endif
}
