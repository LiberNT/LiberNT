#include <stddef.h>
#include <exception>
#include <stdexcept>
#include <iostream>
#include <locale>
#include <sstream>

exception::exception() throw() {}
exception::exception(const char *const &) throw() {}
exception::~exception() throw() {}
const char *exception::what() const throw() { return ""; }

namespace std {
__Named_exception::__Named_exception(const string &)
{
    _M_name = _M_static_name;
    _M_static_name[0] = '\0';
}

__Named_exception::~__Named_exception() _STLP_NOTHROW_INHERENTLY {}

const char *__Named_exception::what() const _STLP_NOTHROW_INHERENTLY
{
    return _M_name ? _M_name : "";
}

runtime_error::~runtime_error() _STLP_NOTHROW_INHERENTLY {}

ios_base::ios_base()
    : _M_fmtflags(0), _M_iostate(0), _M_openmode(0), _M_seekdir(0),
      _M_exception_mask(0), _M_precision(6), _M_width(0), _M_locale(),
      _M_callbacks(0), _M_num_callbacks(0), _M_callback_index(0),
      _M_iwords(0), _M_num_iwords(0), _M_pwords(0), _M_num_pwords(0)
{}

ios_base::~ios_base() {}

void ios_base::_M_throw_failure() {}

locale ios_base::imbue(const locale &l)
{
    locale prev(_M_locale);
    _M_locale = l;
    return prev;
}

locale::locale() _STLP_NOTHROW : _M_impl(0) {}
locale::locale(const locale &o) _STLP_NOTHROW : _M_impl(o._M_impl) {}
locale::~locale() _STLP_NOTHROW {}
const locale &locale::operator=(const locale &o) _STLP_NOTHROW
{
    _M_impl = o._M_impl;
    return *this;
}

locale::facet *locale::_M_use_facet(const locale::id &) const
{
    return 0;
}

locale::id ctype<wchar_t>::id = { 0 };

namespace priv {
locale::id &_GetFacetId(const num_put<wchar_t, ostreambuf_iterator<wchar_t, char_traits<wchar_t> > > *)
{
    static locale::id np_id = { 0 };
    return np_id;
}
}

ostream cerr(0);
}
