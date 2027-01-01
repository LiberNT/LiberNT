#define STANDALONE
#include <apitest.h>

extern void func_DocumentActivateMe(void);
extern void func_BodyWindowEvents(void);
extern void func_CommentTag(void);
extern void func_ComputedStyle(void);
extern void func_ElementSinks(void);
extern void func_EmptyDocument(void);
extern void func_ScriptMembers(void);
extern void func_ComputedStyleInfo(void);
extern void func_SvgTagName(void);
extern void func_AttributeNameCase(void);
extern void func_AttributeNode(void);
extern void func_DocumentNodeIfaces(void);
extern void func_IframeMessages(void);
extern void func_IframeLocation(void);
extern void func_DetachedDocument(void);
extern void func_FrameLoadOrder(void);
extern void func_FrameObjects(void);
extern void func_FrameOrigin(void);
extern void func_FrameOriginVBScript(void);
extern void func_FrameScriptAddress(void);
extern void func_FrameWindowReads(void);
extern void func_InterfaceCounts(void);
extern void func_NestedScriptTurn(void);
extern void func_ListenerMethods(void);
extern void func_PageResources(void);
extern void func_PageStructure(void);
extern void func_ScriptTypes(void);
extern void func_ScriptTimeLimit(void);
extern void func_WindowMembers(void);
extern void func_DocumentAggregation(void);
extern void func_DocumentBeforeUnload(void);
extern void func_DocumentBindCallback(void);
extern void func_DocumentCaller(void);
extern void func_DocumentCommands(void);
extern void func_DocumentEventsTail(void);
extern void func_DocumentContainerLock(void);
extern void func_DocumentCreate(void);
extern void func_DocumentControl(void);
extern void func_DocumentDispatchEx(void);
extern void func_DocumentInPlaceObject(void);
extern void func_DocumentNavigateUrl(void);
extern void func_DocumentOleObject(void);
extern void func_DocumentRefresh(void);
extern void func_DocumentSave(void);
extern void func_DocumentFieldFocus(void);
extern void func_DocumentFormFields(void);
extern void func_DocumentTextareaScroll(void);
extern void func_DocumentTextSmoothing(void);
extern void func_DocumentView(void);
extern void func_DocumentModeRules(void);
extern void func_DocumentModeLiteral(void);
extern void func_DocumentPartialLoad(void);
extern void func_FieldCover(void);
extern void func_HostCallDownload(void);
extern void func_DocumentPersistMoniker(void);
extern void func_DocumentScriptState(void);
extern void func_DocumentInitNewEvents(void);
extern void func_DocumentLoadWake(void);
extern void func_DocumentMhtml(void);
extern void func_DocumentStreamRead(void);
extern void func_DocumentUnloaded(void);
extern void func_DocumentUnloadOrder(void);
extern void func_DocumentUnloadView(void);
extern void func_DocumentElements(void);
extern void func_DocumentExternal(void);
extern void func_DocumentFactoryNavigate(void);
extern void func_DocumentHandlers(void);
extern void func_DocumentIndirectEval(void);
extern void func_DocumentFileFolders(void);
extern void func_DocumentFileStyle(void);
extern void func_DocumentResourceScript(void);
extern void func_DocumentDeferredScript(void);
extern void func_DocumentEncodedResource(void);
extern void func_DocumentPageOverflow(void);
extern void func_DocumentImageLoad(void);
extern void func_DocumentLoad(void);
extern void func_DocumentMembers(void);
extern void func_DocumentScript(void);
extern void func_DocumentSelectorAlias(void);
extern void func_DocumentUrlObject(void);
extern void func_DocumentTokenList(void);
extern void func_DocumentAnimationSelector(void);
extern void func_DocumentChildRemoval(void);
extern void func_DocumentParserBody(void);
extern void func_DocumentReadySource(void);
extern void func_DocumentScriptError(void);
extern void func_DocumentBodyColor(void);
extern void func_DocumentLoadScroll(void);
extern void func_DocumentScrollRender(void);
extern void func_DocumentForeignObject(void);
extern void func_DocumentFrameReentry(void);
extern void func_FrameSourceReentry(void);
extern void func_DocumentTimers(void);
extern void func_DocumentWindowExtras(void);
extern void func_DocumentXmlMime(void);
extern void func_DocumentWrite(void);
extern void func_HostCallFlags(void);
extern void func_HTMLAttributeCollection(void);
extern void func_HTMLStyleSheetImports(void);
extern void func_HTMLTableElement(void);
extern void func_HTMLDocumentControlHost(void);
extern void func_HTMLDocumentDom(void);
extern void func_HTMLDocumentEmbed(void);
extern void func_HTMLDocumentEvents(void);
extern void func_HTMLDocumentExternalObjects(void);
extern void func_HTMLDocumentInterfaces(void);
extern void func_HTMLDocumentReentry(void);
extern void func_WebBrowserEmbed(void);
extern void func_StorageEvent(void);
extern void func_StylesheetRelation(void);
extern void func_TextareaInForm(void);
extern void func_ViewAhead(void);
extern void func_ViewBinary(void);
extern void func_ViewErrors(void);
extern void func_ViewFontReady(void);
extern void func_ViewFonts(void);
extern void func_ViewObservers(void);
extern void func_ViewOrigins(void);
extern void func_ViewParallel(void);
extern void func_ViewRepaint(void);
extern void func_ViewReply(void);
extern void func_ViewScripts(void);
extern void func_ViewStream(void);
extern void func_ViewWidth(void);
extern void func_XMLHttpRequestSync(void);

const struct test winetest_testlist[] =
{
    { "DocumentActivateMe", func_DocumentActivateMe },
    { "BodyWindowEvents", func_BodyWindowEvents },
    { "CommentTag", func_CommentTag },
    { "ComputedStyle", func_ComputedStyle },
    { "ElementSinks", func_ElementSinks },
    { "EmptyDocument", func_EmptyDocument },
    { "ScriptMembers", func_ScriptMembers },
    { "ComputedStyleInfo", func_ComputedStyleInfo },
    { "SvgTagName", func_SvgTagName },
    { "AttributeNameCase", func_AttributeNameCase },
    { "AttributeNode", func_AttributeNode },
    { "DocumentNodeIfaces", func_DocumentNodeIfaces },
    { "IframeMessages", func_IframeMessages },
    { "IframeLocation", func_IframeLocation },
    { "DetachedDocument", func_DetachedDocument },
    { "FrameLoadOrder", func_FrameLoadOrder },
    { "FrameObjects", func_FrameObjects },
    { "FrameOrigin", func_FrameOrigin },
    { "FrameOriginVBScript", func_FrameOriginVBScript },
    { "FrameScriptAddress", func_FrameScriptAddress },
    { "FrameWindowReads", func_FrameWindowReads },
    { "InterfaceCounts", func_InterfaceCounts },
    { "NestedScriptTurn", func_NestedScriptTurn },
    { "ListenerMethods", func_ListenerMethods },
    { "PageResources", func_PageResources },
    { "PageStructure", func_PageStructure },
    { "ScriptTypes", func_ScriptTypes },
    { "ScriptTimeLimit", func_ScriptTimeLimit },
    { "WindowMembers", func_WindowMembers },
    { "DocumentAggregation", func_DocumentAggregation },
    { "DocumentBeforeUnload", func_DocumentBeforeUnload },
    { "DocumentBindCallback", func_DocumentBindCallback },
    { "DocumentCaller", func_DocumentCaller },
    { "DocumentCommands", func_DocumentCommands },
    { "DocumentEventsTail", func_DocumentEventsTail },
    { "DocumentContainerLock", func_DocumentContainerLock },
    { "DocumentCreate", func_DocumentCreate },
    { "DocumentControl", func_DocumentControl },
    { "DocumentDispatchEx", func_DocumentDispatchEx },
    { "DocumentInPlaceObject", func_DocumentInPlaceObject },
    { "DocumentNavigateUrl", func_DocumentNavigateUrl },
    { "DocumentOleObject", func_DocumentOleObject },
    { "DocumentRefresh", func_DocumentRefresh },
    { "DocumentSave", func_DocumentSave },
    { "DocumentFieldFocus", func_DocumentFieldFocus },
    { "DocumentFormFields", func_DocumentFormFields },
    { "DocumentTextareaScroll", func_DocumentTextareaScroll },
    { "DocumentTextSmoothing", func_DocumentTextSmoothing },
    { "DocumentView", func_DocumentView },
    { "DocumentModeRules", func_DocumentModeRules },
    { "DocumentModeLiteral", func_DocumentModeLiteral },
    { "DocumentPartialLoad", func_DocumentPartialLoad },
    { "FieldCover", func_FieldCover },
    { "HostCallDownload", func_HostCallDownload },
    { "DocumentPersistMoniker", func_DocumentPersistMoniker },
    { "DocumentScriptState", func_DocumentScriptState },
    { "DocumentInitNewEvents", func_DocumentInitNewEvents },
    { "DocumentLoadWake", func_DocumentLoadWake },
    { "DocumentMhtml", func_DocumentMhtml },
    { "DocumentStreamRead", func_DocumentStreamRead },
    { "DocumentUnloaded", func_DocumentUnloaded },
    { "DocumentUnloadOrder", func_DocumentUnloadOrder },
    { "DocumentUnloadView", func_DocumentUnloadView },
    { "DocumentElements", func_DocumentElements },
    { "DocumentExternal", func_DocumentExternal },
    { "DocumentFactoryNavigate", func_DocumentFactoryNavigate },
    { "DocumentHandlers", func_DocumentHandlers },
    { "DocumentIndirectEval", func_DocumentIndirectEval },
    { "DocumentFileFolders", func_DocumentFileFolders },
    { "DocumentFileStyle", func_DocumentFileStyle },
    { "DocumentResourceScript", func_DocumentResourceScript },
    { "DocumentDeferredScript", func_DocumentDeferredScript },
    { "DocumentEncodedResource", func_DocumentEncodedResource },
    { "DocumentPageOverflow", func_DocumentPageOverflow },
    { "DocumentImageLoad", func_DocumentImageLoad },
    { "DocumentLoad", func_DocumentLoad },
    { "DocumentMembers", func_DocumentMembers },
    { "DocumentScript", func_DocumentScript },
    { "DocumentSelectorAlias", func_DocumentSelectorAlias },
    { "DocumentUrlObject", func_DocumentUrlObject },
    { "DocumentTokenList", func_DocumentTokenList },
    { "DocumentAnimationSelector", func_DocumentAnimationSelector },
    { "DocumentChildRemoval", func_DocumentChildRemoval },
    { "DocumentParserBody", func_DocumentParserBody },
    { "DocumentReadySource", func_DocumentReadySource },
    { "DocumentScriptError", func_DocumentScriptError },
    { "DocumentBodyColor", func_DocumentBodyColor },
    { "DocumentLoadScroll", func_DocumentLoadScroll },
    { "DocumentScrollRender", func_DocumentScrollRender },
    { "DocumentForeignObject", func_DocumentForeignObject },
    { "DocumentFrameReentry", func_DocumentFrameReentry },
    { "FrameSourceReentry", func_FrameSourceReentry },
    { "DocumentTimers", func_DocumentTimers },
    { "DocumentWindowExtras", func_DocumentWindowExtras },
    { "DocumentXmlMime", func_DocumentXmlMime },
    { "DocumentWrite", func_DocumentWrite },
    { "HostCallFlags", func_HostCallFlags },
    { "HTMLAttributeCollection", func_HTMLAttributeCollection },
    { "HTMLStyleSheetImports", func_HTMLStyleSheetImports },
    { "HTMLTableElement", func_HTMLTableElement },
    { "HTMLDocumentControlHost", func_HTMLDocumentControlHost },
    { "HTMLDocumentDom", func_HTMLDocumentDom },
    { "HTMLDocumentEmbed", func_HTMLDocumentEmbed },
    { "HTMLDocumentEvents", func_HTMLDocumentEvents },
    { "HTMLDocumentExternalObjects", func_HTMLDocumentExternalObjects },
    { "HTMLDocumentInterfaces", func_HTMLDocumentInterfaces },
    { "HTMLDocumentReentry", func_HTMLDocumentReentry },
    { "WebBrowserEmbed", func_WebBrowserEmbed },
    { "StorageEvent", func_StorageEvent },
    { "StylesheetRelation", func_StylesheetRelation },
    { "TextareaInForm", func_TextareaInForm },
    { "ViewAhead", func_ViewAhead },
    { "ViewBinary", func_ViewBinary },
    { "ViewErrors", func_ViewErrors },
    { "ViewFontReady", func_ViewFontReady },
    { "ViewFonts", func_ViewFonts },
    { "ViewObservers", func_ViewObservers },
    { "ViewOrigins", func_ViewOrigins },
    { "ViewParallel", func_ViewParallel },
    { "ViewRepaint", func_ViewRepaint },
    { "ViewReply", func_ViewReply },
    { "ViewScripts", func_ViewScripts },
    { "ViewStream", func_ViewStream },
    { "ViewWidth", func_ViewWidth },
    { "XMLHttpRequestSync", func_XMLHttpRequestSync },
    { 0, 0 }
};
