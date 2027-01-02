#define STANDALONE
#include <apitest.h>

extern void func_AttributeXml(void);
extern void func_CDataText(void);
extern void func_CloneNode(void);
extern void func_DocumentOrigin(void);
extern void func_DocumentSafety(void);
extern void func_ReferenceWhitespace(void);
extern void func_SchemaCategoryRanges(void);
extern void func_SchemaEncoding(void);
extern void func_SchemaHexEscape(void);
extern void func_SchemaLookahead(void);
extern void func_SchemaQName(void);
extern void func_SchemaUtf16Patterns(void);
extern void func_SchemaWordBoundary(void);
extern void func_SelectionRemoveAll(void);
extern void func_StringCompare(void);
extern void func_StylesheetProperties(void);
extern void func_StylesheetScript(void);
extern void func_TextNodeValue(void);
extern void func_XPathId(void);
extern void func_XsltOutput(void);

const struct test winetest_testlist[] =
{
    { "AttributeXml", func_AttributeXml },
    { "CDataText", func_CDataText },
    { "CloneNode", func_CloneNode },
    { "DocumentOrigin", func_DocumentOrigin },
    { "DocumentSafety", func_DocumentSafety },
    { "ReferenceWhitespace", func_ReferenceWhitespace },
    { "SchemaCategoryRanges", func_SchemaCategoryRanges },
    { "SchemaEncoding", func_SchemaEncoding },
    { "SchemaHexEscape", func_SchemaHexEscape },
    { "SchemaLookahead", func_SchemaLookahead },
    { "SchemaQName", func_SchemaQName },
    { "SchemaUtf16Patterns", func_SchemaUtf16Patterns },
    { "SchemaWordBoundary", func_SchemaWordBoundary },
    { "SelectionRemoveAll", func_SelectionRemoveAll },
    { "StringCompare", func_StringCompare },
    { "StylesheetProperties", func_StylesheetProperties },
    { "StylesheetScript", func_StylesheetScript },
    { "TextNodeValue", func_TextNodeValue },
    { "XPathId", func_XPathId },
    { "XsltOutput", func_XsltOutput },
    { 0, 0 }
};
