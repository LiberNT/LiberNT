#ifndef LITEHTML_EL_BEFORE_AFTER_H
#define LITEHTML_EL_BEFORE_AFTER_H

#include "html_tag.h"

namespace litehtml
{
    class el_before_after_base : public html_tag
    {
      public:
        el_before_after_base(const std::shared_ptr<document>& doc, bool before);

        void compute_styles(bool recursive = true) override;

        bool generate_content(int& quote_depth) override;

      private:
        using piece = std::pair<bool, std::string>; // whether it is the address of an image, or text

        void               add_text(const std::string& txt);
        void               add_image(const std::string& url);
        void               add_function(const std::string& fnc, const std::string& params, std::vector<piece>& pieces);
        void               parse_content(const std::string& content, int& quote_depth, std::vector<piece>& pieces);
        static std::string convert_escape(const char* txt);

        std::vector<piece> m_pieces;
    };

    class el_before : public el_before_after_base
    {
      public:
        explicit el_before(const std::shared_ptr<document>& doc) :
            el_before_after_base(doc, true)
        {
        }
    };

    class el_after : public el_before_after_base
    {
      public:
        explicit el_after(const std::shared_ptr<document>& doc) :
            el_before_after_base(doc, false)
        {
        }
    };
} // namespace litehtml

#endif // LITEHTML_EL_BEFORE_AFTER_H
