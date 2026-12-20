/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for __wcserror_s and __wcserror
 */

#include <apitest.h>
#include <errno.h>

typedef errno_t (__cdecl *PFN_wcserror_s)(wchar_t *, size_t, const wchar_t *);
typedef wchar_t *(__cdecl *PFN_wcserror)(const wchar_t *);
static PFN_wcserror_s p_wcserror_s;
static PFN_wcserror p_wcserror;

static void
CheckErrorMessage(size_t BufferSize, const wchar_t *Message, int ErrorNumber,
                  errno_t ExpectedRet, int ExpectedErrno, const wchar_t *Expected)
{
    wchar_t Buffer[80];
    errno_t Result;

    memset(Buffer, 0xa5, sizeof(Buffer));
    errno = ErrorNumber;
    Result = p_wcserror_s(Buffer, BufferSize, Message);
    ok_int(Result, ExpectedRet);
    ok_int(errno, ExpectedErrno);
    ok_wstr(Buffer, Expected);
}

START_TEST(__wcserror_s)
{
    wchar_t Buffer[8];
    wchar_t *ResultString;
    errno_t Result;

    p_wcserror_s = (PFN_wcserror_s)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "__wcserror_s");
    p_wcserror = (PFN_wcserror)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "__wcserror");
    ok(p_wcserror_s != NULL, "__wcserror_s is not exported\n");
    ok(p_wcserror != NULL, "__wcserror is not exported\n");
    if (!p_wcserror_s || !p_wcserror)
        return;

    errno = EINVAL;
    Result = p_wcserror_s(NULL, 20, L"prefix");
    ok_int(Result, EINVAL);
    ok_int(errno, EINVAL);

    memset(Buffer, 0xa5, sizeof(Buffer));
    errno = EINVAL;
    Result = p_wcserror_s(Buffer, 0, L"prefix");
    ok_int(Result, EINVAL);
    ok_int(errno, EINVAL);
    ok(Buffer[0] == 0xa5a5, "size zero modified the buffer\n");

    CheckErrorMessage(1, NULL, EINVAL, 0, EINVAL, L"");
    CheckErrorMessage(5, NULL, EINVAL, 0, EINVAL, L"Inva");
    CheckErrorMessage(17, NULL, EINVAL, 0, EINVAL, L"Invalid argument");
    CheckErrorMessage(17, L"", EINVAL, 0, EINVAL, L"Invalid argument");
    CheckErrorMessage(1, L"a", EINVAL, 0, ERANGE, L"");
    CheckErrorMessage(2, L"a", EINVAL, 0, ERANGE, L"R");
    CheckErrorMessage(3, L"a", EINVAL, 0, ERANGE, L"Re");
    CheckErrorMessage(4, L"a", EINVAL, 0, EINVAL, L"a: ");
    CheckErrorMessage(5, L"a", EINVAL, 0, EINVAL, L"a: I");
    CheckErrorMessage(6, L"a", EINVAL, 0, EINVAL, L"a: In");
    CheckErrorMessage(7, L"a", EINVAL, 0, EINVAL, L"Invali");
    CheckErrorMessage(8, L"a", EINVAL, 0, EINVAL, L"Invalid");
    CheckErrorMessage(9, L"a", EINVAL, 0, EINVAL, L"a: Inval");
    CheckErrorMessage(10, L"a", EINVAL, 0, EINVAL, L"a: Invali");
    CheckErrorMessage(19, L"a", EINVAL, 0, EINVAL, L"a: Invalid argumen");
    CheckErrorMessage(20, L"a", EINVAL, 0, EINVAL, L"a: Invalid argument");
    CheckErrorMessage(20, L"abcdefghijklmnop", EINVAL, 0, EINVAL, L"Invalid argument");
    CheckErrorMessage(40, L"abcdefghijklmnop", EINVAL, 0, EINVAL,
                      L"abcdefghijklmnop: Invalid argument");
    CheckErrorMessage(30, NULL, ENOENT, 0, ENOENT, L"No such file or directory");
    CheckErrorMessage(30, NULL, ERANGE, 0, ERANGE, L"Result too large");

    errno = EINVAL;
    ResultString = p_wcserror(L"prefix");
    ok(ResultString != NULL, "__wcserror returned NULL\n");
    if (ResultString)
        ok_wstr(ResultString, L"prefix: Invalid argument\n");

    errno = EINVAL;
    ResultString = p_wcserror(NULL);
    ok(ResultString != NULL, "__wcserror returned NULL\n");
    if (ResultString)
        ok_wstr(ResultString, L"Invalid argument\n");
}
