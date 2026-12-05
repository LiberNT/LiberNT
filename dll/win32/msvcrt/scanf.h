/*
 * general implementation of scanf used by scanf, sscanf, fscanf,
 * _cscanf, wscanf, swscanf and fwscanf
 *
 * Copyright 1996,1998 Marcus Meissner
 * Copyright 1996 Jukka Iivonen
 * Copyright 1997,2000, 2003 Uwe Bonnes
 * Copyright 2000 Jon Griffiths
 * Copyright 2002 Daniel Gudbjartsson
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

#ifdef WIDE_SCANF
#define _CHAR_ wchar_t
#define _UCHAR_ wchar_t
#define _EOF_ WEOF
#define _EOF_RET (short)WEOF
#define _ISSPACE_(c) iswspace(c)
#define _ISSTRSPACE_(c) ((c) == ' ' || ((c) >= '\t' && (c) <= '\r'))
#define _WIDE2SUPPORTED_(c) c /* No conversion needed (wide to wide) */
#define _CHAR2SUPPORTED_(c) c /* FIXME: convert char to wide char */
#define _CHAR2DIGIT_(c, base) wchar2digit((c), (base))
#define _BITMAPSIZE_ 256*256
#else /* WIDE_SCANF */
#define _CHAR_ char
#define _UCHAR_ unsigned char
#define _EOF_ EOF
#define _EOF_RET EOF
#define _ISSPACE_(c) isspace(c)
#define _ISSTRSPACE_(c) ((c) == ' ' || ((c) >= '\t' && (c) <= '\r'))
#define _WIDE2SUPPORTED_(c) c /* FIXME: convert wide char to char */
#define _CHAR2SUPPORTED_(c) c /* No conversion needed (char to char) */
#define _CHAR2DIGIT_(c, base) char2digit((c), (base))
#define _BITMAPSIZE_ 256
#endif /* WIDE_SCANF */

#if defined(WIDE_SCANF) && defined(SECURE) && !defined(CONSOLE)
#define _EOF_INPUT_RET 0
#else
#define _EOF_INPUT_RET _EOF_RET
#endif

#ifdef CONSOLE
#ifdef WIDE_SCANF
#define _GETC_FUNC_(file) _getwch()
#define _GETC_(file) (consumed++, _getwch())
#define _UNGETC_(nch, file) do { _ungetwch(nch); consumed--; } while(0)
#else
#define _GETC_FUNC_(file) _getch()
#define _GETC_(file) (consumed++, _getch())
#define _UNGETC_(nch, file) do { _ungetch(nch); consumed--; } while(0)
#endif
#define _STRTOD_NAME_(func) console_ ## func
#define _LOCK_FILE_(file) _lock_file(stdin)
#define _UNLOCK_FILE_(file) _unlock_file(stdin)
#ifdef WIDE_SCANF
#ifdef SECURE
#define _FUNCTION_ static int vcwscanf_s_l(const wchar_t *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vcwscanf_l(const wchar_t *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#else  /* WIDE_SCANF */
#ifdef SECURE
#define _FUNCTION_ static int vcscanf_s_l(const char *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vcscanf_l(const char *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#endif /* WIDE_SCANF */
#else
#ifdef STRING
#undef _EOF_
#define _EOF_ 0
#define _GETC_FUNC_(file) (*file++)
#ifdef STRING_LEN
#ifdef WIDE_SCANF
#define _STRTOD_NAME_(func) wstrn_ ## func
#else
#define _STRTOD_NAME_(func) strn_ ## func
#endif
#else
#ifdef WIDE_SCANF
#define _STRTOD_NAME_(func) wstr_ ## func
#else
#define _STRTOD_NAME_(func) str_ ## func
#endif
#endif
#ifdef STRING_LEN
#undef _EOF_
#ifdef WIDE_SCANF
#define _EOF_ WEOF
#define _GETC_(file) (consumed++, consumed>length ? _EOF_ : *file++)
#else /* WIDE_SCANF */
#define _EOF_ EOF
#define _GETC_(file) (consumed++, consumed>length ? _EOF_ : (unsigned char)*file++)
#endif /* WIDE_SCANF */
#define _UNGETC_(nch, file) do { file--; consumed--; } while(0)
#define _LOCK_FILE_(file) do {} while(0)
#define _UNLOCK_FILE_(file) do {} while(0)
#ifdef WIDE_SCANF
#ifdef SECURE
#define _FUNCTION_ static int vsnwscanf_s_l(const wchar_t *file, size_t length, const wchar_t *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vsnwscanf_l(const wchar_t *file, size_t length, const wchar_t *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#else /* WIDE_SCANF */
#ifdef SECURE
#define _FUNCTION_ static int vsnscanf_s_l(const char *file, size_t length, const char *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vsnscanf_l(const char *file, size_t length, const char *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#endif /* WIDE_SCANF */
#else /* STRING_LEN */
#ifdef WIDE_SCANF
#define _GETC_(file) (consumed++, *file++)
#else /* WIDE_SCANF */
#define _GETC_(file) (consumed++, (unsigned char)*file++)
#endif /* WIDE_SCANF */
#define _UNGETC_(nch, file) do { file--; consumed--; } while(0)
#define _LOCK_FILE_(file) do {} while(0)
#define _UNLOCK_FILE_(file) do {} while(0)
#ifdef WIDE_SCANF
#ifdef SECURE
#define _FUNCTION_ static int vswscanf_s_l(const wchar_t *file, const wchar_t *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vswscanf_l(const wchar_t *file, const wchar_t *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#else /* WIDE_SCANF */
#ifdef SECURE
#define _FUNCTION_ static int vsscanf_s_l(const char *file, const char *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vsscanf_l(const char *file, const char *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#endif /* WIDE_SCANF */
#endif /* STRING_LEN */
#else /* STRING */
#ifdef WIDE_SCANF
#define _GETC_FUNC_(file) fgetwc(file)
#define _STRTOD_NAME_(func) filew_ ## func
#define _GETC_(file) (consumed++, fgetwc(file))
#define _UNGETC_(nch, file) do { ungetwc(nch, file); consumed--; } while(0)
#define _LOCK_FILE_(file) _lock_file(file)
#define _UNLOCK_FILE_(file) _unlock_file(file)
#ifdef SECURE
#define _FUNCTION_ static int vfwscanf_s_l(FILE* file, const wchar_t *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vfwscanf_l(FILE* file, const wchar_t *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#else /* WIDE_SCANF */
#define _GETC_FUNC_(file) fgetc(file)
#define _STRTOD_NAME_(func) file_ ## func
#define _GETC_(file) (consumed++, fgetc(file))
#define _UNGETC_(nch, file) do { ungetc(nch, file); consumed--; } while(0)
#define _LOCK_FILE_(file) _lock_file(file)
#define _UNLOCK_FILE_(file) _unlock_file(file)
#ifdef SECURE
#define _FUNCTION_ static int vfscanf_s_l(FILE* file, const char *format, _locale_t locale, va_list ap)
#else  /* SECURE */
#define _FUNCTION_ static int vfscanf_l(FILE* file, const char *format, _locale_t locale, va_list ap)
#endif /* SECURE */
#endif /* WIDE_SCANF */
#endif /* STRING */
#endif /* CONSOLE */

#if (!defined(SECURE) && (!defined(CONSOLE) || !defined(WIDE_SCANF)))
struct _STRTOD_NAME_(strtod_scanf_ctx) {
    pthreadlocinfo locinfo;
#ifdef STRING
    const _CHAR_ *file;
#else
    FILE *file;
#endif
    int length;
    int input_length;
    int read;
    int fetched;
    int cur;
    int back;
    unsigned int stored;
    wchar_t pushback[16];
    BOOL err;
    BOOL eof;
    BOOL input_end;
};

static wchar_t _STRTOD_NAME_(strtod_scanf_get)(void *ctx)
{
    struct _STRTOD_NAME_(strtod_scanf_ctx) *context = ctx;

    context->cur = _EOF_;
    if (!context->length) {
        if (context->input_length == 0) context->input_end = TRUE;
        return WEOF;
    }
    if (context->back) {
        context->cur = context->pushback[(context->stored - context->back) % 16];
        context->back--;
    } else {
        context->cur = _GETC_FUNC_(context->file);
        context->fetched++;
        if (context->cur == _EOF_) {
            context->eof = TRUE;
            return WEOF;
        }
        context->pushback[context->stored % 16] = context->cur;
        context->stored++;
    }

    if (context->length > 0) context->length--;
    if (context->input_length > 0) context->input_length--;
    context->read++;
    return context->cur;
}

static void _STRTOD_NAME_(strtod_scanf_unget)(void *ctx)
{
    struct _STRTOD_NAME_(strtod_scanf_ctx) *context = ctx;

    if (context->read <= 0 || context->back >= 16) {
        context->err = TRUE;
        return;
    }
    if (context->length >= 0) context->length++;
    if (context->input_length >= 0) context->input_length++;
    context->read--;
    context->back++;
    context->cur = context->pushback[(context->stored - context->back) % 16];
}
#endif

_FUNCTION_ {
    pthreadlocinfo locinfo;
    int rd = 0, consumed = 0, conversion_done = 0;
    int nch;
#if defined(STRING)
    int input_eof_at_start;
#endif
#ifdef __REACTOS__
#if defined(SECURE) && !defined(STRING) && !defined(CONSOLE)
    if (!MSVCRT_CHECK_PMT(file != NULL)) return EOF;
#endif
    if (!MSVCRT_CHECK_PMT(format != NULL)) return EOF;
#endif
    if (!*format) return 0;
#ifndef WIDE_SCANF
#ifdef CONSOLE
    TRACE("(%s):\n", debugstr_a(format));
#else /* CONSOLE */
#ifdef STRING
    TRACE("%s (%s)\n", debugstr_a(file), debugstr_a(format));
#else /* STRING */
    TRACE("%p (%s)\n", file, debugstr_a(format));
#endif /* STRING */
#endif /* CONSOLE */
#endif /* WIDE_SCANF */
    _LOCK_FILE_(file);

    nch = _GETC_(file);
#if defined(STRING)
    input_eof_at_start = nch == _EOF_;
#else
    if (nch == _EOF_) {
        _UNLOCK_FILE_(file);
        return _EOF_INPUT_RET;
    }
#endif

    if(!locale)
        locinfo = get_locinfo();
    else
        locinfo = locale->locinfo;

    while (*format) {
	/* a whitespace character in the format string causes scanf to read,
	 * but not store, all consecutive white-space characters in the input
	 * up to the next non-white-space character.  One white space character
	 * in the input matches any number (including zero) and combination of
	 * white-space characters in the input. */
	if (_ISSPACE_(*format)) {
            /* skip whitespace */
            while ((nch!=_EOF_) && _ISSPACE_(nch))
                nch = _GETC_(file);
        }
	/* a format specification causes scanf to read and convert characters
	 * in the input into values of a specified type.  The value is assigned
	 * to an argument in the argument list.  Format specifications have
	 * the form %[*][width][{h | l | I64 | L}]type */
        else if (*format == '%') {
            int st = 0; int suppress = 0; int width = 0;
            int width_specified = 0;
            int zero_width = 0;
	    int base;
	    int l_prefix = 0;
	    int L_prefix = 0;
	    int w_prefix = 0;
	    int prefix_finished = 0;
	    int I64_prefix = 0;
	    int width_score = 0;
	    int output_width;
            format++;
	    /* look for leading asterisk, which means 'suppress assignment of
	     * this field'. */
	    if (*format=='*') {
		format++;
		suppress=1;
	    }
	    /* read prefix (if any) */
	    while (!prefix_finished) {
                /* look for width specification */
                while (*format >= '0' && *format <= '9') {
                    width_specified = 1;
                    width *= 10;
                    width += *format++ - '0';
                }

		switch(*format) {
		case 'h': width_score--; break;
		case 'l':
                    if(*(format+1) == 'l') {
                        I64_prefix = 1;
                        format++;
                    } else
                        width_score++;
                    l_prefix = 1;
                    break;
		case 'j':
		    I64_prefix = 1;
		    break;
		case 't':
		    switch (*(format + 1)) {
		    case 'd':
		    case 'i':
		    case 'o':
		    case 'u':
		    case 'x':
		    case 'X':
			if (sizeof(void *) == sizeof(LONGLONG)) I64_prefix = 1;
			break;
		    default:
			prefix_finished = 1;
		    }
		    break;
		case 'w': w_prefix++; width_score++; break;
		case 'L': L_prefix++; break;
		case 'I':
		    if (*(format + 1) == '6' &&
			*(format + 2) == '4') {
			I64_prefix = 1;
			format += 2;
			break;
		    }
		    else if (*(format + 1) == '3' &&
			     *(format + 2) == '2') {
			format += 2;
			break;
		    }
		    /* fall through */
#if _MSVCR_VER == 0 || _MSVCR_VER >= 140
                case 'z':
#endif
                    switch (*(format + 1)) {
                    case 'd':
                    case 'i':
                    case 'o':
                    case 'u':
                    case 'x':
                    case 'X':
                        if (sizeof(void *) == sizeof(LONGLONG)) I64_prefix = 1;
                        break;
                    default:
                        prefix_finished = 1;
                    }
                    break;
		default:
		    prefix_finished = 1;
		}
		if (!prefix_finished) format++;
	    }
            zero_width = width_specified && width == 0;
            if (zero_width) {
                if (*format != 'c' && *format != 'C' && *format != '[' &&
                    *format != 'n') {
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                }
                if (*format != 'n' && nch==_EOF_ && !rd && !conversion_done) {
                    _UNLOCK_FILE_(file);
                    return _EOF_INPUT_RET;
                }
                break;
            }
	    if (width==0) width=-1; /* no width spec seen */
	    /* read type */
            switch(*format) {
	    case 'p':
	    case 'P': /* pointer. */
                if (sizeof(void *) == sizeof(LONGLONG)) I64_prefix = 1;
                /* fall through */
	    case 'x':
	    case 'X': /* hexadecimal integer. */
		base = 16;
		goto number;
	    case 'o': /* octal integer */
	    case 'O':
		base = 8;
		goto number;
	    case 'u': /* unsigned decimal integer */
	    case 'U':
		base = 10;
		goto number;
	    case 'd': /* signed decimal integer */
	    case 'D':
		base = 10;
		goto number;
	    case 'I':
                if (sizeof(void *) == sizeof(LONGLONG)) I64_prefix = 1;
		base = 0;
		goto number;
	    case 'i': /* generic integer */
		base = 0;
	    number: {
		    /* read an integer */
		    ULONGLONG cur = 0;
		    int negative = 0;
		    int seendigit=0;
                    int signonly = 0;
                    /* skip initial whitespace */
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                    /* get sign */
                    if (nch == '-' || nch == '+') {
			negative = (nch=='-');
                        signonly = 1;
                        nch = _GETC_(file);
			if (width>0) width--;
                    }
		    /* look for leading indication of base */
		    if (width!=0 && nch == '0' && *format != 'p' && *format != 'P') {
                        signonly = 0;
                        nch = _GETC_(file);
			if (width>0) width--;
			seendigit=1;
			if (nch=='x' || nch=='X') {
			    if (base==0)
				base=16;
			    if (base==16) {
				nch = _GETC_(file);
				if (width>0) width--;
				seendigit=0;
			    }
			} else if (base==0) {
			    base = 8;
			    if (width==0)
				nch = _GETC_(file);
			}
		    }
		    /* format %i without indication of base */
		    if (base==0)
			base = 10;
		    /* throw away leading zeros */
		    while (width!=0 && nch=='0') {
                        nch = _GETC_(file);
			if (width>0) width--;
			seendigit=1;
		    }
		    if (width!=0 && _CHAR2DIGIT_(nch, base)!=-1) {
			cur = _CHAR2DIGIT_(nch, base);
			nch = _GETC_(file);
			if (width>0) width--;
			seendigit=1;
		    }
                    /* read until no more digits */
                    while (width!=0 && (nch!=_EOF_) && _CHAR2DIGIT_(nch, base)!=-1) {
                        cur = cur*base + _CHAR2DIGIT_(nch, base);
                        nch = _GETC_(file);
			if (width>0) width--;
			seendigit=1;
                    }
		    /* okay, done! */
		    if (!seendigit) {
                        if (!rd && (width != 0 || !signonly) && nch == _EOF_) {
                            _UNLOCK_FILE_(file);
                            return _EOF_INPUT_RET;
                        }
                        break; /* not a valid number */
                    }
                    st = 1;
                    if (!suppress) {
#define _SET_NUMBER_(type) *va_arg(ap, type*) = negative ? -cur : cur
			if (I64_prefix) _SET_NUMBER_(LONGLONG);
			else if (width_score - w_prefix + L_prefix == -1) _SET_NUMBER_(short int);
			else if (l_prefix) _SET_NUMBER_(LONG);
			else _SET_NUMBER_(int);
		    }
                }
                break;
            case 'e':
            case 'E':
            case 'f':
            case 'g':
            case 'G': { /* read a float */
#ifdef CONSOLE
                    struct _STRTOD_NAME_(strtod_scanf_ctx) ctx = {locinfo, 0, width};
#else
                    struct _STRTOD_NAME_(strtod_scanf_ctx) ctx = {locinfo, file, width};
#endif
                    int negative = 0;
                    ctx.input_length = -1;
                    int float_width_score = width_score - w_prefix + L_prefix;
                    struct fpnum fp;
                    double cur;

                    /* skip initial whitespace */
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                    if (nch == _EOF_)
                        break;
                    ctx.pushback[0] = nch;
                    ctx.stored = 1;
                    ctx.back = 1;
#ifdef STRING
                    ctx.file = file;
#endif
#ifdef STRING_LEN
                    size_t remaining = length - (consumed - 1);
                    if (remaining <= INT_MAX && (ctx.length < 0 || (size_t)ctx.length > remaining))
                        ctx.length = (int)remaining;
                    ctx.input_length = (int)remaining;
#endif

                    fp = fpnum_parse(_STRTOD_NAME_(strtod_scanf_get),
                            _STRTOD_NAME_(strtod_scanf_unget), &ctx, locinfo, FALSE, TRUE);
                    fpnum_double(&fp, &cur);
                    if(!rd && ctx.err) {
                        _UNLOCK_FILE_(file);
                        return _EOF_RET;
                    }
                    if(ctx.err || !ctx.read) {
                        if(!ctx.err && !rd && (ctx.eof || ctx.input_end)) {
                            _UNLOCK_FILE_(file);
                            return _EOF_INPUT_RET;
                        }
                        break;
                    }
#ifdef STRING_LEN
                    consumed += ctx.read - 1;
                    file += ctx.read - 1;
                    nch = _GETC_(file);
#else
                    consumed += ctx.fetched;
#ifdef STRING
                    file = ctx.file;
#endif
                    nch = ctx.cur;
                    if (width > 0 && !ctx.length && nch == _EOF_)
                        nch = _GETC_(file);
#endif

                    st = 1;
                    if (!suppress) {
                        if (float_width_score) _SET_NUMBER_(double);
                        else _SET_NUMBER_(float);
                    }
                }
                break;
		/* According to msdn,
		 * 's' reads a character string in a call to fscanf
		 * and 'S' a wide character string and vice versa in a
		 * call to fwscanf. The 'h', 'w' and 'l' prefixes override
		 * this behaviour. 'h' forces reading char * but 'l' and 'w'
		 * force reading WCHAR. */
	    case 's':
                    output_width = scanf_output_width(width_score);
		    if (output_width > 0) goto widecharstring;
		    else if (output_width < 0) goto charstring;
#ifdef WIDE_SCANF
		    else goto widecharstring;
#else /* WIDE_SCANF */
		    else goto charstring;
#endif /* WIDE_SCANF */
	    case 'S':
                    output_width = scanf_output_width(width_score);
		    if (output_width > 0) goto widecharstring;
		    else if (output_width < 0) goto charstring;
#ifdef WIDE_SCANF
		    else goto charstring;
#else /* WIDE_SCANF */
		    else goto widecharstring;
#endif /* WIDE_SCANF */
	    charstring: { /* read a word into a char */
		    char *sptr = suppress ? NULL : va_arg(ap, char*);
                    char *sptr_beg = sptr;
                    char outbuf[MB_LEN_MAX];
                    int outlen, outi, input_consumed = 0;
#ifdef SECURE
                    unsigned size = suppress ? UINT_MAX : va_arg(ap, unsigned);
#else
                    unsigned size = UINT_MAX;
#endif
                    /* skip initial whitespace */
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                    /* read until whitespace */
                    while (width!=0 && (nch!=_EOF_) && !_ISSTRSPACE_(nch)) {
                        input_consumed = 1;
                        if (!suppress) {
#ifdef WIDE_SCANF
                            outlen = _wctomb_l(outbuf, nch, locale);
#else
                            outlen = 1;
                            outbuf[0] = nch;
#endif
                            if (outlen < 0) {
                                if(size<=locinfo->mb_cur_max) {
                                    _UNLOCK_FILE_(file);
                                    *sptr_beg = 0;
                                    *_errno() = ENOMEM;
                                    return rd;
                                }
                                *sptr = outbuf[0];
                            } else {
                                if(size>outlen) {
                                    for (outi=0; outi<outlen; outi++)
                                        *sptr++ = outbuf[outi];
                                    size -= outlen;
                                    st++;
                                } else {
                                    _UNLOCK_FILE_(file);
                                    *sptr_beg = 0;
                                    *_errno() = ENOMEM;
                                    return rd;
                                }
                            }
                        } else
			st++;
                        nch = _GETC_(file);
			if (width>0) width--;
                    }
                    /* if we have reached the EOF and output nothing then report EOF */
                    if (nch==_EOF_ && rd==0 && !input_consumed) {
                        _UNLOCK_FILE_(file);
                        return _EOF_RET;
                    }
                    /* terminate */
                    if (st && !suppress) *sptr = 0;
                }
                break;
	    widecharstring: { /* read a word into a wchar_t* */
		    wchar_t *sptr = suppress ? NULL : va_arg(ap, wchar_t*);
                    wchar_t *sptr_beg = sptr;
                    wchar_t outch;
#ifndef WIDE_SCANF
                    char inbuf[MB_LEN_MAX];
                    int inlen, mb_lead, mb_trail;
#endif
#ifdef SECURE
                    unsigned size = suppress ? UINT_MAX : va_arg(ap, unsigned);
#else
                    unsigned size = UINT_MAX;
#endif
                    /* skip initial whitespace */
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                    /* read until whitespace */
                    while (width!=0 && (nch!=_EOF_) && !_ISSTRSPACE_(nch)) {
#ifndef WIDE_SCANF
                        inbuf[0] = nch;
                        inlen = 1;
                        mb_lead = _isleadbyte_l((unsigned char)nch, locale);
                        if (mb_lead) {
                            mb_trail = _GETC_(file);
                            if (mb_trail != _EOF_) {
                                inbuf[1] = mb_trail;
                                inlen = 2;
                            }
                        }
#endif
                        if (!suppress) {
                            if(size>1) {
#ifndef WIDE_SCANF
                                if (_mbtowc_l(&outch, inbuf, inlen, locale) < 0) {
                                    outch = '?';
                                    *_errno() = EILSEQ;
                                } else if (!mb_lead && scanf_invalid_mbsingle(inbuf, locale)) {
                                    *_errno() = EILSEQ;
                                }
#else
                                outch = nch;
#endif
                                *sptr++ = outch;
                                size--;
                            } else {
                                _UNLOCK_FILE_(file);
                                *sptr_beg = 0;
                                *_errno() = ENOMEM;
                                return rd;
                            }
                        }
			st++;
                        nch = _GETC_(file);
			if (width>0) width--;
                    }
#if _MSVCR_VER >= 80
                    /* if we have reached the EOF and output nothing then report EOF */
                    if (nch==_EOF_ && rd==0 && st==0) {
                        _UNLOCK_FILE_(file);
                        return _EOF_RET;
                    }
#endif
                    /* terminate */
                    if (st && !suppress) *sptr = 0;
                }
                break;
            /* 'c' and 'C work analogously to 's' and 'S' as described
	     * above */
	    case 'c':
                    output_width = scanf_output_width(width_score);
		    if (output_width > 0) goto widecharacter;
		    else if (output_width < 0) goto character;
#ifdef WIDE_SCANF
		    else goto widecharacter;
#else /* WIDE_SCANF */
		    else goto character;
#endif /* WIDE_SCANF */
	    case 'C':
                    output_width = scanf_output_width(width_score);
		    if (output_width > 0) goto widecharacter;
		    else if (output_width < 0) goto character;
#ifdef WIDE_SCANF
		    else goto character;
#else /* WIDE_SCANF */
		    else goto widecharacter;
#endif /* WIDE_SCANF */
	  character: { /* read single character into char */
                    char *str = suppress ? NULL : va_arg(ap, char*);
                    char *pstr = str;
                    char outbuf[MB_LEN_MAX];
                    int outlen, outi;
#ifdef SECURE
                    unsigned size = suppress ? UINT_MAX : va_arg(ap, unsigned);
#else
                    unsigned size = UINT_MAX;
#endif
                    if (width == -1) width = 1;
                    while (width && (nch != _EOF_))
                    {
                        if (!suppress) {
#ifdef WIDE_SCANF
                            outlen = _wctomb_l(outbuf, nch, locale);
#else
                            outlen = 1;
                            outbuf[0] = nch;
#endif
                            if (outlen < 0) {
                                if(size<locinfo->mb_cur_max) {
                                    _UNLOCK_FILE_(file);
                                    *pstr = 0;
                                    *_errno() = ENOMEM;
                                    return rd;
                                }
                                *str = outbuf[0];
                            } else {
                                if(size >= outlen) {
                                    for (outi=0; outi<outlen; outi++)
                                        *str++ = outbuf[outi];
                                    size -= outlen;
                                    st++;
                                } else {
                                    _UNLOCK_FILE_(file);
                                    *pstr = 0;
                                    *_errno() = ENOMEM;
                                    return rd;
                                }
                            }
                        } else
                        st++;
                        width--;
                        nch = _GETC_(file);
                    }
#if defined(STRING)
                    if (nch == _EOF_ && !st && input_eof_at_start && !rd && !conversion_done) {
                        _UNLOCK_FILE_(file);
                        return _EOF_INPUT_RET;
                    }
#endif
                }
		break;
	  widecharacter: { /* read single character into a wchar_t */
                    wchar_t *str = suppress ? NULL : va_arg(ap, wchar_t*);
                    wchar_t *pstr = str;
                    wchar_t outch;
#ifndef WIDE_SCANF
                    char inbuf[MB_LEN_MAX];
                    int inlen, mb_lead, mb_trail;
#endif
#ifdef SECURE
                    unsigned size = suppress ? UINT_MAX : va_arg(ap, unsigned);
#else
                    unsigned size = UINT_MAX;
#endif
                    if (width == -1) width = 1;
                    while (width && (nch != _EOF_))
                    {
#ifndef WIDE_SCANF
                        inbuf[0] = nch;
                        inlen = 1;
                        mb_lead = _isleadbyte_l((unsigned char)nch, locale);
                        if (mb_lead) {
                            mb_trail = _GETC_(file);
                            if (mb_trail != _EOF_) {
                                inbuf[1] = mb_trail;
                                inlen = 2;
                            }
                        }
#endif
                        if (!suppress) {
                            if(size) size--;
                            else {
                                _UNLOCK_FILE_(file);
                                *pstr = 0;
                                *_errno() = ENOMEM;
                                return rd;
                            }
#ifndef WIDE_SCANF
                            if (_mbtowc_l(&outch, inbuf, inlen, locale) < 0) {
                                outch = '?';
                                *_errno() = EILSEQ;
                            } else if (!mb_lead && scanf_invalid_mbsingle(inbuf, locale)) {
                                *_errno() = EILSEQ;
                            }
#else
                            outch = nch;
#endif
                            *str++ = outch;
                        }
                        st++;
                        width--;
                        nch = _GETC_(file);
                    }
#if defined(STRING)
                    if (nch == _EOF_ && !st && input_eof_at_start && !rd && !conversion_done) {
                        _UNLOCK_FILE_(file);
                        return _EOF_INPUT_RET;
                    }
#endif
	        }
		break;
	    case 'n': {
		    int count_width_score = width_score - w_prefix + L_prefix;

 		    if (!suppress) {
			if (I64_prefix) {
			    long long *n = va_arg(ap, long long*);
			    *n = 0;
			} else if (count_width_score == -1) {
			    short *n = va_arg(ap, short*);
			    *n = consumed - 1;
			} else if (l_prefix) {
			    long *n = va_arg(ap, long*);
			    *n = consumed - 1;
			} else {
			    int *n = va_arg(ap, int*);
			    *n = consumed - 1;
			}
		    }
		    /* This is an odd one: according to the standard,
		     * "Execution of a %n directive does not increment the
		     * assignment count returned at the completion of
		     * execution" even if it wasn't suppressed with the
		     * '*' flag.  The Corrigendum to the standard seems
		     * to contradict this (comment out the assignment to
		     * suppress below if you want to implement these
		     * alternate semantics) but the windows program I'm
		     * looking at expects the behavior I've coded here
		     * (which happens to be what glibc does as well).
		     */
		    suppress = 1;
		    st = 1;
	        }
		break;
	    case '[': {
		    RTL_BITMAP bitMask;
                    ULONG *Mask;
		    int invert = 0; /* Set if we are NOT to find the chars */
                    int unterminated;
                    int wide_output;
                    char *nstr = NULL, *nptr = NULL;
                    wchar_t *wstr = NULL, *wptr = NULL;
                    wchar_t outch;
                    char outbuf[MB_LEN_MAX];
                    int outlen, outi;
#ifndef WIDE_SCANF
                    char inbuf[MB_LEN_MAX];
                    int inlen, mb_lead, mb_trail, mb_eof;
#endif
#ifdef SECURE
                    unsigned size;
#else
                    unsigned size = UINT_MAX;
#endif

                    output_width = scanf_output_width(width_score);
                    if (output_width)
                        wide_output = output_width > 0;
                    else {
#ifdef WIDE_SCANF
                        wide_output = 1;
#else
                        wide_output = 0;
#endif
                    }
                    if (!suppress) {
                        if (wide_output)
                            wstr = wptr = va_arg(ap, wchar_t*);
                        else
                            nstr = nptr = va_arg(ap, char*);
                    }
#ifdef SECURE
                    size = suppress ? UINT_MAX : va_arg(ap, unsigned);
#endif

		    /* Init our bitmap */
		    Mask = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, _BITMAPSIZE_/8);
		    RtlInitializeBitMap(&bitMask, Mask, _BITMAPSIZE_);

		    /* Read the format */
		    format++;
		    if(*format == '^') {
			invert = 1;
			format++;
		    }
		    if(*format == ']') {
			RtlSetBits(&bitMask, ']', 1);
			format++;
		    }
                    while(*format && (*format != ']')) {
			/* According to msdn:
			 * "Note that %[a-z] and %[z-a] are interpreted as equivalent to %[abcde...z]." */
                        if(format[1] == '-' && format[2] && format[2] != ']') {
                            if ((_UCHAR_)format[0] < (_UCHAR_)format[2])
                                RtlSetBits(&bitMask, (_UCHAR_)format[0], (_UCHAR_)format[2] - (_UCHAR_)format[0] + 1);
                            else
                                RtlSetBits(&bitMask, (_UCHAR_)format[2], (_UCHAR_)format[0] - (_UCHAR_)format[2] + 1);
			    format += 2;
			} else
			    RtlSetBits(&bitMask, (_UCHAR_)*format, 1);
			format++;
		    }
                    unterminated = !*format;
                    /* read until char is not suitable */
                    while ((width != 0) && (nch != _EOF_)) {
                        int fits;
                        if (unterminated)
                            fits = !invert;
			else if(!invert)
			    fits = RtlAreBitsSet(&bitMask, nch, 1);
			else
			    fits = RtlAreBitsClear(&bitMask, nch, 1);
                        if (!fits)
                            break;
#ifndef WIDE_SCANF
                        mb_lead = 0;
                        mb_eof = 0;
                        if (wide_output) {
                            inbuf[0] = nch;
                            inlen = 1;
                            mb_lead = _isleadbyte_l((unsigned char)nch, locale);
                            if (mb_lead) {
                                mb_trail = _GETC_(file);
                                if (mb_trail != _EOF_) {
                                    inbuf[1] = mb_trail;
                                    inlen = 2;
                                } else {
                                    mb_eof = 1;
                                }
                            }
                        }
#endif
			if (!suppress) {
                            if (wide_output) {
                                if(size>1) {
#ifndef WIDE_SCANF
                                    if (_mbtowc_l(&outch, inbuf, inlen, locale) < 0) {
                                        outch = '?';
                                        *_errno() = EILSEQ;
                                    } else if (!mb_lead && scanf_invalid_mbsingle(inbuf, locale)) {
                                        *_errno() = EILSEQ;
                                    }
#else
                                    outch = nch;
#endif
                                    *wptr++ = outch;
                                    size--;
                                    st++;
                                } else {
                                    _UNLOCK_FILE_(file);
                                    *wstr = 0;
                                    *_errno() = ENOMEM;
                                    HeapFree(GetProcessHeap(), 0, Mask);
                                    return rd;
                                }
                            } else {
#ifdef WIDE_SCANF
                                outlen = _wctomb_l(outbuf, nch, locale);
#else
                                outlen = 1;
                                outbuf[0] = nch;
#endif
                                if (outlen < 0) {
                                    if(size>locinfo->mb_cur_max) {
                                        *nptr = outbuf[0];
                                    } else {
                                        _UNLOCK_FILE_(file);
                                        *nstr = 0;
                                        *_errno() = ENOMEM;
                                        HeapFree(GetProcessHeap(), 0, Mask);
                                        return rd;
                                    }
                                } else {
                                    if(size>outlen) {
                                        for (outi=0; outi<outlen; outi++)
                                            *nptr++ = outbuf[outi];
                                        size -= outlen;
                                        st++;
                                    } else {
                                        _UNLOCK_FILE_(file);
                                        *nstr = 0;
                                        *_errno() = ENOMEM;
                                        HeapFree(GetProcessHeap(), 0, Mask);
                                        return rd;
                                    }
                                }
                            }
                        } else
                            st++;
                        nch = _GETC_(file);
#ifndef WIDE_SCANF
                        if (mb_eof)
                            nch = _EOF_;
#endif
                        if (width>0) width--;
                    }
                    if (nch==_EOF_ && !conversion_done && st==0) {
                        _UNLOCK_FILE_(file);
                        HeapFree(GetProcessHeap(), 0, Mask);
                        return _EOF_INPUT_RET;
                    }
                    /* terminate */
                    if (st && !suppress) {
                        if (wide_output)
                            *wptr = 0;
                        else
                            *nptr = 0;
                    }
		    HeapFree(GetProcessHeap(), 0, Mask);
                }
                break;
            case 'F':
                while ((nch!=_EOF_) && _ISSPACE_(nch))
                    nch = _GETC_(file);
                if (nch == _EOF_) {
                    if (!rd) {
                        _UNLOCK_FILE_(file);
                        return _EOF_INPUT_RET;
                    }
                } else
                    *_errno() = EINVAL;
                break;
            default:
		/* From spec: "if a percent sign is followed by a character
		 * that has no meaning as a format-control character, that
		 * character and the following characters are treated as
		 * an ordinary sequence of characters, that is, a sequence
		 * of characters that must match the input.  For example,
		 * to specify that a percent-sign character is to be input,
		 * use %%." */
                if (*format != '%' || width_specified) {
                    while ((nch!=_EOF_) && _ISSPACE_(nch))
                        nch = _GETC_(file);
                }
                if ((_CHAR_)nch == *format) {
                    suppress = 1; /* whoops no field to be read */
                    st = 1; /* but we got what we expected */
                    nch = _GETC_(file);
                } else if (nch == _EOF_) {
#if defined(STRING)
                    if ((*format != '%' || width_specified || input_eof_at_start) && !rd && !conversion_done) {
#else
                    if (*format != '%' && !rd) {
#endif
                        _UNLOCK_FILE_(file);
                        return _EOF_INPUT_RET;
                    }
                } else if (*format != '%' || width_specified) {
                    *_errno() = EINVAL;
                }
                break;
            }
            if (st) conversion_done = 1;
            if (st && !suppress) rd++;
            else if (!st) break;
        }
	/* a non-white-space character causes scanf to read, but not store,
	 * a matching non-white-space character. */
        else {
            /* check for character match */
            if ((_CHAR_)nch == *format) {
		nch = _GETC_(file);
            } else {
#if defined(STRING)
                if (nch == _EOF_ && input_eof_at_start && !rd && !conversion_done) {
                    _UNLOCK_FILE_(file);
                    return _EOF_INPUT_RET;
                }
#endif
                break;
            }
        }
        if (*format) format++;
    }
    if (nch!=_EOF_) {
	_UNGETC_(nch, file);
    }

    TRACE("returning %d\n", rd);
    _UNLOCK_FILE_(file);
    return rd;
}

#undef _CHAR_
#undef _UCHAR_
#undef _EOF_
#undef _EOF_RET
#undef _EOF_INPUT_RET
#undef _ISSPACE_
#undef _ISSTRSPACE_
#undef _CHAR2SUPPORTED_
#undef _WIDE2SUPPORTED_
#undef _CHAR2DIGIT_
#undef _GETC_FUNC_
#undef _STRTOD_NAME_
#undef _GETC_
#undef _UNGETC_
#undef _LOCK_FILE_
#undef _UNLOCK_FILE_
#undef _FUNCTION_
#undef _BITMAPSIZE_
