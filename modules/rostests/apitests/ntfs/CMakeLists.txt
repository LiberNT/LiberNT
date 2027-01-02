
list(APPEND SOURCE
    MissingSecurity.c
    IndexMetadata.c
    FullBaseGrowth.c
    FreeClusters.c
    PagingWriteGap.c
    FilePosition.c
    ConcurrentIo.c
    DirectIo.c
    CreateSecurity.c
    DeleteAfterChange.c
    AppendWrite.c
    ColdDirectory.c
    ControlDevice.c
    OverwriteFlush.c
    SparseWriteGrowth.c
    SparseVolumeFlag.c
    WriteTime.c
    DirectoryTime.c
    ArchiveAttribute.c
    Settings.c
    ShortName.c
    SettableAttributes.c
    InvalidLeafName.c
    OverwriteAttributes.c
    OverwriteStreams.c
    OpenDispositions.c
    UsnJournal.c
    StreamAfterChange.c
    StreamGrowth.c
    WriteLimit.c
    FileControls.c
    FileInformation.c
    testlist.c)

add_executable(ntfs_apitest ${SOURCE})
target_link_libraries(ntfs_apitest wine)
set_module_type(ntfs_apitest win32cui)
add_importlibs(ntfs_apitest advapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET ntfs_apitest)
