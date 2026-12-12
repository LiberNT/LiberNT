/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The file index lookup's entry walk: the file id a QUERY_DIRECTORY reply carries for a
 *              name, in either layout servers send (plain C, no Windows headers, so the host tests it)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_INDEX_H_
#define _SMBC_INDEX_H_

/* A FILE_ID_FULL_DIRECTORY_INFORMATION chain as a server sends it. MS-SMB2 2.2.18.5 packs the entry
 * (FileId at 0x44, FileName at 0x4C); Samba sends it with the file id 8-byte aligned (0x48 / 0x50).
 * Both share NextEntryOffset at 0 and FileNameLength (bytes) at 0x3C, and the last entry has no next
 * offset. Each entry is tried padded first (what the proof boot saw), then packed: whichever offset
 * yields the wanted name gives the file id. */
#define SMBC_INDEX_NEXT_OFFSET      0x00
#define SMBC_INDEX_NAME_LENGTH      0x3C
#define SMBC_INDEX_FILE_ID_PADDED   0x48
#define SMBC_INDEX_NAME_PADDED      0x50
#define SMBC_INDEX_FILE_ID_PACKED   0x44
#define SMBC_INDEX_NAME_PACKED      0x4C

/* Match: the entry's NameChars UTF-16 units against the leaf's LeafChars units, case-insensitively
 * (the caller's compare, so the engine uses the CRT's and the host test its own). */
typedef int (*SMBC_INDEX_MATCH)(const unsigned short *Name, unsigned int NameChars, const unsigned short *Leaf,
                                unsigned int LeafChars);

/* walks the chain in Entries[0..Returned) for Leaf (LeafChars UTF-16 units); returns 1 and *FileId
 * when found, 0 otherwise (a chain that runs past Returned ends the walk). */
int SmbcIndexFindFileId(const unsigned char *Entries, unsigned int Returned, const unsigned short *Leaf,
                        unsigned int LeafChars, SMBC_INDEX_MATCH Match, unsigned long long *FileId);

#endif
