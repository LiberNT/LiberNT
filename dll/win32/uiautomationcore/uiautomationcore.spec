@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
@ stdcall DockPattern_SetDockPosition(ptr long)
@ stdcall ExpandCollapsePattern_Collapse(ptr)
@ stdcall ExpandCollapsePattern_Expand(ptr)
@ stdcall GridPattern_GetItem(ptr long long ptr)
#@ stub IgnoreLeaksInCurrentlyTrackedMemory
@ stdcall InvokePattern_Invoke(ptr)
@ stdcall ItemContainerPattern_FindItemByProperty(ptr ptr long int64 int64 ptr)
@ stdcall LegacyIAccessiblePattern_DoDefaultAction(ptr)
@ stdcall LegacyIAccessiblePattern_GetIAccessible(ptr ptr)
@ stdcall LegacyIAccessiblePattern_Select(ptr long)
@ stdcall LegacyIAccessiblePattern_SetValue(ptr wstr)
@ stdcall MultipleViewPattern_GetViewName(ptr long ptr)
@ stdcall MultipleViewPattern_SetCurrentView(ptr long)
#@ stub PostTestCheckForLeaks
@ stdcall RangeValuePattern_SetValue(ptr double)
@ stdcall ScrollItemPattern_ScrollIntoView(ptr)
@ stdcall ScrollPattern_Scroll(ptr long long)
@ stdcall ScrollPattern_SetScrollPercent(ptr double double)
@ stdcall SelectionItemPattern_AddToSelection(ptr)
@ stdcall SelectionItemPattern_RemoveFromSelection(ptr)
@ stdcall SelectionItemPattern_Select(ptr)
@ stdcall SynchronizedInputPattern_Cancel(ptr)
@ stdcall SynchronizedInputPattern_StartListening(ptr long)
@ stdcall TextPattern_GetSelection(ptr ptr)
@ stdcall TextPattern_GetVisibleRanges(ptr ptr)
@ stdcall TextPattern_RangeFromChild(ptr ptr ptr)
@ stdcall TextPattern_RangeFromPoint(ptr double double ptr)
@ stdcall TextPattern_get_DocumentRange(ptr ptr)
@ stdcall TextPattern_get_SupportedTextSelection(ptr ptr)
@ stub TextRange_AddToSelection
@ stdcall TextRange_Clone(ptr ptr)
@ stub TextRange_Compare
@ stub TextRange_CompareEndpoints
@ stub TextRange_ExpandToEnclosingUnit
@ stub TextRange_FindAttribute
@ stub TextRange_FindText
@ stub TextRange_GetAttributeValue
@ stub TextRange_GetBoundingRectangles
@ stub TextRange_GetChildren
@ stub TextRange_GetEnclosingElement
@ stdcall TextRange_GetText(ptr long ptr)
@ stub TextRange_Move
@ stub TextRange_MoveEndpointByRange
@ stub TextRange_MoveEndpointByUnit
@ stub TextRange_RemoveFromSelection
@ stub TextRange_ScrollIntoView
@ stub TextRange_Select
@ stdcall TogglePattern_Toggle(ptr)
@ stdcall TransformPattern_Move(ptr double double)
@ stdcall TransformPattern_Resize(ptr double double)
@ stdcall TransformPattern_Rotate(ptr double)
@ stdcall UiaAddEvent(ptr long ptr long ptr long ptr ptr)
@ stdcall UiaClientsAreListening()
@ stdcall UiaDisconnectAllProviders()
@ stdcall UiaDisconnectProvider(ptr)
@ stdcall UiaEventAddWindow(ptr long)
@ stdcall UiaEventRemoveWindow(ptr long)
@ stdcall UiaFind(ptr ptr ptr ptr ptr ptr)
@ stub UiaGetErrorDescription
@ stdcall UiaGetPatternProvider(ptr long ptr)
@ stdcall UiaGetPropertyValue(ptr long ptr)
@ stdcall UiaGetReservedMixedAttributeValue(ptr)
@ stdcall UiaGetReservedNotSupportedValue(ptr)
@ stdcall UiaGetRootNode(ptr)
@ stdcall UiaGetRuntimeId(ptr ptr)
@ stdcall UiaGetUpdatedCache(ptr ptr long ptr ptr ptr)
@ stdcall UiaHPatternObjectFromVariant(ptr ptr)
@ stdcall UiaHTextRangeFromVariant(ptr ptr)
@ stdcall UiaHUiaNodeFromVariant(ptr ptr)
@ stdcall UiaHasServerSideProvider(long)
@ stdcall UiaHostProviderFromHwnd(long ptr)
#@ stub UiaIAccessibleFromProvider
@ stdcall UiaLookupId(long ptr)
@ stdcall UiaNavigate(ptr long ptr ptr ptr ptr)
@ stdcall UiaNodeFromFocus(ptr ptr ptr)
@ stdcall UiaNodeFromHandle(long ptr)
@ stub UiaNodeFromPoint
@ stdcall UiaNodeFromProvider(ptr ptr)
@ stdcall UiaNodeRelease(ptr)
@ stdcall UiaPatternRelease(ptr)
#@ stub UiaProviderForNonClient
@ stdcall UiaProviderFromIAccessible(ptr long long ptr)
@ stdcall UiaRaiseAsyncContentLoadedEvent(ptr long double)
@ stdcall UiaRaiseAutomationEvent(ptr long)
@ stdcall UiaRaiseAutomationPropertyChangedEvent(ptr long int128 int128)
@ stdcall UiaRaiseChangesEvent(ptr long ptr)
@ stdcall UiaRaiseNotificationEvent(ptr long long wstr wstr)
@ stdcall UiaRaiseStructureChangedEvent(ptr long ptr long)
@ stdcall UiaRaiseTextEditTextChangedEvent(ptr long ptr)
@ stdcall UiaRegisterProviderCallback(ptr)
@ stdcall UiaRemoveEvent(ptr)
@ stdcall UiaReturnRawElementProvider(long long long ptr)
@ stub UiaSetFocus
@ stdcall UiaTextRangeRelease(ptr)
#@ stub UpdateErrorLoggingCallback
@ stdcall ValuePattern_SetValue(ptr wstr)
@ stdcall VirtualizedItemPattern_Realize(ptr)
@ stdcall WindowPattern_Close(ptr)
@ stdcall WindowPattern_SetWindowVisualState(ptr long)
@ stdcall WindowPattern_WaitForInputIdle(ptr long ptr)
