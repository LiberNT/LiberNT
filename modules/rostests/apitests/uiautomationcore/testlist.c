#define STANDALONE
#include <apitest.h>

extern void func_StringProperties(void);
extern void func_CacheRequest(void);
extern void func_AnnotationPattern(void);

extern void func_StylesPattern(void);

extern void func_ProviderWindowLookup(void);
extern void func_SpreadsheetItemPattern(void);

extern void func_SpreadsheetNamedItem(void);
extern void func_DragDropPatterns(void);
extern void func_TextChildPattern(void);
extern void func_TextPatternNavigation(void);
extern void func_TextPatternCaret(void);
extern void func_TextEditPattern(void);
extern void func_TextEditEvents(void);
extern void func_SelectionContainer(void);
extern void func_TextPatternsRemote(void);
extern void func_SynchronizedInputPattern(void);
extern void func_RuntimeId(void);

const struct test winetest_testlist[] =
{
    { "StringProperties", func_StringProperties },
    { "CacheRequest", func_CacheRequest },
    { "AnnotationPattern", func_AnnotationPattern },
    { "StylesPattern", func_StylesPattern },
    { "ProviderWindowLookup", func_ProviderWindowLookup },
    { "SpreadsheetItemPattern", func_SpreadsheetItemPattern },
    { "SpreadsheetNamedItem", func_SpreadsheetNamedItem },
    { "DragDropPatterns", func_DragDropPatterns },
    { "TextChildPattern", func_TextChildPattern },
    { "TextPatternNavigation", func_TextPatternNavigation },
    { "TextPatternCaret", func_TextPatternCaret },
    { "TextEditPattern", func_TextEditPattern },
    { "TextEditEvents", func_TextEditEvents },
    { "SelectionContainer", func_SelectionContainer },
    { "TextPatternsRemote", func_TextPatternsRemote },
    { "SynchronizedInputPattern", func_SynchronizedInputPattern },
    { "RuntimeId", func_RuntimeId },
    { 0, 0 }
};
