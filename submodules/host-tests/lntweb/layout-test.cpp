/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Web view page layout host test
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include <litehtml.h>
#include "pagestyle.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <iterator>

static int Failures;

class TestContainer : public litehtml::document_container
{
public:
    std::string Fills;
    std::vector<float> Opacities;
    std::string Masks;

    void push_mask(litehtml::uint_ptr, const std::vector<litehtml::mask_layer> &Layers) override
    {
        for (const auto &Layer : Layers)
            Masks += Layer.source.url + (Layer.repeat == litehtml::background_repeat_no_repeat ? " once;" : ";");
    }
    litehtml::uint_ptr create_font(const litehtml::font_description &, const litehtml::document *,
                                   litehtml::font_metrics *Metrics) override
    {
        Metrics->font_size = 16;
        Metrics->height = 20;
        Metrics->ascent = 15;
        Metrics->descent = 5;
        Metrics->x_height = 8;
        Metrics->ch_width = 10;
        Metrics->draw_spaces = false;
        return 1;
    }
    void delete_font(litehtml::uint_ptr) override {}
    litehtml::pixel_t text_width(const char *Text, litehtml::uint_ptr) override
    {
        return (litehtml::pixel_t)(10 * (int)strlen(Text));
    }
    void draw_text(litehtml::uint_ptr, const char *, const litehtml::draw_text_opt &) override {}
    litehtml::pixel_t pt_to_px(float Points) const override { return (litehtml::pixel_t)(Points * 96 / 72); }
    litehtml::pixel_t get_default_font_size() const override { return 16; }
    const char *get_default_font_name() const override { return "Test"; }
    void draw_list_marker(litehtml::uint_ptr, const litehtml::list_marker &, const litehtml::clipping *) override {}
    litehtml::uint_ptr load_image(const std::string &, const std::string &, bool) override { return 1; }
    void get_image_size(litehtml::uint_ptr, litehtml::size &Size) override
    {
        Size.width = 100;
        Size.height = 30;
    }
    void draw_image(litehtml::uint_ptr, const litehtml::background_layer &, litehtml::uint_ptr,
                    const litehtml::clipping *) override {}
    void draw_solid_fill(litehtml::uint_ptr, const litehtml::background_layer &Layer,
                         const litehtml::web_color &Color, const litehtml::clipping *) override
    {
        char Text[128];
        int Alpha = (int)(Color.alpha * (Opacities.empty() ? 1 : Opacities.back()));

        if (Alpha == 0)
            return;
        snprintf(Text, sizeof(Text), "%d,%d %dx%d #%02x%02x%02x%02x;", (int)Layer.border_box.x, (int)Layer.border_box.y,
                 (int)Layer.border_box.width, (int)Layer.border_box.height, Color.red, Color.green, Color.blue,
                 Alpha);
        Fills += Text;
    }
    void draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer &,
                              const litehtml::background_layer::linear_gradient &, const litehtml::clipping *) override {}
    void draw_radial_gradient(litehtml::uint_ptr, const litehtml::background_layer &,
                              const litehtml::background_layer::radial_gradient &, const litehtml::clipping *) override {}
    void draw_conic_gradient(litehtml::uint_ptr, const litehtml::background_layer &,
                             const litehtml::background_layer::conic_gradient &, const litehtml::clipping *) override {}
    void draw_borders(litehtml::uint_ptr, const litehtml::borders &, const litehtml::position &, bool,
                      const litehtml::clipping *) override {}
    void draw_combobox_marker(litehtml::uint_ptr, const litehtml::position &, const litehtml::web_color &,
                              const litehtml::clipping *) override {}
    void draw_checkbox_marker(litehtml::uint_ptr, const litehtml::position &, const litehtml::web_color &,
                              const litehtml::clipping *) override {}
    void set_caption(const char *) override {}
    void set_base_url(const char *) override {}
    void link(const std::shared_ptr<litehtml::document> &, const litehtml::element::ptr &) override {}
    void on_anchor_click(const char *, const litehtml::element::ptr &) override {}
    void on_mouse_event(const litehtml::element::ptr &, litehtml::mouse_event) override {}
    void set_cursor(const char *) override {}
    void transform_text(std::string &, litehtml::text_transform) override {}
    void import_css(std::string &, const std::string &, std::string &) override {}
    void push_opacity(litehtml::uint_ptr, float Opacity) override
    {
        Opacities.push_back(Opacities.empty() ? Opacity : Opacities.back() * Opacity);
    }
    void pop_opacity(litehtml::uint_ptr) override { Opacities.pop_back(); }
    void get_viewport(litehtml::position &Viewport) const override { Viewport = {0, 0, 1000, 600}; }
    litehtml::element::ptr create_element(const char *, const litehtml::string_map &,
                                          const std::shared_ptr<litehtml::document> &) override { return nullptr; }
    void get_media_features(litehtml::media_features &Media) const override
    {
        Media.type = litehtml::media_type_screen;
        Media.width = Media.device_width = 1000;
        Media.height = Media.device_height = 600;
        Media.color = 8;
        Media.resolution = 96;
    }
    void get_language(std::string &Language, std::string &) const override { Language = "en"; }
};

static litehtml::document::ptr
Load(TestContainer &Container, const std::string &Html)
{
    litehtml::document::ptr Document = litehtml::document::createFromString(Html, &Container,
                                                                              std::string(litehtml::master_css) + LNTWEB_PAGE_CSS);

    if (Document)
        Document->render(1000);
    return Document;
}

static void
Expect(const litehtml::document::ptr &Document, const char *Selector, int X, int Y, int Width, int Height, int Line)
{
    litehtml::element::ptr Element = Document ? Document->root()->select_one(Selector) : nullptr;
    litehtml::position Box;

    if (Element)
        Box = Element->get_placement();
    if (!Element || (X >= 0 && (int)Box.x != X) || (Y >= 0 && (int)Box.y != Y) || (Width >= 0 && (int)Box.width != Width) ||
        (Height >= 0 && (int)Box.height != Height))
    {
        printf("line %d: %s is at %d,%d %dx%d, expected %d,%d %dx%d\n", Line, Selector, (int)Box.x, (int)Box.y,
               (int)Box.width, (int)Box.height, X, Y, Width, Height);
        Failures++;
    }
}

#define EXPECT(Selector, X, Y, Width, Height) Expect(Document, Selector, X, Y, Width, Height, __LINE__)
#define PAGE(Body) "<!DOCTYPE html><html><head><style>body{margin:0}table{border-spacing:0}td{padding:0}</style></head><body>" \
                   Body "</body></html>"

static void
TestCenter(void)
{
    TestContainer Container;
    litehtml::document::ptr Document;

    Document = Load(Container, PAGE("<center><table><tr><td id=a>aaaaaaaaaa</td></tr></table></center>"));
    EXPECT("#a", 450, 0, 100, 20);
    Document = Load(Container, PAGE("<center><form><table><tr><td id=a>aaaaaaaaaa</td></tr></table></form></center>"));
    EXPECT("#a", 450, 0, 100, 20);
    Document = Load(Container, PAGE("<center><div id=a style='width:200px'>a</div></center>"));
    EXPECT("#a", 400, 0, 200, 20);
    Document = Load(Container, PAGE("<div align=center><div id=a style='width:200px'>a</div></div>"));
    EXPECT("#a", 400, 0, 200, 20);
    Document = Load(Container, PAGE("<div style='text-align:center'><div id=a style='width:200px'>a</div></div>"));
    EXPECT("#a", 0, 0, 200, 20);
    Document = Load(Container, PAGE("<center><div style='text-align:left'><div id=a style='width:200px'>a</div></div></center>"));
    EXPECT("#a", 0, 0, 200, 20);
    Document = Load(Container, PAGE("<center><table><tr><td width=300><div id=a style='width:100px'>a</div></td></tr></table></center>"));
    EXPECT("#a", 350, 0, 100, 20);
    Document = Load(Container, PAGE("<center><div id=a style='width:200px;margin-left:50px'>a</div></center>"));
    EXPECT("#a", 425, 0, 200, 20);
    Document = Load(Container, PAGE("<div align=CENTER><div id=a style='width:200px'>a</div></div>"));
    EXPECT("#a", 400, 0, 200, 20);
    Document = Load(Container, PAGE("<center><div id=a>a</div><div id=b style='width:1200px'>b</div></center>"));
    EXPECT("#a", 0, 0, 1000, 20);
    EXPECT("#b", 0, 20, 1200, 20);
    Document = Load(Container, PAGE("<table width=400><tr><td align=center><div id=a style='width:100px'>a</div></td></tr></table>"));
    EXPECT("#a", 150, 0, 100, 20);
    Document = Load(Container, PAGE("<center><p><img id=a src=a></p></center>"));
    EXPECT("#a", 450, -1, 100, 30);
}

static void
TestPercentColumns(void)
{
    TestContainer Container;
    litehtml::document::ptr Document;

    Document = Load(Container, PAGE("<table><tr><td id=a width='25%'>a</td><td id=b><div style='width:200px'>b</div></td>"
                                    "<td id=c width='25%'>c</td></tr></table>"));
    EXPECT("#a", 0, 0, 100, 20);
    EXPECT("#b", 100, 0, 200, 20);
    EXPECT("#c", 300, 0, 100, 20);
    Document = Load(Container, PAGE("<table><tr><td id=a width='25%'>aaaaaaaaaa</td><td id=b>b</td></tr></table>"));
    EXPECT("#a", 0, 0, 100, 20);
    EXPECT("#b", 100, 0, 300, 20);
    Document = Load(Container, PAGE("<table><tr><td id=a width='50%'>a</td><td id=b><div style='width:800px'>b</div></td>"
                                    "</tr></table>"));
    EXPECT("#a", 0, 0, 200, 20);
    EXPECT("#b", 200, 0, 800, 20);
    Document = Load(Container, PAGE("<div style='float:left'><table><tr><td id=a width='25%'>aaaaaaaaaa</td><td id=b>b</td></tr></table></div>"));
    EXPECT("#a", 0, 0, 100, 20);
    EXPECT("#b", 100, 0, 300, 20);
}

#define BOX "display:inline-block;width:100px;height:40px"

static void
TestInlineBlocks(void)
{
    TestContainer Container;
    litehtml::document::ptr Document;

    Document = Load(Container, PAGE("<div style='white-space:nowrap;width:150px'><b id=a style='" BOX "'></b>"
                                    "<b id=b style='" BOX "'></b></div>"));
    EXPECT("#a", 0, 0, 100, 40);
    EXPECT("#b", 100, 0, 100, 40);
    Document = Load(Container, PAGE("<div style='white-space:nowrap;width:150px'><b id=a style='" BOX "'></b> "
                                    "<b id=b style='" BOX "'></b></div>"));
    EXPECT("#b", 110, 0, 100, 40);
    Document = Load(Container, PAGE("<div style='width:150px'><b id=a style='" BOX "'></b><b id=b style='" BOX "'></b></div>"));
    EXPECT("#b", 0, -1, 100, 40);
    Document = Load(Container, PAGE("<div style='display:flex'><div id=c><b id=a style='" BOX "'></b>"
                                    "<b id=b style='" BOX "'></b></div></div>"));
    EXPECT("#b", 100, 0, 100, 40);
    EXPECT("#c", 0, 0, 200, -1);
    Document = Load(Container, PAGE("<div style='display:flex;float:right'><div id=c><b id=a style='" BOX "'></b>"
                                    "<b id=b style='" BOX "'></b></div></div>"));
    EXPECT("#c", 800, 0, 200, -1);
    EXPECT("#b", 900, 0, 100, 40);
    Document = Load(Container, PAGE("<div style='display:flex;float:right'><div id=c style='float:right'><b id=a style='" BOX "'></b>"
                                    "<b id=b style='" BOX "'></b></div></div>"));
    EXPECT("#c", 800, 0, 200, -1);
    EXPECT("#b", 900, 0, 100, 40);
    Document = Load(Container, PAGE("<div style='display:flex;float:right'><div id=c><div style='display:inline'><div id=a style='" BOX "'>"
                                    "</div></div><b id=b style='" BOX "'></b></div></div>"));
    EXPECT("#c", 800, 0, 200, -1);
    EXPECT("#a", 800, 0, 100, 40);
    EXPECT("#b", 900, 0, 100, 40);
    Document = Load(Container, PAGE("<div style='display:flex;float:right'><div id=c><b id=a style='" BOX ";margin:0 10px'></b>"
                                    "<b id=b style='" BOX ";box-sizing:border-box;width:auto;min-width:80px;padding:0 5px'>bb</b></div></div>"));
    EXPECT("#c", 800, 0, 200, -1);
    Document = Load(Container, PAGE("<div style='float:left' id=c><div style='display:inline'><div id=a style='display:inline-block'>"
                                    "<div style='width:100px;height:40px'></div></div></div><b id=b style='" BOX "'></b></div>"));
    EXPECT("#c", 0, 0, 200, -1);
    EXPECT("#a", 0, 0, 100, 40);
    EXPECT("#b", 100, 0, 100, 40);
    Document = Load(Container, PAGE("<span>a<div id=a>b</div>c</span>"));
    EXPECT("#a", 0, 20, 1000, 20);
    Document = Load(Container, PAGE("<div style='float:left' id=c><div style='min-width:80px'>bb</div></div>"));
    EXPECT("#c", 0, 0, 80, 20);
    Document = Load(Container, PAGE("<div style='float:left' id=c><div style='min-width:50%'>bb</div></div>"));
    EXPECT("#c", 0, 0, 20, 20);
    Document = Load(Container, PAGE("<div style='float:left' id=c><div style='min-width:10px'>bb</div></div>"));
    EXPECT("#c", 0, 0, 20, 20);
}

static void
TestNoScript(void)
{
    TestContainer Container;
    litehtml::document::ptr Document;

    Document = Load(Container, PAGE("<noscript>a</noscript><div id=a>a</div>"));
    EXPECT("#a", 0, 0, 1000, 20);
    Document = Load(Container, PAGE("<style>noscript{display:block}</style><noscript>a</noscript><div id=a>a</div>"));
    EXPECT("#a", 0, 0, 1000, 20);
}

static void
Painted(const char *Html, const char *Fills, int Line)
{
    TestContainer Container;
    litehtml::position Clip = {0, 0, 1000, 600};
    litehtml::document::ptr Document = Load(Container, Html);

    if (Document)
        Document->draw(0, 0, 0, &Clip);
    if (Container.Fills != Fills || !Container.Opacities.empty())
    {
        printf("line %d: painted %s expected %s\n", Line, Container.Fills.c_str(), Fills);
        Failures++;
    }
}

#define PAINTED(Body, Fills) Painted(PAGE(Body), Fills, __LINE__)
#define RED "width:10px;height:10px;background:#f00;"

static void
TestOpacity(void)
{
    PAINTED("<div style='" RED "'></div>", "0,0 10x10 #ff0000ff;");
    PAINTED("<div style='" RED "opacity:1'></div>", "0,0 10x10 #ff0000ff;");
    PAINTED("<div style='" RED "opacity:0'></div>", "");
    PAINTED("<div style='" RED "opacity:0%'></div>", "");
    PAINTED("<div style='" RED "opacity:-1'></div>", "");
    PAINTED("<div style='" RED "opacity:2'></div>", "0,0 10x10 #ff0000ff;");
    PAINTED("<div style='" RED "opacity:nonsense'></div>", "0,0 10x10 #ff0000ff;");
    PAINTED("<div style='" RED "opacity:.5'></div>", "0,0 10x10 #ff00007f;");
    PAINTED("<div style='" RED "opacity:50%'></div><div style='" RED "'></div>", "0,10 10x10 #ff0000ff;0,0 10x10 #ff00007f;");
    PAINTED("<div style='opacity:.5'><div style='" RED "opacity:.5'></div></div>", "0,0 10x10 #ff00003f;");
    PAINTED("<div style='opacity:0'><div style='" RED "opacity:1'></div></div>", "");
    PAINTED("<div style='opacity:0'><div style='" RED "position:absolute'></div></div>", "");
    PAINTED("<div style='opacity:.5'><b style='" RED "display:inline-block'></b></div>", "0,5 10x10 #ff00007f;");
    PAINTED("<style>#a{" RED "position:relative}#a:before{content:' ';position:absolute;top:0;left:0;width:100%;height:100%;"
            "background:#fff;opacity:0}</style><div id=a></div>", "0,0 10x10 #ff0000ff;");
}

static void
TestPrefixedMask()
{
    static const char *const Styles[] =
    {
        "mask-image:url(a);mask-repeat:no-repeat", "-webkit-mask-image:url(a);-webkit-mask-repeat:no-repeat",
        "-webkit-mask:url(a) no-repeat", "-WEBKIT-MASK:url(a) no-repeat",
        "-webkit-mask:url(b);mask:url(a) no-repeat",
    };

    for (const char *Style : Styles)
    {
        TestContainer Container;
        litehtml::document::ptr Document =
            Load(Container, "<div style='width:10px;height:10px;" + std::string(Style) + "'></div>");
        litehtml::position Clip(0, 0, 1000, 600);

        Document->draw(0, 0, 0, &Clip);
        if (Container.Masks != "a once;")
        {
            printf("mask \"%s\": \"%s\"\n", Style, Container.Masks.c_str());
            Failures++;
        }
    }
}

static void
TestGenericFaces()
{
    auto Is = [](const char *Family, const wchar_t *Expected)
    {
        const wchar_t *Face = lntweb::GenericFace(Family);
        return Face && !wcscmp(Face, Expected);
    };

    if (!Is("serif", L"Times New Roman") || !Is("sans-serif", L"Arial") || !Is("monospace", L"Courier New") ||
        lntweb::GenericFace("system-ui"))
    {
        printf("generic font families: wrong face\n");
        Failures++;
    }
}

static void
TestClearFields()
{
    TestContainer Container;
    litehtml::document::ptr Document =
        Load(Container, "<style>#a{opacity:0}#b{opacity:.5}</style><i id=a><b id=c>x</b></i><i id=b>x</i>");
    auto Clear = [&Document](const char *Selector) { return lntweb::IsClear(Document->root()->select_one(Selector)); };

    if (!Clear("#a") || !Clear("#c") || Clear("#b"))
    {
        printf("clear fields: %d %d %d, expected 1 1 0\n", Clear("#a"), Clear("#c"), Clear("#b"));
        Failures++;
    }
}

static void
TestLineBoxes()
{
    TestContainer Container;
    litehtml::document::ptr Document =
        Load(Container, PAGE("<div style='width:100px'>aaa <a id=a>bbbb cccc</a></div><div id=b style='padding:3px;border:5px solid'>b</div>"));
    auto Boxes = [&Document](const char *Selector) {
        std::string Text;
        for (const auto &Box : lntweb::LineBoxes(Document->root()->select_one(Selector)))
            Text += std::to_string((int)Box.x) + "," + std::to_string((int)Box.y) + "," + std::to_string((int)Box.width) + "," +
                    std::to_string((int)Box.height) + ";";
        return Text;
    };

    if (Boxes("#a") != "40,0,40,20;0,20,40,20;" || Boxes("#b") != "0,40,1000,36;")
    {
        printf("line boxes: %s and %s\n", Boxes("#a").c_str(), Boxes("#b").c_str());
        Failures++;
    }
}

static void
Dump(const litehtml::element::ptr &Element, int Depth)
{
    litehtml::position Box = Element->get_placement();
    const char *Class = Element->get_attr("class", ""), *Id = Element->get_attr("id", "");

    if (Element->get_tagName()[0])
    {
        printf("%*s%s.%s#%s %d,%d %dx%d\n", Depth, "", Element->get_tagName(), Class, Id, (int)Box.x, (int)Box.y,
               (int)Box.width, (int)Box.height);
    }
    for (const auto &Child : Element->children())
        Dump(Child, Depth + 1);
}

int
main(int argc, char **argv)
{
    if (argc > 1)
    {
        TestContainer Container;
        std::ifstream File(argv[1], std::ios::binary);
        litehtml::document::ptr Document =
            Load(Container, std::string(std::istreambuf_iterator<char>(File), std::istreambuf_iterator<char>()));
        if (Document)
        {
            litehtml::position Clip = {0, 0, 1000, 600};
            Dump(Document->root(), 0);
            Document->draw(0, 0, 0, &Clip);
            printf("%s\n", Container.Fills.c_str());
        }
        return 0;
    }
    TestCenter();
    TestPercentColumns();
    TestInlineBlocks();
    TestNoScript();
    TestOpacity();
    TestPrefixedMask();
    TestClearFields();
    TestGenericFaces();
    TestLineBoxes();
    printf("lntweb.layout: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
