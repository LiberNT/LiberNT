#include "html.h"
#include "stylesheet.h"
#include "html_tag.h"
#include "css_parser.h"
#include "document.h"
#include "document_container.h"

#include <algorithm>
#include <iterator>

namespace litehtml
{

    // ( <declaration> )  https://drafts.csswg.org/css-conditional-3/#typedef-supports-decl
    static bool eval_supports_declaration(const css_token_vector& tokens, document_container* container)
    {
        // a <supports-decl> holds exactly one declaration
        for(const auto& token : tokens)
        {
            if(token.ch == ';')
            {
                return false;
            }
        }
        // the declaration is supported if litehtml was able to parse it
        style st;
        st.add(tokens, "", container);
        return !st.empty();
    }

    // These return false when the syntax is invalid, which is not the same as a condition that is
    // false: an @supports rule with an invalid condition is invalid and its block is never applied.
    static bool parse_supports_condition(const css_token_vector& tokens, int& index, bool& result,
                                         document_container* container);

    // <supports-in-parens> = ( <supports-condition> ) | <supports-feature> | <general-enclosed>
    static bool parse_supports_in_parens(const css_token& token, bool& result, document_container* container)
    {
        // <general-enclosed> = <function-token> <any-value>? )
        // Any such function is unsupported, so it evaluates to false.
        if(token.type == CV_FUNCTION)
        {
            result = false;
            return true;
        }
        // everything but a block is not a <supports-in-parens> at all
        if(token.type != ROUND_BLOCK)
        {
            return false;
        }

        // ( <supports-condition> )
        int  index = 0;
        bool value = false;
        if(parse_supports_condition(token.value, index, value, container))
        {
            skip_whitespace(token.value, index);
            if(index == static_cast<int>(token.value.size()))
            {
                result = value;
                return true;
            }
        }
        // ( <declaration> ), or <general-enclosed> = ( <any-value>? ) which evaluates to false
        result = eval_supports_declaration(token.value, container);
        return true;
    }

    // https://drafts.csswg.org/css-conditional-3/#typedef-supports-condition
    // <supports-condition> = not <supports-in-parens>
    //                      | <supports-in-parens> [ and <supports-in-parens> ]*
    //                      | <supports-in-parens> [ or <supports-in-parens> ]*
    static bool parse_supports_condition(const css_token_vector& tokens, int& index, bool& result,
                                         document_container* container)
    {
        auto parse_operand = [&](bool& value) {
            skip_whitespace(tokens, index);
            if(!parse_supports_in_parens(at(tokens, index), value, container))
            {
                return false;
            }
            index++;
            return true;
        };
        auto next_ident = [&]() {
            skip_whitespace(tokens, index);
            return lowcase(at(tokens, index).ident());
        };

        if(next_ident() == "not")
        {
            index++;
            if(!parse_operand(result))
            {
                return false;
            }
            result = !result;
            return true;
        }

        if(!parse_operand(result))
        {
            return false;
        }

        std::string op = next_ident();
        if(op != "and" && op != "or")
        {
            return true; // a single <supports-in-parens>, the caller checks what follows it
        }
        // mixing `and` and `or` without parentheses is invalid, so the operator cannot change
        while(next_ident() == op)
        {
            index++;
            bool operand = false;
            if(!parse_operand(operand))
            {
                return false;
            }
            result = op == "and" ? result && operand : result || operand;
        }
        return true;
    }

    static bool eval_supports_condition(const css_token_vector& tokens, document_container* container)
    {
        int  index  = 0;
        bool result = false;
        if(!parse_supports_condition(tokens, index, result, container))
        {
            return false;
        }
        skip_whitespace(tokens, index);
        return index == static_cast<int>(tokens.size()) && result;
    }

    // https://drafts.csswg.org/css-cascade-5/#typedef-layer-name
    // <layer-name> = <ident> [ '.' <ident> ]*
    static bool is_css_wide_keyword(const std::string& ident)
    {
        return is_one_of(ident, "initial", "inherit", "unset", "revert", "revert-layer", "default");
    }

    // Parses <layer-name> starting at index. Whitespace between the segments is not allowed, so it is not skipped
    // inside the name; the caller checks what follows the name.
    static bool parse_layer_name(const css_token_vector& tokens, int& index, std::vector<std::string>& name)
    {
        skip_whitespace(tokens, index);
        const css_token& token = at(tokens, index);
        if(token.type != IDENT || is_css_wide_keyword(token.ident()))
        {
            return false;
        }
        name.push_back(token.ident());
        index++;
        while(at(tokens, index).type == '.')
        {
            index++;
            const css_token& segment = at(tokens, index);
            if(segment.type != IDENT || is_css_wide_keyword(segment.ident()))
            {
                return false;
            }
            name.push_back(segment.ident());
            index++;
        }
        return true;
    }

    // https://www.w3.org/TR/css-syntax-3/#parse-a-css-stylesheet
    template <class Input> // Input == string or css_token_vector
    void css::parse_css_stylesheet(const Input& input, const std::string& baseurl, const std::shared_ptr<document>& doc,
                                   const media_query_list_list::ptr& media, bool top_level, css_layer* layer)
    {
        // To parse a CSS stylesheet, first parse a stylesheet.
        parse_raw_rules(css_parser::parse_stylesheet(input, top_level), baseurl, doc, media, top_level,
                        layer ? layer : &m_outer_layer);
    }

    template void css::parse_css_stylesheet(const std::string& input, const std::string& baseurl,
                                            const std::shared_ptr<document>&  doc,
                                            const media_query_list_list::ptr& media, bool top_level, css_layer* layer);
    template void css::parse_css_stylesheet(const css_token_vector& input, const std::string& baseurl,
                                            const std::shared_ptr<document>&  doc,
                                            const media_query_list_list::ptr& media, bool top_level, css_layer* layer);

    // rules must be owned by the caller exclusively: nested block tokens are moved out of them.
    void css::parse_raw_rules(const raw_rule::vector& rules, const std::string& baseurl,
                              const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                              bool top_level, css_layer* layer)
    {
        if(doc && media)
        {
            doc->add_media_list(media);
        }

        bool import_allowed = top_level;
        bool import_seen    = false;

        // Interpret all of the resulting top-level qualified rules as style rules, defined below.
        // If any style rule is invalid, or any at-rule is not recognized or is invalid according
        // to its grammar or context, it's a parse error. Discard that rule.
        for(const auto& rule : rules)
        {
            if(rule->type == raw_rule::qualified)
            {
                if(parse_style_rule(rule, baseurl, doc, media, layer))
                {
                    import_allowed = false;
                }
                continue;
            }

            // Otherwise: at-rule
            switch(_id(lowcase(rule->name)))
            {
            case _charset_: // ignored  https://www.w3.org/TR/css-syntax-3/#charset-rule
                break;

            case _import_:
                if(import_allowed)
                {
                    import_seen = parse_import_rule(rule, baseurl, doc, media, layer) || import_seen;
                } else
                {
                    css_parse_error("incorrect placement of @import rule");
                }
                break;

            // https://www.w3.org/TR/css-conditional-3/#at-media
            // @media <media-query-list> { <stylesheet> }
            case _media_:
                {
                    if(rule->block.type != CURLY_BLOCK)
                    {
                        break;
                    }
                    auto new_media = media;
                    auto mq_list   = parse_media_query_list(rule->prelude, doc);
                    // An empty media query list evaluates to true.
                    // https://drafts.csswg.org/mediaqueries-5/#example-6f06ee45
                    if(!mq_list.empty())
                    {
                        new_media = std::make_shared<media_query_list_list>(media ? *media : media_query_list_list());
                        new_media->add(mq_list);
                    }
                    parse_raw_rules(css_parser::parse_stylesheet(std::move(rule->block.value), false), baseurl, doc,
                                    new_media, false, layer);
                    import_allowed = false;
                    break;
                }

            // https://drafts.csswg.org/css-conditional-3/#at-supports
            // @supports <supports-condition> { <stylesheet> }
            case _supports_:
                {
                    if(rule->block.type != CURLY_BLOCK)
                    {
                        break;
                    }
                    auto condition = normalize(rule->prelude, f_componentize);
                    if(eval_supports_condition(condition, doc ? doc->container() : nullptr))
                    {
                        parse_raw_rules(css_parser::parse_stylesheet(std::move(rule->block.value), false), baseurl, doc,
                                        media, false, layer);
                    }
                    import_allowed = false;
                    break;
                }

            // https://drafts.csswg.org/css-cascade-5/#at-layer
            // @layer <layer-name># ;
            // @layer <layer-name>? { <stylesheet> }
            case _layer_:
                {
                    if(rule->block.type == CURLY_BLOCK)
                    {
                        parse_layer_block(rule, baseurl, doc, media, layer, import_allowed);
                    } else
                    {
                        // A layer statement only declares the layer order, so it is allowed before @import. After an
                        // @import, however, it makes any following @import rules invalid.
                        parse_layer_statement(rule, layer);
                        if(import_seen)
                        {
                            import_allowed = false;
                        }
                    }
                    break;
                }

            default:
                css_parse_error("unrecognized rule @" + rule->name);
            }
        }
    }

    // https://drafts.csswg.org/css-cascade-5/#at-layer
    // @layer <layer-name># ;
    void css::parse_layer_statement(const raw_rule::ptr& rule, css_layer* parent)
    {
        // Parse all names first: an invalid name makes the whole rule invalid, so none of the layers are declared.
        std::vector<std::vector<std::string>> names;
        int                                   index = 0;
        while(true)
        {
            skip_whitespace(rule->prelude, index);
            std::vector<std::string> name;
            if(!parse_layer_name(rule->prelude, index, name))
            {
                css_parse_error("invalid @layer statement rule");
                return;
            }
            names.push_back(std::move(name));
            skip_whitespace(rule->prelude, index);
            if(index == static_cast<int>(rule->prelude.size()))
            {
                break;
            }
            if(at(rule->prelude, index).type != ',')
            {
                css_parse_error("invalid @layer statement rule");
                return;
            }
            index++; // ','
        }

        for(const auto& name : names)
        {
            find_or_create_layer(parent, name);
        }
    }

    // https://drafts.csswg.org/css-cascade-5/#at-layer
    // @layer <layer-name>? { <stylesheet> }
    void css::parse_layer_block(const raw_rule::ptr& rule, const std::string& baseurl,
                                const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                                css_layer* parent, bool& import_allowed)
    {
        int        index = 0;
        css_layer* layer = nullptr;
        skip_whitespace(rule->prelude, index);
        if(index == static_cast<int>(rule->prelude.size()))
        {
            // @layer { ... } is an anonymous layer, unique for this occurrence.
            layer = create_anonymous_layer(parent);
        } else
        {
            std::vector<std::string> name;
            if(!parse_layer_name(rule->prelude, index, name))
            {
                css_parse_error("invalid @layer block rule");
                return;
            }
            skip_whitespace(rule->prelude, index);
            if(index != static_cast<int>(rule->prelude.size()))
            {
                css_parse_error("invalid @layer block rule");
                return;
            }
            layer = find_or_create_layer(parent, name);
        }

        parse_raw_rules(css_parser::parse_stylesheet(std::move(rule->block.value), false), baseurl, doc, media, false,
                        layer);
        import_allowed = false;
    }

    css_layer* css::find_or_create_layer(css_layer* parent, const std::vector<std::string>& name)
    {
        css_layer* layer = parent;
        for(const auto& segment : name)
        {
            auto child = std::find_if(layer->children.begin(), layer->children.end(), [&](const css_layer::ptr& item) {
                return !item->anonymous && item->name == segment;
            });
            if(child == layer->children.end())
            {
                auto new_layer    = std::make_shared<css_layer>();
                new_layer->name   = segment;
                new_layer->parent = layer;
                layer->children.push_back(new_layer);
                layer = new_layer.get();
            } else
            {
                layer = child->get();
            }
        }
        return layer;
    }

    css_layer* css::create_anonymous_layer(css_layer* parent)
    {
        auto layer       = std::make_shared<css_layer>();
        layer->parent    = parent;
        layer->anonymous = true;
        parent->children.push_back(layer);
        return layer.get();
    }

    // https://drafts.csswg.org/css-cascade-5/#layer-ordering
    // Nested layers are grouped within their parent: the rules declared directly in a layer are sorted after the
    // rules of its nested layers, and unlayered rules are sorted after all layers.
    void css::flatten_layers(css_layer& layer, std::uint32_t& order)
    {
        for(const auto& child : layer.children)
        {
            flatten_layers(*child, order);
        }
        layer.order = order++;
    }

    // https://drafts.csswg.org/css-cascade-5/#at-import
    // `supports` is not supported
    // @import [ <url> | <string> ] [ layer | layer(<layer-name>) ]? <media-query-list>?
    bool css::parse_import_rule(const raw_rule::ptr& rule, const std::string& baseurl,
                                const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                                css_layer* layer)
    {
        auto tokens = rule->prelude;
        int  index  = 0;
        skip_whitespace(tokens, index);
        auto        tok = at(tokens, index);
        std::string url;
        auto        parse_string = [](const css_token& tok, std::string& str) {
            if(tok.type != STRING)
            {
                return false;
            }
            str = tok.str();
            return true;
        };
        bool ok = parse_url(tok, url) || parse_string(tok, url);
        if(!ok)
        {
            css_parse_error("invalid @import rule");
            return false;
        }
        index++; // the url or string token

        // The optional layer keyword or layer() function assigns the imported rules to a new anonymous layer or to
        // a named cascade layer. The layer is added even if the stylesheet fails to load.
        css_layer* import_layer = layer;
        skip_whitespace(tokens, index);
        if(at(tokens, index).type == IDENT && at(tokens, index).ident() == "layer")
        {
            index++;
            import_layer = create_anonymous_layer(layer);
        } else if(at(tokens, index).type == CV_FUNCTION && lowcase(at(tokens, index).name()) == "layer")
        {
            const css_token_vector&  function_tokens = at(tokens, index).value;
            int                      function_index  = 0;
            std::vector<std::string> name;
            if(!parse_layer_name(function_tokens, function_index, name))
            {
                css_parse_error("invalid @import rule");
                return false;
            }
            skip_whitespace(function_tokens, function_index);
            if(function_index != static_cast<int>(function_tokens.size()))
            {
                css_parse_error("invalid @import rule");
                return false;
            }
            index++;
            import_layer = find_or_create_layer(layer, name);
        }

        document_container* container = doc ? doc->container() : nullptr;
        if(!container)
        {
            return false;
        }
        std::string         css_text;
        std::string         css_baseurl = baseurl;
        m_has_import = true;
        container->import_css(css_text, url, css_baseurl);

        auto new_media = media;
        auto mq_list   = parse_media_query_list(slice(tokens, index), doc);
        if(!mq_list.empty())
        {
            new_media = std::make_shared<media_query_list_list>(media ? *media : media_query_list_list());
            new_media->add(mq_list);
        }

        parse_css_stylesheet(css_text, css_baseurl, doc, new_media, true, import_layer);
        return true;
    }

    // https://www.w3.org/TR/css-syntax-3/#style-rules
    bool css::parse_style_rule(const raw_rule::ptr& rule, const std::string& baseurl,
                               const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                               css_layer* layer)
    {
        // The prelude of the qualified rule is parsed as a <selector-list>. If this returns failure, the entire style
        // rule is invalid.
        auto list = parse_selector_list(rule->prelude, strict_mode, doc ? doc->mode() : no_quirks_mode);
        if(list.empty())
        {
            css_parse_error("invalid selector");
            return false;
        }

        style::ptr style = std::make_shared<litehtml::style>(); // style block
        // The content of the qualified rule's block is parsed as a style block's contents.
        style->add(rule->block.value, baseurl, doc ? doc->container() : nullptr, doc ? doc->mode() : no_quirks_mode);

        for(const auto& sel : list)
        {
            sel->m_style       = style;
            sel->m_media_query = media;
            sel->m_layer       = layer;
            sel->calc_specificity();
            add_selector(sel);
        }
        return true;
    }

    namespace
    {
        using media_copies = std::unordered_map<const media_query_list_list*, media_query_list_list::ptr>;

        void own_media(css_selector::ptr& selector, media_copies& copies, media_query_list_list::vector& lists)
        {
            if(!selector->m_media_query)
            {
                return;
            }
            auto& copy = copies[selector->m_media_query.get()];
            if(!copy)
            {
                copy = std::make_shared<media_query_list_list>(*selector->m_media_query);
                lists.push_back(copy);
            }
            selector                = std::make_shared<css_selector>(*selector);
            selector->m_media_query = copy;
        }
    } // namespace

    media_query_list_list::vector css::share(const std::shared_ptr<const css>& origin)
    {
        assert(origin && origin->m_lookup.built() && !origin->m_origin && m_selectors.empty());
        media_copies                  copies;
        media_query_list_list::vector lists;

        m_origin    = origin;
        m_selectors = origin->m_selectors;
        for(auto& selector : m_selectors)
        {
            own_media(selector, copies, lists);
        }
        return lists;
    }

    bool css::share_more(const std::shared_ptr<const css>& rules, css& added, media_query_list_list::vector& lists)
    {
        assert(m_origin && rules && rules->m_lookup.built() && !rules->m_origin && added.m_selectors.empty());
        media_copies         copies;
        css_selector::vector all;
        const auto&          old  = m_origin->m_selectors;
        std::size_t          next = 0;

        all.reserve(rules->m_selectors.size());
        for(const auto& selector : rules->m_selectors)
        {
            if(next < old.size() && old[next] == selector)
            {
                all.push_back(m_selectors[next++]);
            } else
            {
                added.m_selectors.push_back(selector);
                all.push_back(selector);
                own_media(all.back(), copies, lists);
            }
        }
        if(next < old.size())
        {
            added.m_selectors.clear();
            lists.clear();
            return false;
        }
        added.m_lookup.build(added.m_selectors);
        m_selectors.swap(all);
        m_origin = rules;
        return true;
    }

    std::shared_ptr<css> css::join(const std::shared_ptr<const css>& origin, css& added,
                                   const std::function<bool(const css_selector::ptr&)>& keep)
    {
        assert(origin && origin->m_lookup.built() && !origin->m_origin && !added.m_origin && !added.has_layers());
        auto                 joined = std::make_shared<css>();
        css_selector::vector kept;

        joined->m_cascade_scope     = origin->m_cascade_scope;
        joined->m_has_import        = origin->m_has_import || added.m_has_import;
        joined->m_layers            = origin->m_layers ? origin->m_layers : origin;
        joined->m_outer_layer.order = origin->m_outer_layer.order;
        added.m_cascade_scope       = origin->m_cascade_scope;
        added.sort_selectors(origin->m_outer_layer.order);
        for(const auto& selector : added.m_selectors)
        {
            selector->m_layer = nullptr;
        }
        kept.reserve(origin->m_selectors.size());
        std::copy_if(origin->m_selectors.begin(), origin->m_selectors.end(), std::back_inserter(kept), keep);
        joined->m_selectors.reserve(kept.size() + added.m_selectors.size());
        std::merge(kept.begin(), kept.end(), added.m_selectors.begin(), added.m_selectors.end(),
                   std::back_inserter(joined->m_selectors),
                   [&](const css_selector::ptr& v1, const css_selector::ptr& v2) { return joined->is_before(*v1, *v2); });
        joined->m_lookup.build(joined->m_selectors);
        return joined;
    }

    bool css::move_rules(std::size_t first, std::size_t last)
    {
        assert(!m_origin && !m_lookup.built() && first <= last && last <= m_selectors.size());
        const auto begin = m_selectors.begin() + static_cast<std::ptrdiff_t>(first);
        const auto end   = m_selectors.begin() + static_cast<std::ptrdiff_t>(last);

        if(std::any_of(begin, end, [](const css_selector::ptr& selector) {
               const css_layer* layer = selector->m_layer;
               while(layer && !layer->anonymous)
               {
                   layer = layer->parent;
               }
               return layer != nullptr;
           }))
        {
            return false;
        }
        std::for_each(begin, end, [this](const css_selector::ptr& selector) { selector->m_order = m_next_order++; });
        return true;
    }

    // Cascade layers take precedence over specificity, so the layer order is compared first.
    bool css::is_before(const css_selector& v1, const css_selector& v2) const
    {
        const auto order1 = (v1.m_layer ? v1.m_layer : &m_outer_layer)->order;
        const auto order2 = (v2.m_layer ? v2.m_layer : &m_outer_layer)->order;
        return order1 != order2 ? order1 < order2 : v1 < v2;
    }

    void css::sort_selectors(std::uint32_t first_layer)
    {
        assert(!m_origin);
        // Flatten the cascade layer tree once all rules are parsed. Rules directly in a layer are sorted after the
        // rules of its nested layers, and unlayered rules are sorted last (see flatten_layers).
        std::uint32_t order = first_layer;
        flatten_layers(m_outer_layer, order);

        const auto layer_order = [this](const css_selector& selector) {
            return (selector.m_layer ? selector.m_layer : &m_outer_layer)->order;
        };
        for(const auto& sel : m_selectors)
        {
            sel->note_dependencies();
            if(sel->m_style)
            {
                sel->m_style->m_cascade_scope = m_cascade_scope;
                sel->m_style->m_cascade_rank  = layer_order(*sel);
            }
        }

        std::sort(m_selectors.begin(), m_selectors.end(),
                  [this](const css_selector::ptr& v1, const css_selector::ptr& v2) { return is_before(*v1, *v2); });

        // The lookup depends on the selector order, which the sort above just established.
        m_lookup.build(m_selectors);
    }

    namespace
    {
        // The constraints of a compound selector that the element itself has to satisfy, from the most to the
        // least selective one.
        struct selector_key
        {
            string_id id        = empty_id;
            string_id cls       = empty_id;
            string_id tag       = star_id;
            string_id attribute = empty_id;
        };

        // Collects the key of one compound selector. The selectors of :is()/:where() are followed when they hold
        // a single complex selector, because that selector then has to match the element as well.
        void collect_selector_key(const css_element_selector& selector, selector_key& key)
        {
            if(key.tag == star_id)
            {
                key.tag = selector.m_tag;
            }
            for(const auto& attr : selector.m_attrs)
            {
                switch(attr.type)
                {
                case select_id:
                    if(key.id == empty_id)
                    {
                        key.id = attr.name;
                    }
                    break;
                case select_class:
                    if(key.cls == empty_id)
                    {
                        key.cls = attr.name;
                    }
                    break;
                case select_attr:
                    if(key.attribute == empty_id)
                    {
                        key.attribute = attr.name;
                    }
                    break;
                case select_pseudo_class:
                    if(is_one_of(attr.name, _is_, _where_) && attr.selector_list.size() == 1)
                    {
                        collect_selector_key(attr.selector_list.front()->m_right, key);
                    }
                    break;
                default:
                    break;
                }
            }
        }
    } // namespace

    void selector_lookup::build(const css_selector::vector& selectors)
    {
        m_by_id.clear();
        m_by_class.clear();
        m_by_tag.clear();
        m_by_attr.clear();
        m_universal.clear();
        m_selection_selectors.clear();
        m_built = true;

        for(std::uint32_t index = 0; index < static_cast<std::uint32_t>(selectors.size()); ++index)
        {
            const css_selector& selector = *selectors[index];
            if(has_selection_pseudo_element(selector.m_right))
            {
                // Universal ::selection rules are collected by the document once; only the scoped ones are kept
                // per element, and they are kept for every element like before.
                if(!is_universal_selection_selector(selector))
                {
                    m_selection_selectors.push_back(index);
                }
                continue;
            }

            // Only constraints verified directly against the element can serve as a key, the ones nested in
            // :not()/... are found by select() itself.
            selector_key key;
            collect_selector_key(selector.m_right, key);

            // The keys are ordered from the most to the least selective one, so an element only evaluates a
            // selector through the narrowest bucket it can. Pseudo-classes are deliberately not used as keys:
            // a rule like .foo:hover has to be recorded for elements that do not have the state yet, so that
            // refresh_styles() can apply it when the state changes.
            if(key.id != empty_id)
            {
                m_by_id[key.id].push_back(index);
            } else if(key.cls != empty_id)
            {
                m_by_class[key.cls].push_back(index);
            } else if(key.tag != star_id)
            {
                m_by_tag[key.tag].push_back(index);
            } else if(key.attribute != empty_id)
            {
                m_by_attr[key.attribute].push_back(index);
            } else
            {
                m_universal.push_back(index);
            }
        }
    }

    const selector_lookup::index_vector& selector_lookup::find_bucket(const bucket_map& buckets, string_id key)
    {
        static const index_vector empty;
        const auto                it = buckets.find(key);
        return it != buckets.end() ? it->second : empty;
    }

    void selector_lookup::candidates(string_id tag, string_id id, const std::vector<string_id>& classes,
                                     const attributes_list& attributes, index_vector& out) const
    {
        out.clear();
        if(m_universal.empty() && m_by_id.empty() && m_by_class.empty() && m_by_tag.empty() && m_by_attr.empty())
        {
            return;
        }

        const auto append = [&out](const index_vector& bucket) { out.insert(out.end(), bucket.begin(), bucket.end()); };
        append(m_universal);
        append(find_bucket(m_by_tag, tag));
        append(find_bucket(m_by_id, id));
        for(const string_id cls : classes)
        {
            append(find_bucket(m_by_class, cls));
        }
        for(const auto& attribute : attributes)
        {
            append(find_bucket(m_by_attr, _id(attribute.first)));
        }

        // Each selector is stored in exactly one bucket, so the indices are unique; only the order has to be
        // restored, because the matched selectors are applied in selector (cascade) order.
        if(out.size() > 1)
        {
            std::sort(out.begin(), out.end());
        }
    }

    void selector_matches::mentioned::add(const css_element_selector& selector)
    {
        for(const auto& attr : selector.m_attrs)
        {
            if(attr.type == select_id)
            {
                ids.insert(attr.name);
            } else if(attr.type == select_class)
            {
                classes.insert(attr.name);
            } else if(attr.type == select_attr)
            {
                attributes.insert(_s(attr.name));
            } else if(attr.type == select_pseudo_class)
            {
                // selector_lookup also uses the names inside :is() and :where()
                for(const auto& nested : attr.selector_list)
                {
                    add(nested->m_right);
                }
            }
        }
    }

    selector_matches::selector_matches(std::shared_ptr<const css> rules) :
        m_rules(std::move(rules))
    {
        assert(m_rules && m_rules->lookup().built());
        m_siblings.reserve(m_rules->selectors().size());
        for(const auto& selector : m_rules->selectors())
        {
            bool siblings = false;
            m_own.add(selector->m_right);
            for(const css_selector* part = selector.get(); part->m_left; part = part->m_left.get())
            {
                siblings = siblings || part->m_combinator == combinator_adjacent_sibling ||
                           part->m_combinator == combinator_general_sibling;
                m_ancestors.add(part->m_left->m_right);
            }
            m_siblings.push_back(siblings);
        }
    }

    void selector_matches::begin()
    {
        constexpr std::size_t limit = 50000;

        m_path.clear();
        if(m_nodes.size() > limit || m_matches.size() > limit)
        {
            m_nodes.clear();
            m_matches.clear();
        }
    }

    void selector_matches::make_key(std::uint32_t parent, const html_tag& el, const mentioned& names)
    {
        const auto add = [this](std::uint32_t value) {
            for(int shift = 0; shift < 32; shift += 8)
            {
                m_key.push_back(static_cast<char>(value >> shift));
            }
        };
        const auto add_text = [&](const std::string& text) {
            add(static_cast<std::uint32_t>(text.size()));
            m_key += text;
        };

        m_key.clear();
        add(parent);
        add(static_cast<std::uint32_t>(el.tag()));
        add(static_cast<std::uint32_t>(names.ids.count(el.id()) ? el.id() : empty_id));
        for(const string_id cls : el.classes())
        {
            if(names.classes.count(cls))
            {
                m_key.push_back('.');
                add(static_cast<std::uint32_t>(cls));
            }
        }
        if(!names.attributes.empty())
        {
            for(const auto& attribute : el.attributes())
            {
                if(names.attributes.count(attribute.first))
                {
                    m_key.push_back('=');
                    add_text(attribute.first);
                    add_text(attribute.second);
                }
            }
        }
    }

    // Node 0 stands for the missing parent of the root element.
    std::uint32_t selector_matches::find_node(const html_tag* el)
    {
        if(!el)
        {
            return 0;
        }

        const element::ptr parent = el->parent();
        const auto         enter  = [this](const html_tag* step_el) {
            make_key(m_path.empty() ? 0 : m_path.back().node, *step_el, m_ancestors);
            const auto found = m_nodes.emplace(m_key, static_cast<std::uint32_t>(m_nodes.size() + 1)).first;
            m_path.push_back({step_el, found->second});
        };
        while(!m_path.empty() && m_path.back().el != el && m_path.back().el != parent.get())
        {
            m_path.pop_back();
        }
        if(m_path.empty())
        {
            std::vector<const html_tag*> chain;
            for(element::ptr up = parent; up; up = up->parent())
            {
                const auto* tag = dynamic_cast<const html_tag*>(up.get());
                assert(tag);
                chain.push_back(tag);
            }
            std::for_each(chain.rbegin(), chain.rend(), enter);
        }
        if(m_path.empty() || m_path.back().el != el)
        {
            enter(el);
        }
        return m_path.back().node;
    }

    const selector_matches::match_vector& selector_matches::find(html_tag& el)
    {
        const element::ptr parent = el.parent();

        make_key(find_node(dynamic_cast<const html_tag*>(parent.get())), el, m_own);
        const auto [found, added] = m_matches.try_emplace(m_key);
        if(added)
        {
            selector_lookup::index_vector candidates;
            m_rules->lookup().candidates(el.tag(), el.id(), el.classes(), el.attributes(), candidates);
            for(const std::uint32_t index : candidates)
            {
                const css_selector& selector = *m_rules->selectors()[index];
                const bool          again    = m_siblings[index];
                const int           result   = again ? el.select(selector.m_right, false) : el.select(selector, false);
                if(result != select_no_match)
                {
                    found->second.push_back({index, result, again});
                }
            }
        }
        return found->second;
    }

} // namespace litehtml
