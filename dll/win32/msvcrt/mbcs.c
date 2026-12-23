/*
 * msvcrt.dll mbcs functions
 *
 * Copyright 1999 Alexandre Julliard
 * Copyright 2000 Jon Griffths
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
 *
 * FIXME
 * Not currently binary compatible with win32. MSVCRT_mbctype must be
 * populated correctly and the ismb* functions should reference it.
 */

#include "include/stdio.h"
#include "include/limits.h"
#include "include/ctype.h"
#include "include/mbctype.h"
#include "include/mbstring.h"

#include "msvcrt.h"
#include "mtdll.h"
#include "winnls.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(msvcrt);

unsigned char MSVCRT_mbctype[257] = { 0 };

/* It seems that the data about valid trail bytes is not available from kernel32
 * so we have to store is here. The format is the same as for lead bytes in CPINFO */
struct cp_extra_info_t
{
    int cp;
    BYTE TrailBytes[MAX_LEADBYTES];
};

static struct cp_extra_info_t g_cpextrainfo[] =
{
    {932, {0x40, 0x7e, 0x80, 0xfc, 0, 0}},
    {936, {0x40, 0xfe, 0, 0}},
    {949, {0x41, 0xfe, 0, 0}},
    {950, {0x40, 0x7e, 0xa1, 0xfe, 0, 0}},
    {1361, {0x31, 0x7e, 0x81, 0xfe, 0, 0}},
    {20932, {1, 255, 0, 0}},  /* seems to give different results on different systems */
    {0, {1, 255, 0, 0}}       /* match all with FIXME */
};

#ifdef __LIBERNT__
static BYTE johab_lead_bytes[MAX_LEADBYTES] = {0x81, 0xd3, 0xd8, 0xde, 0xe0, 0xf9, 0, 0};

#endif
/* Maps cp932 single byte character to multi byte character */
static const unsigned char mbbtombc_932[] = {
  0x40,0x49,0x68,0x94,0x90,0x93,0x95,0x66,0x69,0x6a,0x96,0x7b,0x43,0x7c,0x44,0x5e,
  0x4f,0x50,0x51,0x52,0x53,0x54,0x55,0x56,0x57,0x58,0x46,0x47,0x83,0x81,0x84,0x48,
  0x97,0x60,0x61,0x62,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x6b,0x6c,0x6d,0x6e,
  0x6f,0x70,0x71,0x72,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x6d,0x8f,0x6e,0x4f,0x51,
  0x65,0x81,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x8b,0x8c,0x8d,0x8e,0x8f,
  0x90,0x91,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0x6f,0x62,0x70,0x50,
  0x42,0x75,0x76,0x41,0x45,0x92,0x40,0x42,0x44,0x46,0x48,0x83,0x85,0x87,0x62,
  0x5b,0x41,0x43,0x45,0x47,0x49,0x4a,0x4c,0x4e,0x50,0x52,0x54,0x56,0x58,0x5a,0x5c,
  0x5e,0x60,0x63,0x65,0x67,0x69,0x6a,0x6b,0x6c,0x6d,0x6e,0x71,0x74,0x77,0x7a,0x7d,
  0x7e,0x80,0x81,0x82,0x84,0x86,0x88,0x89,0x8a,0x8b,0x8c,0x8d,0x8f,0x93,0x4a,0x4b };

/* Maps multibyte cp932 punctuation marks to single byte equivalents */
static const unsigned char mbctombb_932_punct[] = {
  0x20,0xa4,0xa1,0x2c,0x2e,0xa5,0x3a,0x3b,0x3f,0x21,0xde,0xdf,0x00,0x00,0x00,0x5e,
  0x7e,0x5f,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xb0,0x00,0x00,0x2f,0x00,
  0x00,0x00,0x7c,0x00,0x00,0x60,0x27,0x00,0x22,0x28,0x29,0x00,0x00,0x5b,0x5d,0x7b,
  0x7d,0x00,0x00,0x00,0x00,0xa2,0xa3,0x00,0x00,0x00,0x00,0x2b,0x2d,0x00,0x00,0x00,
  0x00,0x3d,0x00,0x3c,0x3e,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5c,
  0x24,0x00,0x00,0x25,0x23,0x26,0x2a,0x40};

/* Maps multibyte cp932 hiragana/katakana to single-byte equivalents */
static const unsigned char mbctombb_932_kana[] = {
  0xa7,0xb1,0xa8,0xb2,0xa9,0xb3,0xaa,0xb4,0xab,0xb5,0xb6,0xb6,0xb7,0xb7,0xb8,0xb8,
  0xb9,0xb9,0xba,0xba,0xbb,0xbb,0xbc,0xbc,0xbd,0xbd,0xbe,0xbe,0xbf,0xbf,0xc0,0xc0,
  0xc1,0xc1,0xaf,0xc2,0xc2,0xc3,0xc3,0xc4,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xca,
  0xca,0xcb,0xcb,0xcb,0xcc,0xcc,0xcc,0xcd,0xcd,0xcd,0xce,0xce,0xce,0xcf,0xd0,0xd1,
  0xd2,0xd3,0xac,0xd4,0xad,0xd5,0xae,0xd6,0xd7,0xd8,0xd9,0xda,0xdb,0xdc,0xdc,0xb2,
  0xb4,0xa6,0xdd,0xb3,0xb6,0xb9};

static wchar_t msvcrt_mbc_to_wc_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    wchar_t chW;
    char mbch[2];
    int n_chars;

    if(locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (ch <= 0xff) {
        mbch[0] = ch;
        n_chars = 1;
    } else {
        mbch[0] = (ch >> 8) & 0xff;
        mbch[1] = ch & 0xff;
        n_chars = 2;
    }
    if (!MultiByteToWideChar(mbcinfo->mbcodepage, 0, mbch, n_chars, &chW, 1))
    {
        WARN("MultiByteToWideChar failed on %x\n", ch);
        return 0;
    }
    return chW;
}

static inline size_t u_strlen( const unsigned char *str )
{
  return strlen( (const char*) str );
}

static inline unsigned char* u_strncat( unsigned char* dst, const unsigned char* src, size_t len )
{
  return (unsigned char*)strncat( (char*)dst, (const char*)src, len);
}

static inline int u_strcmp( const unsigned char *s1, const unsigned char *s2 )
{
  return strcmp( (const char*)s1, (const char*)s2 );
}

static inline int u_strcasecmp( const unsigned char *s1, const unsigned char *s2 )
{
  return _stricmp( (const char*)s1, (const char*)s2 );
}

static inline int u_strncmp( const unsigned char *s1, const unsigned char *s2, size_t len )
{
  return strncmp( (const char*)s1, (const char*)s2, len );
}

static inline int u_strncasecmp( const unsigned char *s1, const unsigned char *s2, size_t len )
{
  return _strnicmp( (const char*)s1, (const char*)s2, len );
}

static inline unsigned char *u_strchr( const unsigned char *s, unsigned char x )
{
  return (unsigned char*) strchr( (const char*)s, x );
}

static inline unsigned char* u_strpbrk(const unsigned char *str, const unsigned char *accept)
{
  return (unsigned char*)strpbrk((const char*)str, (const char*)accept);
}

static inline unsigned char *u_strrchr( const unsigned char *s, unsigned char x )
{
  return (unsigned char*) strrchr( (const char*)s, x );
}

static inline unsigned char* u__strrev(unsigned char *str)
{
  return (unsigned char*)_strrev((char *)str);
}

static inline unsigned char *u__strset( unsigned char *s, unsigned char c )
{
  return (unsigned char*) _strset( (char*)s, c);
}

static inline unsigned char *u__strnset( unsigned char *s, unsigned char c, size_t len )
{
  return (unsigned char*) _strnset( (char*)s, c, len );
}

/*********************************************************************
 *		__p__mbctype (MSVCRT.@)
 */
unsigned char* CDECL __p__mbctype(void)
{
#if defined(__LIBERNT__) && _MSVCR_VER == 0
  return MSVCRT_mbctype;
#else
  return get_mbcinfo()->mbctype;
#endif
}

/*********************************************************************
 *		__p___mb_cur_max(MSVCRT.@)
 */
int* CDECL __p___mb_cur_max(void)
{
  return &get_locinfo()->mb_cur_max;
}

/*********************************************************************
 *		___mb_cur_max_func(MSVCRT.@)
 */
int CDECL ___mb_cur_max_func(void)
{
  return get_locinfo()->mb_cur_max;
}

#if _MSVCR_VER>=80
/*********************************************************************
 *		___mb_cur_max_l_func  (MSVCR80.@)
 */
int CDECL ___mb_cur_max_l_func(_locale_t locale)
{
  pthreadlocinfo locinfo;

  if(!locale)
    locinfo = get_locinfo();
  else
    locinfo = locale->locinfo;

  return locinfo->mb_cur_max;
}
#endif

struct mbcinfo_cp_search {
  UINT codepage;
  LCID lcid;
};

static BOOL CALLBACK mbcinfo_cp_locale_proc(LPWSTR name, DWORD flags, LPARAM param)
{
  struct mbcinfo_cp_search *search = (struct mbcinfo_cp_search*)param;
  DWORD codepage = 0;

  if(!(flags & LOCALE_SPECIFICDATA))
    return TRUE;

  if(!GetLocaleInfoEx(name, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
          (WCHAR*)&codepage, sizeof(codepage)/sizeof(WCHAR)))
    return TRUE;

  if(codepage != search->codepage)
    return TRUE;

  search->lcid = LocaleNameToLCID(name, 0);
  return FALSE;
}

threadmbcinfo* create_mbcinfo(int cp, LCID lcid, threadmbcinfo *old_mbcinfo)
{
  threadmbcinfo *mbcinfo;
  int newcp;
  CPINFO cpi;
  BYTE *bytes;
  WORD chartypes[256];
  char bufA[256];
  WCHAR bufW[256], lowW[256], upW[256];
  int charcount, maxchar;
  int ret;
  int i;

  if(old_mbcinfo && cp==old_mbcinfo->mbcodepage
          && (lcid==-1 || lcid==old_mbcinfo->mblcid)) {
    InterlockedIncrement(&old_mbcinfo->refcount);
    return old_mbcinfo;
  }

  mbcinfo = malloc(sizeof(threadmbcinfo));
  if(!mbcinfo)
    return NULL;
  mbcinfo->refcount = 1;

  switch (cp)
  {
    case _MB_CP_ANSI:
      newcp = GetACP();
      break;
    case _MB_CP_OEM:
      newcp = GetOEMCP();
      break;
    case _MB_CP_LOCALE:
      newcp = get_locinfo()->lc_codepage;
      if(newcp)
          break;
      /* fall through (C locale) */
    case _MB_CP_SBCS:
      newcp = 20127;   /* ASCII */
      break;
    default:
      newcp = cp;
      break;
  }

  if (!GetCPInfo(newcp, &cpi))
  {
    WARN("Codepage %d not found\n", newcp);
    free(mbcinfo);
    return NULL;
  }

  if(lcid == -1) {
    WCHAR wbuf[LOCALE_NAME_MAX_LENGTH];
    sprintf(bufA, ".%d", newcp);
    mbcinfo->mblcid = -1;
    if(cpi.MaxCharSize > 1)
    {
      struct mbcinfo_cp_search search;

      search.codepage = newcp;
      search.lcid = -1;
      EnumSystemLocalesEx(mbcinfo_cp_locale_proc, LOCALE_WINDOWS, (LPARAM)&search, NULL);
      mbcinfo->mblcid = search.lcid;
    }
    if(mbcinfo->mblcid == -1)
      mbcinfo->mblcid = locale_to_sname(bufA, NULL, NULL, wbuf) ? LocaleNameToLCID(wbuf, LOCALE_ALLOW_NEUTRAL_NAMES) : -1;
  } else {
    mbcinfo->mblcid = lcid;
  }

  if(mbcinfo->mblcid == -1)
  {
    WARN("Can't assign LCID to codepage (%d)\n", mbcinfo->mblcid);
    mbcinfo->mblcid = 0;
  }

  /* setup the _mbctype */
  memset(mbcinfo->mbctype, 0, sizeof(unsigned char[257]));
  memset(mbcinfo->mbcasemap, 0, sizeof(unsigned char[256]));

  bytes = cpi.LeadByte;
#ifdef __LIBERNT__
  if (newcp == 1361)
    bytes = johab_lead_bytes;
#endif
  while (bytes[0] || bytes[1])
  {
    for (i = bytes[0]; i <= bytes[1]; i++)
      mbcinfo->mbctype[i + 1] |= _M1;
    bytes += 2;
  }

  if (cpi.MaxCharSize == 2)
  {
    /* trail bytes not available through kernel32 but stored in a structure in msvcrt */
    struct cp_extra_info_t *cpextra = g_cpextrainfo;

    mbcinfo->ismbcodepage = 1;
    while (TRUE)
    {
      if (cpextra->cp == 0 || cpextra->cp == newcp)
      {
        if (cpextra->cp == 0)
          FIXME("trail bytes data not available for DBCS codepage %d - assuming all bytes\n", newcp);

        bytes = cpextra->TrailBytes;
        while (bytes[0] || bytes[1])
        {
          for (i = bytes[0]; i <= bytes[1]; i++)
            mbcinfo->mbctype[i + 1] |= _M2;
          bytes += 2;
        }
        break;
      }
      cpextra++;
    }
  }
  else
    mbcinfo->ismbcodepage = 0;

  maxchar = (newcp == CP_UTF8) ? 128 : 256;

  /* we can't use GetStringTypeA directly because we don't have a locale - only a code page
   */
  charcount = 0;
  for (i = 0; i < maxchar; i++)
    if (!(mbcinfo->mbctype[i + 1] & _M1))
      bufA[charcount++] = i;

  ret = MultiByteToWideChar(newcp, 0, bufA, charcount, bufW, charcount);
  if (ret != charcount)
  {
    ERR("MultiByteToWideChar of chars failed for cp %d, ret=%d (exp %d), error=%ld\n",
            newcp, ret, charcount, GetLastError());
  }

  GetStringTypeW(CT_CTYPE1, bufW, charcount, chartypes);
  LCMapStringW(mbcinfo->mblcid, LCMAP_LOWERCASE, bufW, charcount, lowW, charcount);
  LCMapStringW(mbcinfo->mblcid, LCMAP_UPPERCASE, bufW, charcount, upW, charcount);

  charcount = 0;
  for (i = 0; i < maxchar; i++)
    if (!(mbcinfo->mbctype[i + 1] & _M1))
    {
      if (chartypes[charcount] & C1_UPPER)
      {
        mbcinfo->mbctype[i + 1] |= _SBUP;
        bufW[charcount] = lowW[charcount];
      }
      else if (chartypes[charcount] & C1_LOWER)
      {
	mbcinfo->mbctype[i + 1] |= _SBLOW;
        bufW[charcount] = upW[charcount];
      }
      charcount++;
    }

  ret = WideCharToMultiByte(newcp, 0, bufW, charcount, bufA, charcount, NULL, NULL);
  if (ret != charcount)
  {
    ERR("WideCharToMultiByte failed for cp %d, ret=%d (exp %d), error=%ld\n",
            newcp, ret, charcount, GetLastError());
  }

  charcount = 0;
  for (i = 0; i < maxchar; i++)
  {
    if(!(mbcinfo->mbctype[i + 1] & _M1))
    {
      if(mbcinfo->mbctype[i + 1] & (_SBUP | _SBLOW))
        mbcinfo->mbcasemap[i] = bufA[charcount];
      charcount++;
    }
  }

  if (newcp == 932)   /* CP932 only - set _MP and _MS */
  {
    /* On Windows it's possible to calculate the _MP and _MS from CT_CTYPE1
     * and CT_CTYPE3. But as of Wine 0.9.43 we return wrong values what makes
     * it hard. As this is set only for codepage 932 we hardcode it what gives
     * also faster execution.
     */
    for (i = 161; i <= 165; i++)
      mbcinfo->mbctype[i + 1] |= _MP;
    for (i = 166; i <= 223; i++)
      mbcinfo->mbctype[i + 1] |= _MS;
  }

  mbcinfo->mbcodepage = newcp;
  return mbcinfo;
}

/*********************************************************************
 *              _setmbcp (MSVCRT.@)
 */
int CDECL _setmbcp(int cp)
{
    thread_data_t *data = msvcrt_get_thread_data();
    threadmbcinfo *mbcinfo;

    mbcinfo = create_mbcinfo(cp, -1, get_mbcinfo());
    if(!mbcinfo)
    {
        *_errno() = EINVAL;
        return -1;
    }

    if(data->locale_flags & LOCALE_THREAD)
    {
        if(data->locale_flags & LOCALE_FREE)
            free_mbcinfo(data->mbcinfo);
        data->mbcinfo = mbcinfo;
    }
    else
    {
        _lock(_MB_CP_LOCK);
        free_mbcinfo(MSVCRT_locale->mbcinfo);
        MSVCRT_locale->mbcinfo = mbcinfo;
        memcpy(MSVCRT_mbctype, MSVCRT_locale->mbcinfo->mbctype, sizeof(MSVCRT_mbctype));
        _unlock(_MB_CP_LOCK);
    }
    return 0;
}

/*********************************************************************
 *		_getmbcp (MSVCRT.@)
 */
int CDECL _getmbcp(void)
{
  return get_mbcinfo()->mbcodepage;
}

/*********************************************************************
 *		_mbsnextc_l(MSVCRT.@)
 */
unsigned int CDECL _mbsnextc_l(const unsigned char* str, _locale_t locale)
{
  if (!MSVCRT_CHECK_PMT(str))
    return 0;

  if (_ismbblead_l(*str, locale) && str[1] != '\0')
    return *str << 8 | str[1];
  return *str;
}

/*********************************************************************
 *		_mbsnextc(MSVCRT.@)
 */
unsigned int CDECL _mbsnextc(const unsigned char* str)
{
    return _mbsnextc_l(str, NULL);
}

/*********************************************************************
 *		_mbctolower_l(MSVCRT.@)
 */
unsigned int CDECL _mbctolower_l(unsigned int c, _locale_t locale)
{
    unsigned char str[2], ret[2];
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if (c > 0xff)
    {
        if (!_ismbblead_l((c >> 8) & 0xff, locale))
            return c;

        str[0] = c >> 8;
        str[1] = c;
        switch(__crtLCMapStringA(mbcinfo->mblcid, LCMAP_LOWERCASE,
                    (char*)str, 2, (char*)ret, 2, mbcinfo->mbcodepage, 0))
        {
        case 0:
            return c;
        case 1:
            return ret[0];
        default:
            return ret[1] + (ret[0] << 8);
        }
    }

    return mbcinfo->mbctype[c + 1] & _SBUP ? mbcinfo->mbcasemap[c] : c;
}

/*********************************************************************
 *		_mbctolower(MSVCRT.@)
 */
unsigned int CDECL _mbctolower(unsigned int c)
{
    return _mbctolower_l(c, NULL);
}

/*********************************************************************
 *		_mbctoupper_l(MSVCRT.@)
 */
unsigned int CDECL _mbctoupper_l(unsigned int c, _locale_t locale)
{
    unsigned char str[2], ret[2];
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if (c > 0xff)
    {
        if (!_ismbblead_l((c >> 8) & 0xff, locale))
            return c;

        str[0] = c >> 8;
        str[1] = c;
        switch(__crtLCMapStringA(mbcinfo->mblcid, LCMAP_UPPERCASE,
                    (char*)str, 2, (char*)ret, 2, mbcinfo->mbcodepage, 0))
        {
        case 0:
            return c;
        case 1:
            return ret[0];
        default:
            return ret[1] + (ret[0] << 8);
        }
    }

    return mbcinfo->mbctype[c + 1] & _SBLOW ? mbcinfo->mbcasemap[c] : c;
}

/*********************************************************************
 *		_mbctoupper(MSVCRT.@)
 */
unsigned int CDECL _mbctoupper(unsigned int c)
{
    return _mbctoupper_l(c, NULL);
}

/*********************************************************************
 *		_mbctombb_l (MSVCRT.@)
 */
unsigned int CDECL _mbctombb_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    unsigned int value;

    if(locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if(mbcinfo->mbcodepage == 932)
    {
        if(c >= 0x829f && c <= 0x82f1)    /* Hiragana */
            return mbctombb_932_kana[c - 0x829f];
        if(c >= 0x8340 && c <= 0x8396 && c != 0x837f)    /* Katakana */
            return mbctombb_932_kana[c - 0x8340 - (c >= 0x837f ? 1 : 0)];
        if(c >= 0x8140 && c <= 0x8197)    /* Punctuation */
        {
            value = mbctombb_932_punct[c - 0x8140];
            return value ? value : c;
        }
        if((c >= 0x824f && c <= 0x8258) || /* Fullwidth digits */
           (c >= 0x8260 && c <= 0x8279))   /* Fullwidth capitals letters */
            return c - 0x821f;
        if(c >= 0x8281 && c <= 0x829a)     /* Fullwidth small letters */
            return c - 0x8220;
        /* all other cases return c */
    }
    return c;
}

/*********************************************************************
 *		_mbctombb (MSVCRT.@)
 */
unsigned int CDECL _mbctombb(unsigned int c)
{
    return _mbctombb_l(c, NULL);
}

/*********************************************************************
 *		_mbcjistojms_l(MSVCRT.@)
 *
 *		Converts a jis character to sjis.
 *		Based on description from
 *		http://www.slayers.ne.jp/~oouchi/code/jistosjis.html
 */
unsigned int CDECL _mbcjistojms_l(unsigned int c, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  /* Conversion takes place only when codepage is 932.
     In all other cases, c is returned unchanged */
  if(mbcinfo->mbcodepage == 932)
  {
    if(HIBYTE(c) >= 0x21 && HIBYTE(c) <= 0x7e &&
       LOBYTE(c) >= 0x21 && LOBYTE(c) <= 0x7e)
    {
      if(HIBYTE(c) % 2)
        c += 0x1f;
      else
        c += 0x7d;

      if(LOBYTE(c) >= 0x7F)
        c += 0x1;

      c = (((HIBYTE(c) - 0x21)/2 + 0x81) << 8) | LOBYTE(c);

      if(HIBYTE(c) > 0x9f)
        c += 0x4000;
    }
    else
    {
      *_errno() = EILSEQ;
      return 0; /* Codepage is 932, but c can't be converted */
    }
  }

  return c;
}

/*********************************************************************
 *		_mbcjistojms(MSVCRT.@)
 */
unsigned int CDECL _mbcjistojms(unsigned int c)
{
    return _mbcjistojms_l(c, NULL);
}

/*********************************************************************
 *		_mbcjmstojis_l(MSVCRT.@)
 *
 *		Converts a sjis character to jis.
 */
unsigned int CDECL _mbcjmstojis_l(unsigned int c, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  /* Conversion takes place only when codepage is 932.
     In all other cases, c is returned unchanged */
  if(mbcinfo->mbcodepage == 932)
  {
    if(_ismbclegal_l(c, locale) && HIBYTE(c) < 0xf0)
    {
      if(HIBYTE(c) >= 0xe0)
        c -= 0x4000;

      c = (((HIBYTE(c) - 0x81)*2 + 0x21) << 8) | LOBYTE(c);

      if(LOBYTE(c) > 0x7f)
        c -= 0x1;

      if(LOBYTE(c) > 0x9d)
        c += 0x83;
      else
        c -= 0x1f;
    }
    else
    {
      *_errno() = EILSEQ;
      return 0; /* Codepage is 932, but c can't be converted */
    }
  }

  return c;
}

/*********************************************************************
 *		_mbcjmstojis(MSVCRT.@)
 */
unsigned int CDECL _mbcjmstojis(unsigned int c)
{
    return _mbcjmstojis_l(c, NULL);
}

/*********************************************************************
 *		_mbclen_l(MSVCRT.@)
 */
size_t CDECL _mbclen_l(const unsigned char* str, _locale_t locale)
{
    return _ismbblead_l(*str, locale) && str[1] ? 2 : 1;
}

/*********************************************************************
 *		_mbclen(MSVCRT.@)
 */
size_t CDECL _mbclen(const unsigned char* str)
{
    return _mbclen_l(str, NULL);
}

/*********************************************************************
 *		_mbsinc_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsinc_l(const unsigned char* str, _locale_t locale)
{
    return (unsigned char *)(str + _mbclen_l(str, locale));
}

/*********************************************************************
 *		_mbsinc(MSVCRT.@)
 */
unsigned char* CDECL _mbsinc(const unsigned char* str)
{
    if (!MSVCRT_CHECK_PMT(str != NULL))
        return NULL;

    return _mbsinc_l(str, NULL);
}

/*********************************************************************
 *		_mbsninc_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsninc_l(const unsigned char* str, size_t num, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(!str)
    return NULL;

  mbcinfo = locale ? locale->mbcinfo : get_mbcinfo();

  while (num > 0 && *str)
  {
    if (mbcinfo->ismbcodepage && (mbcinfo->mbctype[*str + 1] & _M1))
    {
      if (!*(str+1))
         break;
      str++;
    }
    str++;
    num--;
  }

  return (unsigned char*)str;
}

/*********************************************************************
 *		_mbsninc(MSVCRT.@)
 */
unsigned char* CDECL _mbsninc(const unsigned char* str, size_t num)
{
  return _mbsninc_l(str, num, NULL);
}

/*********************************************************************
 *              _mbsnlen_l(MSVCRT.@)
 */
size_t CDECL _mbsnlen_l(const unsigned char *str,
        size_t maxsize, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    size_t i = 0, len = 0;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(!mbcinfo->ismbcodepage)
        return strnlen((const char*)str, maxsize);

    while(i<maxsize && str[i])
    {
        if (_ismbblead_l(str[i], locale))
        {
            i++;
            if (!str[i])  /* count only full chars */
                break;
        }
        i++;
        len++;
    }
    return i < maxsize ? len : maxsize;
}

/*********************************************************************
 *		_mbslen(MSVCRT.@)
 */
size_t CDECL _mbslen(const unsigned char* str)
{
    return _mbsnlen_l(str, -1, NULL);
}

/*********************************************************************
 *              _mbslen_l(MSVCRT.@)
 */
size_t CDECL _mbslen_l(const unsigned char* str, _locale_t locale)
{
    return _mbsnlen_l(str, -1, locale);
}

/*********************************************************************
 *              _mbsnlen(MSVCRT.@)
 */
size_t CDECL _mbsnlen(const unsigned char* str, size_t maxsize)
{
    return _mbsnlen_l(str, maxsize, NULL);
}

/*********************************************************************
 *              _mbccpy_s_l(MSVCRT.@)
 */
int CDECL _mbccpy_s_l(unsigned char* dest, size_t maxsize,
        int *copied, const unsigned char* src, _locale_t locale)
{
    if(copied) *copied = 0;
    if(!MSVCRT_CHECK_PMT(dest != NULL && maxsize >= 1)) return EINVAL;
    dest[0] = 0;
    if(!MSVCRT_CHECK_PMT(src != NULL)) return EINVAL;

    if(_ismbblead_l(*src, locale)) {
        if(!src[1]) {
            if(copied) *copied = 1;
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        if(maxsize < 2) {
            MSVCRT_INVALID_PMT("dst buffer is too small", ERANGE);
            return ERANGE;
        }

        *dest++ = *src++;
        *dest = *src;
        if(copied) *copied = 2;
    }else {
        *dest = *src;
        if(copied) *copied = 1;
    }

    return 0;
}

/*********************************************************************
 *		_mbccpy(MSVCRT.@)
 */
void CDECL _mbccpy(unsigned char* dest, const unsigned char* src)
{
    _mbccpy_s_l(dest, 2, NULL, src, NULL);
}

/*********************************************************************
 *              _mbccpy_l(MSVCRT.@)
 */
void CDECL _mbccpy_l(unsigned char* dest, const unsigned char* src,
        _locale_t locale)
{
    _mbccpy_s_l(dest, 2, NULL, src, locale);
}

/*********************************************************************
 *              _mbccpy_s(MSVCRT.@)
 */
int CDECL _mbccpy_s(unsigned char* dest, size_t maxsize,
        int *copied, const unsigned char* src)
{
    return _mbccpy_s_l(dest, maxsize, copied, src, NULL);
}


/*********************************************************************
 *		_mbsncpy_l(MSVCRT.@)
 * REMARKS
 *  The parameter n is the number or characters to copy, not the size of
 *  the buffer. Use _mbsnbcpy_l for a function analogical to strncpy
 */
unsigned char* CDECL _mbsncpy_l(unsigned char* dst, const unsigned char* src, size_t n, _locale_t locale)
{
    unsigned char* ret = dst;
    pthreadmbcinfo mbcinfo;

    if (!n)
        return dst;
    if (!MSVCRT_CHECK_PMT(dst && src))
        return NULL;
    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        while (*src && n)
        {
            n--;
            if (_ismbblead_l(*src, locale))
            {
                if (!*(src + 1))
                {
                    *dst++ = 0;
                    *dst++ = 0;
                    break;
                }
                *dst++ = *src++;
            }
            *dst++ = *src++;
        }
    }
    else
    {
        while (n)
        {
            n--;
            if (!(*dst++ = *src++)) break;
        }
    }
    while (n--) *dst++ = 0;
    return ret;
}

errno_t CDECL _mbsncpy_s_l(unsigned char* dst, size_t maxsize, const unsigned char* src, size_t n, _locale_t locale)
{
    if (!dst && !maxsize && !n)
        return 0;

    if (!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if (!MSVCRT_CHECK_PMT(maxsize != 0)) return EINVAL;
    if (!n) {
        *dst = 0;
        return 0;
    }
    if (!MSVCRT_CHECK_PMT(src != NULL)) {
        *dst = 0;
        return EINVAL;
    }

    {
        errno_t ret = strncpy_s((char*)dst, maxsize, (const char*)src, n);
        if (ret == ERANGE)
            *_errno() = ERANGE;
        return ret;
    }
}

errno_t CDECL _mbsncpy_s(unsigned char* dst, size_t maxsize, const unsigned char* src, size_t n)
{
    return _mbsncpy_s_l(dst, maxsize, src, n, NULL);
}

/*********************************************************************
 *		_mbsncpy(MSVCRT.@)
 * REMARKS
 *  The parameter n is the number or characters to copy, not the size of
 *  the buffer. Use _mbsnbcpy for a function analogical to strncpy
 */
unsigned char* CDECL _mbsncpy(unsigned char* dst, const unsigned char* src, size_t n)
{
    return _mbsncpy_l(dst, src, n, NULL);
}

/*********************************************************************
 *              _mbsnbcpy_s_l(MSVCRT.@)
 * REMARKS
 * Unlike _mbsnbcpy this function does not pad the rest of the dest
 * string with 0
 */
int CDECL _mbsnbcpy_s_l(unsigned char* dst, size_t size,
        const unsigned char* src, size_t n, _locale_t locale)
{
    size_t copied = 0;
    size_t leadpos = (size_t)-1;
    size_t remaining = n;
    BOOL truncate = n == _TRUNCATE;
    BOOL invalid_lead;

    if (!dst && !size && !n)
        return 0;
    if (!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if (!MSVCRT_CHECK_PMT(size != 0)) return EINVAL;
    if (!n)
    {
        dst[0] = '\0';
        return 0;
    }
    if (!MSVCRT_CHECK_PMT(src != NULL))
    {
        dst[0] = '\0';
        return EINVAL;
    }

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
    {
        int ret = strncpy_s((char *)dst, size, (const char *)src, n);

        if (ret == ERANGE)
            *_errno() = ERANGE;
        return ret;
    }

    while (copied < size && *src && remaining)
    {
        unsigned char c = *src;

        dst[copied] = c;
        if (leadpos != (size_t)-1)
            leadpos = (size_t)-1;
        else if (_ismbblead_l(c, locale))
            leadpos = copied;
        copied++;
        src++;
        remaining--;
    }

    invalid_lead = leadpos != (size_t)-1 &&
        (copied < size || !remaining || !*src);
    if (invalid_lead)
    {
        dst[leadpos] = '\0';
        if (leadpos + 1 < size)
            dst[leadpos + 1] = '\0';
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    if (copied == size)
    {
        if (truncate)
        {
            size_t end = 0;

            while (end + 1 < size)
            {
                if (_ismbblead_l(dst[end], locale))
                {
                    if (end + 2 >= size)
                        break;
                    end += 2;
                }
                else
                    end++;
            }
            dst[end] = '\0';
            return STRUNCATE;
        }

        dst[0] = '\0';
        *_errno() = ERANGE;
        return ERANGE;
    }

    dst[copied] = '\0';
    return 0;
}

/*********************************************************************
 *              _mbsnbcpy_s(MSVCRT.@)
 */
int CDECL _mbsnbcpy_s(unsigned char* dst, size_t size, const unsigned char* src, size_t n)
{
    return _mbsnbcpy_s_l(dst, size, src, n, NULL);
}

static BOOL mbscpy_orphan_lead_before(const unsigned char *start,
        const unsigned char *boundary, _locale_t locale)
{
    const unsigned char *p = start;

    while (p < boundary)
    {
        if (_ismbblead_l(*p, locale))
        {
            if (p + 1 == boundary)
                return TRUE;
            p += 2;
        }
        else
            p++;
    }

    return FALSE;
}

/*********************************************************************
 *              _mbscpy_s_l(MSVCRT.@)
 */
int CDECL _mbscpy_s_l(unsigned char *dst, size_t size,
        const unsigned char *src, _locale_t locale)
{
    unsigned char *p;
    size_t available;

    if(!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if(!MSVCRT_CHECK_PMT(size != 0)) return EINVAL;
    if(!MSVCRT_CHECK_PMT(src != NULL))
    {
        dst[0] = '\0';
        return EINVAL;
    }

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
        return strcpy_s((char *)dst, size, (const char *)src);

    p = dst;
    available = size;
    while ((*p++ = *src++) != '\0' && --available > 0)
    {
    }

    if (available == 0)
    {
        if (*src == '\0' && mbscpy_orphan_lead_before(dst, p, locale))
        {
            p[-1] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        dst[0] = '\0';
        *_errno() = ERANGE;
        return ERANGE;
    }

    if (mbscpy_orphan_lead_before(dst, p - 1, locale))
    {
        p[-2] = '\0';
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    return 0;
}

/*********************************************************************
 *              _mbscpy_s(MSVCRT.@)
 */
int CDECL _mbscpy_s(unsigned char *dst, size_t size, const unsigned char *src)
{
    return _mbscpy_s_l(dst, size, src, NULL);
}

/*********************************************************************
 *              _mbsnbcpy_l(MSVCRT.@)
 * REMARKS
 *  Like strncpy this function doesn't enforce the string to be
 *  NUL-terminated
 */
unsigned char* CDECL _mbsnbcpy_l(unsigned char* dst, const unsigned char* src, size_t n, _locale_t locale)
{
    unsigned char* ret = dst;
    pthreadmbcinfo mbcinfo;

    if (!n)
        return dst;
    if (!MSVCRT_CHECK_PMT(dst && src))
        return NULL;
    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();
    if (mbcinfo->ismbcodepage)
    {
        BOOL is_lead = FALSE;
        while (*src && n)
        {
            is_lead = (!is_lead && _ismbblead_l(*src, locale));
            n--;
            *dst++ = *src++;
        }

        if (is_lead) /* if string ends with a lead, remove it */
            *(dst - 1) = 0;
    }
    else
    {
        while (n)
        {
            n--;
            if (!(*dst++ = *src++)) break;
        }
    }
    while (n--) *dst++ = 0;
    return ret;
}

/*********************************************************************
 *              _mbsnbcpy(MSVCRT.@)
 * REMARKS
 *  Like strncpy this function doesn't enforce the string to be
 *  NUL-terminated
 */
unsigned char* CDECL _mbsnbcpy(unsigned char* dst, const unsigned char* src, size_t n)
{
    return _mbsnbcpy_l(dst, src, n, NULL);
}

/*********************************************************************
 *		_mbscmp_l(MSVCRT.@)
 */
int CDECL _mbscmp_l(const unsigned char* str, const unsigned char* cmp, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if (!MSVCRT_CHECK_PMT(str && cmp))
    return _NLSCMPERROR;

  mbcinfo = locale ? locale->mbcinfo : get_mbcinfo();

  if(mbcinfo->ismbcodepage)
  {
    do {
      unsigned int strc = (_ismbblead_l(*str, locale) && !str[1]) ? 0 : _mbsnextc_l(str, locale);
      unsigned int cmpc = (_ismbblead_l(*cmp, locale) && !cmp[1]) ? 0 : _mbsnextc_l(cmp, locale);
      if (!strc)
        return cmpc ? -1 : 0;
      if (!cmpc)
        return 1;
      if(strc != cmpc)
        return strc < cmpc ? -1 : 1;
      str +=(strc > 255) ? 2 : 1;
      cmp +=(strc > 255) ? 2 : 1; /* equal, use same increment */
    } while(1);
  }
  return u_strcmp(str, cmp); /* ASCII CP */
}

/*********************************************************************
 *		_mbscmp(MSVCRT.@)
 */
int CDECL _mbscmp(const unsigned char* str, const unsigned char* cmp)
{
    return _mbscmp_l(str, cmp, NULL);
}

/*********************************************************************
 *              _mbsnbicoll_l(MSVCRT.@)
 */
int CDECL _mbsnbicoll_l(const unsigned char *str1, const unsigned char *str2, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    int result;

    if (!len)
        return 0;

    if (!MSVCRT_CHECK_PMT(str1 && str2))
        return _NLSCMPERROR;

    if (!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if (!mbcinfo->ismbcodepage)
        return _strnicoll_l((const char*)str1, (const char*)str2, len, locale);

    {
        size_t len1 = strnlen((const char*)str1, len);
        size_t len2 = strnlen((const char*)str2, len);

        if ((len1 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
                (const char*)str1, len1, NULL, 0)) ||
            (len2 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
                (const char*)str2, len2, NULL, 0)))
        {
            return _NLSCMPERROR;
        }

#ifdef __LIBERNT__
        result = CompareStringA(mbcinfo->mblcid, NORM_IGNORECASE | SORT_STRINGSORT,
                (const char*)str1, len1, (const char*)str2, len2);
#else
        result = CompareStringA(mbcinfo->mblcid, NORM_IGNORECASE,
                (const char*)str1, len1, (const char*)str2, len2);
#endif
    }
    if (!result)
        return _NLSCMPERROR;
    return result - CSTR_EQUAL;
}

/*********************************************************************
 *              _mbsicoll_l(MSVCRT.@)
 */
int CDECL _mbsicoll_l(const unsigned char *str1, const unsigned char *str2, _locale_t locale)
{
    return _mbsnbicoll_l(str1, str2, INT_MAX, locale);
}

/*********************************************************************
 *              _mbsnbicoll(MSVCRT.@)
 */
int CDECL _mbsnbicoll(const unsigned char *str1, const unsigned char *str2, size_t len)
{
    return _mbsnbicoll_l(str1, str2, len, NULL);
}

/*********************************************************************
 *		_mbsicoll(MSVCRT.@)
 */
int CDECL _mbsicoll(const unsigned char* str, const unsigned char* cmp)
{
#if _MSVCR_VER>=60 && _MSVCR_VER<=71
    return CompareStringA(get_mbcinfo()->mblcid, NORM_IGNORECASE,
            (const char*)str, -1, (const char*)cmp, -1)-CSTR_EQUAL;
#else
    return _mbsnbicoll_l(str, cmp, INT_MAX, NULL);
#endif
}

/*********************************************************************
 *              _mbsnbcoll_l(MSVCRT.@)
 */
int CDECL _mbsnbcoll_l(const unsigned char *str1, const unsigned char *str2, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    size_t len1, len2;
    int ret;

    if(!len)
        return 0;
    if(!MSVCRT_CHECK_PMT(str1 && str2 && len <= INT_MAX))
        return _NLSCMPERROR;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(!mbcinfo->ismbcodepage)
        return _strncoll_l((const char*)str1, (const char*)str2, len, locale);

    len1 = strnlen((const char*)str1, len);
    len2 = strnlen((const char*)str2, len);
    if(len1 != len2)
    {
        if(!len1 && len2 == 1 && _ismbblead_l(str2[0], locale))
            return 0;
        if(!len2 && len1 == 1 && _ismbblead_l(str1[0], locale))
            return 0;
    }

    if((len1 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
            (const char*)str1, len1, NULL, 0)) ||
       (len2 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
            (const char*)str2, len2, NULL, 0)))
    {
        *_errno() = EINVAL;
        return _NLSCMPERROR;
    }

    ret = CompareStringA(mbcinfo->mblcid, SORT_STRINGSORT,
            (const char*)str1, len1, (const char*)str2, len2);
    if(!ret)
    {
        *_errno() = EINVAL;
        return _NLSCMPERROR;
    }
    return ret - CSTR_EQUAL;
}

/*********************************************************************
 *              _mbscoll_l(MSVCRT.@)
 */
int CDECL _mbscoll_l(const unsigned char *str1, const unsigned char *str2, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!MSVCRT_CHECK_PMT(str1 && str2))
        return _NLSCMPERROR;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(!mbcinfo->ismbcodepage)
        return _strcoll_l((const char*)str1, (const char*)str2, locale);
    return _mbsnbcoll_l(str1, str2, INT_MAX, locale);
}

/*********************************************************************
 *              _mbsnbcoll(MSVCRT.@)
 */
int CDECL _mbsnbcoll(const unsigned char *str1, const unsigned char *str2, size_t len)
{
    return _mbsnbcoll_l(str1, str2, len, NULL);
}

/*********************************************************************
 *		_mbscoll(MSVCRT.@)
 */
int CDECL _mbscoll(const unsigned char* str, const unsigned char* cmp)
{
#if _MSVCR_VER>=60 && _MSVCR_VER<=71
    return CompareStringA(get_mbcinfo()->mblcid, 0,
            (const char*)str, -1, (const char*)cmp, -1)-CSTR_EQUAL;
#else
    return _mbscoll_l(str, cmp, NULL);
#endif
}

/*********************************************************************
 *		_mbsicmp_l(MSVCRT.@)
 */
int CDECL _mbsicmp_l(const unsigned char* str, const unsigned char* cmp, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(!MSVCRT_CHECK_PMT(str && cmp))
    return _NLSCMPERROR;

  if(!locale)
    mbcinfo = get_mbcinfo();
  else
    mbcinfo = locale->mbcinfo;
  if(mbcinfo->ismbcodepage)
  {
    unsigned int strc, cmpc;
    do {
      if(!*str)
        return *cmp ? -1 : 0;
      if(!*cmp)
        return 1;
      strc = _mbctolower_l(_mbsnextc_l(str, locale), locale);
      cmpc = _mbctolower_l(_mbsnextc_l(cmp, locale), locale);
      if(strc != cmpc)
        return strc < cmpc ? -1 : 1;
      str +=(strc > 255) ? 2 : 1;
      cmp +=(strc > 255) ? 2 : 1; /* equal, use same increment */
    } while(1);
  }
  return u_strcasecmp(str, cmp); /* ASCII CP */
}

/*********************************************************************
 *		_mbsicmp(MSVCRT.@)
 */
int CDECL _mbsicmp(const unsigned char* str, const unsigned char* cmp)
{
  return _mbsicmp_l(str, cmp, NULL);
}

/*********************************************************************
 *		_mbsncmp_l(MSVCRT.@)
 */
int CDECL _mbsncmp_l(const unsigned char* str, const unsigned char* cmp,
        size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    unsigned int strc, cmpc;

    if (!len)
        return 0;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return u_strncmp(str, cmp, len); /* ASCII CP */

    if (!MSVCRT_CHECK_PMT(str && cmp))
        return _NLSCMPERROR;

    while (len--)
    {
        int inc;

        if (!*str)
            return *cmp ? -1 : 0;
        if (!*cmp)
            return 1;
        strc = (_ismbblead_l(*str, locale) && !str[1]) ? 0 : _mbsnextc_l(str, locale);
        cmpc = (_ismbblead_l(*cmp, locale) && !cmp[1]) ? 0 : _mbsnextc_l(cmp, locale);
        if (strc != cmpc)
            return strc < cmpc ? -1 : 1;
        inc = (strc > 255) ? 2 : 1; /* Equal, use same increment */
        str += inc;
        cmp += inc;
    }
    return 0; /* Matched len chars */
}

/*********************************************************************
 *		_mbsncmp(MSVCRT.@)
 */
int CDECL _mbsncmp(const unsigned char* str, const unsigned char* cmp, size_t len)
{
    return _mbsncmp_l(str, cmp, len, NULL);
}

/*********************************************************************
 *              _mbsnbcmp_l(MSVCRT.@)
 */
int CDECL _mbsnbcmp_l(const unsigned char* str, const unsigned char* cmp, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (!len)
        return 0;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned int strc, cmpc;
        if (!MSVCRT_CHECK_PMT(str && cmp))
            return _NLSCMPERROR;
        while (len)
        {
            int clen;
            if (!*str)
                return *cmp ? -1 : 0;
            if (!*cmp)
                return 1;
            if (_ismbblead_l(*str, locale))
            {
                strc = (len >= 2 && str[1]) ? _mbsnextc_l(str, locale) : 0;
                clen = 2;
            }
            else
            {
                strc = *str;
                clen = 1;
            }
            if (_ismbblead_l(*cmp, locale))
                cmpc = (len >= 2 && cmp[1]) ? _mbsnextc_l(cmp, locale) : 0;
            else
                cmpc = *cmp;
            if(strc != cmpc)
                return strc < cmpc ? -1 : 1;
            if (len < clen)
                return 0;
            len -= clen;
            str += clen;
            cmp += clen;
        }
        return 0; /* Matched len chars */
    }
    return u_strncmp(str, cmp, len);
}

/*********************************************************************
 *              _mbsnbcmp(MSVCRT.@)
 */
int CDECL _mbsnbcmp(const unsigned char* str, const unsigned char* cmp, size_t len)
{
    return _mbsnbcmp_l(str, cmp, len, NULL);
}

/*********************************************************************
 *		_mbsnicmp(MSVCRT.@)
 *
 * Compare two multibyte strings case insensitively to 'len' characters.
 */
int CDECL _mbsnicmp_l(const unsigned char* str, const unsigned char* cmp, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (!len)
        return 0;
    if (!MSVCRT_CHECK_PMT(str && cmp))
        return _NLSCMPERROR;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();
    /* FIXME: No tolower() for mb strings yet */
    if (mbcinfo->ismbcodepage)
    {
        unsigned int strc, cmpc;
        while (len--)
        {
            if (!*str)
                return *cmp ? -1 : 0;
            if (!*cmp)
                return 1;
            strc = (_ismbblead_l(*str, locale) && !str[1]) ? 0 : _mbsnextc_l(str, locale);
            cmpc = (_ismbblead_l(*cmp, locale) && !cmp[1]) ? 0 : _mbsnextc_l(cmp, locale);
            strc = _mbctolower_l(strc, locale);
            cmpc = _mbctolower_l(cmpc, locale);
            if (strc != cmpc)
                return strc < cmpc ? -1 : 1;
            str += (strc > 255) ? 2 : 1;
            cmp += (strc > 255) ? 2 : 1; /* Equal, use same increment */
        }
        return 0; /* Matched len chars */
    }
    return u_strncasecmp(str, cmp, len); /* ASCII CP */
}

/*********************************************************************
 *		_mbsnicmp(MSVCRT.@)
 *
 * Compare two multibyte strings case insensitively to 'len' characters.
 */
int CDECL _mbsnicmp(const unsigned char* str, const unsigned char* cmp, size_t len)
{
  return _mbsnicmp_l(str, cmp, len,  NULL);
}

/*********************************************************************
 *              _mbsnbicmp_l(MSVCRT.@)
 */
int CDECL _mbsnbicmp_l(const unsigned char* str, const unsigned char* cmp, size_t len, _locale_t locale)
{

    pthreadmbcinfo mbcinfo;

    if (!len)
        return 0;
    if (!MSVCRT_CHECK_PMT(str && cmp))
        return _NLSCMPERROR;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned int strc, cmpc;
        while (len)
        {
            int clen;
            if (!*str)
                return *cmp ? -1 : 0;
            if (!*cmp)
                return 1;
            if (_ismbblead_l(*str, locale))
            {
                strc = (len >= 2 && str[1]) ? _mbsnextc_l(str, locale) : 0;
                clen = 2;
            }
            else
            {
                strc = *str;
                clen = 1;
            }
            if (_ismbblead_l(*cmp, locale))
                cmpc = (len >= 2 && cmp[1]) ? _mbsnextc_l(cmp, locale) : 0;
            else
                cmpc = *cmp;
            strc = _mbctolower_l(strc, locale);
            cmpc = _mbctolower_l(cmpc, locale);
            if (strc != cmpc)
                return strc < cmpc ? -1 : 1;
            if (len < clen)
                return 0;
            len -= clen;
            str += clen;
            cmp += clen;
        }
        return 0; /* Matched len bytes */
    }
    return u_strncasecmp(str, cmp, len);
}

/*********************************************************************
 *              _mbsnbicmp(MSVCRT.@)
 */
int CDECL _mbsnbicmp(const unsigned char* str, const unsigned char* cmp, size_t len)
{
    return _mbsnbicmp_l(str, cmp, len, NULL);
}

/*********************************************************************
 *		_mbscat (MSVCRT.@)
 */
unsigned char * CDECL _mbscat( unsigned char *dst, const unsigned char *src )
{
    strcat( (char *)dst, (const char *)src );
    return dst;
}

static BOOL mbscat_orphan_lead_before(const unsigned char *start,
        const unsigned char *boundary, _locale_t locale)
{
    const unsigned char *p = start;

    while (p < boundary)
    {
        if (_ismbblead_l(*p, locale))
        {
            if (p + 1 == boundary)
                return TRUE;
            p += 2;
        }
        else
            p++;
    }

    return FALSE;
}

/*********************************************************************
 *		_mbscat_s_l (MSVCRT.@)
 */
int CDECL _mbscat_s_l( unsigned char *dst, size_t size,
        const unsigned char *src, _locale_t locale )
{
    unsigned char *p;
    size_t available;
    BOOL invalid_mbc = FALSE;

    if(!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if(!MSVCRT_CHECK_PMT(size != 0)) return EINVAL;
    if(!MSVCRT_CHECK_PMT(src != NULL))
    {
        *dst = '\0';
        return EINVAL;
    }

    p = dst;
    available = size;
    while (available > 0 && *p != '\0')
    {
        p++;
        available--;
    }

    if (available == 0)
    {
        *dst = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
        return strcat_s((char *)dst, size, (const char *)src);

    if (p != dst && mbscat_orphan_lead_before(dst, p, locale))
    {
        p--;
        *p = '\0';
        available++;
        invalid_mbc = TRUE;
    }

    while ((*p++ = *src++) != '\0' && --available > 0)
    {
    }

    if (available == 0)
    {
        if (*src == '\0' && mbscat_orphan_lead_before(dst, p, locale))
        {
            p[-1] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        *dst = '\0';
        *_errno() = ERANGE;
        return ERANGE;
    }

    if (mbscat_orphan_lead_before(dst, p - 1, locale))
    {
        p[-2] = '\0';
        invalid_mbc = TRUE;
    }

    if (invalid_mbc)
    {
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    return 0;
}

/*********************************************************************
 *		_mbscat_s (MSVCRT.@)
 */
int CDECL _mbscat_s( unsigned char *dst, size_t size, const unsigned char *src )
{
    return _mbscat_s_l(dst, size, src, NULL);
}

/*********************************************************************
 *		_mbscpy (MSVCRT.@)
 */
unsigned char* CDECL _mbscpy( unsigned char *dst, const unsigned char *src )
{
    strcpy( (char *)dst, (const char *)src );
    return dst;
}

/*********************************************************************
 *		_mbsstr_l (MSVCRT.@)
 */
unsigned char * CDECL _mbsstr_l(const unsigned char *haystack, const unsigned char *needle, _locale_t locale)
{
    return (unsigned char *)strstr( (const char *)haystack, (const char *)needle );
}

/*********************************************************************
 *		_mbsstr (MSVCRT.@)
 */
unsigned char * CDECL _mbsstr(const unsigned char *haystack, const unsigned char *needle)
{
    return (unsigned char *)strstr( (const char *)haystack, (const char *)needle );
}

/*********************************************************************
 *		_mbschr_l(MSVCRT.@)
 */
unsigned char* CDECL _mbschr_l(const unsigned char* s, unsigned int x, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(!MSVCRT_CHECK_PMT(s))
    return NULL;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();
  if(mbcinfo->ismbcodepage)
  {
    unsigned int c;
    while (1)
    {
      c = _mbsnextc_l(s, locale);
      if (c == x)
        return (unsigned char*)s;
      if (!c)
        return NULL;
      s += c > 255 ? 2 : 1;
    }
  }
  return u_strchr(s, x); /* ASCII CP */
}

/*********************************************************************
 *		_mbschr(MSVCRT.@)
 */
unsigned char* CDECL _mbschr(const unsigned char* s, unsigned int x)
{
  return _mbschr_l(s, x, NULL);
}

/*********************************************************************
 *		_mbsrchr_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsrchr_l(const unsigned char *s, unsigned int x, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(s))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned char *match = NULL;
        unsigned int c;

        while (1)
        {
            c = _mbsnextc_l(s, locale);
            if (c == x)
                match = (unsigned char *)s;
            if (!c)
                return match;
            s += (c > 255) ? 2 : 1;
        }
    }
    return u_strrchr(s, x);
}

/*********************************************************************
 *		_mbsrchr(MSVCRT.@)
 */
unsigned char* CDECL _mbsrchr(const unsigned char* s, unsigned int x)
{
    return _mbsrchr_l(s, x, NULL);
}

/*********************************************************************
 *              _mbstok_s_l(MSVCRT.@)
 */
unsigned char* CDECL _mbstok_s_l(unsigned char *str, const unsigned char *delim,
        unsigned char **ctx, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    unsigned char *token;
    const unsigned char *ctl;
    int dbc;

    if(!MSVCRT_CHECK_PMT(ctx != NULL)) return NULL;
    if(!MSVCRT_CHECK_PMT(delim != NULL)) return NULL;
    if(!MSVCRT_CHECK_PMT(str || *ctx)) return NULL;

    if(locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if(!mbcinfo->ismbcodepage)
        return (unsigned char*)strtok_s((char*)str, (const char*)delim, (char**)ctx);

    if(!str)
        str = *ctx;

    for(; *str; str++)
    {
        for(ctl = delim; *ctl; ctl++)
        {
            if(_ismbblead_l(*ctl, locale))
            {
                if(!ctl[1])
                {
                    ctl++;
                    *_errno() = EILSEQ;
                    break;
                }
                if(ctl[0] == str[0] && ctl[1] == str[1])
                    break;
                ctl++;
            }
            else if(*ctl == *str)
                break;
        }
        if(!*ctl)
            break;
        if(_ismbblead_l(*str, locale))
        {
            str++;
            if(!*str)
            {
                *_errno() = EILSEQ;
                break;
            }
        }
    }

    token = str;
    for(; *str; str++)
    {
        dbc = 0;
        for(ctl = delim; *ctl; ctl++)
        {
            if(_ismbblead_l(*ctl, locale))
            {
                if(!ctl[1])
                {
                    ctl++;
                    break;
                }
                if(ctl[0] == str[0] && ctl[1] == str[1])
                {
                    dbc = 1;
                    break;
                }
                ctl++;
            }
            else if(*ctl == *str)
                break;
        }
        if(*ctl)
        {
            *str++ = 0;
            if(dbc)
                *str++ = 0;
            break;
        }
        if(_ismbblead_l(str[0], locale))
        {
            if(!str[1])
            {
                *str = 0;
                break;
            }
            str++;
        }
    }

    *ctx = str;
    return token == str ? NULL : token;
}


/*********************************************************************
 *              _mbstok_s(MSVCRT.@)
 */
unsigned char* CDECL _mbstok_s(unsigned char *str,
        const unsigned char *delim, unsigned char **ctx)
{
    return _mbstok_s_l(str, delim, ctx, NULL);
}

/*********************************************************************
 *              _mbstok_l(MSVCRT.@)
 */
unsigned char* CDECL _mbstok_l(unsigned char *str,
        const unsigned char *delim, _locale_t locale)
{
    return _mbstok_s_l(str, delim, &msvcrt_get_thread_data()->mbstok_next, locale);
}

/*********************************************************************
 *		_mbstok(MSVCRT.@)
 */
unsigned char* CDECL _mbstok(unsigned char *str, const unsigned char *delim)
{
    thread_data_t *data = msvcrt_get_thread_data();

    return _mbstok_s_l(str, delim, &data->mbstok_next, NULL);
}

/*********************************************************************
 *		_mbbtombc_l(MSVCRT.@)
 */
unsigned int CDECL _mbbtombc_l(unsigned int c, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  if(mbcinfo->mbcodepage == 932)
  {
    if(c >= 0x20 && c <= 0x7e) {
      if((c >= 0x41 && c <= 0x5a) || (c >= 0x61 && c <= 0x7a) || (c >= 0x30 && c <= 0x39))
        return mbbtombc_932[c - 0x20] | 0x8200;
      else
        return mbbtombc_932[c - 0x20] | 0x8100;
    }
    else if(c >= 0xa1 && c <= 0xdf) {
      if(c >= 0xa6 && c <= 0xdd && c != 0xb0)
        return mbbtombc_932[c - 0xa1 + 0x5f] | 0x8300;
      else
        return mbbtombc_932[c - 0xa1 + 0x5f] | 0x8100;
    }
  }
  return c;  /* not Japanese or no MB char */
}

/*********************************************************************
 *		_mbbtombc(MSVCRT.@)
 */
unsigned int CDECL _mbbtombc(unsigned int c)
{
    return _mbbtombc_l(c, NULL);
}

/*********************************************************************
 *		_ismbbkana_l(MSVCRT.@)
 */
int CDECL _ismbbkana_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if(mbcinfo->mbcodepage == 932)
    {
        /* Japanese/Katakana, CP 932 */
        return (c >= 0xa1 && c <= 0xdf);
    }
    return 0;
}

/*********************************************************************
 *              _ismbbkana(MSVCRT.@)
 */
int CDECL _ismbbkana(unsigned int c)
{
    return _ismbbkana_l( c, NULL );
}

/*********************************************************************
 *              _ismbcdigit_l(MSVCRT.@)
 */
int CDECL _ismbcdigit_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (ch <= 0xff)
        return _isctype_l(ch, _DIGIT, locale);

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return 0;

    return _iswdigit_l( msvcrt_mbc_to_wc_l(ch, locale), locale ) != 0;
}

/*********************************************************************
 *              _ismbcdigit(MSVCRT.@)
 */
int CDECL _ismbcdigit(unsigned int ch)
{
    return _ismbcdigit_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcgraph_l(MSVCRT.@)
 */
int CDECL _ismbcgraph_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    wchar_t chW;
    char mbch[2];
    int n_chars;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
    {
        if (ch > 0xff)
            return 0;
        return _isctype_l(ch, _ALPHA | _DIGIT | _PUNCT, locale) != 0;
    }

    if (ch <= 0xff) {
        mbch[0] = ch;
        n_chars = 1;
    } else {
        mbch[0] = (ch >> 8) & 0xff;
        mbch[1] = ch & 0xff;
        n_chars = 2;
    }
    if (!MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS, mbch, n_chars, &chW, 1))
        return 0;

    return _iswgraph_l(chW, locale) != 0;
}

/*********************************************************************
 *              _ismbcgraph(MSVCRT.@)
 */
int CDECL _ismbcgraph(unsigned int ch)
{
    return _ismbcgraph_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcalpha_l (MSVCRT.@)
 */
int CDECL _ismbcalpha_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return ch <= 0xff && _isctype_l(ch, _ALPHA, locale) != 0;

    return _iswalpha_l( msvcrt_mbc_to_wc_l(ch, locale), locale ) != 0;
}

/*********************************************************************
 *              _ismbcalpha (MSVCRT.@)
 */
int CDECL _ismbcalpha(unsigned int ch)
{
    return _ismbcalpha_l( ch, NULL );
}

/*********************************************************************
 *              _ismbclower_l (MSVCRT.@)
 */
int CDECL _ismbclower_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
    {
        if (ch > 0xff)
            return 0;
        if (locale)
            return _isctype_l(ch, _LOWER, locale) != 0;
    }

    return _iswlower_l( msvcrt_mbc_to_wc_l(ch, locale), locale ) != 0;
}

/*********************************************************************
 *              _ismbclower (MSVCRT.@)
 */
int CDECL _ismbclower(unsigned int ch)
{
    return _ismbclower_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcupper_l (MSVCRT.@)
 */
int CDECL _ismbcupper_l(unsigned int ch, _locale_t locale)
{
    return _iswupper_l( msvcrt_mbc_to_wc_l(ch, locale), locale );
}

/*********************************************************************
 *              _ismbcupper (MSVCRT.@)
 */
int CDECL _ismbcupper(unsigned int ch)
{
    return _ismbcupper_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcsymbol_l(MSVCRT.@)
 */
int CDECL _ismbcsymbol_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->mbcodepage == 932)
        return ch >= 0x8141 && ch <= 0x81ac && ch != 0x817f;

    return 0;
}

/*********************************************************************
 *              _ismbcsymbol(MSVCRT.@)
 */
int CDECL _ismbcsymbol(unsigned int ch)
{
    return _ismbcsymbol_l(ch, NULL);
}

/*********************************************************************
 *              _ismbcalnum_l (MSVCRT.@)
 */
int CDECL _ismbcalnum_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return ch <= 0xff && _isctype_l(ch, _ALPHA | _DIGIT, locale) != 0;

    return _iswalnum_l( msvcrt_mbc_to_wc_l(ch, locale), locale ) != 0;
}

/*********************************************************************
 *              _ismbcalnum (MSVCRT.@)
 */
int CDECL _ismbcalnum(unsigned int ch)
{
    return _ismbcalnum_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcspace_l (MSVCRT.@)
 */
int CDECL _ismbcspace_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (ch <= 0xff)
        return _isctype_l(ch, _SPACE, locale);

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return 0;

    return _iswspace_l( msvcrt_mbc_to_wc_l(ch, locale), locale ) != 0;
}

/*********************************************************************
 *              _ismbcspace (MSVCRT.@)
 */
int CDECL _ismbcspace(unsigned int ch)
{
    return _ismbcspace_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcprint_l (MSVCRT.@)
 */
int CDECL _ismbcprint_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    wchar_t chW;
    char mbch[2];
    int n_chars;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
    {
        if (ch > 0xff)
            return 0;
        return _isctype_l(ch, _ALPHA | _BLANK | _DIGIT | _PUNCT, locale) != 0;
    }

    if (ch <= 0xff) {
        mbch[0] = ch;
        n_chars = 1;
    } else {
        mbch[0] = (ch >> 8) & 0xff;
        mbch[1] = ch & 0xff;
        n_chars = 2;
    }
    if (!MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS, mbch, n_chars, &chW, 1))
        return 0;

    return _iswprint_l(chW, locale) != 0;
}

/*********************************************************************
 *              _ismbcprint (MSVCRT.@)
 */
int CDECL _ismbcprint(unsigned int ch)
{
    return _ismbcprint_l( ch, NULL );
}

/*********************************************************************
 *              _ismbcpunct_l (MSVCRT.@)
 */
int CDECL _ismbcpunct_l(unsigned int ch, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    wchar_t chW;
    char mbch[2];
    int n_chars;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
    {
        if (ch > 0xff)
            return 0;
        return _isctype_l(ch, _PUNCT, locale) != 0;
    }

    if (ch <= 0xff) {
        mbch[0] = ch;
        n_chars = 1;
    } else {
        mbch[0] = (ch >> 8) & 0xff;
        mbch[1] = ch & 0xff;
        n_chars = 2;
    }
    if (!MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS, mbch, n_chars, &chW, 1))
        return 0;

    return _iswpunct_l(chW, locale) != 0;
}

/*********************************************************************
 *              _ismbcpunct(MSVCRT.@)
 */
int CDECL _ismbcpunct(unsigned int ch)
{
    return _ismbcpunct_l( ch, NULL );
}

/*********************************************************************
 *		_ismbchira_l(MSVCRT.@)
 */
int CDECL _ismbchira_l(unsigned int c, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  if(mbcinfo->mbcodepage == 932)
  {
    /* Japanese/Hiragana, CP 932 */
    return (c >= 0x829f && c <= 0x82f1);
  }
  return 0;
}

/*********************************************************************
 *		_ismbchira(MSVCRT.@)
 */
int CDECL _ismbchira(unsigned int c)
{
    return _ismbchira_l(c, NULL);
}

/*********************************************************************
 *		_ismbckata_l(MSVCRT.@)
 */
int CDECL _ismbckata_l(unsigned int c, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  if(mbcinfo->mbcodepage == 932)
  {
    /* Japanese/Katakana, CP 932 */
    return (c >= 0x8340 && c <= 0x8396 && c != 0x837f);
  }
  return 0;
}

/*********************************************************************
 *		_ismbckata(MSVCRT.@)
 */
int CDECL _ismbckata(unsigned int c)
{
    return _ismbckata_l(c, NULL);
}

/*********************************************************************
 *		_ismbblead_l(MSVCRT.@)
 */
int CDECL _ismbblead_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    return (mbcinfo->mbctype[(c&0xff) + 1] & _M1) != 0;
}

/*********************************************************************
 *		_ismbblead(MSVCRT.@)
 */
int CDECL _ismbblead(unsigned int c)
{
    return _ismbblead_l(c, NULL);
}

/*********************************************************************
 *              _ismbbtrail_l(MSVCRT.@)
 */
int CDECL _ismbbtrail_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    return (mbcinfo->mbctype[(c&0xff) + 1] & _M2) != 0;
}

/*********************************************************************
 *		_ismbbtrail(MSVCRT.@)
 */
int CDECL _ismbbtrail(unsigned int c)
{
    return _ismbbtrail_l(c, NULL);
}

/*********************************************************************
 *              _ismbclegal_l(MSVCRT.@)
 */
int CDECL _ismbclegal_l(unsigned int c, _locale_t locale)
{
    return _ismbblead_l(HIBYTE(c), locale) && _ismbbtrail_l(LOBYTE(c), locale);
}

/*********************************************************************
 *              _ismbclegal(MSVCRT.@)
 */
int CDECL _ismbclegal(unsigned int c)
{
    return _ismbclegal_l(c, NULL);
}

/*********************************************************************
 *		_ismbslead_l(MSVCRT.@)
 */
int CDECL _ismbslead_l(const unsigned char* start, const unsigned char* str, _locale_t locale)
{
  pthreadmbcinfo mbcinfo;
  int lead = 0;

  if (!MSVCRT_CHECK_PMT(start && str))
    return 0;

  if(locale)
      mbcinfo = locale->mbcinfo;
  else
      mbcinfo = get_mbcinfo();

  if(!mbcinfo->ismbcodepage)
    return 0;

  /* Lead bytes can also be trail bytes so we need to analyse the string
   */
  while (start <= str)
  {
    if (!*start)
      return 0;
    lead = !lead && _ismbblead_l(*start, locale);
    start++;
  }

  return lead ? -1 : 0;
}

/*********************************************************************
 *		_ismbslead(MSVCRT.@)
 */
int CDECL _ismbslead(const unsigned char* start, const unsigned char* str)
{
  return _ismbslead_l(start, str, NULL);
}

/*********************************************************************
 *		_ismbstrail_l(MSVCRT.@)
 */
int CDECL _ismbstrail_l(const unsigned char* start, const unsigned char* str, _locale_t locale)
{
  if (!MSVCRT_CHECK_PMT(start && str))
    return 0;

  /* Note: this function doesn't check _ismbbtrail */
  if ((str > start) && _ismbslead_l(start, str-1, locale))
    return -1;
  else
    return 0;
}

/*********************************************************************
 *		_ismbstrail(MSVCRT.@)
 */
int CDECL _ismbstrail(const unsigned char* start, const unsigned char* str)
{
  return _ismbstrail_l(start, str, NULL);
}

/*********************************************************************
 *		_mbsdec_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsdec_l(const unsigned char *start,
        const unsigned char *cur, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(start && cur))
        return NULL;
    if (start >= cur)
        return NULL;

    if (!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if (mbcinfo->ismbcodepage)
    {
        const unsigned char *scan = cur - 1;
        size_t lead_bytes = 0;

        while (scan > start)
        {
            scan--;
            if (!_ismbblead_l(*scan, locale))
                break;
            lead_bytes++;
        }

        return (unsigned char *)(cur - 1 - (lead_bytes & 1));
    }

    return (unsigned char *)cur - 1; /* ASCII CP or SB char */
}

/*********************************************************************
 *		_mbsdec(MSVCRT.@)
 */
unsigned char* CDECL _mbsdec(const unsigned char *start, const unsigned char *cur)
{
    return _mbsdec_l(start, cur, NULL);
}


/*********************************************************************
 *		_mbbtype_l(MSVCRT.@)
 */
int CDECL _mbbtype_l(unsigned char c, int type, _locale_t locale)
{
    if (type == 1)
        return _ismbbtrail_l(c, locale) ? _MBC_TRAIL : _MBC_ILLEGAL;
    else
        return _ismbblead_l(c, locale) ? _MBC_LEAD
                : (_isprint_l(c, locale) || _ismbbkana_l(c, locale)) ? _MBC_SINGLE : _MBC_ILLEGAL;
}

/*********************************************************************
 *		_mbbtype(MSVCRT.@)
 */
int CDECL _mbbtype(unsigned char c, int type)
{
    return _mbbtype_l(c, type, NULL);
}

/*********************************************************************
 *		_mbsbtype_l (MSVCRT.@)
 */
int CDECL _mbsbtype_l(const unsigned char *str, size_t count, _locale_t locale)
{
    int chartype = _MBC_ILLEGAL;
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(str))
        return _MBC_ILLEGAL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return _MBC_SINGLE;
    do
    {
        if (!count && !*str)
            return _MBC_ILLEGAL;
        if (!MSVCRT_CHECK_PMT(*str))
            return _MBC_ILLEGAL;
        chartype = _mbbtype_l(*str++, chartype, locale);
    } while (count--);

    return chartype;
}

/*********************************************************************
 *		_mbsbtype (MSVCRT.@)
 */
int CDECL _mbsbtype(const unsigned char *str, size_t count)
{
    return _mbsbtype_l(str, count, NULL);
}


/*********************************************************************
 *		_mbsset_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsset_l(unsigned char* str, unsigned int c, _locale_t locale)
{
    unsigned char* ret = str;
    unsigned char highval;
    unsigned char lowval;
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(str))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage || c < 256)
        return u__strset(str, c); /* ASCII CP or SB char */

    highval = c >> 8;
    lowval = c & 0xff;
    if (!lowval)
    {
        errno = EINVAL;
        highval = ' ';
        lowval = ' ';
    }

    while (str[0])
    {
        *str++ = highval;
        if (str[0])
            *str++ = lowval;
        else
            str[-1] = ' ';
    }

    return ret;
}

/*********************************************************************
 *		_mbsset(MSVCRT.@)
 */
unsigned char* CDECL _mbsset(unsigned char* str, unsigned int c)
{
    return _mbsset_l(str, c, NULL);
}

/*********************************************************************
 *		_mbsset_s_l(MSVCRT.@)
 */
static errno_t mbsset_s_common(unsigned char* str, size_t size, unsigned int c,
                               _locale_t locale, BOOL use_locale, BOOL validate_sbcs)
{
    unsigned char *p, *end, *write_limit;
    unsigned char lead, trail, byte;
    BOOL dbcs = FALSE;

    if (!str || !size)
    {
        *_errno() = EINVAL;
        return EINVAL;
    }

    lead = (unsigned char)(c >> 8);
    trail = (unsigned char)c;
    byte = trail;

    if (use_locale)
    {
        if (lead)
        {
            if (!locale->mbcinfo->ismbcodepage ||
                !_ismbblead_l(lead, locale) || !trail)
            {
                str[0] = '\0';
                *_errno() = EILSEQ;
                return EILSEQ;
            }
            dbcs = TRUE;
        }
        else if (locale->mbcinfo->ismbcodepage && _ismbblead_l(trail, locale))
        {
            str[0] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }
    }
    else if (validate_sbcs && lead)
    {
        str[0] = '\0';
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    p = str;
    end = str + size;
    write_limit = end - 1;

    while (*p && p < write_limit)
    {
        if (!dbcs)
        {
            *p++ = byte;
            continue;
        }

        if (!p[1])
        {
            *p = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        *p = lead;
        if (p + 1 >= write_limit)
            break;
        p[1] = trail;
        p += 2;
    }

    while (p < end && *p)
        p++;
    if (p == end)
    {
        str[0] = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    return 0;
}

errno_t CDECL _mbsset_s_l(unsigned char* str, size_t size, unsigned int c, _locale_t locale)
{
    return mbsset_s_common(str, size, c, locale, locale != NULL, FALSE);
}

/*********************************************************************
 *		_mbsset_s(MSVCRT.@)
 */
errno_t CDECL _mbsset_s(unsigned char* str, size_t size, unsigned int c)
{
    return mbsset_s_common(str, size, c, NULL, FALSE, TRUE);
}

/*********************************************************************
 *		_mbsnbset_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsnbset_l(unsigned char *str, unsigned int c, size_t len, _locale_t locale)
{
    unsigned char *ret = str;
    unsigned char highval;
    unsigned char lowval;
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return u__strnset(str, c, len); /* ASCII CP */

    if (!MSVCRT_CHECK_PMT(str != NULL || len == 0))
        return NULL;

    if (c < 256)
        return u__strnset(str, c, len); /* SB char */

    highval = c >> 8;
    lowval = c & 0xff;
    if (!lowval)
    {
        errno = EINVAL;
        highval = ' ';
        lowval = ' ';
    }

    while (len-- && str[0])
    {
        if (!len-- || !str[1])
        {
            str[0] = ' ';
            break;
        }
        *str++ = highval;
        *str++ = lowval;
    }

    return ret;
}

/*********************************************************************
 *		_mbsnbset(MSVCRT.@)
 */
unsigned char* CDECL _mbsnbset(unsigned char *str, unsigned int c, size_t len)
{
    return _mbsnbset_l(str, c, len, NULL);
}

/*********************************************************************
 *		_mbsnbset_s_l(MSVCRT.@)
 */
static errno_t mbsnbset_s_common(unsigned char* str, size_t size, unsigned int c,
                                 size_t count, _locale_t locale, BOOL use_locale,
                                 BOOL validate_sbcs)
{
    unsigned char *p;
    unsigned char lead, trail, byte;
    size_t available;
    BOOL dbcs = FALSE, mbcs_error = FALSE, mblead = FALSE;

    if (!count && !str && !size)
        return 0;

    if (!str || !size)
    {
        *_errno() = EINVAL;
        return EINVAL;
    }

    lead = (unsigned char)(c >> 8);
    trail = (unsigned char)c;
    byte = trail;

    if (use_locale)
    {
        if (lead)
        {
            if (!locale->mbcinfo->ismbcodepage ||
                !_ismbblead_l(lead, locale) || !trail)
            {
                str[0] = '\0';
                *_errno() = EILSEQ;
                return EILSEQ;
            }
            dbcs = TRUE;
        }
        else if (locale->mbcinfo->ismbcodepage && _ismbblead_l(trail, locale))
        {
            str[0] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }
    }
    else if (validate_sbcs && lead)
    {
        str[0] = '\0';
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    p = str;
    available = size;

    if (dbcs)
    {
        if (count & 1)
        {
            count--;
            mbcs_error = TRUE;
        }
        count /= 2;

        while (*p && count && --available > 0)
        {
            if (!p[1])
            {
                *p = '\0';
                available++;
                mbcs_error = TRUE;
                break;
            }

            *p++ = lead;
            if (--available == 0)
                break;
            *p++ = trail;
            count--;
        }
    }
    else
    {
        while (*p && count && --available > 0)
        {
            if (use_locale && locale->mbcinfo->ismbcodepage)
                mblead = mblead ? FALSE : (_ismbblead_l(*p, locale) != 0);
            *p++ = byte;
            count--;
        }

        if (!count && mblead && *p && --available > 0)
        {
            mbcs_error = TRUE;
            if (!p[1])
            {
                *p = '\0';
                available++;
            }
            else
            {
                *p++ = ' ';
            }
        }
    }

    while (*p && available)
    {
        if (--available == 0)
            break;
        p++;
    }

    if (*p || !available)
    {
        str[0] = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    if (mbcs_error)
    {
        *_errno() = EILSEQ;
        return EILSEQ;
    }
    return 0;
}

errno_t CDECL _mbsnbset_s_l(unsigned char* str, size_t size, unsigned int c,
                            size_t count, _locale_t locale)
{
    return mbsnbset_s_common(str, size, c, count, locale, locale != NULL, FALSE);
}

/*********************************************************************
 *		_mbsnbset_s(MSVCRT.@)
 */
errno_t CDECL _mbsnbset_s(unsigned char* str, size_t size, unsigned int c, size_t count)
{
    return mbsnbset_s_common(str, size, c, count, NULL, FALSE, TRUE);
}

/*********************************************************************
 *		_mbsnset(MSVCRT.@)
 */
unsigned char* CDECL _mbsnset_l(unsigned char* str, unsigned int c, size_t len, _locale_t locale)
{
    unsigned char *ret = str;
    unsigned char highval;
    unsigned char lowval;
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(str != NULL || len == 0))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage || c < 256)
        return u__strnset(str, c, len); /* ASCII CP or SB char */

    highval = c >> 8;
    lowval = c & 0xff;
    if (!lowval)
    {
        errno = EINVAL;
        highval = ' ';
        lowval = ' ';
    }

    while (len-- && str[0])
    {
        *str++ = highval;
        if (str[0])
            *str++ = lowval;
        else
        {
            str[-1] = ' ';
            break;
        }
    }

    return ret;
}

/*********************************************************************
 *		_mbsnset(MSVCRT.@)
 */
unsigned char* CDECL _mbsnset(unsigned char* str, unsigned int c, size_t len)
{
    return _mbsnset_l(str, c, len, NULL);
}

/*********************************************************************
 *		_mbsnset_s_l(MSVCRT.@)
 */
static errno_t mbsnset_s_common(unsigned char* str, size_t size, unsigned int c,
                                size_t count, _locale_t locale, BOOL use_locale,
                                BOOL validate_sbcs)
{
    unsigned char *p, *end, *write_limit;
    unsigned char lead, trail, byte;
    BOOL dbcs = FALSE, mbcs_error = FALSE, mblead = FALSE;

    if (!count && !str && !size)
        return 0;

    if (!str || !size)
    {
        *_errno() = EINVAL;
        return EINVAL;
    }

    lead = (unsigned char)(c >> 8);
    trail = (unsigned char)c;
    byte = trail;

    if (use_locale)
    {
        if (lead)
        {
            if (!locale->mbcinfo->ismbcodepage ||
                !_ismbblead_l(lead, locale) || !trail)
            {
                str[0] = '\0';
                *_errno() = EILSEQ;
                return EILSEQ;
            }
            dbcs = TRUE;
        }
        else if (locale->mbcinfo->ismbcodepage && _ismbblead_l(trail, locale))
        {
            str[0] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }
    }
    else if (validate_sbcs && lead)
    {
        str[0] = '\0';
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    p = str;
    end = str + size;
    write_limit = end - 1;

    while (count && *p && p < write_limit)
    {
        if (!dbcs)
        {
            if (use_locale && locale->mbcinfo->ismbcodepage)
                mblead = mblead ? FALSE : (_ismbblead_l(*p, locale) != 0);
            *p++ = byte;
            count--;
            continue;
        }

        if (!p[1])
        {
            *p = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        *p = lead;
        if (p + 1 >= write_limit)
            break;
        p[1] = trail;
        p += 2;
        count--;
    }

    if (!count && mblead && *p && p < write_limit)
    {
        mbcs_error = TRUE;
        if (!p[1])
            *p = '\0';
        else
            *p++ = ' ';
    }

    while (p < end && *p)
        p++;
    if (p == end)
    {
        str[0] = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    if (mbcs_error)
    {
        *_errno() = EILSEQ;
        return EILSEQ;
    }
    return 0;
}

errno_t CDECL _mbsnset_s_l(unsigned char* str, size_t size, unsigned int c,
                           size_t count, _locale_t locale)
{
    return mbsnset_s_common(str, size, c, count, locale, locale != NULL, FALSE);
}

/*********************************************************************
 *		_mbsnset_s(MSVCRT.@)
 */
errno_t CDECL _mbsnset_s(unsigned char* str, size_t size, unsigned int c, size_t count)
{
    return mbsnset_s_common(str, size, c, count, NULL, FALSE, TRUE);
}

/*********************************************************************
 *		_mbsnccnt_l(MSVCRT.@)
 * 'c' is for 'character'.
 */
size_t CDECL _mbsnccnt_l(const unsigned char* str, size_t len, _locale_t locale)
{
    size_t pos = 0, ret = 0;

    if (!len)
        return 0;
    if (!MSVCRT_CHECK_PMT(str))
        return 0;

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
    {
        ret = u_strlen(str);
        return min(ret, len);
    }

    while (pos < len && str[pos])
    {
        if (_ismbblead_l(str[pos], locale))
        {
            if (pos + 1 >= len || !str[pos + 1])
                break;
            pos += 2;
        }
        else
            pos++;
        ret++;
    }
    return ret;
}

/*********************************************************************
 *		_mbsnccnt(MSVCRT.@)
 * 'c' is for 'character'.
 */
size_t CDECL _mbsnccnt(const unsigned char* str, size_t len)
{
    return _mbsnccnt_l(str, len, NULL);
}

/*********************************************************************
 *		_mbsnbcnt_l(MSVCRT.@)
 * 'b' is for byte count.
 */
size_t CDECL _mbsnbcnt_l(const unsigned char* str, size_t len, _locale_t locale)
{
    size_t ret;
    size_t pos = 0, chars = 0;

    if (!len)
        return 0;
    if (!MSVCRT_CHECK_PMT(str))
        return 0;

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
    {
        ret = u_strlen(str);
        return min(ret, len);
    }

    while (chars < len && str[pos])
    {
        if (_ismbblead_l(str[pos], locale))
        {
            if (!str[pos + 1])
                break;
            pos += 2;
        }
        else
            pos++;
        chars++;
    }
    return pos;
}

/*********************************************************************
 *		_mbsnbcnt(MSVCRT.@)
 * 'b' is for byte count.
 */
size_t CDECL _mbsnbcnt(const unsigned char* str, size_t len)
{
    return _mbsnbcnt_l(str, len, NULL);
}

/*********************************************************************
 *		_mbsnbcat_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsnbcat_l(unsigned char *dst, const unsigned char *src, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

#ifdef __LIBERNT__
    if (!len)
        return dst;
#endif

    if (!MSVCRT_CHECK_PMT(dst && src))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned char *start = dst;

        while (*dst++)
            ;
        dst--;

        if (dst != start &&
            _mbsbtype_l(start, (dst - start) - 1, locale) == _MBC_LEAD)
            dst--;

        while (len--)
        {
            if (_ismbblead_l(*src, locale))
            {
                *dst++ = *src++;
                if (!len)
                {
                    dst[-1] = '\0';
                    break;
                }
                len--;
                if ((*dst++ = *src++) == '\0')
                {
                    dst[-2] = '\0';
                    break;
                }
            }
            else if ((*dst++ = *src++) == '\0')
                break;
        }

        if (dst != start &&
            _mbsbtype_l(start, (dst - start) - 1, locale) == _MBC_LEAD)
            dst[-1] = '\0';
        else
            *dst = '\0';

        return start;
    }
    return u_strncat(dst, src, len); /* ASCII CP */
}

/*********************************************************************
 *		_mbsnbcat(MSVCRT.@)
 */
unsigned char* CDECL _mbsnbcat(unsigned char *dst, const unsigned char *src, size_t len)
{
    return _mbsnbcat_l(dst, src, len, NULL);
}

static BOOL mbsnbcat_orphan_lead_before(const unsigned char *start,
        const unsigned char *boundary, _locale_t locale)
{
    const unsigned char *p = start;

    while (p < boundary)
    {
        if (_ismbblead_l(*p, locale))
        {
            if (p + 1 == boundary)
                return TRUE;
            p += 2;
        }
        else
            p++;
    }

    return FALSE;
}

/*********************************************************************
 *		_mbsnbcat_s_l(MSVCRT.@)
 */
int CDECL _mbsnbcat_s_l(unsigned char *dst, size_t size, const unsigned char *src, size_t len, _locale_t locale)
{
    unsigned char *p;
    size_t available;
    BOOL invalid_mbc = FALSE;

    if (len == 0 && dst == NULL && size == 0)
        return 0;

    if (!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if (!MSVCRT_CHECK_PMT(size != 0)) return EINVAL;
    if (len != 0 && !MSVCRT_CHECK_PMT(src != NULL))
    {
        *dst = '\0';
        return EINVAL;
    }

    p = dst;
    available = size;
    while (available > 0 && *p != 0)
    {
        p++;
        available--;
    }

    if (available == 0)
    {
        *dst = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
        return strncat_s((char *)dst, size, (const char *)src, len);

    if (p != dst && mbsnbcat_orphan_lead_before(dst, p, locale))
    {
        p--;
        *p = '\0';
        available++;
        invalid_mbc = TRUE;
    }

    if (len == _TRUNCATE)
    {
        while ((*p++ = *src++) != 0 && --available > 0)
        {
        }
    }
    else
    {
        while (len > 0 && (*p++ = *src++) != 0 && --available > 0)
        {
            len--;
        }
        if (len == 0)
            *p++ = '\0';
    }

    if (available == 0)
    {
        if (len != _TRUNCATE && (*src == 0 || len == 1) &&
                mbsnbcat_orphan_lead_before(dst, p, locale))
        {
            p[-1] = '\0';
            *_errno() = EILSEQ;
            return EILSEQ;
        }

        if (len == _TRUNCATE)
        {
            if (invalid_mbc)
                *_errno() = EILSEQ;

            if (size > 1 && mbsnbcat_orphan_lead_before(dst, dst + size - 1, locale))
            {
                dst[size - 2] = '\0';
                return STRUNCATE;
            }

            dst[size - 1] = '\0';
            return STRUNCATE;
        }

        *dst = '\0';
        *_errno() = ERANGE;
        return ERANGE;
    }

    if (available < size && mbsnbcat_orphan_lead_before(dst, p - 1, locale))
    {
        p[-2] = '\0';
        invalid_mbc = TRUE;
    }

    if (invalid_mbc)
    {
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    return 0;
}

/*********************************************************************
 *		_mbsnbcat_s(MSVCRT.@)
 */
int CDECL _mbsnbcat_s(unsigned char *dst, size_t size, const unsigned char *src, size_t len)
{
    return _mbsnbcat_s_l(dst, size, src, len, NULL);
}


static BOOL mbsncat_ends_with_orphan_lead(const unsigned char *start,
        const unsigned char *end, _locale_t locale)
{
    const unsigned char *p = start;

    while (p < end)
    {
        if (_ismbblead_l(*p, locale))
        {
            if (p + 1 == end)
                return TRUE;
            p += 2;
        }
        else
            p++;
    }

    return FALSE;
}

/*********************************************************************
 *		_mbsncat_s_l(MSVCRT.@)
 */
int CDECL _mbsncat_s_l(unsigned char *dst, size_t size, const unsigned char *src,
        size_t count, _locale_t locale)
{
    unsigned char *p;
    size_t available;
    BOOL invalid_mbc = FALSE;

    if (count == 0 && dst == NULL && size == 0)
        return 0;

    if (!MSVCRT_CHECK_PMT(dst != NULL)) return EINVAL;
    if (!MSVCRT_CHECK_PMT(size != 0)) return EINVAL;
    if (count != 0 && !MSVCRT_CHECK_PMT(src != NULL))
    {
        *dst = '\0';
        return EINVAL;
    }

    if (!(locale ? locale->mbcinfo : get_mbcinfo())->ismbcodepage)
        return strncat_s((char *)dst, size, (const char *)src, count);

    p = dst;
    available = size;
    while (available > 0 && *p != 0)
    {
        p++;
        available--;
    }

    if (available == 0)
    {
        *dst = '\0';
        *_errno() = EINVAL;
        return EINVAL;
    }

    if (p != dst && mbsncat_ends_with_orphan_lead(dst, p, locale))
    {
        p--;
        *p = '\0';
        available++;
        invalid_mbc = TRUE;
    }

    if (count == _TRUNCATE)
    {
        while ((*p++ = *src++) != 0 && --available > 0)
        {
        }
    }
    else
    {
        while (count > 0)
        {
            if (_ismbblead_l(*src, locale))
            {
                if (src[1] == 0)
                {
                    *p = '\0';
                    invalid_mbc = TRUE;
                    break;
                }
                if (available <= 2)
                {
                    available = 0;
                    break;
                }
                *p++ = *src++;
                *p++ = *src++;
                available -= 2;
            }
            else
            {
                if ((*p++ = *src++) == 0 || --available == 0)
                    break;
            }
            count--;
        }
        if (count == 0)
            *p++ = '\0';
    }

    if (available == 0)
    {
        if (count == _TRUNCATE)
        {
            if (invalid_mbc)
                *_errno() = EILSEQ;

            if (size > 1 && mbsncat_ends_with_orphan_lead(dst, dst + size - 1, locale))
            {
                dst[size - 2] = '\0';
                return STRUNCATE;
            }

            dst[size - 1] = '\0';
            return STRUNCATE;
        }

        *dst = '\0';
        *_errno() = ERANGE;
        return ERANGE;
    }

    if (invalid_mbc)
    {
        *_errno() = EILSEQ;
        return EILSEQ;
    }

    return 0;
}

/*********************************************************************
 *		_mbsncat_s(MSVCRT.@)
 */
int CDECL _mbsncat_s(unsigned char *dst, size_t size, const unsigned char *src, size_t count)
{
    return _mbsncat_s_l(dst, size, src, count, NULL);
}

/*********************************************************************
 *		_mbsncat_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsncat_l(unsigned char* dst, const unsigned char* src, size_t len, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if (!len)
        return dst;

    if (!MSVCRT_CHECK_PMT(dst && src))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned char *start = dst;

        while (*dst++)
            ;
        dst--;

        if (_ismbslead_l(start, dst, locale))
            dst--;

        while (len--)
        {
            if (_ismbblead_l(*src, locale))
            {
                *dst++ = *src++;
                if ((*dst++ = *src++) == '\0')
                {
                    dst[-2] = '\0';
                    break;
                }
            }
            else if ((*dst++ = *src++) == '\0')
                break;
        }

        if (dst != start &&
            _mbsbtype_l(start, (dst - start) - 1, locale) == _MBC_LEAD)
            dst[-1] = '\0';
        else
            *dst = '\0';

        return start;
    }
    return u_strncat(dst, src, len); /* ASCII CP */
}

/*********************************************************************
 *		_mbsncat(MSVCRT.@)
 */
unsigned char* CDECL _mbsncat(unsigned char* dst, const unsigned char* src, size_t len)
{
    return _mbsncat_l(dst, src, len, NULL);
}

/*********************************************************************
 *              _mbslwr_l(MSVCRT.@)
 */
unsigned char* CDECL _mbslwr_l(unsigned char *s, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    unsigned char *ret = s;

    if (!s)
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned int c;

        while (*s)
        {
            c = _mbctolower_l(_mbsnextc_l(s, locale), locale);
            /* Note that I assume that the size of the character is unchanged */
            if (c > 255)
            {
                *s++ = (c >> 8);
                c = c & 0xff;
            }
            *s++ = c;
        }
    }
    else
    {
        for ( ; *s; s++) *s = _mbctolower_l(*s, locale);
    }
    return ret;
}

/*********************************************************************
 *              _mbslwr(MSVCRT.@)
 */
unsigned char* CDECL _mbslwr(unsigned char *s)
{
    return _mbslwr_l(s, NULL);
}

static int mbscase_s_l(unsigned char *s, size_t len, _locale_t locale, BOOL upper)
{
    unsigned char *cp, *dst;
    pthreadmbcinfo mbcinfo;
    size_t stringlen;

    if (!s && !len)
        return 0;
    if (!MSVCRT_CHECK_PMT(s && len))
        return EINVAL;

    stringlen = strnlen((const char *)s, len);
    if (!MSVCRT_CHECK_PMT(stringlen < len))
    {
        s[0] = '\0';
        return EINVAL;
    }

    mbcinfo = locale ? locale->mbcinfo : get_mbcinfo();

    for (cp = s, dst = s; *cp; cp++)
    {
        if (_ismbblead_l(*cp, locale))
        {
            unsigned char ret[2];
            int retlen;

            retlen = __crtLCMapStringA(mbcinfo->mblcid,
                    upper ? LCMAP_UPPERCASE : LCMAP_LOWERCASE,
                    (const char *)cp, 2, (char *)ret, sizeof(ret),
                    mbcinfo->mbcodepage, 1);
            if (!retlen)
            {
                s[0] = '\0';
                *_errno() = EILSEQ;
                return EILSEQ;
            }

            *dst++ = ret[0];
            cp++;
            if (retlen > 1)
                *dst++ = ret[1];
        }
        else if (upper)
            *dst++ = _mbctoupper_l(*cp, locale);
        else
            *dst++ = _mbctolower_l(*cp, locale);
    }

    *dst = '\0';
    return 0;
}

/*********************************************************************
 *              _mbslwr_s_l(MSVCRT.@)
 */
int CDECL _mbslwr_s_l(unsigned char* s, size_t len, _locale_t locale)
{
  return mbscase_s_l(s, len, locale, FALSE);
}

/*********************************************************************
 *              _mbslwr_s(MSVCRT.@)
 */
int CDECL _mbslwr_s(unsigned char* str, size_t len)
{
  return _mbslwr_s_l(str, len, NULL);
}

/*********************************************************************
 *              _mbsupr_l(MSVCRT.@)
 */
unsigned char* CDECL _mbsupr_l(unsigned char* s, _locale_t locale)
{
    unsigned char *ret = s;
    pthreadmbcinfo mbcinfo;

    if (!MSVCRT_CHECK_PMT(s))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (mbcinfo->ismbcodepage)
    {
        unsigned int c;
        while (*s)
        {
            c = _mbctoupper_l(_mbsnextc_l(s, locale), locale);
            /* Note that I assume that the size of the character is unchanged */
            if (c > 255)
            {
                *s++ = (c >> 8);
                c = c & 0xff;
            }
            *s++ = c;
        }
    }
    else
        for ( ; *s; s++) *s = _mbctoupper_l(*s, locale);
    return ret;
}

/*********************************************************************
 *              _mbsupr(MSVCRT.@)
 */
unsigned char* CDECL _mbsupr(unsigned char* s)
{
   return _mbsupr_l(s, NULL);
}

/*********************************************************************
 *              _mbsupr_s_l(MSVCRT.@)
 */
int CDECL _mbsupr_s_l(unsigned char* s, size_t len, _locale_t locale)
{
  return mbscase_s_l(s, len, locale, TRUE);
}

/*********************************************************************
 *              _mbsupr_s(MSVCRT.@)
 */
int CDECL _mbsupr_s(unsigned char* s, size_t len)
{
  return _mbsupr_s_l(s, len, NULL);
}

/*********************************************************************
 *              _mbsspn_l (MSVCRT.@)
 */
size_t CDECL _mbsspn_l(const unsigned char* string,
        const unsigned char* set, _locale_t locale)
{
    const unsigned char *p, *q;

    for (p = string; *p; p++)
    {
        for (q = set; *q; q++)
        {
            if (_ismbblead_l(*q, locale))
            {
                /* duplicate a bug in native implementation */
                if (!q[1]) break;

                if (p[0] == q[0] && p[1] == q[1])
                {
                    p++;
                    break;
                }
                q++;
            }
            else
            {
                if (p[0] == q[0]) break;
            }
        }
        if (!*q) break;
    }
    return p - string;
}

/*********************************************************************
 *              _mbsspn (MSVCRT.@)
 */
size_t CDECL _mbsspn(const unsigned char* string, const unsigned char* set)
{
    return _mbsspn_l(string, set, NULL);
}

/*********************************************************************
 *              _mbsspnp_l (MSVCRT.@)
 */
unsigned char* CDECL _mbsspnp_l(const unsigned char* string, const unsigned char* set, _locale_t locale)
{
    string += _mbsspn_l(string, set, locale);
    return *string ? (unsigned char*)string : NULL;
}

/*********************************************************************
 *              _mbsspnp (MSVCRT.@)
 */
unsigned char* CDECL _mbsspnp(const unsigned char* string, const unsigned char* set)
{
    return _mbsspnp_l(string, set, NULL);
}

/*********************************************************************
 *		_mbscspn_l (MSVCRT.@)
 */
size_t CDECL _mbscspn_l(const unsigned char* str,
        const unsigned char* cmp, _locale_t locale)
{
    const unsigned char *p, *q;

    for (p = str; *p; p++)
    {
        for (q = cmp; *q; q++)
        {
            if (_ismbblead_l(*q, locale))
            {
                /* duplicate a bug in native implementation */
                if (!q[1]) return 0;

                if (p[0] == q[0] && p[1] == q[1])
                    return p - str;
                q++;
            }
            else if (p[0] == q[0])
                return p - str;
        }
    }
    return p - str;
}

/*********************************************************************
 *		_mbscspn (MSVCRT.@)
 */
size_t CDECL _mbscspn(const unsigned char* str, const unsigned char* cmp)
{
    return _mbscspn_l(str, cmp, NULL);
}

/*********************************************************************
 *              _mbsrev_l (MSVCRT.@)
 */
unsigned char* CDECL _mbsrev_l(unsigned char* str, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    unsigned char *p, tmp;

    if (!MSVCRT_CHECK_PMT(str))
        return NULL;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return u__strrev(str);

    for (p = str; *p; p++)
    {
        if (_ismbblead_l(*p, locale))
        {
            if (p[1])
            {
                tmp = p[0];
                p[0] = p[1];
                p[1] = tmp;
                p++;
            }
            else
            {
                /* drop trailing lead char */
                p[0] = 0;
                *_errno() = EINVAL;
            }
        }
    }
    return u__strrev(str);
}

/*********************************************************************
 *              _mbsrev (MSVCRT.@)
 */
unsigned char* CDECL _mbsrev(unsigned char* str)
{
    return _mbsrev_l(str, NULL);
}

/*********************************************************************
 *		_mbspbrk_l (MSVCRT.@)
 */
unsigned char* CDECL _mbspbrk_l(const unsigned char *str,
        const unsigned char *accept, _locale_t locale)
{
    const unsigned char* p;
    pthreadmbcinfo mbcinfo;

    if (locale)
        mbcinfo = locale->mbcinfo;
    else
        mbcinfo = get_mbcinfo();

    if (!mbcinfo->ismbcodepage)
        return u_strpbrk(str, accept);

    if (!MSVCRT_CHECK_PMT(str && accept))
        return NULL;

    while (*str)
    {
        for (p = accept; *p; p += (_ismbblead_l(*p, locale) ? 2 : 1))
        {
            /* duplicate a bug in native implementation */
            if (_ismbblead_l(*p, locale) && !p[1])
                return (unsigned char*)str;

            if (*p == *str)
                if (!_ismbblead_l(*p, locale) || p[1] == str[1])
                    return (unsigned char*)str;
        }
        str += (_ismbblead_l(*str, locale) ? 2 : 1);
    }
    return NULL;
}

/*********************************************************************
 *		_mbspbrk (MSVCRT.@)
 */
unsigned char* CDECL _mbspbrk(const unsigned char *str, const unsigned char *accept)
{
    return _mbspbrk_l(str, accept, NULL);
}

/*
 * Functions depending on locale codepage
 */

/*********************************************************************
 *		_mblen_l(MSVCRT.@)
 * REMARKS
 *  Unlike most of the multibyte string functions this function uses
 *  the locale codepage, not the codepage set by _setmbcp
 */
int CDECL _mblen_l(const char* str, size_t size, _locale_t locale)
{
    pthreadlocinfo locinfo;

    if (!str || !*str || !size)
        return 0;

    if (locale)
        locinfo = locale->locinfo;
    else
        locinfo = get_locinfo();

    if (locinfo->mb_cur_max == 1)
        return 1; /* ASCII CP */
    return !_isleadbyte_l((unsigned char)*str, locale) ? 1 : (size > 1 ? 2 : -1);
}

/*********************************************************************
 *		mblen(MSVCRT.@)
 */
int CDECL mblen(const char* str, size_t size)
{
    return _mblen_l(str, size, NULL);
}

/*********************************************************************
 *              mbrlen(MSVCRT.@)
 */
size_t CDECL mbrlen(const char *str, size_t len, mbstate_t *state)
{
    mbstate_t s = (state ? *state : 0);
    size_t ret;

    if(!len || !str || !*str)
        return 0;

    if(get_locinfo()->mb_cur_max == 1) {
        return 1;
    }else if(!s && isleadbyte((unsigned char)*str)) {
        if(len == 1) {
            s = (unsigned char)*str;
            ret = -2;
        }else {
            ret = 2;
        }
    }else if(!s) {
        ret = 1;
    }else {
        s = 0;
        ret = 2;
    }

    if(state)
        *state = s;
    return ret;
}

size_t CDECL _mbstrnlen_l(const char *str, size_t maxsize, _locale_t locale)
{
    pthreadlocinfo locinfo;
    CPINFO cpi;
    size_t size = 0, len = 0;
    int i;

    if(!MSVCRT_CHECK_PMT(str != NULL)) return -1;
    if(!MSVCRT_CHECK_PMT(maxsize <= INT_MAX)) return -1;

    if(!locale)
        locinfo = get_locinfo();
    else
        locinfo = locale->locinfo;

    if(locinfo->mb_cur_max == 1)
        return strnlen(str, maxsize);

    if(!maxsize) {
        *_errno() = EILSEQ;
        return -1;
    }

    if(!MultiByteToWideChar(locinfo->lc_codepage, MB_PRECOMPOSED | MB_ERR_INVALID_CHARS,
                            str, (int)maxsize, NULL, 0)) {
        *_errno() = EILSEQ;
        return -1;
    }

    if(!GetCPInfo(locinfo->lc_codepage, &cpi)) {
        *_errno() = EILSEQ;
        return -1;
    }

    while(size < maxsize && str[size])
    {
        BOOL lead = FALSE;

        for(i=0; i<MAX_LEADBYTES && (cpi.LeadByte[i] || cpi.LeadByte[i+1]); i+=2)
            if((unsigned char)str[size] >= cpi.LeadByte[i] &&
               (unsigned char)str[size] <= cpi.LeadByte[i+1])
            {
                lead = TRUE;
                break;
            }

        if(lead)
        {
            size++;
            if(size >= maxsize)
                break;
            if(!str[size])
                break;
        }
        size++;
        len++;
    }

    return size >= maxsize ? maxsize : len;
}

size_t CDECL _mbstrnlen(const char *str, size_t maxsize)
{
    return _mbstrnlen_l(str, maxsize, NULL);
}

/*********************************************************************
 *		_mbstrlen_l(MSVCRT.@)
 */
size_t CDECL _mbstrlen_l(const char* str, _locale_t locale)
{
    pthreadlocinfo locinfo;

    if(!locale)
        locinfo = get_locinfo();
    else
        locinfo = locale->locinfo;

    if(locinfo->mb_cur_max > 1) {
        size_t len;
        len = MultiByteToWideChar(locinfo->lc_codepage, MB_ERR_INVALID_CHARS,
                                  str, -1, NULL, 0);
        if (!len) {
            *_errno() = EILSEQ;
            return -1;
        }
        return len - 1;
    }

    return strlen(str);
}

/*********************************************************************
 *		_mbstrlen(MSVCRT.@)
 */
size_t CDECL _mbstrlen(const char* str)
{
    return _mbstrlen_l(str, NULL);
}

/*********************************************************************
 *		_mbtowc_l(MSVCRT.@)
 */
int CDECL _mbtowc_l(wchar_t *dst, const char* str, size_t n, _locale_t locale)
{
    pthreadlocinfo locinfo;
    wchar_t tmpdst;

    if(!locale)
        locinfo = get_locinfo();
    else
        locinfo = locale->locinfo;

    if(n <= 0 || !str)
        return 0;

    if(!*str) {
        if(dst) *dst = 0;
        return 0;
    }

    if(!locinfo->lc_codepage) {
        if(dst) *dst = (unsigned char)*str;
        return 1;
    }
    if(n>=2 && _isleadbyte_l((unsigned char)*str, locale)) {
        if(!MultiByteToWideChar(locinfo->lc_codepage, 0, str, 2, &tmpdst, 1))
            return -1;
        if(dst) *dst = tmpdst;
        return 2;
    }
    if(!MultiByteToWideChar(locinfo->lc_codepage, 0, str, 1, &tmpdst, 1))
        return -1;
    if(dst) *dst = tmpdst;
    return 1;
}

/*********************************************************************
 *              mbtowc(MSVCRT.@)
 */
int CDECL mbtowc(wchar_t *dst, const char* str, size_t n)
{
    return _mbtowc_l(dst, str, n, NULL);
}

/*********************************************************************
 *              btowc(MSVCRT.@)
 */
wint_t CDECL btowc(int c)
{
    unsigned char letter = c;
    wchar_t ret;

    if(c == EOF)
        return WEOF;
    if(!get_locinfo()->lc_codepage)
        return c & 255;
    if(!MultiByteToWideChar(get_locinfo()->lc_codepage,
                MB_ERR_INVALID_CHARS, (LPCSTR)&letter, 1, &ret, 1))
        return WEOF;

    return ret;
}

/*********************************************************************
 *              mbrtowc(MSVCRT.@)
 */
size_t CDECL mbrtowc(wchar_t *dst, const char *str,
        size_t n, mbstate_t *state)
{
    pthreadlocinfo locinfo = get_locinfo();
    mbstate_t s = (state ? *state : 0);
    char tmpstr[2];
    int len = 0;

    if(dst)
        *dst = 0;

    if(!n || !str || !*str)
        return 0;

    if(locinfo->mb_cur_max == 1) {
        tmpstr[len++] = *str;
    }else if(!s && isleadbyte((unsigned char)*str)) {
        if(n == 1) {
            s = (unsigned char)*str;
            len = -2;
        }else {
            tmpstr[0] = str[0];
            tmpstr[1] = str[1];
            len = 2;
        }
    }else if(!s) {
        tmpstr[len++] = *str;
    }else {
        tmpstr[0] = s;
        tmpstr[1] = *str;
        len = 2;
        s = 0;
    }

    if(len > 0) {
        if(!MultiByteToWideChar(locinfo->lc_codepage, 0, tmpstr, len, dst, dst ? 1 : 0))
            len = -1;
    }

    if(state)
        *state = s;
    return len;
}

static inline int get_utf8_char_len(char ch)
{
    if((ch&0xf8) == 0xf0)
        return 4;
    else if((ch&0xf0) == 0xe0)
        return 3;
    else if((ch&0xe0) == 0xc0)
        return 2;
    return 1;
}

/*********************************************************************
 *		_mbstowcs_l(MSVCRT.@)
 */
size_t CDECL _mbstowcs_l(wchar_t *wcstr, const char *mbstr,
        size_t count, _locale_t locale)
{
    pthreadlocinfo locinfo;
    size_t i, size;

    if(!mbstr) {
        *_errno() = EINVAL;
        return -1;
    }

    if(!locale)
        locinfo = get_locinfo();
    else
        locinfo = locale->locinfo;

    if(!locinfo->lc_codepage) {
        if(!wcstr)
            return strlen(mbstr);

        for(i=0; i<count; i++) {
            wcstr[i] = (unsigned char)mbstr[i];
            if(!wcstr[i]) break;
        }
        return i;
    }

    /* Ignore count parameter */
    if(!wcstr) {
        size = MultiByteToWideChar(locinfo->lc_codepage,
                MB_ERR_INVALID_CHARS, mbstr, -1, NULL, 0);
        if(!size) {
            *_errno() = EILSEQ;
            return -1;
        }
        return size - 1;
    }

    for(i=0, size=0; i<count; i++) {
        if(mbstr[size] == '\0')
            break;

        if(locinfo->lc_codepage == CP_UTF8) {
            int j, chlen = get_utf8_char_len(mbstr[size]);

            for(j = 1; j < chlen; j++)
            {
                if(!mbstr[size + j])
                {
                    if(count) wcstr[0] = '\0';
                    *_errno() = EILSEQ;
                    return -1;
                }
            }
            size += chlen;
        }
        else
            size += (_isleadbyte_l((unsigned char)mbstr[size], locale) ? 2 : 1);
    }

    if(size) {
        size = MultiByteToWideChar(locinfo->lc_codepage,
                MB_ERR_INVALID_CHARS, mbstr, size, wcstr, count);
        if(!size) {
            if(count) wcstr[0] = '\0';
            *_errno() = EILSEQ;
            return -1;
        }
    }

    if(size<count)
        wcstr[size] = '\0';

    return size;
}

/*********************************************************************
 *		mbstowcs(MSVCRT.@)
 */
size_t CDECL mbstowcs(wchar_t *wcstr,
        const char *mbstr, size_t count)
{
    return _mbstowcs_l(wcstr, mbstr, count, NULL);
}

/*********************************************************************
 *              _mbstowcs_s_l(MSVCRT.@)
 */
int CDECL _mbstowcs_s_l(size_t *ret, wchar_t *wcstr,
        size_t size, const char *mbstr, size_t count, _locale_t locale)
{
    size_t conv;
    int err = 0;

    if (!MSVCRT_CHECK_PMT((wcstr && size) || (!wcstr && !size))) return EINVAL;
    if (ret) *ret = 0;
    if (wcstr) wcstr[0] = '\0';
    if (!MSVCRT_CHECK_PMT(mbstr != NULL)) return EINVAL;

    if (!wcstr) {
        conv = _mbstowcs_l(NULL, mbstr, 0, locale);
        if (conv == (size_t)-1) return *_errno();
        if (ret) *ret = conv + 1;
        return 0;
    }

    if(count==_TRUNCATE || size<count)
        conv = size;
    else
        conv = count;

    conv = _mbstowcs_l(wcstr, mbstr, conv, locale);
    if(conv == (size_t)-1) {
        conv = 0;
        err = *_errno();
    }else if(conv<size)
        wcstr[conv++] = '\0';
    else if(conv==size && count==_TRUNCATE && wcstr[conv-1]!='\0') {
        wcstr[conv-1] = '\0';
        err = STRUNCATE;
    }else if(conv==size && wcstr[conv-1]!='\0') {
        MSVCRT_INVALID_PMT("wcstr[size] is too small", ERANGE);
        wcstr[0] = '\0';
        return ERANGE;
    }

    if(ret)
        *ret = conv;
    return err;
}

/*********************************************************************
 *              mbstowcs_s(MSVCRT.@)
 */
int CDECL _mbstowcs_s(size_t *ret, wchar_t *wcstr,
        size_t size, const char *mbstr, size_t count)
{
    return _mbstowcs_s_l(ret, wcstr, size, mbstr, count, NULL);
}

/*********************************************************************
 *              mbsrtowcs(MSVCRT.@)
 */
size_t CDECL mbsrtowcs(wchar_t *wcstr,
        const char **pmbstr, size_t count, mbstate_t *state)
{
    mbstate_t s = (state ? *state : 0);
    wchar_t tmpdst;
    size_t ret = 0;
    const char *p;

    if(!MSVCRT_CHECK_PMT(pmbstr != NULL))
        return -1;

    p = *pmbstr;
    while(!wcstr || count>ret) {
        int ch_len = mbrtowc(&tmpdst, p, 2, &s);
        if(wcstr)
            wcstr[ret] = tmpdst;

        if(ch_len < 0) {
            return -1;
        }else if(ch_len == 0) {
            if(wcstr) *pmbstr = NULL;
            return ret;
        }

        p += ch_len;
        ret++;
    }

    if(wcstr) *pmbstr = p;
    return ret;
}

/*********************************************************************
 *              mbsrtowcs_s(MSVCRT.@)
 */
int CDECL mbsrtowcs_s(size_t *ret, wchar_t *wcstr, size_t len,
        const char **mbstr, size_t count, mbstate_t *state)
{
    size_t tmp;

    if(!ret) ret = &tmp;
    if(!MSVCRT_CHECK_PMT(!!wcstr == !!len)) {
        *ret = -1;
        return EINVAL;
    }

    *ret = mbsrtowcs(wcstr, mbstr, count>len ? len : count, state);
    if(*ret == -1) {
        if(wcstr) *wcstr = 0;
        return *_errno();
    }
    (*ret)++;
    if(*ret > len) {
        /* no place for terminating '\0' */
        if(wcstr) *wcstr = 0;
        return 0;
    }
    if(wcstr) wcstr[(*ret)-1] = 0;
    return 0;
}

/*********************************************************************
 *		_mbctohira_l (MSVCRT.@)
 *
 *              Converts a sjis katakana character to hiragana.
 */
unsigned int CDECL _mbctohira_l(unsigned int c, _locale_t locale)
{
    if(_ismbckata_l(c, locale) && c <= 0x8393)
        return (c - 0x8340 - (c >= 0x837f ? 1 : 0)) + 0x829f;
    return c;
}

/*********************************************************************
 *		_mbctohira (MSVCRT.@)
 */
unsigned int CDECL _mbctohira(unsigned int c)
{
    return _mbctohira_l(c, NULL);
}

/*********************************************************************
 *		_mbctokata_l (MSVCRT.@)
 *
 *              Converts a sjis hiragana character to katakana.
 */
unsigned int CDECL _mbctokata_l(unsigned int c, _locale_t locale)
{
    if(_ismbchira_l(c, locale))
        return (c - 0x829f) + 0x8340 + (c >= 0x82de ? 1 : 0);
    return c;
}


/*********************************************************************
 *		_mbctokata (MSVCRT.@)
 */
unsigned int CDECL _mbctokata(unsigned int c)
{
    return _mbctokata_l(c, NULL);
}

/*********************************************************************
 *		_ismbcl0_l (MSVCRT.@)
 */
int CDECL _ismbcl0_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(mbcinfo->mbcodepage == 932)
    {
        /* JIS non-Kanji */
        return _ismbclegal_l(c, locale) && c >= 0x8140 && c <= 0x889e;
    }

    return 0;
}

/*********************************************************************
 *		_ismbcl0 (MSVCRT.@)
 */
int CDECL _ismbcl0(unsigned int c)
{
    return _ismbcl0_l(c, NULL);
}

/*********************************************************************
 *		_ismbcl1_l (MSVCRT.@)
 */
int CDECL _ismbcl1_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(mbcinfo->mbcodepage == 932)
    {
        /* JIS level-1 */
        return _ismbclegal_l(c, locale) && c >= 0x889f && c <= 0x9872;
    }

    return 0;
}

/*********************************************************************
 *		_ismbcl1 (MSVCRT.@)
 */
int CDECL _ismbcl1(unsigned int c)
{
    return _ismbcl1_l(c, NULL);
}

/*********************************************************************
 *		_ismbcl2_l (MSVCRT.@)
 */
int CDECL _ismbcl2_l(unsigned int c, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;

    if(!locale)
        mbcinfo = get_mbcinfo();
    else
        mbcinfo = locale->mbcinfo;

    if(mbcinfo->mbcodepage == 932)
    {
        /* JIS level-2 */
        return _ismbclegal_l(c, locale) && c >= 0x989f && c <= 0xeaa4;
    }

    return 0;
}

/*********************************************************************
 *		_ismbcl2 (MSVCRT.@)
 */
int CDECL _ismbcl2(unsigned int c)
{
    return _ismbcl2_l(c, NULL);
}

#ifdef __LIBERNT__
int CDECL _isalnum_l(int c, _locale_t locale);
int CDECL _isalpha_l(int c, _locale_t locale);
int CDECL _isgraph_l(int c, _locale_t locale);
int CDECL _ispunct_l(int c, _locale_t locale);

static int ismbb_flags(unsigned int c, unsigned char flags, _locale_t locale)
{
    pthreadmbcinfo mbcinfo = locale ? locale->mbcinfo : get_mbcinfo();

    return (mbcinfo->mbctype[(c & 0xff) + 1] & flags) != 0;
}

/*********************************************************************
 *		_ismbbkalnum_l(MSVCRT.@)
 */
int CDECL _ismbbkalnum_l(unsigned int c, _locale_t locale)
{
    return ismbb_flags(c, _MS, locale);
}

/*********************************************************************
 *		_ismbbkalnum(MSVCRT.@)
 */
int CDECL _ismbbkalnum(unsigned int c)
{
    return _ismbbkalnum_l(c, NULL);
}

/*********************************************************************
 *		_ismbbkpunct_l(MSVCRT.@)
 */
int CDECL _ismbbkpunct_l(unsigned int c, _locale_t locale)
{
    return ismbb_flags(c, _MP, locale);
}

/*********************************************************************
 *		_ismbbkpunct(MSVCRT.@)
 */
int CDECL _ismbbkpunct(unsigned int c)
{
    return _ismbbkpunct_l(c, NULL);
}

/*********************************************************************
 *		_ismbbkprint_l(MSVCRT.@)
 */
int CDECL _ismbbkprint_l(unsigned int c, _locale_t locale)
{
    return ismbb_flags(c, _MS | _MP, locale);
}

/*********************************************************************
 *		_ismbbkprint(MSVCRT.@)
 */
int CDECL _ismbbkprint(unsigned int c)
{
    return _ismbbkprint_l(c, NULL);
}

/*********************************************************************
 *		_ismbbalnum_l(MSVCRT.@)
 */
int CDECL _ismbbalnum_l(unsigned int c, _locale_t locale)
{
    return _isalnum_l(c & 0xff, locale) || _ismbbkalnum_l(c, locale);
}

/*********************************************************************
 *		_ismbbalnum(MSVCRT.@)
 */
int CDECL _ismbbalnum(unsigned int c)
{
    return _ismbbalnum_l(c, NULL);
}

/*********************************************************************
 *		_ismbbalpha_l(MSVCRT.@)
 */
int CDECL _ismbbalpha_l(unsigned int c, _locale_t locale)
{
    return _isalpha_l(c & 0xff, locale) || _ismbbkalnum_l(c, locale);
}

/*********************************************************************
 *		_ismbbalpha(MSVCRT.@)
 */
int CDECL _ismbbalpha(unsigned int c)
{
    return _ismbbalpha_l(c, NULL);
}

/*********************************************************************
 *		_ismbbgraph_l(MSVCRT.@)
 */
int CDECL _ismbbgraph_l(unsigned int c, _locale_t locale)
{
    return _isgraph_l(c & 0xff, locale) || _ismbbkprint_l(c, locale);
}

/*********************************************************************
 *		_ismbbgraph(MSVCRT.@)
 */
int CDECL _ismbbgraph(unsigned int c)
{
    return _ismbbgraph_l(c, NULL);
}

/*********************************************************************
 *		_ismbbprint_l(MSVCRT.@)
 */
int CDECL _ismbbprint_l(unsigned int c, _locale_t locale)
{
    return _isprint_l(c & 0xff, locale) || _ismbbkprint_l(c, locale);
}

/*********************************************************************
 *		_ismbbprint(MSVCRT.@)
 */
int CDECL _ismbbprint(unsigned int c)
{
    return _ismbbprint_l(c, NULL);
}

/*********************************************************************
 *		_ismbbpunct_l(MSVCRT.@)
 */
int CDECL _ismbbpunct_l(unsigned int c, _locale_t locale)
{
    return _ispunct_l(c & 0xff, locale) || _ismbbkpunct_l(c, locale);
}

/*********************************************************************
 *		_ismbbpunct(MSVCRT.@)
 */
int CDECL _ismbbpunct(unsigned int c)
{
    return _ismbbpunct_l(c, NULL);
}

static size_t mbsncoll_byte_count(const unsigned char *str, size_t count, _locale_t locale)
{
    const unsigned char *p = str;

    while (count-- && *p)
    {
        if (_ismbblead_l(*p, locale))
        {
            p++;
            if (!*p)
            {
                p--;
                break;
            }
        }
        p++;
    }
    return p - str;
}

static int mbsncoll_flags(const unsigned char *str1, const unsigned char *str2, size_t count, DWORD flags, _locale_t locale)
{
    pthreadmbcinfo mbcinfo;
    size_t len1, len2;
    int ret;

    if (!count) return 0;
    if (!MSVCRT_CHECK_PMT(str1 != NULL)) return _NLSCMPERROR;
    if (!MSVCRT_CHECK_PMT(str2 != NULL)) return _NLSCMPERROR;
    if (!MSVCRT_CHECK_PMT(count <= INT_MAX)) return _NLSCMPERROR;

    mbcinfo = locale ? locale->mbcinfo : get_mbcinfo();
    if (!mbcinfo->ismbcodepage)
        return flags ? _strnicoll_l((const char *)str1, (const char *)str2, count, locale)
                     : _strncoll_l((const char *)str1, (const char *)str2, count, locale);

    len1 = mbsncoll_byte_count(str1, count, locale);
    len2 = mbsncoll_byte_count(str2, count, locale);
    if ((len1 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
            (const char *)str1, (int)len1, NULL, 0)) ||
        (len2 && !MultiByteToWideChar(mbcinfo->mbcodepage, MB_ERR_INVALID_CHARS,
            (const char *)str2, (int)len2, NULL, 0)))
    {
        *_errno() = EINVAL;
        return _NLSCMPERROR;
    }

    ret = CompareStringA(mbcinfo->mblcid, SORT_STRINGSORT | flags, (const char *)str1, (int)len1, (const char *)str2, (int)len2);
    if (!ret)
    {
        *_errno() = EINVAL;
        return _NLSCMPERROR;
    }
    return ret - CSTR_EQUAL;
}

/*********************************************************************
 *		_mbsncoll_l(MSVCRT.@)
 */
int CDECL _mbsncoll_l(const unsigned char *str1, const unsigned char *str2, size_t count, _locale_t locale)
{
    return mbsncoll_flags(str1, str2, count, 0, locale);
}

/*********************************************************************
 *		_mbsncoll(MSVCRT.@)
 */
int CDECL _mbsncoll(const unsigned char *str1, const unsigned char *str2, size_t count)
{
    return mbsncoll_flags(str1, str2, count, 0, NULL);
}

/*********************************************************************
 *		_mbsnicoll_l(MSVCRT.@)
 */
int CDECL _mbsnicoll_l(const unsigned char *str1, const unsigned char *str2, size_t count, _locale_t locale)
{
    return mbsncoll_flags(str1, str2, count, NORM_IGNORECASE, locale);
}

/*********************************************************************
 *		_mbsnicoll(MSVCRT.@)
 */
int CDECL _mbsnicoll(const unsigned char *str1, const unsigned char *str2, size_t count)
{
    return mbsncoll_flags(str1, str2, count, NORM_IGNORECASE, NULL);
}
#endif
