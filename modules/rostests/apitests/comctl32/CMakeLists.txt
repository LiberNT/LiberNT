
list(APPEND SOURCE
    ../include/msgtrace.c
    AnimateFrameSize.c
    button.c
    ButtonBoxPlacement.c
    ButtonClickPoint.c
    ButtonIdealFont.c
    ButtonImeContext.c
    ButtonThemeHandle.c
    ClassModule.c
    ComboCloseSelect.c
    ComboOpenClick.c
    ComboTextRepaint.c
    ControlBackground.c
    DialogButtonHeight.c
    DllGetVersion.c
    DSA_DeleteItem.c
    EditCreateNotify.c
    EditImeContext.c
    EditMirroring.c
    imagelist.c
    ListBoxScrollTimer.c
    ListViewActivate.c
    ListViewEmptyMarkup.c
    ListViewArrangeScroll.c
    ListViewFirstPaint.c
    ListViewFocusCues.c
    MonthCalGridInfo.c
    StatusBarHeight.c
    ListViewGroupCells.c
    ListViewGroups.c
    ListViewHeaderSync.c
    ListViewHover.c
    ListViewIconLabel.c
    ListViewTextMetrics.c
    ListViewLabelEdit.c
    ListViewRename.c
    ListViewListMode.c
    ListViewRedrawHeader.c
    ListViewSnapToGrid.c
    ListViewMarquee.c
    ListViewWorkAreas.c
    LoadIconWithScaleDown.c
    OwnerDrawButtonCues.c
    propsheet.c
    PropSheetPageFont.c
    PropSheetRecalc.c
    PropSheetTitle.c
    PropSheetWizardInit.c
    RebarColors.c
    RebarRowHeight.c
    RtlReading.c
    ScrollBarControl.c
    TabControlKeys.c
    TabItemExtra.c
    StatusBarResize.c
    SysLinkIdealSize.c
    TaskDialogFont.c
    TaskDialogLink.c
    TaskDialogTitle.c
    TrackbarRangeThumb.c
    TreeViewItemOffset.c
    TreeViewItemRect.c
    TreeViewLabelEdit.c
    testlist.c
    ThemeChangeColors.c
    themestate.c
    toolbar.c
    ToolbarAutoSizeText.c
    ToolbarExtras.c
    ToolbarLayout.c
    tooltip.c)

add_executable(comctl32_apitest
    ${SOURCE}
    comctl32_apitest.rc)

target_link_libraries(comctl32_apitest wine)
set_module_type(comctl32_apitest win32cui)
add_importlibs(comctl32_apitest usp10 uxtheme comctl32 ole32 imm32 user32 gdi32 version msvcrt kernel32 ntdll)
add_rostests_file(TARGET comctl32_apitest)
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/comctl32v5.manifest")
