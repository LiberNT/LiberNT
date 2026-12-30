1 stub DllRegisterServer
2 stub DebugExtensionInitialize
3 stub DebugExtensionNotify
4 stub DebugExtensionUninitialize
5 stdcall JetAddColumn(ptr ptr str ptr ptr long ptr) JetAddColumnA
6 stdcall JetAddColumnA(ptr ptr str ptr ptr long ptr)
7 stdcall JetAddColumnW(ptr ptr wstr ptr ptr long ptr)
8 stdcall JetAttachDatabase(ptr str long) JetAttachDatabaseA
9 stdcall JetAttachDatabase2(ptr str long long) JetAttachDatabase2A
10 stdcall JetAttachDatabase2A(ptr str long long)
11 stdcall JetAttachDatabase2W(ptr wstr long long)
12 stub JetAttachDatabase3
13 stub JetAttachDatabase3A
14 stub JetAttachDatabase3W
15 stdcall JetAttachDatabaseA(ptr str long)
16 stdcall JetAttachDatabaseW(ptr wstr long)
17 stub JetAttachDatabaseWithStreaming
18 stub JetAttachDatabaseWithStreamingA
19 stub JetAttachDatabaseWithStreamingW
20 stdcall JetBackup(str long ptr) JetBackupA
21 stdcall JetBackupA(str long ptr)
22 stdcall JetBackupInstance(ptr str long ptr) JetBackupInstanceA
23 stdcall JetBackupInstanceA(ptr str long ptr)
24 stdcall JetBackupInstanceW(ptr wstr long ptr)
25 stdcall JetBackupW(wstr long ptr)
26 stub JetBeginDatabaseIncrementalReseed
27 stub JetBeginDatabaseIncrementalReseedA
28 stub JetBeginDatabaseIncrementalReseedW
29 stdcall JetBeginExternalBackup(long)
30 stdcall JetBeginExternalBackupInstance(ptr long)
31 stdcall JetBeginSession(ptr ptr str str) JetBeginSessionA
32 stdcall JetBeginSessionA(ptr ptr str str)
33 stdcall JetBeginSessionW(ptr ptr wstr wstr)
34 stub JetBeginSurrogateBackup
35 stdcall JetBeginTransaction(ptr)
36 stdcall JetBeginTransaction2(ptr long)
37 stdcall JetBeginTransaction3(ptr int64 long)
38 stdcall JetCloseDatabase(ptr long long)
39 stdcall JetCloseFile(ptr)
40 stdcall JetCloseFileInstance(ptr ptr)
41 stdcall JetCloseTable(ptr ptr)
42 stdcall JetCommitTransaction(ptr long)
43 stdcall JetCommitTransaction2(ptr long long ptr)
44 stdcall JetCompact(ptr str str ptr ptr long) JetCompactA
45 stdcall JetCompactA(ptr str str ptr ptr long)
46 stdcall JetCompactW(ptr wstr wstr ptr ptr long)
47 stdcall JetComputeStats(ptr ptr)
48 stdcall JetConfigureProcessForCrashDump(long)
49 stub JetConsumeLogData
50 stub JetConvertDDL
51 stub JetConvertDDLA
52 stub JetConvertDDLW
53 stdcall JetCreateDatabase(ptr str str ptr long) JetCreateDatabaseA
54 stdcall JetCreateDatabase2(ptr str long ptr long) JetCreateDatabase2A
55 stdcall JetCreateDatabase2A(ptr str long ptr long)
56 stdcall JetCreateDatabase2W(ptr wstr long ptr long)
57 stub JetCreateDatabase3
58 stub JetCreateDatabase3A
59 stub JetCreateDatabase3W
60 stdcall JetCreateDatabaseA(ptr str str ptr long)
61 stdcall JetCreateDatabaseW(ptr wstr wstr ptr long)
62 stub JetCreateDatabaseWithStreaming
63 stub JetCreateDatabaseWithStreamingA
64 stub JetCreateDatabaseWithStreamingW
65 stub JetCreateEncryptionKey
66 stdcall JetCreateIndex(ptr ptr str long str long long) JetCreateIndexA
67 stdcall JetCreateIndex2(ptr ptr ptr long) JetCreateIndex2A
68 stdcall JetCreateIndex2A(ptr ptr ptr long)
69 stdcall JetCreateIndex2W(ptr ptr ptr long)
70 stdcall JetCreateIndex3A(ptr ptr ptr long)
71 stdcall JetCreateIndex3W(ptr ptr ptr long)
72 stdcall JetCreateIndex4A(ptr ptr ptr long)
73 stdcall JetCreateIndex4W(ptr ptr ptr long)
74 stdcall JetCreateIndexA(ptr ptr str long str long long)
75 stdcall JetCreateIndexW(ptr ptr wstr long wstr long long)
76 stdcall JetCreateInstance(ptr str) JetCreateInstanceA
77 stdcall JetCreateInstance2(ptr str str long) JetCreateInstance2A
78 stdcall JetCreateInstance2A(ptr str str long)
79 stdcall JetCreateInstance2W(ptr wstr wstr long)
80 stdcall JetCreateInstanceA(ptr str)
81 stdcall JetCreateInstanceW(ptr wstr)
82 stdcall JetCreateTable(ptr long str long long ptr) JetCreateTableA
83 stdcall JetCreateTableA(ptr long str long long ptr)
84 stdcall JetCreateTableColumnIndex(ptr long ptr) JetCreateTableColumnIndexA
85 stdcall JetCreateTableColumnIndex2(ptr long ptr) JetCreateTableColumnIndex2A
86 stdcall JetCreateTableColumnIndex2A(ptr long ptr)
87 stdcall JetCreateTableColumnIndex2W(ptr long ptr)
88 stdcall JetCreateTableColumnIndex3A(ptr long ptr)
89 stdcall JetCreateTableColumnIndex3W(ptr long ptr)
90 stdcall JetCreateTableColumnIndex4A(ptr long ptr)
91 stdcall JetCreateTableColumnIndex4W(ptr long ptr)
92 stub JetCreateTableColumnIndex5A
93 stub JetCreateTableColumnIndex5W
94 stdcall JetCreateTableColumnIndexA(ptr long ptr)
95 stdcall JetCreateTableColumnIndexW(ptr long ptr)
96 stdcall JetCreateTableW(ptr long wstr long long ptr)
97 stub JetDBUtilities
98 stub JetDBUtilitiesA
99 stub JetDBUtilitiesW
100 stub JetDatabaseScan
101 stdcall JetDefragment(ptr long str ptr ptr long) JetDefragmentA
102 stdcall JetDefragment2(ptr long str ptr ptr ptr long) JetDefragment2A
103 stdcall JetDefragment2A(ptr long str ptr ptr ptr long)
104 stdcall JetDefragment2W(ptr long wstr ptr ptr ptr long)
105 stdcall JetDefragment3(ptr str str ptr ptr ptr ptr long) JetDefragment3A
106 stdcall JetDefragment3A(ptr str str ptr ptr ptr ptr long)
107 stdcall JetDefragment3W(ptr wstr wstr ptr ptr ptr ptr long)
108 stdcall JetDefragmentA(ptr long str ptr ptr long)
109 stdcall JetDefragmentW(ptr long wstr ptr ptr long)
110 stdcall JetDelete(ptr ptr)
111 stdcall JetDeleteColumn(ptr ptr str) JetDeleteColumnA
112 stdcall JetDeleteColumn2(ptr ptr str long) JetDeleteColumn2A
113 stdcall JetDeleteColumn2A(ptr ptr str long)
114 stdcall JetDeleteColumn2W(ptr ptr wstr long)
115 stdcall JetDeleteColumnA(ptr ptr str)
116 stdcall JetDeleteColumnW(ptr ptr wstr)
117 stdcall JetDeleteIndex(ptr ptr str) JetDeleteIndexA
118 stdcall JetDeleteIndexA(ptr ptr str)
119 stdcall JetDeleteIndexW(ptr ptr wstr)
120 stdcall JetDeleteTable(ptr long str) JetDeleteTableA
121 stub JetDeleteTable2
122 stub JetDeleteTable2A
123 stub JetDeleteTable2W
124 stdcall JetDeleteTableA(ptr long str)
125 stdcall JetDeleteTableW(ptr long wstr)
126 stdcall JetDetachDatabase(ptr str) JetDetachDatabaseA
127 stdcall JetDetachDatabase2(ptr str long) JetDetachDatabase2A
128 stdcall JetDetachDatabase2A(ptr str long)
129 stdcall JetDetachDatabase2W(ptr wstr long)
130 stdcall JetDetachDatabaseA(ptr str)
131 stdcall JetDetachDatabaseW(ptr wstr)
132 stdcall JetDupCursor(ptr ptr ptr long)
133 stdcall JetDupSession(ptr ptr)
134 stdcall JetEnableMultiInstance(ptr long ptr) JetEnableMultiInstanceA
135 stdcall JetEnableMultiInstanceA(ptr long ptr)
136 stdcall JetEnableMultiInstanceW(ptr long ptr)
137 stub JetEndDatabaseIncrementalReseed
138 stub JetEndDatabaseIncrementalReseedA
139 stub JetEndDatabaseIncrementalReseedW
140 stdcall JetEndExternalBackup()
141 stdcall JetEndExternalBackupInstance(ptr)
142 stdcall JetEndExternalBackupInstance2(ptr long)
143 stdcall JetEndSession(ptr long)
144 stub JetEndSurrogateBackup
145 stdcall JetEnumerateColumns(ptr ptr long ptr ptr ptr ptr ptr long long)
146 stdcall JetEscrowUpdate(ptr ptr long ptr long ptr long ptr long)
147 stdcall JetExternalRestore(ptr ptr ptr long ptr long long ptr) JetExternalRestoreA
148 stdcall JetExternalRestore2(ptr ptr ptr long ptr ptr ptr ptr ptr ptr) JetExternalRestore2A
149 stdcall JetExternalRestore2A(ptr ptr ptr long ptr ptr ptr ptr ptr ptr)
150 stdcall JetExternalRestore2W(ptr ptr ptr long ptr ptr ptr ptr ptr ptr)
151 stdcall JetExternalRestoreA(ptr ptr ptr long ptr long long ptr)
152 stdcall JetExternalRestoreW(ptr ptr ptr long ptr long long ptr)
153 stdcall JetFreeBuffer(ptr)
154 stdcall JetGetAttachInfo(ptr long ptr) JetGetAttachInfoA
155 stdcall JetGetAttachInfoA(ptr long ptr)
156 stdcall JetGetAttachInfoInstance(ptr ptr long ptr) JetGetAttachInfoInstanceA
157 stdcall JetGetAttachInfoInstanceA(ptr ptr long ptr)
158 stdcall JetGetAttachInfoInstanceW(ptr ptr long ptr)
159 stdcall JetGetAttachInfoW(ptr long ptr)
160 stdcall JetGetBookmark(ptr ptr ptr long ptr)
161 stdcall JetGetColumnInfo(ptr long str str ptr long long) JetGetColumnInfoA
162 stdcall JetGetColumnInfoA(ptr long str str ptr long long)
163 stdcall JetGetColumnInfoW(ptr long wstr wstr ptr long long)
164 stub JetGetCounter
165 stdcall JetGetCurrentIndex(ptr ptr ptr long) JetGetCurrentIndexA
166 stdcall JetGetCurrentIndexA(ptr ptr ptr long)
167 stdcall JetGetCurrentIndexW(ptr ptr ptr long)
168 stdcall JetGetCursorInfo(ptr ptr ptr long long)
169 stdcall JetGetDatabaseFileInfo(str ptr long long) JetGetDatabaseFileInfoA
170 stdcall JetGetDatabaseFileInfoA(str ptr long long)
171 stdcall JetGetDatabaseFileInfoW(wstr ptr long long)
172 stdcall JetGetDatabaseInfo(ptr long ptr long long) JetGetDatabaseInfoA
173 stdcall JetGetDatabaseInfoA(ptr long ptr long long)
174 stdcall JetGetDatabaseInfoW(ptr long ptr long long)
175 stub JetGetDatabasePages
176 stdcall JetGetErrorInfoW(ptr ptr long long long)
177 stdcall JetGetIndexInfo(ptr long str str ptr long long) JetGetIndexInfoA
178 stdcall JetGetIndexInfoA(ptr long str str ptr long long)
179 stdcall JetGetIndexInfoW(ptr long wstr wstr ptr long long)
180 stdcall JetGetInstanceInfo(ptr ptr) JetGetInstanceInfoA
181 stdcall JetGetInstanceInfoA(ptr ptr)
182 stdcall JetGetInstanceInfoW(ptr ptr)
183 stdcall JetGetInstanceMiscInfo(ptr ptr long long)
184 stdcall JetGetLS(ptr ptr ptr long)
185 stdcall JetGetLock(ptr ptr long)
186 stub JetGetLogFileInfo
187 stub JetGetLogFileInfoA
188 stub JetGetLogFileInfoW
189 stdcall JetGetLogInfo(ptr long ptr) JetGetLogInfoA
190 stdcall JetGetLogInfoA(ptr long ptr)
191 stdcall JetGetLogInfoInstance(ptr ptr long ptr) JetGetLogInfoInstanceA
192 stdcall JetGetLogInfoInstance2(ptr ptr long ptr ptr) JetGetLogInfoInstance2A
193 stdcall JetGetLogInfoInstance2A(ptr ptr long ptr ptr)
194 stdcall JetGetLogInfoInstance2W(ptr ptr long ptr ptr)
195 stdcall JetGetLogInfoInstanceA(ptr ptr long ptr)
196 stdcall JetGetLogInfoInstanceW(ptr ptr long ptr)
197 stdcall JetGetLogInfoW(ptr long ptr)
198 stub JetGetMaxDatabaseSize
199 stdcall JetGetObjectInfo(ptr long long str str ptr long long) JetGetObjectInfoA
200 stdcall JetGetObjectInfoA(ptr long long str str ptr long long)
201 stdcall JetGetObjectInfoW(ptr long long wstr wstr ptr long long)
202 stub JetGetPageInfo
203 stub JetGetPageInfo2
204 stub JetGetRBSFileInfoA
205 stub JetGetRBSFileInfoW
206 stdcall JetGetRecordPosition(ptr ptr ptr long)
207 stdcall JetGetRecordSize(ptr ptr ptr long)
208 stdcall JetGetRecordSize2(ptr ptr ptr long)
209 stub JetGetRecordSize3
210 stub JetGetResourceParam
211 stdcall JetGetSecondaryIndexBookmark(ptr ptr ptr long ptr ptr long ptr long)
212 stub JetGetSessionInfo
213 stdcall JetGetSessionParameter(ptr long ptr long ptr)
214 stdcall JetGetSystemParameter(ptr ptr long ptr ptr long) JetGetSystemParameterA
215 stdcall JetGetSystemParameterA(ptr ptr long ptr ptr long)
216 stdcall JetGetSystemParameterW(ptr ptr long ptr ptr long)
217 stdcall JetGetTableColumnInfo(ptr ptr str ptr long long) JetGetTableColumnInfoA
218 stdcall JetGetTableColumnInfoA(ptr ptr str ptr long long)
219 stdcall JetGetTableColumnInfoW(ptr ptr wstr ptr long long)
220 stdcall JetGetTableIndexInfo(ptr ptr str ptr long long) JetGetTableIndexInfoA
221 stdcall JetGetTableIndexInfoA(ptr ptr str ptr long long)
222 stdcall JetGetTableIndexInfoW(ptr ptr wstr ptr long long)
223 stdcall JetGetTableInfo(ptr ptr ptr long long) JetGetTableInfoA
224 stdcall JetGetTableInfoA(ptr ptr ptr long long)
225 stdcall JetGetTableInfoW(ptr ptr ptr long long)
226 stdcall JetGetThreadStats(ptr long)
227 stdcall JetGetTruncateLogInfoInstance(ptr ptr long ptr) JetGetTruncateLogInfoInstanceA
228 stdcall JetGetTruncateLogInfoInstanceA(ptr ptr long ptr)
229 stdcall JetGetTruncateLogInfoInstanceW(ptr ptr long ptr)
230 stdcall JetGetVersion(ptr ptr)
231 stdcall JetGotoBookmark(ptr ptr ptr long)
232 stdcall JetGotoPosition(ptr ptr ptr)
233 stdcall JetGotoSecondaryIndexBookmark(ptr ptr ptr long ptr long long)
234 stdcall JetGrowDatabase(ptr long long ptr)
235 stdcall JetIdle(ptr long)
236 stdcall JetIndexRecordCount(ptr ptr ptr long)
237 stdcall JetIndexRecordCount2(ptr ptr ptr int64)
238 stdcall JetInit(ptr)
239 stdcall JetInit2(ptr long)
240 stdcall JetInit3(ptr ptr long) JetInit3A
241 stdcall JetInit3A(ptr ptr long)
242 stdcall JetInit3W(ptr ptr long)
243 stub JetInit4
244 stub JetInit4A
245 stub JetInit4W
246 stdcall JetIntersectIndexes(ptr ptr long ptr long)
247 stdcall JetMakeKey(ptr ptr ptr long long)
248 stdcall JetMove(ptr ptr long long)
249 stdcall JetOSSnapshotAbort(ptr long)
250 stdcall JetOSSnapshotEnd(ptr long)
251 stdcall JetOSSnapshotFreeze(ptr ptr ptr long) JetOSSnapshotFreezeA
252 stdcall JetOSSnapshotFreezeA(ptr ptr ptr long)
253 stdcall JetOSSnapshotFreezeW(ptr ptr ptr long)
254 stdcall JetOSSnapshotGetFreezeInfo(ptr ptr ptr long) JetOSSnapshotGetFreezeInfoA
255 stdcall JetOSSnapshotGetFreezeInfoA(ptr ptr ptr long)
256 stdcall JetOSSnapshotGetFreezeInfoW(ptr ptr ptr long)
257 stdcall JetOSSnapshotPrepare(ptr long)
258 stdcall JetOSSnapshotPrepareInstance(ptr ptr long)
259 stdcall JetOSSnapshotThaw(ptr long)
260 stdcall JetOSSnapshotTruncateLog(ptr long)
261 stdcall JetOSSnapshotTruncateLogInstance(ptr ptr long)
262 stub JetOnlinePatchDatabasePage
263 stdcall JetOpenDatabase(ptr str str ptr long) JetOpenDatabaseA
264 stdcall JetOpenDatabaseA(ptr str str ptr long)
265 stdcall JetOpenDatabaseW(ptr wstr wstr ptr long)
266 stdcall JetOpenFile(str ptr ptr ptr) JetOpenFileA
267 stdcall JetOpenFileA(str ptr ptr ptr)
268 stdcall JetOpenFileInstance(ptr str ptr ptr ptr) JetOpenFileInstanceA
269 stdcall JetOpenFileInstanceA(ptr str ptr ptr ptr)
270 stdcall JetOpenFileInstanceW(ptr wstr ptr ptr ptr)
271 stub JetOpenFileSectionInstance
272 stub JetOpenFileSectionInstanceA
273 stub JetOpenFileSectionInstanceW
274 stdcall JetOpenFileW(wstr ptr ptr ptr)
275 stdcall JetOpenTable(ptr long str ptr long long ptr) JetOpenTableA
276 stdcall JetOpenTableA(ptr long str ptr long long ptr)
277 stdcall JetOpenTableW(ptr long wstr ptr long long ptr)
278 stdcall JetOpenTempTable(ptr ptr long long ptr ptr)
279 stdcall JetOpenTempTable2(ptr ptr long long long ptr ptr)
280 stdcall JetOpenTempTable3(ptr ptr long ptr long ptr ptr)
281 stdcall JetOpenTemporaryTable(ptr ptr)
282 stdcall JetOpenTemporaryTable2(ptr ptr)
283 stub JetPatchDatabasePages
284 stub JetPatchDatabasePagesA
285 stub JetPatchDatabasePagesW
286 stub JetPrepareToCommitTransaction
287 stdcall JetPrepareUpdate(ptr ptr long)
288 stub JetPrereadColumnsByReference
289 stub JetPrereadIndexRange
290 stdcall JetPrereadIndexRanges(ptr ptr ptr long ptr ptr long long)
291 stdcall JetPrereadKeys(ptr ptr ptr ptr long ptr long)
292 stub JetPrereadTablesW
293 stub JetRBSCancelRevert
294 stub JetRBSExecuteRevert
295 stub JetRBSPrepareRevert
296 stdcall JetReadFile(ptr ptr long ptr)
297 stdcall JetReadFileInstance(ptr ptr ptr long ptr)
298 stdcall JetRegisterCallback(ptr ptr long ptr ptr ptr)
299 stub JetRemoveLogfileA
300 stub JetRemoveLogfileW
301 stdcall JetRenameColumn(ptr ptr str str long) JetRenameColumnA
302 stdcall JetRenameColumnA(ptr ptr str str long)
303 stdcall JetRenameColumnW(ptr ptr wstr wstr long)
304 stdcall JetRenameTable(ptr long str str) JetRenameTableA
305 stdcall JetRenameTableA(ptr long str str)
306 stdcall JetRenameTableW(ptr long wstr wstr)
307 stub JetResetCounter
308 stdcall JetResetSessionContext(ptr)
309 stdcall JetResetTableSequential(ptr ptr long)
310 stdcall JetResizeDatabase(ptr long long ptr long)
311 stdcall JetRestore(str ptr) JetRestoreA
312 stdcall JetRestore2(str str ptr) JetRestore2A
313 stdcall JetRestore2A(str str ptr)
314 stdcall JetRestore2W(wstr wstr ptr)
315 stdcall JetRestoreA(str ptr)
316 stdcall JetRestoreInstance(ptr str str ptr) JetRestoreInstanceA
317 stdcall JetRestoreInstanceA(ptr str str ptr)
318 stdcall JetRestoreInstanceW(ptr wstr wstr ptr)
319 stdcall JetRestoreW(wstr ptr)
320 stdcall JetRetrieveColumn(ptr ptr long ptr long ptr long ptr)
321 stub JetRetrieveColumnByReference
322 stub JetRetrieveColumnFromRecordStream
323 stdcall JetRetrieveColumns(ptr ptr ptr long)
324 stdcall JetRetrieveKey(ptr ptr ptr long ptr long)
325 stub JetRetrieveTaggedColumnList
326 stdcall JetRollback(ptr long)
327 stdcall JetSeek(ptr ptr long)
328 stdcall JetSetColumn(ptr ptr long ptr long long ptr)
329 stdcall JetSetColumnDefaultValue(ptr long str str ptr long long) JetSetColumnDefaultValueA
330 stdcall JetSetColumnDefaultValueA(ptr long str str ptr long long)
331 stdcall JetSetColumnDefaultValueW(ptr long wstr wstr ptr long long)
332 stdcall JetSetColumns(ptr ptr ptr long)
333 stdcall JetSetCurrentIndex(ptr ptr str) JetSetCurrentIndexA
334 stdcall JetSetCurrentIndex2(ptr ptr str long) JetSetCurrentIndex2A
335 stdcall JetSetCurrentIndex2A(ptr ptr str long)
336 stdcall JetSetCurrentIndex2W(ptr ptr wstr long)
337 stdcall JetSetCurrentIndex3(ptr ptr str long long) JetSetCurrentIndex3A
338 stdcall JetSetCurrentIndex3A(ptr ptr str long long)
339 stdcall JetSetCurrentIndex3W(ptr ptr wstr long long)
340 stdcall JetSetCurrentIndex4(ptr ptr str ptr long long) JetSetCurrentIndex4A
341 stdcall JetSetCurrentIndex4A(ptr ptr str ptr long long)
342 stdcall JetSetCurrentIndex4W(ptr ptr wstr ptr long long)
343 stdcall JetSetCurrentIndexA(ptr ptr str)
344 stdcall JetSetCurrentIndexW(ptr ptr wstr)
345 stdcall JetSetCursorFilter(ptr ptr ptr long long)
346 stdcall JetSetDatabaseSize(ptr str long ptr) JetSetDatabaseSizeA
347 stdcall JetSetDatabaseSizeA(ptr str long ptr)
348 stdcall JetSetDatabaseSizeW(ptr wstr long ptr)
349 stdcall JetSetIndexRange(ptr ptr long)
350 stdcall JetSetLS(ptr ptr ptr long)
351 stub JetSetMaxDatabaseSize
352 stub JetSetResourceParam
353 stdcall JetSetSessionContext(ptr ptr)
354 stdcall JetSetSessionParameter(ptr long ptr long)
355 stdcall JetSetSystemParameter(ptr ptr long ptr str) JetSetSystemParameterA
356 stdcall JetSetSystemParameterA(ptr ptr long ptr str)
357 stdcall JetSetSystemParameterW(ptr ptr long ptr wstr)
358 stub JetSetTableInfo
359 stub JetSetTableInfoA
360 stub JetSetTableInfoW
361 stdcall JetSetTableSequential(ptr ptr long)
362 stub JetSnapshotStart
363 stub JetSnapshotStartA
364 stub JetSnapshotStartW
365 stub JetSnapshotStop
366 stdcall JetStopBackup()
367 stdcall JetStopBackupInstance(ptr)
368 stdcall JetStopService()
369 stdcall JetStopServiceInstance(ptr)
370 stdcall JetStopServiceInstance2(ptr long)
371 stub JetStreamRecords
372 stdcall JetTerm(ptr)
373 stdcall JetTerm2(ptr long)
374 stub JetTestHook
375 stub JetTracing
376 stdcall JetTruncateLog()
377 stdcall JetTruncateLogInstance(ptr)
378 stdcall JetUnregisterCallback(ptr ptr long ptr)
379 stdcall JetUpdate(ptr ptr ptr long ptr)
380 stdcall JetUpdate2(ptr ptr ptr long ptr long)
381 stub JetUpgradeDatabase
382 stub JetUpgradeDatabaseA
383 stub JetUpgradeDatabaseW
384 stub ese
385 stub rgEDBGGlobals
