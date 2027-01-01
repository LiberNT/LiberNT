/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver encodes text as UTF-8 within its buffers and sends it byte by byte
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/utf8.c"
#include <hostrt.h>
#include <stdlib.h>

ULONG SACDebug;
static CHAR Sent[PAGE_SIZE + 1];
static ULONG SentLength, FailAt;

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Command, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer,
                                PSIZE_T OutputBufferSize)
{
    HOST_CHECK(Command == HeadlessCmdPutData && InputBufferSize == 1 && !OutputBuffer && !OutputBufferSize);
    if (++SentLength == FailAt)
        return STATUS_UNSUCCESSFUL;
    Sent[SentLength - 1] = *(PCHAR)InputBuffer;
    return STATUS_SUCCESS;
}

static ULONG Encoded(WCHAR Character, PUCHAR Bytes)
{
    if (Character < 0x80)
    {
        Bytes[0] = (UCHAR)Character;
        return 1;
    }
    if (Character < 0x800)
    {
        Bytes[0] = (UCHAR)(0xC0 + Character / 0x40);
        Bytes[1] = (UCHAR)(0x80 + Character % 0x40);
        return 2;
    }
    Bytes[0] = (UCHAR)(0xE0 + Character / 0x1000);
    Bytes[1] = (UCHAR)(0x80 + Character / 0x40 % 0x40);
    Bytes[2] = (UCHAR)(0x80 + Character % 0x40);
    return 3;
}

static VOID EveryCharacter(VOID)
{
    ULONG Character, Wrong = 0;

    for (Character = 1; Character < 0x10000; Character++)
    {
        WCHAR Text[2] = { (WCHAR)Character, UNICODE_NULL };
        UCHAR Expected[3];
        CHAR Output[8];
        ULONG Count, Read, Length = Encoded(Text[0], Expected);

        if (!SacTranslateUnicodeToUtf8(Text, 1, Output, sizeof(Output), &Count, &Read) || Count != Length ||
            Read != 1 || memcmp(Output, Expected, Length))
        {
            Wrong++;
        }
    }
    HOST_CHECK_MSG(Wrong == 0, "%u characters were encoded wrong", Wrong);
}

static VOID SmallBuffers(VOID)
{
    static const WCHAR Characters[] = { L'a', 0xE9, 0x20AC };
    ULONG Kind, Size;

    for (Kind = 0; Kind < 3; Kind++)
    {
        for (Size = 0; Size <= 9; Size++)
        {
            WCHAR Text[] = { Characters[Kind], Characters[Kind], Characters[Kind], UNICODE_NULL };
            ULONG Width = Kind + 1;
            ULONG Room = Width == 1 ? Size : (Size ? (Size - 1) / Width : 0);
            ULONG Expected = min(Room, 3), Count, Read;
            PCHAR Output = malloc(Size);

            HOST_CHECK(SacTranslateUnicodeToUtf8(Text, 3, Output, Size, &Count, &Read));
            HOST_CHECK_MSG(Read == Expected && Count == Expected * Width, "%u bytes for %u of a character of %u: %u, %u",
                           Size, Expected, Width, Read, Count);
            free(Output);
        }
    }
}

static VOID EndOfText(VOID)
{
    WCHAR Stops[] = { L'a', L'b', UNICODE_NULL, L'c' };
    CHAR Output[8];
    ULONG Count, Read;
    PWCHAR Text;

    SacTranslateUnicodeToUtf8(Stops, 4, Output, sizeof(Output), &Count, &Read);
    HOST_CHECK(Count == 2 && Read == 2 && !memcmp(Output, "ab", 2));
    SacTranslateUnicodeToUtf8(Stops, 1, Output, sizeof(Output), &Count, &Read);
    HOST_CHECK(Count == 1 && Read == 1);
    SacTranslateUnicodeToUtf8(Stops, 0, Output, sizeof(Output), &Count, &Read);
    HOST_CHECK(Count == 0 && Read == 0);

    Text = malloc(2 * sizeof(WCHAR));
    Text[0] = L'x';
    Text[1] = L'y';
    SacTranslateUnicodeToUtf8(Text, 2, Output, sizeof(Output), &Count, &Read);
    HOST_CHECK(Count == 2 && Read == 2 && !memcmp(Output, "xy", 2));
    free(Text);
}

static VOID SendText(VOID)
{
    static WCHAR Long[PAGE_SIZE + 100];
    ULONG i;

    Utf8ConversionBuffer = malloc(Utf8ConversionBufferSize);
    HOST_CHECK(Utf8ConversionBufferSize == PAGE_SIZE);

    HOST_CHECK(UTF8EncodeAndSend(L"") == STATUS_SUCCESS && SentLength == 0);
    HOST_CHECK(UTF8EncodeAndSend(L"h\x00E9\x20AC") == STATUS_SUCCESS);
    HOST_CHECK(SentLength == 6 && !memcmp(Sent, "h\xC3\xA9\xE2\x82\xAC", 6));

    SentLength = 0;
    FailAt = 2;
    HOST_CHECK(UTF8EncodeAndSend(L"abcd") == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(SentLength == 2, "%u bytes were sent to a terminal that failed at the second", SentLength);

    FailAt = SentLength = 0;
    for (i = 0; i < RTL_NUMBER_OF(Long) - 1; i++)
        Long[i] = L'z';
    HOST_CHECK(UTF8EncodeAndSend(Long) == STATUS_SUCCESS);
    HOST_CHECK(SentLength == PAGE_SIZE);
    free(Utf8ConversionBuffer);
}

int main(void)
{
    EveryCharacter();
    SmallBuffers();
    SendText();
    EndOfText();
    return HOST_CHECK_DONE();
}
