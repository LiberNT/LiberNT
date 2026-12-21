@ stub EvtArchiveExportedLog
@ stub EvtCancel
@ stub EvtClearLog
@ stdcall EvtClose(ptr)
@ stdcall EvtCreateBookmark(wstr)
@ stdcall EvtCreateRenderContext(long ptr long)
@ stdcall EvtExportLog(ptr wstr wstr wstr long)
@ stdcall EvtFormatMessage(ptr ptr long long ptr long long ptr ptr)
@ stdcall EvtGetChannelConfigProperty(ptr long long long ptr ptr)
@ stdcall EvtGetEventInfo(ptr long long ptr ptr)
@ stub EvtGetEventMetadataProperty
@ stub EvtGetExtendedStatus
@ stdcall EvtGetLogInfo(ptr long long ptr ptr)
@ stub EvtGetObjectArrayProperty
@ stub EvtGetObjectArraySize
@ stub EvtGetPublisherMetadataProperty
@ stdcall EvtGetQueryInfo(ptr long long ptr ptr)
@ stub EvtIntAssertConfig
@ stub EvtIntCreateBinXMLFromCustomXML
@ stub EvtIntCreateLocalLogfile
@ stub EvtIntGetClassicLogDisplayName
@ stub EvtIntRenderResourceEventTemplate
@ stub EvtIntReportAuthzEventAndSourceAsync
@ stub EvtIntReportEventAndSourceAsync
@ stub EvtIntRetractConfig
@ stub EvtIntSysprepCleanup
@ stub EvtIntWriteXmlEventToLocalLogfile
@ stdcall EvtNext(ptr long ptr long long ptr)
@ stdcall EvtNextChannelPath(ptr long ptr ptr)
@ stub EvtNextEventMetadata
@ stub EvtNextPublisherId
@ stdcall EvtOpenChannelConfig(ptr wstr long)
@ stdcall EvtOpenChannelEnum(ptr long)
@ stub EvtOpenEventMetadataEnum
@ stdcall EvtOpenLog(ptr wstr long)
@ stub EvtOpenPublisherEnum
@ stdcall EvtOpenPublisherMetadata(ptr wstr wstr long long)
@ stdcall EvtOpenSession(long ptr long long)
@ stdcall EvtQuery(ptr wstr wstr long)
@ stdcall EvtRender(ptr ptr long long ptr ptr ptr)
@ stdcall EvtSaveChannelConfig(ptr long)
@ stub EvtSeek
@ stdcall EvtSetChannelConfigProperty(ptr long long ptr)
@ stub EvtSetObjectArrayProperty
@ stdcall EvtSubscribe(ptr ptr wstr wstr ptr ptr ptr long)
@ stub EvtUpdateBookmark
