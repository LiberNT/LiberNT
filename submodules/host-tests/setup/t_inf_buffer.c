/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a buffered INF is parsed to its last character and stays inside its copy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/inflib/infhostgen.c"
#include "sdk/lib/inflib/infhost.h"

static unsigned Checks, Failures;

static void
Check(int Passed, unsigned Length, const char *What)
{
    Checks++;
    if (Passed)
        return;
    Failures++;
    fprintf(stderr, "%u characters: %s\n", Length, What);
}

static void
CheckBuffer(unsigned Length, int Wide)
{
    static const char Head[] = "[A]\r\nKey=";
    static const WCHAR Section[] = { 'A', 0 }, Key[] = { 'K', 'e', 'y', 0 };
    unsigned Index, Size = sizeof(Head) - 1 + Length;
    char *Bytes = malloc(Size);
    WCHAR *Words = malloc((Size + 1) * sizeof(WCHAR)), Value[128];
    PINFCONTEXT Context = NULL;
    ULONG ErrorLine, Required;
    HINF Inf;
    int Status;

    memcpy(Bytes, Head, sizeof(Head) - 1);
    memset(Bytes + sizeof(Head) - 1, 'v', Length);
    Words[0] = 0xfeff;
    for (Index = 0; Index < Size; Index++)
        Words[Index + 1] = Bytes[Index];

    Status = Wide ? InfHostOpenBufferedFile(&Inf, Words, (Size + 1) * sizeof(WCHAR), 0, &ErrorLine)
                  : InfHostOpenBufferedFile(&Inf, Bytes, Size, 0, &ErrorLine);
    Check(Status == 0 && Inf != NULL, Length, "not opened");
    if (Status == 0)
    {
        Check(InfHostFindFirstLine(Inf, Section, Key, &Context) == 0, Length, "no line");
        Check(InfHostGetStringField(Context, 1, Value, 128, &Required) == 0, Length, "no value");
        for (Index = 0; Index < Length && Value[Index] == 'v'; Index++) { }
        Check(Index == Length && Value[Index] == 0, Length, "wrong value");
        InfHostFreeContext(Context);
        InfHostCloseFile(Inf);
    }
    free(Words);
    free(Bytes);
}

int
main(void)
{
    unsigned Length;

    for (Length = 1; Length < 100; Length++)
    {
        CheckBuffer(Length, 0);
        CheckBuffer(Length, 1);
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
