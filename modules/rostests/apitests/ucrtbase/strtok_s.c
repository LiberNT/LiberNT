#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

static unsigned int InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned int
HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int
BufferMatches(const unsigned char *Buffer, const char *ExpectedHex, size_t Count)
{
    for (size_t i = 0; i < Count; ++i)
    {
        unsigned int Expected = (HexValue(ExpectedHex[i * 2]) << 4) |
                                HexValue(ExpectedHex[i * 2 + 1]);
        if (Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static void
RunValidationCase(const char *Name, const char *Text, const char *Control,
                  int NullString, int NullControl, int NullContext,
                  int TerminatorIndex, int SeedIndex,
                  int ResultIndex, int ContextIndex,
                  int ExpectedError, unsigned int ExpectedHandlers,
                  const char *ExpectedHex)
{
    unsigned char Buffer[12];
    char *Context = NULL;
    char *Result;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    strcpy((char *)Buffer, Text);
    if (TerminatorIndex >= 0)
        Buffer[TerminatorIndex] = 0;
    if (SeedIndex >= 0)
        Context = (char *)Buffer + SeedIndex;

    InvalidParameters = 0;
    errno = 7;
    Result = strtok_s(NullString ? NULL : (char *)Buffer,
                      NullControl ? NULL : Control,
                      NullContext ? NULL : &Context);
    Error = errno;

    if (ResultIndex >= 0)
        ok(Result == (char *)Buffer + ResultIndex, "%s returned the wrong token\n", Name);
    else
        ok(Result == NULL, "%s did not return NULL\n", Name);

    if (ContextIndex != -2)
    {
        if (ContextIndex >= 0)
            ok(Context == (char *)Buffer + ContextIndex, "%s left the wrong context\n", Name);
        else
            ok(Context == NULL, "%s did not leave a NULL context\n", Name);
    }
    ok(Error == ExpectedError, "%s left errno %d\n", Name, Error);
    ok(InvalidParameters == ExpectedHandlers, "%s invoked the handler %u times\n", Name, InvalidParameters);
    ok(BufferMatches(Buffer, ExpectedHex, sizeof(Buffer)), "%s produced unexpected buffer bytes\n", Name);
}

static void
RunValidationCases(void)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunValidationCase("basic", ";;ab,cd;", ";,", 0, 0, 0, -1, -1,
                      2, 5, 7, 0, "3b3b61620063643b00555555");
    RunValidationCase("seeded", "ab,cd", ",", 1, 0, 0, 2, 3,
                      3, 5, 7, 0, "616200636400555555555555");
    RunValidationCase("empty", "", ",", 0, 0, 0, -1, -1,
                      -1, 0, 7, 0, "005555555555555555555555");
    RunValidationCase("alldelim", ";;", ";", 0, 0, 0, -1, -1,
                      -1, 2, 7, 0, "3b3b00555555555555555555");
    RunValidationCase("emptyctl", "ab", "", 0, 0, 0, -1, -1,
                      0, 2, 7, 0, "616200555555555555555555");
    RunValidationCase("highbit", "x\x80" "y", "\x80", 0, 0, 0, -1, -1,
                      0, 2, 7, 0, "780079005555555555555555");
    RunValidationCase("nullctx", "ab", ",", 0, 0, 1, -1, -1,
                      -1, -2, EINVAL, 1, "616200555555555555555555");
    RunValidationCase("nullctl", "ab", ",", 0, 1, 0, -1, -1,
                      -1, -1, EINVAL, 1, "616200555555555555555555");
    RunValidationCase("nullstart", "ab", ",", 1, 0, 0, -1, -1,
                      -1, -1, EINVAL, 1, "616200555555555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}

START_TEST(strtok_s)
{
    char First[] = ";one;;two:three;";
    char Second[] = "x,y,";
    char *FirstContext = NULL;
    char *SecondContext = NULL;

    const char *Token = strtok_s(First, ";", &FirstContext);
    ok(Token == First + 1 && strcmp(Token, "one") == 0, "Wrong first token in the first string\n");
    Token = strtok_s(Second, ",", &SecondContext);
    ok(Token == Second && strcmp(Token, "x") == 0, "Wrong first token in the second string\n");

    if (!FirstContext || !SecondContext)
        return;

    Token = strtok_s(NULL, ";:", &FirstContext);
    ok(Token == First + 6 && strcmp(Token, "two") == 0, "Wrong token after adjacent delimiters\n");
    Token = strtok_s(NULL, ",", &SecondContext);
    ok(Token == Second + 2 && strcmp(Token, "y") == 0, "Wrong continuation in the second string\n");
    Token = strtok_s(NULL, ";", &FirstContext);
    ok(Token == First + 10 && strcmp(Token, "three") == 0, "Wrong continuation after changing delimiters\n");

    Token = strtok_s(NULL, ";", &FirstContext);
    ok(Token == NULL, "First string was not exhausted\n");
    Token = strtok_s(NULL, ",", &SecondContext);
    ok(Token == NULL, "Second string was not exhausted\n");

    RunValidationCases();
}
