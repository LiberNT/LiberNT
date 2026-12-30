/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _strerror_s
 */

#include <apitest.h>
#include <errno.h>

typedef errno_t (__cdecl *PFN_strerror_s)(char *, size_t, const char *);
static PFN_strerror_s p_strerror_s;

static void
CheckErrorMessage(size_t BufferSize, const char *Message, int ErrorNumber,
                  errno_t ExpectedRet, int ExpectedErrno, const char *Expected)
{
    char Buffer[80];
    errno_t Result;

    memset(Buffer, 0xa5, sizeof(Buffer));
    errno = ErrorNumber;
    Result = p_strerror_s(Buffer, BufferSize, Message);
    ok_int(Result, ExpectedRet);
    ok_int(errno, ExpectedErrno);
    ok_str(Buffer, Expected);
}

START_TEST(_strerror_s)
{
    char Buffer[8];
    errno_t Result;

    p_strerror_s = (PFN_strerror_s)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_strerror_s");
    ok(p_strerror_s != NULL, "_strerror_s is not exported\n");
    if (!p_strerror_s)
        return;

    errno = EINVAL;
    Result = p_strerror_s(NULL, 20, "prefix");
    ok_int(Result, EINVAL);
    ok_int(errno, EINVAL);

    memset(Buffer, 0xa5, sizeof(Buffer));
    errno = EINVAL;
    Result = p_strerror_s(Buffer, 0, "prefix");
    ok_int(Result, EINVAL);
    ok_int(errno, EINVAL);
    ok(Buffer[0] == (char)0xa5, "size zero modified the buffer\n");

    CheckErrorMessage(1, NULL, EINVAL, 0, EINVAL, "");
    CheckErrorMessage(5, NULL, EINVAL, 0, EINVAL, "Inva");
    CheckErrorMessage(17, NULL, EINVAL, 0, EINVAL, "Invalid argument");
    CheckErrorMessage(17, "", EINVAL, 0, EINVAL, "Invalid argument");
    CheckErrorMessage(1, "a", EINVAL, 0, ERANGE, "");
    CheckErrorMessage(2, "a", EINVAL, 0, ERANGE, "R");
    CheckErrorMessage(3, "a", EINVAL, 0, ERANGE, "Re");
    CheckErrorMessage(4, "a", EINVAL, 0, EINVAL, "a: ");
    CheckErrorMessage(5, "a", EINVAL, 0, EINVAL, "a: I");
    CheckErrorMessage(6, "a", EINVAL, 0, EINVAL, "a: In");
    CheckErrorMessage(7, "a", EINVAL, 0, EINVAL, "Invali");
    CheckErrorMessage(8, "a", EINVAL, 0, EINVAL, "Invalid");
    CheckErrorMessage(9, "a", EINVAL, 0, EINVAL, "a: Inval");
    CheckErrorMessage(10, "a", EINVAL, 0, EINVAL, "a: Invali");
    CheckErrorMessage(19, "a", EINVAL, 0, EINVAL, "a: Invalid argumen");
    CheckErrorMessage(20, "a", EINVAL, 0, EINVAL, "a: Invalid argument");
    CheckErrorMessage(20, "abcdefghijklmnop", EINVAL, 0, EINVAL, "Invalid argument");
    CheckErrorMessage(40, "abcdefghijklmnop", EINVAL, 0, EINVAL,
                      "abcdefghijklmnop: Invalid argument");
    CheckErrorMessage(30, NULL, ENOENT, 0, ENOENT, "No such file or directory");
    CheckErrorMessage(30, NULL, ERANGE, 0, ERANGE, "Result too large");
}
