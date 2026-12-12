/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how Windows.Data.Xml.Dom.XmlDocument serializes attribute values
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Data_Xml_Dom
#include <windows.data.xml.dom.h>

static void
CheckNodeXml(
    _In_ const char *Label,
    _In_ IUnknown *Node,
    _In_ const WCHAR *Expected)
{
    IXmlNodeSerializer *Serializer;
    HSTRING Xml = NULL;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Node, &IID_IXmlNodeSerializer, (void **)&Serializer);
    ok(hr == S_OK, "%s: IXmlNodeSerializer query failed, hr %#lx\n", Label, hr);
    if (FAILED(hr))
        return;
    hr = IXmlNodeSerializer_GetXml(Serializer, &Xml);
    ok(hr == S_OK, "%s: GetXml failed, hr %#lx\n", Label, hr);
    if (SUCCEEDED(hr))
    {
        ok(!wcscmp(WindowsGetStringRawBuffer(Xml, NULL), Expected), "%s: got %ls\n", Label,
           WindowsGetStringRawBuffer(Xml, NULL));
        WindowsDeleteString(Xml);
    }
    IXmlNodeSerializer_Release(Serializer);
}

static void
SetAndCheckAttribute(
    _In_ IXmlElement *Element,
    _In_ const WCHAR *Name,
    _In_ const WCHAR *Value)
{
    HSTRING HName = CreateHString(Name), HValue = CreateHString(Value), Back = NULL;
    HRESULT hr;

    hr = IXmlElement_SetAttribute(Element, HName, HValue);
    ok(hr == S_OK, "SetAttribute(%ls) failed, hr %#lx\n", Name, hr);
    hr = IXmlElement_GetAttribute(Element, HName, &Back);
    ok(hr == S_OK, "GetAttribute(%ls) failed, hr %#lx\n", Name, hr);
    if (SUCCEEDED(hr))
    {
        ok(!wcscmp(WindowsGetStringRawBuffer(Back, NULL), Value), "GetAttribute(%ls) did not return the value set\n", Name);
        WindowsDeleteString(Back);
    }
    WindowsDeleteString(HName);
    WindowsDeleteString(HValue);
}

START_TEST(XmlDocument)
{
    static const WCHAR Source[] = L"<toast a=\"x&#10;y&#9;z&#13;w\"><text>l1\nl2</text></toast>";
    IXmlDocumentIO *DocumentIO = NULL;
    IXmlDocument *Document = NULL;
    IXmlElement *Root = NULL;
    IInspectable *Instance;
    HSTRING Class, Text;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(hr == S_OK || hr == S_FALSE, "RoInitialize failed, hr %#lx\n", hr);

    Class = CreateHString(RuntimeClass_Windows_Data_Xml_Dom_XmlDocument);
    hr = RoActivateInstance(Class, &Instance);
    WindowsDeleteString(Class);
    ok(hr == S_OK, "XmlDocument activation failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    IInspectable_QueryInterface(Instance, &IID_IXmlDocument, (void **)&Document);
    IInspectable_QueryInterface(Instance, &IID_IXmlDocumentIO, (void **)&DocumentIO);
    IInspectable_Release(Instance);
    ok(Document != NULL && DocumentIO != NULL, "XmlDocument interfaces missing\n");
    if (Document == NULL || DocumentIO == NULL)
        return;

    Text = CreateHString(Source);
    hr = IXmlDocumentIO_LoadXml(DocumentIO, Text);
    WindowsDeleteString(Text);
    ok(hr == S_OK, "LoadXml failed, hr %#lx\n", hr);

    /* Line feed, tab and carriage return in an attribute value are written as character references */
    CheckNodeXml("loaded", (IUnknown *)Document,
                 L"<toast a=\"x&#xA;y&#x9;z&#xD;w\"><text>l1\r\nl2</text></toast>");

    hr = IXmlDocument_get_DocumentElement(Document, &Root);
    ok(hr == S_OK && Root != NULL, "get_DocumentElement failed, hr %#lx\n", hr);
    if (Root != NULL)
    {
        SetAndCheckAttribute(Root, L"launch", L"k1\nv1\naction\n{\"a\":\"\"}");
        SetAndCheckAttribute(Root, L"b", L"t\tr\rq\"s'l<g>a&");
        SetAndCheckAttribute(Root, L"c", L"crlf\r\nend");
        CheckNodeXml("document", (IUnknown *)Document,
                     L"<toast a=\"x&#xA;y&#x9;z&#xD;w\" launch=\"k1&#xA;v1&#xA;action&#xA;{&quot;a&quot;:&quot;&quot;}\" "
                     L"b=\"t&#x9;r&#xD;q&quot;s'l&lt;g&gt;a&amp;\" c=\"crlf&#xD;&#xA;end\"><text>l1\r\nl2</text></toast>");
        CheckNodeXml("element", (IUnknown *)Root,
                     L"<toast a=\"x&#xA;y&#x9;z&#xD;w\" launch=\"k1&#xA;v1&#xA;action&#xA;{&quot;a&quot;:&quot;&quot;}\" "
                     L"b=\"t&#x9;r&#xD;q&quot;s'l&lt;g&gt;a&amp;\" c=\"crlf&#xD;&#xA;end\"><text>l1\r\nl2</text></toast>");
        IXmlElement_Release(Root);
    }

    IXmlDocumentIO_Release(DocumentIO);
    IXmlDocument_Release(Document);
    RoUninitialize();
}
