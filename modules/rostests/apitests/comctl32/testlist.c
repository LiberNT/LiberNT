#define STANDALONE
#include <apitest.h>

extern void func_EditMirroring(void);
extern void func_AnimateFrameSize(void);
extern void func_buttonv6(void);
extern void func_DllGetVersion(void);
extern void func_DSA_DeleteItem(void);
extern void func_ButtonBoxPlacement(void);
extern void func_ButtonClickPoint(void);
extern void func_ClassModule(void);
extern void func_ComboCloseSelect(void);
extern void func_ComboOpenClick(void);
extern void func_ComboTextRepaint(void);
extern void func_ControlBackground(void);
extern void func_EditCreateNotify(void);
extern void func_ButtonImeContext(void);
extern void func_ButtonThemeHandle(void);
extern void func_EditImeContext(void);
extern void func_ImageListApi(void);
extern void func_ImageListOverlay(void);
extern void func_ImageListResize(void);
extern void func_ImageListResizeEdges(void);
extern void func_ImageListStatistics(void);
extern void func_ListBoxScrollTimer(void);
extern void func_ListViewActivate(void);
extern void func_ListViewEmptyMarkup(void);
extern void func_ListViewArrangeScroll(void);
extern void func_ListViewFirstPaint(void);
extern void func_ListViewFocusCues(void);
extern void func_MonthCalGridInfo(void);
extern void func_StatusBarHeight(void);
extern void func_ListViewGroupCells(void);
extern void func_ListViewGroups(void);
extern void func_ListViewGroupOrder(void);
extern void func_ListViewHeaderSync(void);
extern void func_ListViewHover(void);
extern void func_ListViewIconLabel(void);
extern void func_ListViewTextMetrics(void);
extern void func_ListViewLabelEdit(void);
extern void func_ListViewRename(void);
extern void func_ListViewListMode(void);
extern void func_ListViewRedrawHeader(void);
extern void func_ListViewSnapToGrid(void);
extern void func_ListViewTileColumns(void);
extern void func_ListViewTileViewSettings(void);
extern void func_ListViewFixedTileLayout(void);
extern void func_ListViewTilePaint(void);
extern void func_ListViewMarquee(void);
extern void func_ListViewWorkAreas(void);
extern void func_LoadIconWithScaleDown(void);
extern void func_OwnerDrawButtonCues(void);
extern void func_propsheetv6(void);
extern void func_PropSheetPageFont(void);
extern void func_PropSheetRecalc(void);
extern void func_PropSheetTitle(void);
extern void func_PropSheetWizardInit(void);
extern void func_RebarColors(void);
extern void func_RebarRowHeight(void);
extern void func_RtlReading(void);
extern void func_ScrollBarControl(void);
extern void func_TabControlKeys(void);
extern void func_TabItemExtra(void);
extern void func_StatusBarResize(void);
extern void func_SysLinkIdealSize(void);
extern void func_ButtonIdealFont(void);
extern void func_DialogButtonHeight(void);
extern void func_TaskDialogFont(void);
extern void func_TaskDialogLink(void);
extern void func_TaskDialogTitle(void);
extern void func_TrackbarRangeThumb(void);
extern void func_TreeViewItemOffset(void);
extern void func_TreeViewItemRect(void);
extern void func_TreeViewLabelEdit(void);
extern void func_ThemeChangeColors(void);
extern void func_ToolbarAutoSizeText(void);
extern void func_themestate(void);
extern void func_toolbarv6(void);
extern void func_ToolbarExtras(void);
extern void func_ToolbarLayout(void);
extern void func_ToolbarMixedButtons(void);
extern void func_tooltipv6(void);

const struct test winetest_testlist[] =
{
    { "AnimateFrameSize", func_AnimateFrameSize },
    { "EditMirroring", func_EditMirroring },
    { "buttonv6", func_buttonv6 },
    { "DllGetVersion", func_DllGetVersion },
    { "DSA_DeleteItem", func_DSA_DeleteItem },
    { "ButtonBoxPlacement", func_ButtonBoxPlacement },
    { "ButtonClickPoint", func_ButtonClickPoint },
    { "ClassModule", func_ClassModule },
    { "ComboCloseSelect", func_ComboCloseSelect },
    { "ComboOpenClick", func_ComboOpenClick },
    { "ComboTextRepaint", func_ComboTextRepaint },
    { "ControlBackground", func_ControlBackground },
    { "EditCreateNotify", func_EditCreateNotify },
    { "ButtonImeContext", func_ButtonImeContext },
    { "ButtonThemeHandle", func_ButtonThemeHandle },
    { "EditImeContext", func_EditImeContext },
    { "ImageListApi", func_ImageListApi },
    { "ImageListOverlay", func_ImageListOverlay },
    { "ImageListResize", func_ImageListResize },
    { "ImageListResizeEdges", func_ImageListResizeEdges },
    { "ImageListStatistics", func_ImageListStatistics },
    { "ListBoxScrollTimer", func_ListBoxScrollTimer },
    { "ListViewActivate", func_ListViewActivate },
    { "ListViewEmptyMarkup", func_ListViewEmptyMarkup },
    { "ListViewArrangeScroll", func_ListViewArrangeScroll },
    { "ListViewFirstPaint", func_ListViewFirstPaint },
    { "ListViewFocusCues", func_ListViewFocusCues },
    { "MonthCalGridInfo", func_MonthCalGridInfo },
    { "StatusBarHeight", func_StatusBarHeight },
    { "ListViewGroupCells", func_ListViewGroupCells },
    { "ListViewGroups", func_ListViewGroups },
    { "ListViewGroupOrder", func_ListViewGroupOrder },
    { "ListViewHeaderSync", func_ListViewHeaderSync },
    { "ListViewHover", func_ListViewHover },
    { "ListViewIconLabel", func_ListViewIconLabel },
    { "ListViewTextMetrics", func_ListViewTextMetrics },
    { "ListViewLabelEdit", func_ListViewLabelEdit },
    { "ListViewRename", func_ListViewRename },
    { "ListViewListMode", func_ListViewListMode },
    { "ListViewRedrawHeader", func_ListViewRedrawHeader },
    { "ListViewSnapToGrid", func_ListViewSnapToGrid },
    { "ListViewTileColumns", func_ListViewTileColumns },
    { "ListViewTileViewSettings", func_ListViewTileViewSettings },
    { "ListViewFixedTileLayout", func_ListViewFixedTileLayout },
    { "ListViewTilePaint", func_ListViewTilePaint },
    { "ListViewMarquee", func_ListViewMarquee },
    { "ListViewWorkAreas", func_ListViewWorkAreas },
    { "LoadIconWithScaleDown", func_LoadIconWithScaleDown },
    { "OwnerDrawButtonCues", func_OwnerDrawButtonCues },
    { "propsheetv6", func_propsheetv6 },
    { "PropSheetPageFont", func_PropSheetPageFont },
    { "PropSheetRecalc", func_PropSheetRecalc },
    { "PropSheetTitle", func_PropSheetTitle },
    { "PropSheetWizardInit", func_PropSheetWizardInit },
    { "RebarColors", func_RebarColors },
    { "RebarRowHeight", func_RebarRowHeight },
    { "RtlReading", func_RtlReading },
    { "ScrollBarControl", func_ScrollBarControl },
    { "TabControlKeys", func_TabControlKeys },
    { "TabItemExtra", func_TabItemExtra },
    { "StatusBarResize", func_StatusBarResize },
    { "SysLinkIdealSize", func_SysLinkIdealSize },
    { "ButtonIdealFont", func_ButtonIdealFont },
    { "DialogButtonHeight", func_DialogButtonHeight },
    { "TaskDialogFont", func_TaskDialogFont },
    { "TaskDialogLink", func_TaskDialogLink },
    { "TaskDialogTitle", func_TaskDialogTitle },
    { "TrackbarRangeThumb", func_TrackbarRangeThumb },
    { "TreeViewItemOffset", func_TreeViewItemOffset },
    { "TreeViewItemRect", func_TreeViewItemRect },
    { "TreeViewLabelEdit", func_TreeViewLabelEdit },
    { "ThemeChangeColors", func_ThemeChangeColors },
    { "ToolbarAutoSizeText", func_ToolbarAutoSizeText },
    { "themestate", func_themestate },
    { "toolbarv6", func_toolbarv6 },
    { "ToolbarExtras", func_ToolbarExtras },
    { "ToolbarLayout", func_ToolbarLayout },
    { "ToolbarMixedButtons", func_ToolbarMixedButtons },
    { "tooltipv6", func_tooltipv6 },
    { 0, 0 }
};
