/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list for the NTFS API tests
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_MissingSecurity(void);
extern void func_IndexMetadata(void);
extern void func_FullBaseGrowth(void);
extern void func_FreeClusters(void);
extern void func_VolumeLock(void);
extern void func_ShrinkLock(void);
extern void func_DismountInformation(void);
extern void func_DismountWrite(void);
extern void func_DismountRemountWrite(void);
extern void func_SurpriseRemovalWrite(void);
extern void func_ConcurrentIo(void);
extern void func_CreateRace(void);
extern void func_PagingWriteGap(void);
extern void func_ReadPosition(void);
extern void func_WritePosition(void);
extern void func_DirectIo(void);
extern void func_ResidentWrite(void);
extern void func_UnalignedWriteThrough(void);
extern void func_CreateSecurity(void);
extern void func_DeleteAfterChange(void);
extern void func_RenameTarget(void);
extern void func_AppendWrite(void);
extern void func_CachedParentName(void);
extern void func_ColdDirectory(void);
extern void func_ControlDevice(void);
extern void func_OverwriteFlush(void);
extern void func_SparseWriteGrowth(void);
extern void func_SparseVolumeFlag(void);
extern void func_WriteTime(void);
extern void func_DirectoryTime(void);
extern void func_ArchiveAttribute(void);
extern void func_SettableAttributes(void);
extern void func_InvalidLeafName(void);
extern void func_OverwriteAttributes(void);
extern void func_OverwriteStreams(void);
extern void func_ShortNameCreation(void);
extern void func_VolumeDisplay(void);
extern void func_ShortNameDelete(void);
extern void func_ShortNameReplace(void);
extern void func_ShortNameReuse(void);
extern void func_ShortNameMove(void);
extern void func_UsnJournalLifecycle(void);
extern void func_UsnJournalPersist(void);
extern void func_UsnJournalMapped(void);
extern void func_UsnJournalRecords(void);
extern void func_UsnJournalFileData(void);
extern void func_UsnJournalPage(void);
extern void func_UsnJournalWait(void);
extern void func_UsnJournalTimeout(void);
extern void func_UsnJournalLock(void);
extern void func_UsnJournalMetadata(void);
extern void func_UsnJournalAllocation(void);
extern void func_UsnJournalStreamRename(void);
extern void func_UsnJournalMarkHandle(void);
extern void func_UsnJournalReplace(void);
extern void func_UsnJournalTrim(void);
extern void func_UsnJournalMappedWriter(void);
extern void func_StreamAfterChange(void);

const struct test winetest_testlist[] =
{
    { "MissingSecurity", func_MissingSecurity },
    { "IndexMetadata", func_IndexMetadata },
    { "FullBaseGrowth", func_FullBaseGrowth },
    { "FreeClusters", func_FreeClusters },
    { "VolumeLock", func_VolumeLock },
    { "ShrinkLock", func_ShrinkLock },
    { "DismountInformation", func_DismountInformation },
    { "DismountWrite", func_DismountWrite },
    { "DismountRemountWrite", func_DismountRemountWrite },
    { "SurpriseRemovalWrite", func_SurpriseRemovalWrite },
    { "ConcurrentIo", func_ConcurrentIo },
    { "CreateRace", func_CreateRace },
    { "PagingWriteGap", func_PagingWriteGap },
    { "ReadPosition", func_ReadPosition },
    { "WritePosition", func_WritePosition },
    { "DirectIo", func_DirectIo },
    { "ResidentWrite", func_ResidentWrite },
    { "UnalignedWriteThrough", func_UnalignedWriteThrough },
    { "CreateSecurity", func_CreateSecurity },
    { "DeleteAfterChange", func_DeleteAfterChange },
    { "RenameTarget", func_RenameTarget },
    { "AppendWrite", func_AppendWrite },
    { "CachedParentName", func_CachedParentName },
    { "ColdDirectory", func_ColdDirectory },
    { "ControlDevice", func_ControlDevice },
    { "OverwriteFlush", func_OverwriteFlush },
    { "SparseWriteGrowth", func_SparseWriteGrowth },
    { "SparseVolumeFlag", func_SparseVolumeFlag },
    { "WriteTime", func_WriteTime },
    { "DirectoryTime", func_DirectoryTime },
    { "ArchiveAttribute", func_ArchiveAttribute },
    { "SettableAttributes", func_SettableAttributes },
    { "InvalidLeafName", func_InvalidLeafName },
    { "OverwriteAttributes", func_OverwriteAttributes },
    { "OverwriteStreams", func_OverwriteStreams },
    { "ShortNameCreation", func_ShortNameCreation },
    { "VolumeDisplay", func_VolumeDisplay },
    { "ShortNameDelete", func_ShortNameDelete },
    { "ShortNameReplace", func_ShortNameReplace },
    { "ShortNameReuse", func_ShortNameReuse },
    { "ShortNameMove", func_ShortNameMove },
    { "UsnJournalLifecycle", func_UsnJournalLifecycle },
    { "UsnJournalPersist", func_UsnJournalPersist },
    { "UsnJournalMapped", func_UsnJournalMapped },
    { "UsnJournalRecords", func_UsnJournalRecords },
    { "UsnJournalFileData", func_UsnJournalFileData },
    { "UsnJournalPage", func_UsnJournalPage },
    { "UsnJournalWait", func_UsnJournalWait },
    { "UsnJournalTimeout", func_UsnJournalTimeout },
    { "UsnJournalLock", func_UsnJournalLock },
    { "UsnJournalMetadata", func_UsnJournalMetadata },
    { "UsnJournalAllocation", func_UsnJournalAllocation },
    { "UsnJournalStreamRename", func_UsnJournalStreamRename },
    { "UsnJournalMarkHandle", func_UsnJournalMarkHandle },
    { "UsnJournalReplace", func_UsnJournalReplace },
    { "UsnJournalTrim", func_UsnJournalTrim },
    { "UsnJournalMappedWriter", func_UsnJournalMappedWriter },
    { "StreamAfterChange", func_StreamAfterChange },
    { 0, 0 }
};
