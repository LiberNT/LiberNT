
list(APPEND SOURCE
    BodyWindowEvents.c
    CommentTag.c
    ComputedStyle.c
    EmptyDocument.c
    ScriptMembers.c
    ComputedStyleInfo.c
    SvgTagName.c
    AttributeNameCase.c
    AttributeNode.c
    DocumentNodeIfaces.c
    IframeMessages.c
    IframeLocation.c
    DetachedDocument.c
    FrameLoadOrder.c
    FrameObjects.c
    FrameOrigin.c
    FrameWindowReads.c
    InterfaceCounts.c
    NestedScriptTurn.c
    ListenerMethods.c
    PageResources.c
    PageStructure.c
    ScriptTypes.c
    ScriptTimeLimit.c
    WindowMembers.c
    DocumentCaller.c
    DocumentCommands.c
    DocumentEventsTail.c
    DocumentFactoryNavigate.c
    DocumentHandlers.c
    DocumentIndirectEval.c
    DocumentMembers.c
    DocumentModeRules.c
    DocumentModeLiteral.c
    DocumentOle.c
    DocumentPartialLoad.c
    DocumentPersist.c
    DocumentScriptState.c
    DocumentSite.c
    DocumentWindowExtras.c
    DocumentXmlMime.c
    ElementSinks.c
    Embed.cpp
    FieldCover.c
    HostCallDownload.c
    HostCallFlags.c
    HTMLAttributeCollection.c
    HTMLTableElement.c
    HTMLDocument.c
    HTMLStyleSheetImports.c
    StorageEvent.c
    StylesheetRelation.c
    TextareaInForm.c
    ViewAhead.c
    ViewBinary.c
    ViewErrors.c
    ViewFontReady.c
    ViewFonts.c
    ViewObservers.c
    ViewOrigins.c
    ViewParallel.c
    ViewRepaint.c
    ViewReply.c
    ViewScripts.c
    ViewStream.c
    ViewWidth.c
    XMLHttpRequestSync.c
    testlist.c)

add_executable(mshtml_apitest ${SOURCE} PageScript.rc)
set_module_type(mshtml_apitest win32cui)
target_link_libraries(mshtml_apitest ${PSEH_LIB} uuid)
add_importlibs(mshtml_apitest hlink shlwapi urlmon wininet ws2_32 oleaut32 ole32 user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET mshtml_apitest)
