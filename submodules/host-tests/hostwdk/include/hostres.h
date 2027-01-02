/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load strings from a resource script compiled by host_resources()
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <hostcheck.h>

static unsigned
HostResWord(const unsigned char *Data)
{
    return Data[0] | (Data[1] << 8);
}

static size_t
HostResDword(const unsigned char *Data)
{
    return HostResWord(Data) | ((size_t)HostResWord(Data + 2) << 16);
}

/* The string <Id> of the primary language <Language> of HOST_RESOURCES; its length, and 0 when there is none */
static int
HostLoadString(unsigned Language, unsigned Id, unsigned short *Buffer, int Size)
{
    static unsigned char *File;
    static size_t FileSize;
    size_t Entry;

    if (!File)
    {
        FILE *Stream = fopen(HOST_RESOURCES, "rb");

        HOST_CHECK_MSG(Stream != NULL, "cannot open %s", HOST_RESOURCES);
        if (!Stream)
            exit(1);
        fseek(Stream, 0, SEEK_END);
        FileSize = (size_t)ftell(Stream);
        rewind(Stream);
        File = (unsigned char *)malloc(FileSize);
        HOST_CHECK(File && fread(File, 1, FileSize, Stream) == FileSize);
        fclose(Stream);
    }

    Buffer[0] = 0;
    for (Entry = 0; Entry + 32 <= FileSize;)
    {
        size_t DataSize = HostResDword(File + Entry), HeaderSize = HostResDword(File + Entry + 4);
        const unsigned char *Header = File + Entry, *Text = Header + HeaderSize;
        unsigned Skip = Id % 16, Length, i;

        if (HeaderSize < 32 || HeaderSize > FileSize - Entry || DataSize > FileSize - Entry - HeaderSize)
        {
            HOST_CHECK_MSG(0, "%s is damaged", HOST_RESOURCES);
            break;
        }
        Entry += (HeaderSize + DataSize + 3) & ~(size_t)3;
        /* Numbered type 6, a string table, and the number of the block of 16 strings */
        if (HeaderSize != 32 || HostResDword(Header + 8) != 0x6FFFF || HostResDword(Header + 12) != (0xFFFF | ((size_t)(Id / 16 + 1) << 16)))
            continue;
        if ((HostResWord(Header + 22) & 0x3FF) != Language)
            continue;
        while (Skip--)
            Text += 2 + 2 * HostResWord(Text);
        Length = HostResWord(Text);
        if (!Length)
            continue;
        HOST_CHECK((int)Length < Size);
        for (i = 0; i < Length && (int)i < Size - 1; i++)
            Buffer[i] = (unsigned short)HostResWord(Text + 2 + 2 * i);
        Buffer[i] = 0;
        return (int)i;
    }
    return 0;
}
