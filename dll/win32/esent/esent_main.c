/*
 * PROJECT:     LiberNT Extensible Storage Engine
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Entry points of the database engine that report it as unavailable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(esent);

typedef long JET_ERR;
typedef ULONG_PTR JET_API_PTR;
typedef JET_API_PTR JET_INSTANCE;
typedef JET_API_PTR JET_SESID;
typedef JET_API_PTR JET_TABLEID;
typedef unsigned long JET_COLUMNID;
typedef unsigned long JET_DBID;
typedef unsigned long JET_GRBIT;
typedef const char *JET_PCSTR;
typedef const WCHAR *JET_PCWSTR;

#define JET_errFeatureNotAvailable (-1001)

/* TODO: no database engine; every entry point reports JET_errFeatureNotAvailable */

JET_ERR WINAPI JetCreateInstanceA(JET_INSTANCE *pinstance, JET_PCSTR szInstanceName)
{
    FIXME("(%p, %s): database engine not available\n", pinstance, debugstr_a(szInstanceName));
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetCreateInstanceW(JET_INSTANCE *pinstance, JET_PCWSTR szInstanceName)
{
    FIXME("(%p, %s): database engine not available\n", pinstance, debugstr_w(szInstanceName));
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetCreateInstance2A(JET_INSTANCE *pinstance, JET_PCSTR szInstanceName, JET_PCSTR szDisplayName,
                                   JET_GRBIT grbit)
{
    FIXME("(%p, %s, %s, %lx): database engine not available\n", pinstance, debugstr_a(szInstanceName),
          debugstr_a(szDisplayName), grbit);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetCreateInstance2W(JET_INSTANCE *pinstance, JET_PCWSTR szInstanceName, JET_PCWSTR szDisplayName,
                                   JET_GRBIT grbit)
{
    FIXME("(%p, %s, %s, %lx): database engine not available\n", pinstance, debugstr_w(szInstanceName),
          debugstr_w(szDisplayName), grbit);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetGetInstanceInfoA(unsigned long *pcInstanceInfo, void **paInstanceInfo)
{
    FIXME("(%p, %p): database engine not available\n", pcInstanceInfo, paInstanceInfo);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetGetInstanceInfoW(unsigned long *pcInstanceInfo, void **paInstanceInfo)
{
    FIXME("(%p, %p): database engine not available\n", pcInstanceInfo, paInstanceInfo);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetGetSystemParameterA(JET_INSTANCE instance, JET_SESID sesid, unsigned long paramid,
                                      JET_API_PTR *plParam, char *szParam, unsigned long cbMax)
{
    FIXME("(%Ix, %Ix, %lu, %p, %p, %lu): database engine not available\n", instance, sesid, paramid, plParam,
          szParam, cbMax);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetGetSystemParameterW(JET_INSTANCE instance, JET_SESID sesid, unsigned long paramid,
                                      JET_API_PTR *plParam, WCHAR *szParam, unsigned long cbMax)
{
    FIXME("(%Ix, %Ix, %lu, %p, %p, %lu): database engine not available\n", instance, sesid, paramid, plParam,
          szParam, cbMax);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetSetSystemParameterA(JET_INSTANCE *pinstance, JET_SESID sesid, unsigned long paramid,
                                      JET_API_PTR lParam, JET_PCSTR szParam)
{
    FIXME("(%p, %Ix, %lu, %Ix, %s): database engine not available\n", pinstance, sesid, paramid, lParam,
          debugstr_a(szParam));
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetSetSystemParameterW(JET_INSTANCE *pinstance, JET_SESID sesid, unsigned long paramid,
                                      JET_API_PTR lParam, JET_PCWSTR szParam)
{
    FIXME("(%p, %Ix, %lu, %Ix, %s): database engine not available\n", pinstance, sesid, paramid, lParam,
          debugstr_w(szParam));
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetInit(JET_INSTANCE *pinstance)
{
    FIXME("(%p): database engine not available\n", pinstance);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetTerm(JET_INSTANCE instance)
{
    FIXME("(%Ix): database engine not available\n", instance);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetBeginSessionW(JET_INSTANCE instance, JET_SESID *psesid, JET_PCWSTR szUserName,
                                JET_PCWSTR szPassword)
{
    FIXME("(%Ix, %p): database engine not available\n", instance, psesid);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetAttachDatabase2W(JET_SESID sesid, JET_PCWSTR szFilename, const unsigned long cpgDatabaseSizeMax,
                                   JET_GRBIT grbit)
{
    FIXME("(%Ix, %s, %lu, %lx): database engine not available\n", sesid, debugstr_w(szFilename),
          cpgDatabaseSizeMax, grbit);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetOpenDatabaseW(JET_SESID sesid, JET_PCWSTR szFilename, JET_PCWSTR szConnect, JET_DBID *pdbid,
                                JET_GRBIT grbit)
{
    FIXME("(%Ix, %s, %p, %lx): database engine not available\n", sesid, debugstr_w(szFilename), pdbid, grbit);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetOpenTableW(JET_SESID sesid, JET_DBID dbid, JET_PCWSTR szTableName, const void *pvParameters,
                             unsigned long cbParameters, JET_GRBIT grbit, JET_TABLEID *ptableid)
{
    FIXME("(%Ix, %lu, %s, %lx, %p): database engine not available\n", sesid, dbid, debugstr_w(szTableName), grbit,
          ptableid);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetCloseTable(JET_SESID sesid, JET_TABLEID tableid)
{
    FIXME("(%Ix, %Ix): database engine not available\n", sesid, tableid);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetGetTableColumnInfoW(JET_SESID sesid, JET_TABLEID tableid, JET_PCWSTR szColumnName, void *pvResult,
                                      unsigned long cbMax, unsigned long InfoLevel)
{
    FIXME("(%Ix, %Ix, %s, %lu): database engine not available\n", sesid, tableid, debugstr_w(szColumnName),
          InfoLevel);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetMove(JET_SESID sesid, JET_TABLEID tableid, long cRow, JET_GRBIT grbit)
{
    FIXME("(%Ix, %Ix, %ld, %lx): database engine not available\n", sesid, tableid, cRow, grbit);
    return JET_errFeatureNotAvailable;
}

JET_ERR WINAPI JetRetrieveColumn(JET_SESID sesid, JET_TABLEID tableid, JET_COLUMNID columnid, void *pvData,
                                 unsigned long cbData, unsigned long *pcbActual, JET_GRBIT grbit, void *pretinfo)
{
    FIXME("(%Ix, %Ix, %lu): database engine not available\n", sesid, tableid, columnid);
    return JET_errFeatureNotAvailable;
}

#define JET_ARGS0 (void)
#define JET_ARGS1 (ULONG_PTR a1)
#define JET_ARGS2 (ULONG_PTR a1, ULONG_PTR a2)
#define JET_ARGS3 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3)
#define JET_ARGS4 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4)
#define JET_ARGS5 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5)
#define JET_ARGS6 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5, ULONG_PTR a6)
#define JET_ARGS7 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5, ULONG_PTR a6, ULONG_PTR a7)
#define JET_ARGS8 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5, ULONG_PTR a6, \
                    ULONG_PTR a7, ULONG_PTR a8)
#define JET_ARGS9 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5, ULONG_PTR a6, \
                    ULONG_PTR a7, ULONG_PTR a8, ULONG_PTR a9)
#define JET_ARGS10 (ULONG_PTR a1, ULONG_PTR a2, ULONG_PTR a3, ULONG_PTR a4, ULONG_PTR a5, ULONG_PTR a6, \
                    ULONG_PTR a7, ULONG_PTR a8, ULONG_PTR a9, ULONG_PTR a10)

#define JET_NOT_AVAILABLE(name, args)                       \
    JET_ERR WINAPI name args                                \
    {                                                       \
        FIXME("%s: database engine not available\n", #name); \
        return JET_errFeatureNotAvailable;                  \
    }

JET_NOT_AVAILABLE(JetAddColumnA, JET_ARGS7)
JET_NOT_AVAILABLE(JetAddColumnW, JET_ARGS7)
JET_NOT_AVAILABLE(JetAttachDatabase2A, JET_ARGS4)
JET_NOT_AVAILABLE(JetAttachDatabaseA, JET_ARGS3)
JET_NOT_AVAILABLE(JetAttachDatabaseW, JET_ARGS3)
JET_NOT_AVAILABLE(JetBackupA, JET_ARGS3)
JET_NOT_AVAILABLE(JetBackupInstanceA, JET_ARGS4)
JET_NOT_AVAILABLE(JetBackupInstanceW, JET_ARGS4)
JET_NOT_AVAILABLE(JetBackupW, JET_ARGS3)
JET_NOT_AVAILABLE(JetBeginExternalBackup, JET_ARGS1)
JET_NOT_AVAILABLE(JetBeginExternalBackupInstance, JET_ARGS2)
JET_NOT_AVAILABLE(JetBeginSessionA, JET_ARGS4)
JET_NOT_AVAILABLE(JetBeginTransaction, JET_ARGS1)
JET_NOT_AVAILABLE(JetBeginTransaction2, JET_ARGS2)
JET_NOT_AVAILABLE(JetBeginTransaction3, JET_ARGS4)
JET_NOT_AVAILABLE(JetCloseDatabase, JET_ARGS3)
JET_NOT_AVAILABLE(JetCloseFile, JET_ARGS1)
JET_NOT_AVAILABLE(JetCloseFileInstance, JET_ARGS2)
JET_NOT_AVAILABLE(JetCommitTransaction, JET_ARGS2)
JET_NOT_AVAILABLE(JetCommitTransaction2, JET_ARGS4)
JET_NOT_AVAILABLE(JetCompactA, JET_ARGS6)
JET_NOT_AVAILABLE(JetCompactW, JET_ARGS6)
JET_NOT_AVAILABLE(JetComputeStats, JET_ARGS2)
JET_NOT_AVAILABLE(JetConfigureProcessForCrashDump, JET_ARGS1)
JET_NOT_AVAILABLE(JetCreateDatabase2A, JET_ARGS5)
JET_NOT_AVAILABLE(JetCreateDatabase2W, JET_ARGS5)
JET_NOT_AVAILABLE(JetCreateDatabaseA, JET_ARGS5)
JET_NOT_AVAILABLE(JetCreateDatabaseW, JET_ARGS5)
JET_NOT_AVAILABLE(JetCreateIndex2A, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndex2W, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndex3A, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndex3W, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndex4A, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndex4W, JET_ARGS4)
JET_NOT_AVAILABLE(JetCreateIndexA, JET_ARGS7)
JET_NOT_AVAILABLE(JetCreateIndexW, JET_ARGS7)
JET_NOT_AVAILABLE(JetCreateTableA, JET_ARGS6)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex2A, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex2W, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex3A, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex3W, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex4A, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndex4W, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndexA, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableColumnIndexW, JET_ARGS3)
JET_NOT_AVAILABLE(JetCreateTableW, JET_ARGS6)
JET_NOT_AVAILABLE(JetDefragment2A, JET_ARGS7)
JET_NOT_AVAILABLE(JetDefragment2W, JET_ARGS7)
JET_NOT_AVAILABLE(JetDefragment3A, JET_ARGS8)
JET_NOT_AVAILABLE(JetDefragment3W, JET_ARGS8)
JET_NOT_AVAILABLE(JetDefragmentA, JET_ARGS6)
JET_NOT_AVAILABLE(JetDefragmentW, JET_ARGS6)
JET_NOT_AVAILABLE(JetDelete, JET_ARGS2)
JET_NOT_AVAILABLE(JetDeleteColumn2A, JET_ARGS4)
JET_NOT_AVAILABLE(JetDeleteColumn2W, JET_ARGS4)
JET_NOT_AVAILABLE(JetDeleteColumnA, JET_ARGS3)
JET_NOT_AVAILABLE(JetDeleteColumnW, JET_ARGS3)
JET_NOT_AVAILABLE(JetDeleteIndexA, JET_ARGS3)
JET_NOT_AVAILABLE(JetDeleteIndexW, JET_ARGS3)
JET_NOT_AVAILABLE(JetDeleteTableA, JET_ARGS3)
JET_NOT_AVAILABLE(JetDeleteTableW, JET_ARGS3)
JET_NOT_AVAILABLE(JetDetachDatabase2A, JET_ARGS3)
JET_NOT_AVAILABLE(JetDetachDatabase2W, JET_ARGS3)
JET_NOT_AVAILABLE(JetDetachDatabaseA, JET_ARGS2)
JET_NOT_AVAILABLE(JetDetachDatabaseW, JET_ARGS2)
JET_NOT_AVAILABLE(JetDupCursor, JET_ARGS4)
JET_NOT_AVAILABLE(JetDupSession, JET_ARGS2)
JET_NOT_AVAILABLE(JetEnableMultiInstanceA, JET_ARGS3)
JET_NOT_AVAILABLE(JetEnableMultiInstanceW, JET_ARGS3)
JET_NOT_AVAILABLE(JetEndExternalBackup, JET_ARGS0)
JET_NOT_AVAILABLE(JetEndExternalBackupInstance, JET_ARGS1)
JET_NOT_AVAILABLE(JetEndExternalBackupInstance2, JET_ARGS2)
JET_NOT_AVAILABLE(JetEndSession, JET_ARGS2)
JET_NOT_AVAILABLE(JetEnumerateColumns, JET_ARGS10)
JET_NOT_AVAILABLE(JetEscrowUpdate, JET_ARGS9)
JET_NOT_AVAILABLE(JetExternalRestore2A, JET_ARGS10)
JET_NOT_AVAILABLE(JetExternalRestore2W, JET_ARGS10)
JET_NOT_AVAILABLE(JetExternalRestoreA, JET_ARGS8)
JET_NOT_AVAILABLE(JetExternalRestoreW, JET_ARGS8)
JET_NOT_AVAILABLE(JetFreeBuffer, JET_ARGS1)
JET_NOT_AVAILABLE(JetGetAttachInfoA, JET_ARGS3)
JET_NOT_AVAILABLE(JetGetAttachInfoInstanceA, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetAttachInfoInstanceW, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetAttachInfoW, JET_ARGS3)
JET_NOT_AVAILABLE(JetGetBookmark, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetColumnInfoA, JET_ARGS7)
JET_NOT_AVAILABLE(JetGetColumnInfoW, JET_ARGS7)
JET_NOT_AVAILABLE(JetGetCurrentIndexA, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetCurrentIndexW, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetCursorInfo, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetDatabaseFileInfoA, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetDatabaseFileInfoW, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetDatabaseInfoA, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetDatabaseInfoW, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetErrorInfoW, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetIndexInfoA, JET_ARGS7)
JET_NOT_AVAILABLE(JetGetIndexInfoW, JET_ARGS7)
JET_NOT_AVAILABLE(JetGetInstanceMiscInfo, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetLS, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetLock, JET_ARGS3)
JET_NOT_AVAILABLE(JetGetLogInfoA, JET_ARGS3)
JET_NOT_AVAILABLE(JetGetLogInfoInstance2A, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetLogInfoInstance2W, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetLogInfoInstanceA, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetLogInfoInstanceW, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetLogInfoW, JET_ARGS3)
JET_NOT_AVAILABLE(JetGetObjectInfoA, JET_ARGS8)
JET_NOT_AVAILABLE(JetGetObjectInfoW, JET_ARGS8)
JET_NOT_AVAILABLE(JetGetRecordPosition, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetRecordSize, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetRecordSize2, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetSecondaryIndexBookmark, JET_ARGS9)
JET_NOT_AVAILABLE(JetGetSessionParameter, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetTableColumnInfoA, JET_ARGS6)
JET_NOT_AVAILABLE(JetGetTableIndexInfoA, JET_ARGS6)
JET_NOT_AVAILABLE(JetGetTableIndexInfoW, JET_ARGS6)
JET_NOT_AVAILABLE(JetGetTableInfoA, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetTableInfoW, JET_ARGS5)
JET_NOT_AVAILABLE(JetGetThreadStats, JET_ARGS2)
JET_NOT_AVAILABLE(JetGetTruncateLogInfoInstanceA, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetTruncateLogInfoInstanceW, JET_ARGS4)
JET_NOT_AVAILABLE(JetGetVersion, JET_ARGS2)
JET_NOT_AVAILABLE(JetGotoBookmark, JET_ARGS4)
JET_NOT_AVAILABLE(JetGotoPosition, JET_ARGS3)
JET_NOT_AVAILABLE(JetGotoSecondaryIndexBookmark, JET_ARGS7)
JET_NOT_AVAILABLE(JetGrowDatabase, JET_ARGS4)
JET_NOT_AVAILABLE(JetIdle, JET_ARGS2)
JET_NOT_AVAILABLE(JetIndexRecordCount, JET_ARGS4)
JET_NOT_AVAILABLE(JetIndexRecordCount2, JET_ARGS5)
JET_NOT_AVAILABLE(JetInit2, JET_ARGS2)
JET_NOT_AVAILABLE(JetInit3A, JET_ARGS3)
JET_NOT_AVAILABLE(JetInit3W, JET_ARGS3)
JET_NOT_AVAILABLE(JetIntersectIndexes, JET_ARGS5)
JET_NOT_AVAILABLE(JetMakeKey, JET_ARGS5)
JET_NOT_AVAILABLE(JetOSSnapshotAbort, JET_ARGS2)
JET_NOT_AVAILABLE(JetOSSnapshotEnd, JET_ARGS2)
JET_NOT_AVAILABLE(JetOSSnapshotFreezeA, JET_ARGS4)
JET_NOT_AVAILABLE(JetOSSnapshotFreezeW, JET_ARGS4)
JET_NOT_AVAILABLE(JetOSSnapshotGetFreezeInfoA, JET_ARGS4)
JET_NOT_AVAILABLE(JetOSSnapshotGetFreezeInfoW, JET_ARGS4)
JET_NOT_AVAILABLE(JetOSSnapshotPrepare, JET_ARGS2)
JET_NOT_AVAILABLE(JetOSSnapshotPrepareInstance, JET_ARGS3)
JET_NOT_AVAILABLE(JetOSSnapshotThaw, JET_ARGS2)
JET_NOT_AVAILABLE(JetOSSnapshotTruncateLog, JET_ARGS2)
JET_NOT_AVAILABLE(JetOSSnapshotTruncateLogInstance, JET_ARGS3)
JET_NOT_AVAILABLE(JetOpenDatabaseA, JET_ARGS5)
JET_NOT_AVAILABLE(JetOpenFileA, JET_ARGS4)
JET_NOT_AVAILABLE(JetOpenFileInstanceA, JET_ARGS5)
JET_NOT_AVAILABLE(JetOpenFileInstanceW, JET_ARGS5)
JET_NOT_AVAILABLE(JetOpenFileW, JET_ARGS4)
JET_NOT_AVAILABLE(JetOpenTableA, JET_ARGS7)
JET_NOT_AVAILABLE(JetOpenTempTable, JET_ARGS6)
JET_NOT_AVAILABLE(JetOpenTempTable2, JET_ARGS7)
JET_NOT_AVAILABLE(JetOpenTempTable3, JET_ARGS7)
JET_NOT_AVAILABLE(JetOpenTemporaryTable, JET_ARGS2)
JET_NOT_AVAILABLE(JetOpenTemporaryTable2, JET_ARGS2)
JET_NOT_AVAILABLE(JetPrepareUpdate, JET_ARGS3)
JET_NOT_AVAILABLE(JetPrereadIndexRanges, JET_ARGS8)
JET_NOT_AVAILABLE(JetPrereadKeys, JET_ARGS7)
JET_NOT_AVAILABLE(JetReadFile, JET_ARGS4)
JET_NOT_AVAILABLE(JetReadFileInstance, JET_ARGS5)
JET_NOT_AVAILABLE(JetRegisterCallback, JET_ARGS6)
JET_NOT_AVAILABLE(JetRenameColumnA, JET_ARGS5)
JET_NOT_AVAILABLE(JetRenameColumnW, JET_ARGS5)
JET_NOT_AVAILABLE(JetRenameTableA, JET_ARGS4)
JET_NOT_AVAILABLE(JetRenameTableW, JET_ARGS4)
JET_NOT_AVAILABLE(JetResetSessionContext, JET_ARGS1)
JET_NOT_AVAILABLE(JetResetTableSequential, JET_ARGS3)
JET_NOT_AVAILABLE(JetResizeDatabase, JET_ARGS5)
JET_NOT_AVAILABLE(JetRestore2A, JET_ARGS3)
JET_NOT_AVAILABLE(JetRestore2W, JET_ARGS3)
JET_NOT_AVAILABLE(JetRestoreA, JET_ARGS2)
JET_NOT_AVAILABLE(JetRestoreInstanceA, JET_ARGS4)
JET_NOT_AVAILABLE(JetRestoreInstanceW, JET_ARGS4)
JET_NOT_AVAILABLE(JetRestoreW, JET_ARGS2)
JET_NOT_AVAILABLE(JetRetrieveColumns, JET_ARGS4)
JET_NOT_AVAILABLE(JetRetrieveKey, JET_ARGS6)
JET_NOT_AVAILABLE(JetRollback, JET_ARGS2)
JET_NOT_AVAILABLE(JetSeek, JET_ARGS3)
JET_NOT_AVAILABLE(JetSetColumn, JET_ARGS7)
JET_NOT_AVAILABLE(JetSetColumnDefaultValueA, JET_ARGS7)
JET_NOT_AVAILABLE(JetSetColumnDefaultValueW, JET_ARGS7)
JET_NOT_AVAILABLE(JetSetColumns, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetCurrentIndex2A, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetCurrentIndex2W, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetCurrentIndex3A, JET_ARGS5)
JET_NOT_AVAILABLE(JetSetCurrentIndex3W, JET_ARGS5)
JET_NOT_AVAILABLE(JetSetCurrentIndex4A, JET_ARGS6)
JET_NOT_AVAILABLE(JetSetCurrentIndex4W, JET_ARGS6)
JET_NOT_AVAILABLE(JetSetCurrentIndexA, JET_ARGS3)
JET_NOT_AVAILABLE(JetSetCurrentIndexW, JET_ARGS3)
JET_NOT_AVAILABLE(JetSetCursorFilter, JET_ARGS5)
JET_NOT_AVAILABLE(JetSetDatabaseSizeA, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetDatabaseSizeW, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetIndexRange, JET_ARGS3)
JET_NOT_AVAILABLE(JetSetLS, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetSessionContext, JET_ARGS2)
JET_NOT_AVAILABLE(JetSetSessionParameter, JET_ARGS4)
JET_NOT_AVAILABLE(JetSetTableSequential, JET_ARGS3)
JET_NOT_AVAILABLE(JetStopBackup, JET_ARGS0)
JET_NOT_AVAILABLE(JetStopBackupInstance, JET_ARGS1)
JET_NOT_AVAILABLE(JetStopService, JET_ARGS0)
JET_NOT_AVAILABLE(JetStopServiceInstance, JET_ARGS1)
JET_NOT_AVAILABLE(JetStopServiceInstance2, JET_ARGS2)
JET_NOT_AVAILABLE(JetTerm2, JET_ARGS2)
JET_NOT_AVAILABLE(JetTruncateLog, JET_ARGS0)
JET_NOT_AVAILABLE(JetTruncateLogInstance, JET_ARGS1)
JET_NOT_AVAILABLE(JetUnregisterCallback, JET_ARGS4)
JET_NOT_AVAILABLE(JetUpdate, JET_ARGS5)
JET_NOT_AVAILABLE(JetUpdate2, JET_ARGS6)
