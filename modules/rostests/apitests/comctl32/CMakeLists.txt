
list(APPEND SOURCE
    ../include/msgtrace.c
    button.c
    ButtonBoxPlacement.c
    ButtonClickPoint.c
    ButtonIdealFont.c
    ButtonImeContext.c
    ClassModule.c
    ComboCloseSelect.c
    ControlBackground.c
    DialogButtonHeight.c
    DllGetVersion.c
    DSA_DeleteItem.c
    EditCreateNotify.c
    EditImeContext.c
    imagelist.c
    ListViewActivate.c
    ListViewEmptyMarkup.c
    ListViewArrangeScroll.c
    ListViewFirstPaint.c
    ListViewFocusCues.c
    StatusBarHeight.c
    ListViewGroups.c
    ListViewHeaderSync.c
    ListViewHover.c
    ListViewIconLabel.c
    ListViewLabelEdit.c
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
    ScrollBarControl.c
    TabControlKeys.c
    StatusBarResize.c
    SysLinkIdealSize.c
    TaskDialogCloseButton.c
    TaskDialogCopy.c
    TaskDialogExpando.c
    TaskDialogNavigate.c
    TaskDialogFont.c
    TaskDialogTitle.c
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

target_link_libraries(comctl32_apitest wine uuid)
set_module_type(comctl32_apitest win32cui)
add_importlibs(comctl32_apitest uxtheme comctl32 oleacc oleaut32 ole32 imm32 user32 gdi32 version msvcrt kernel32 ntdll)
add_rostests_file(TARGET comctl32_apitest)
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/comctl32v5.manifest")
