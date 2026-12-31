#ifndef LITEHTML_STYLESHEET_H
#define LITEHTML_STYLESHEET_H

#include <cassert>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "css_selector.h"
#include "css_tokenizer.h"
#include "types.h"

namespace litehtml
{

    // https://www.w3.org/TR/cssom-1/#css-declarations
    struct raw_declaration
    {
        using vector = std::vector<raw_declaration>;

        // property name
        std::string name;
        // default value is specified here to get rid of gcc warning "missing initializer for member"
        css_token_vector value;

        bool important = false;

        operator bool() const
        {
            return name != "";
        }
    };

    // intermediate half-parsed rule that is used internally by the parser
    class raw_rule
    {
      public:
        using ptr    = std::shared_ptr<raw_rule>;
        using vector = std::vector<ptr>;

        enum rule_type
        {
            qualified,
            at
        };

        raw_rule(rule_type _type, std::string _name = {}) :
            type(_type),
            name(std::move(_name))
        {
        }

        rule_type type;
        // An at-rule has a name, a prelude consisting of a list of component values, and an optional block consisting
        // of a simple {} block.
        std::string name;
        // https://www.w3.org/TR/css-syntax-3/#qualified-rule
        // A qualified rule has a prelude consisting of a list of component values, and a block consisting of a simple
        // {} block. Note: Most qualified rules will be style rules, where the prelude is a selector and the block a
        // list of declarations.
        css_token_vector prelude;
        css_token        block;
    };

    // https://drafts.csswg.org/css-cascade-5/#cascade-layers
    // A node of the cascade layer tree of one stylesheet. Rules that are not inside any @layer rule belong to the
    // implicit outer layer, which is the css::m_outer_layer node.
    class css_layer
    {
      public:
        using ptr = std::shared_ptr<css_layer>;

        // Segment name; empty for anonymous layers.
        std::string name;
        css_layer*  parent = nullptr;
        // Nested layers in declaration order.
        std::vector<ptr> children;
        // Anonymous layers are unique per declaration and cannot be referenced by name.
        bool anonymous = false;
        // Position in the flattened layer order, assigned by css::sort_selectors. Rules declared directly in a
        // layer are sorted after the rules of its nested layers (the implicit sub-layer). Unlayered rules get
        // the last position.
        std::uint32_t order = 0;
    };

    // string_id is an enum, so the hash of its underlying type is used for the selector lookup buckets.
    struct string_id_hash
    {
        std::size_t operator()(string_id id) const noexcept
        {
            return std::hash<int>()(static_cast<int>(id));
        }
    };

    // Indexes the selectors of one stylesheet by the constraint their right-most compound selector puts on the
    // element itself. The style application then visits only the selectors that can match an element instead of
    // the whole selector list, which is what makes the style computation of large style sheets expensive.
    class selector_lookup
    {
      public:
        using index_vector = std::vector<std::uint32_t>;
        using bucket_map   = std::unordered_map<string_id, index_vector, string_id_hash>;

        // Builds the index in the current selector order. That order is the cascade order in which the matched
        // selectors have to be applied, so the selectors must not be reordered afterwards.
        void build(const css_selector::vector& selectors);

        void invalidate()
        {
            m_built = false;
        }

        bool built() const
        {
            return m_built;
        }

        // Fills out with the selectors that can match an element with the given tag, id, classes and attributes,
        // in ascending (cascade) order. Every selector is reported at most once.
        void candidates(string_id tag, string_id id, const std::vector<string_id>& classes,
                        const attributes_list& attributes, index_vector& out) const;

        // Selectors whose right-most compound selector holds a scope-limited ::selection pseudo-element.
        const index_vector& selection_selectors() const
        {
            return m_selection_selectors;
        }

      private:
        static const index_vector& find_bucket(const bucket_map& buckets, string_id key);

        bucket_map   m_by_id;
        bucket_map   m_by_class;
        bucket_map   m_by_tag;
        bucket_map   m_by_attr;
        index_vector m_universal;
        index_vector m_selection_selectors;
        bool         m_built = false;
    };

    class css;
    class html_tag;

    // Remembers which selectors of a sorted stylesheet match an element. The answer only depends on the element and
    // its ancestors, and only on those of their classes, ids and attributes that a selector mentions, so it is the
    // same for every element that looks the same to the stylesheet, also in a later document. Selectors with a
    // sibling combinator are only remembered as candidates. Not for use by two threads at the same time.
    class selector_matches
    {
      public:
        struct match
        {
            std::uint32_t index  = 0;     // position in css::selectors()
            int           result = 0;     // what html_tag::select() returned without pseudo-classes
            bool          again  = false; // depends on siblings, has to be selected again
        };
        using match_vector = std::vector<match>;

        explicit selector_matches(std::shared_ptr<const css> rules);

        bool made_for(const std::shared_ptr<const css>& rules) const
        {
            return m_rules == rules;
        }

        // Has to be called before the elements of another document are looked up.
        void begin();

        // The matches in cascade order. The reference is valid until the next call of begin().
        const match_vector& find(html_tag& el);

        // Number of different elements looked up so far.
        std::size_t size() const
        {
            return m_matches.size();
        }

      private:
        struct mentioned
        {
            std::unordered_set<string_id, string_id_hash> ids;
            std::unordered_set<string_id, string_id_hash> classes;
            std::unordered_set<std::string>               attributes;

            void add(const css_element_selector& selector);
        };

        struct step
        {
            const html_tag* el;
            std::uint32_t   node;
        };

        void          make_key(std::uint32_t parent, const html_tag& el, const mentioned& names);
        std::uint32_t find_node(const html_tag* el);

        std::shared_ptr<const css>                     m_rules;
        mentioned                                      m_own;       // names in the right-most compound selectors
        mentioned                                      m_ancestors; // names in all other compound selectors
        std::vector<bool>                              m_siblings;  // selectors with a sibling combinator
        std::unordered_map<std::string, std::uint32_t> m_nodes;
        std::unordered_map<std::string, match_vector>  m_matches;
        std::vector<step>                              m_path;
        std::string                                    m_key;
    };

    class css
    {
        css_selector::vector m_selectors;
        // Unlayered rules. Its children are the top-level cascade layers.
        css_layer m_outer_layer;
        // Origin scope of the declarations parsed by this stylesheet, see cascade_scope.
        std::uint32_t m_cascade_scope = cascade_scope_author;
        // Selector index used by the style application. It is built by sort_selectors() because it depends on
        // the selector order.
        selector_lookup m_lookup;
        // Set when the rules were taken over from another stylesheet, which then owns the layers and the lookup.
        std::shared_ptr<const css> m_origin;
        // Owns the layers of the rules that were joined with others.
        std::shared_ptr<const css> m_layers;
        std::int64_t               m_next_order = 0;
        bool                       m_has_import = false;
        std::shared_ptr<selector_matches> m_matches;

      public:
        const css_selector::vector& selectors() const
        {
            return m_selectors;
        }

        const selector_lookup& lookup() const
        {
            return m_origin ? m_origin->m_lookup : m_lookup;
        }

        // Matches of the shared rules, only set while they are applied to a whole document.
        void set_matches(const std::shared_ptr<selector_matches>& matches)
        {
            m_matches = matches;
        }

        selector_matches* matches() const
        {
            return m_matches.get();
        }

        bool has_import() const
        {
            return m_has_import;
        }

        // Shares the sorted rules of origin, which must not change anymore. Whether a media query applies is
        // state of one document, so the rules with a media query are copied and use the lists returned here.
        media_query_list_list::vector share(const std::shared_ptr<const css>& origin);

        // The same when these rules are shared already and all of them are in rules too. The others are returned in
        // added, which can only be used to look them up. Nothing changes when this fails.
        bool share_more(const std::shared_ptr<const css>& rules, css& added, media_query_list_list::vector& lists);

        // Sorts the rules of added, which must not have layers, into those of origin that are kept.
        static std::shared_ptr<css> join(const std::shared_ptr<const css>& origin, css& added,
                                         const std::function<bool(const css_selector::ptr&)>& keep);

        // Rules that are parsed from now on come after all rules with a lower order.
        void set_next_order(std::int64_t order)
        {
            m_next_order = order;
        }

        // Gives unsorted selectors the next orders. Fails for layers without a name, which are not shared by copies.
        bool move_rules(std::size_t first, std::size_t last);

        bool has_layers() const
        {
            return !m_outer_layer.children.empty();
        }

        void set_cascade_scope(std::uint32_t scope)
        {
            m_cascade_scope = scope;
        }

        template <class Input>
        void parse_css_stylesheet(const Input& input, const std::string& baseurl, const std::shared_ptr<document>& doc,
                                  const media_query_list_list::ptr& media = nullptr, bool top_level = true,
                                  css_layer* layer = nullptr);

        // The layers are counted from first_layer.
        void sort_selectors(std::uint32_t first_layer = 0);

      private:
        void parse_raw_rules(const raw_rule::vector& rules, const std::string& baseurl,
                             const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                             bool top_level, css_layer* layer);
        bool parse_style_rule(const raw_rule::ptr& rule, const std::string& baseurl,
                              const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                              css_layer* layer);
        bool parse_import_rule(const raw_rule::ptr& rule, const std::string& baseurl,
                               const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                               css_layer* layer);
        // https://drafts.csswg.org/css-cascade-5/#at-layer
        void       parse_layer_statement(const raw_rule::ptr& rule, css_layer* parent);
        void       parse_layer_block(const raw_rule::ptr& rule, const std::string& baseurl,
                                     const std::shared_ptr<document>& doc, const media_query_list_list::ptr& media,
                                     css_layer* parent, bool& import_allowed);
        css_layer* find_or_create_layer(css_layer* parent, const std::vector<std::string>& name);
        css_layer* create_anonymous_layer(css_layer* parent);
        bool       is_before(const css_selector& v1, const css_selector& v2) const;
        void       flatten_layers(css_layer& layer, std::uint32_t& order);
        void       add_selector(const css_selector::ptr& selector);
    };

    inline void css::add_selector(const css_selector::ptr& selector)
    {
        assert(!m_origin);
        selector->m_order = m_next_order++;
        m_selectors.push_back(selector);
        m_lookup.invalidate();
    }

} // namespace litehtml

#endif // LITEHTML_STYLESHEET_H
