#include "html.h"
#include "el_before_after.h"
#include "el_text.h"
#include "el_space.h"
#include "el_image.h"
#include "document.h"
#include "utf8_strings.h"
#include <cctype>

litehtml::el_before_after_base::el_before_after_base(const std::shared_ptr<document>& doc, bool before) :
    html_tag(doc)
{
    m_tag = before ? __tag_before_ : __tag_after_;
}

void litehtml::el_before_after_base::compute_styles(bool recursive)
{
    html_tag::compute_styles(recursive);

    // A ::before/::after pseudo-element generates a box only when its `content` is not `normal`. The element
    // is kept in the tree so declarations from all matching pseudo rules combine, but it must not take part
    // in layout when nothing is generated (for example a rule that only sets padding).
    bool generates = false;
    if(const property_value* content = m_style.find_property(_content_))
    {
        if(content->is<std::string>())
        {
            const auto& value = content->get<std::string>();
            generates         = value != "none" && value != "normal";
        }
    }
    if(!generates)
    {
        css().set_display(display_none);
    }
}

bool litehtml::el_before_after_base::generate_content(int& quote_depth)
{
    std::vector<piece>    pieces;
    const property_value* content = m_style.find_property(_content_);
    if(content && content->is<std::string>())
    {
        parse_content(content->get<std::string>(), quote_depth, pieces);
    }
    if(pieces == m_pieces)
    {
        return false;
    }
    m_pieces = std::move(pieces);
    m_children.clear();
    for(const auto& [is_image, text] : m_pieces)
    {
        is_image ? add_image(text) : add_text(text);
    }
    for(const auto& child : m_children)
    {
        child->compute_styles();
    }
    return true;
}

void litehtml::el_before_after_base::parse_content(const std::string& content, int& quote_depth,
                                                   std::vector<piece>& pieces)
{
    const css_quotes quotes      = get_quotes();
    const auto       add_keyword = [&](std::string keyword) {
        litehtml::lcase(keyword);
        const auto idx = css_values(content_property_strings).value_index(keyword);
        if(!idx.has_value())
        {
            return;
        }
        switch(static_cast<content_property>(idx.value()))
        {
        case content_property_open_quote:
            pieces.emplace_back(false, quotes.open_quote(quote_depth));
            ++quote_depth;
            break;
        case content_property_close_quote:
            if(quote_depth > 0)
            {
                --quote_depth;
                pieces.emplace_back(false, quotes.close_quote(quote_depth));
            }
            break;
        case content_property_no_open_quote:
            ++quote_depth;
            break;
        case content_property_no_close_quote:
            if(quote_depth > 0)
            {
                --quote_depth;
            }
            break;
        default:
            break; // none, normal
        }
    };

    std::string            fnc;
    std::string::size_type i = 0;
    while(i < content.length() && i != std::string::npos)
    {
        const char chr = content.at(i);
        if(chr == '"' || chr == '\'')
        {
            fnc.clear();
            i++;
            std::string::size_type pos = content.find(chr, i);
            std::string            txt;
            if(pos == std::string::npos)
            {
                txt = content.substr(i);
                i   = std::string::npos;
            } else
            {
                txt = content.substr(i, pos - i);
                i   = pos + 1;
            }
            pieces.emplace_back(false, txt);
        } else if(chr == '(')
        {
            i++;
            litehtml::trim(fnc);
            litehtml::lcase(fnc);
            std::string::size_type pos = content.find(')', i);
            std::string            params;
            if(pos == std::string::npos)
            {
                params = content.substr(i);
                i      = std::string::npos;
            } else
            {
                params = content.substr(i, pos - i);
                i      = pos + 1;
            }
            add_function(fnc, params, pieces);
            fnc.clear();
        } else if(std::isspace(static_cast<unsigned char>(chr)))
        {
            if(!fnc.empty())
            {
                add_keyword(fnc);
                fnc.clear();
            }
            i++;
        } else
        {
            fnc += chr;
            i++;
        }
    }
    if(!fnc.empty())
    {
        add_keyword(fnc);
    }
}

void litehtml::el_before_after_base::add_text(const std::string& txt)
{
    std::string word;
    std::string esc;

    const auto append = [&](const element::ptr& el) {
        el->parent(shared_from_this());
        m_children.push_back(el);
    };

    for(auto chr : txt)
    {
        if(chr == '\\' || (!esc.empty() && esc.length() < 5 &&
                           ((chr >= '0' && chr <= '9') || (chr >= 'A' && chr <= 'Z') || (chr >= 'a' && chr <= 'z'))))
        {
            if(!esc.empty() && chr == '\\')
            {
                word += convert_escape(esc.c_str() + 1);
                esc.clear();
            }
            esc += chr;
        } else
        {
            if(!esc.empty())
            {
                word += convert_escape(esc.c_str() + 1);
                esc.clear();
            }
            if(isspace(static_cast<unsigned char>(chr)))
            {
                if(!word.empty())
                {
                    append(std::make_shared<el_text>(word.c_str(), get_document()));
                    word.clear();
                }
                word += chr;
                append(std::make_shared<el_space>(word.c_str(), get_document()));
                word.clear();
            } else
            {
                word += chr;
            }
        }
    }

    if(!esc.empty())
    {
        word += convert_escape(esc.c_str() + 1);
    }
    if(!word.empty())
    {
        append(std::make_shared<el_text>(word.c_str(), get_document()));
        word.clear();
    }
}

void litehtml::el_before_after_base::add_image(const std::string& url)
{
    element::ptr el = std::make_shared<el_image>(get_document());
    el->set_attr("src", url.c_str());
    el->set_attr("style", "display:inline-block");
    el->set_tagName("img");
    appendChild(el);
    el->parse_attributes();
}

void litehtml::el_before_after_base::add_function(const std::string& fnc, const std::string& params,
                                                  std::vector<piece>& pieces)
{
    constexpr auto content_function_strings = split_css_values<4>("attr;counter;counters;url");

    auto idx = css_values(content_function_strings).value_index(fnc);
    if(!idx.has_value())
    {
        return;
    }
    switch(idx.value())
    {
    // attr
    case 0:
        {
            std::string p_name = params;
            trim(p_name);
            lcase(p_name);
            element::ptr el_parent = parent();
            if(el_parent)
            {
                const char* attr_value = el_parent->get_attr(p_name.c_str());
                if(attr_value)
                {
                    pieces.emplace_back(false, attr_value);
                }
            }
        }
        break;
    // counter
    case 1:
        pieces.emplace_back(false, get_counter_value(params));
        break;
    // counters
    case 2:
        {
            string_vector tokens;
            split_string(params, tokens, ",");
            for(auto& str : tokens)
            {
                trim(str);
            }
            pieces.emplace_back(false, get_counters_value(tokens));
        }
        break;
    // url
    case 3:
        {
            std::string p_url = params;
            trim(p_url);
            if(!p_url.empty())
            {
                if(p_url.at(0) == '\'' || p_url.at(0) == '\"')
                {
                    p_url.erase(0, 1);
                }
            }
            if(!p_url.empty())
            {
                if(p_url.at(p_url.length() - 1) == '\'' || p_url.at(p_url.length() - 1) == '\"')
                {
                    p_url.erase(p_url.length() - 1, 1);
                }
            }
            if(!p_url.empty())
            {
                pieces.emplace_back(true, p_url);
            }
        }
        break;
    }
}

std::string litehtml::el_before_after_base::convert_escape(const char* txt)
{
    char*    str_end;
    char32_t u_str[2];
    u_str[0] = static_cast<char32_t>(strtol(txt, &str_end, 16));
    u_str[1] = 0;
    return litehtml_from_utf32(u_str).c_str();
}
