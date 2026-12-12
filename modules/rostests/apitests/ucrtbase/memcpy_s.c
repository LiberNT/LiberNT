#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef errno_t (__cdecl *SECURE_MEMORY_FN)(void *, size_t, const void *, size_t);

static SECURE_MEMORY_FN SecureMemoryFn;

static int load_secure_memory_fn(void)
{
    HMODULE Module = LoadLibraryA(TEST_DLL_NAME);

    ok(Module != NULL, "load failed\n");
    if (!Module)
        return 0;
    SecureMemoryFn = (SECURE_MEMORY_FN)GetProcAddress(Module, "memcpy_s");
    ok(SecureMemoryFn != NULL, "memcpy_s missing\n");
    return SecureMemoryFn != NULL;
}

static const unsigned char Filled8[8] = {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55};
static const unsigned char Basic8[8] = {'a', 'b', 'c', 0x55, 0x55, 0x55, 0x55, 0x55};
static const unsigned char Zero4Fill8[8] = {0, 0, 0, 0, 0x55, 0x55, 0x55, 0x55};
static const unsigned char Zero2Fill8[8] = {0, 0, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55};
static const unsigned char OverlapRight8[8] = {'a', 'a', 'b', 'c', 'd', 'f', 'g', 'h'};
static const unsigned char OverlapLeft8[8] = {'b', 'c', 'd', 'e', 'e', 'f', 'g', 'h'};
static const unsigned char OverlapSame8[8] = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'};

static void check_error(const char *Name, int NullDest, size_t Size, int NullSource, size_t Count,
                        int ExpectedResult, int ExpectedError, unsigned ExpectedHandler,
                        const unsigned char *Expected)
{
    unsigned char Dest[10];
    unsigned char Source[10] = "abcdefghi";
    int Result, Error;

    memset(Dest, 0x55, sizeof(Dest));
    InvalidParameters = 0;
    errno = 7;
    Result = SecureMemoryFn(NullDest ? NULL : Dest, Size, NullSource ? NULL : Source, Count);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(InvalidParameters == ExpectedHandler, "%s handler count %u expected %u\n",
       Name, InvalidParameters, ExpectedHandler);
    ok(!memcmp(Dest, Expected, 8), "%s bytes differ\n", Name);
}

static void check_overlap(const char *Name, size_t DestOffset, size_t SourceOffset,
                          const unsigned char *Expected)
{
    unsigned char Buffer[10] = "abcdefghi";
    int Result, Error;

    InvalidParameters = 0;
    errno = 7;
    Result = SecureMemoryFn(Buffer + DestOffset, 5, Buffer + SourceOffset, 4);
    Error = errno;
    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(InvalidParameters == 0, "%s handler count %u expected 0\n", Name, InvalidParameters);
    ok(!memcmp(Buffer, Expected, 8), "%s bytes differ\n", Name);
}

START_TEST(memcpy_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    if (!load_secure_memory_fn())
    {
        _set_thread_local_invalid_parameter_handler(Previous);
        skip("memcpy_s export missing\n");
        return;
    }

    check_error("count0-null", 1, 4, 1, 0, 0, 7, 0, Filled8);
    check_error("copy-basic", 0, 4, 0, 3, 0, 7, 0, Basic8);
    check_error("copy-null-source", 0, 4, 1, 3, EINVAL, EINVAL, 1, Zero4Fill8);
    check_error("copy-tight", 0, 2, 0, 3, ERANGE, ERANGE, 1, Zero2Fill8);
    check_error("copy-size0", 0, 0, 0, 1, ERANGE, ERANGE, 1, Filled8);
    check_error("copy-null-dest", 1, 4, 0, 3, EINVAL, EINVAL, 1, Filled8);
    check_overlap("overlap-right", 1, 0, OverlapRight8);
    check_overlap("overlap-left", 0, 1, OverlapLeft8);
    check_overlap("overlap-same", 0, 0, OverlapSame8);

    {
        const unsigned char Source[] = {0x19, 0, 0x80, 0xf4};
        unsigned char Exact[] = {0x11, 0x22, 0x33, 0x44, 0xa5};
        unsigned char Partial[] = {0x11, 0x22, 0x33, 0x44, 0x55};
        const unsigned char Expected[] = {0x19, 0, 0x33, 0x44, 0x55};

        errno_t Status = SecureMemoryFn(Exact, sizeof(Source), Source, sizeof(Source));
        ok(Status == 0, "Exact byte copy returned %d\n", Status);
        ok(memcmp(Exact, Source, sizeof(Source)) == 0, "Exact copy lost byte data\n");
        ok(Exact[sizeof(Source)] == 0xa5, "Exact copy changed the neighboring byte\n");

        Status = SecureMemoryFn(Partial, sizeof(Partial), Source, 2);
        ok(Status == 0, "Partial byte copy returned %d\n", Status);
        ok(memcmp(Partial, Expected, sizeof(Partial)) == 0, "Partial copy did not preserve the tail\n");

        Status = SecureMemoryFn(Partial, sizeof(Partial), Source, 0);
        ok(Status == 0, "Zero-byte copy returned %d\n", Status);
        ok(memcmp(Partial, Expected, sizeof(Partial)) == 0, "Zero-byte copy changed the destination\n");
    }

    _set_thread_local_invalid_parameter_handler(Previous);
}
