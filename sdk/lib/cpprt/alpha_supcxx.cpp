#include <stddef.h>
#include <stdint.h>

extern "C" {
void * __cdecl malloc(size_t size);
void __cdecl free(void *ptr);
void __cdecl abort(void);
}

namespace std {
class type_info {
public:
    virtual ~type_info();
    const char *__name;
protected:
    explicit type_info(const char *n) : __name(n) {}
};
type_info::~type_info() {}

class __node_alloc {
public:
    static void *_M_allocate(size_t &n);
    static void _M_deallocate(void *p, size_t n);
};

void *__node_alloc::_M_allocate(size_t &n)
{
    return malloc(n ? n : 1);
}

void __node_alloc::_M_deallocate(void *p, size_t)
{
    if (p) free(p);
}

void __stl_throw_out_of_range(const char *)
{
    abort();
}

void __stl_throw_length_error(const char *)
{
    abort();
}
}

namespace __cxxabiv1 {
class __class_type_info : public std::type_info {
public:
    explicit __class_type_info(const char *n) : std::type_info(n) {}
    virtual ~__class_type_info();
};
__class_type_info::~__class_type_info() {}

class __si_class_type_info : public __class_type_info {
public:
    const __class_type_info *__base_type;
    explicit __si_class_type_info(const char *n, const __class_type_info *b)
        : __class_type_info(n), __base_type(b) {}
    virtual ~__si_class_type_info();
};
__si_class_type_info::~__si_class_type_info() {}

class __vmi_class_type_info : public __class_type_info {
public:
    unsigned int __flags;
    unsigned int __base_count;
    explicit __vmi_class_type_info(const char *n, int f)
        : __class_type_info(n), __flags((unsigned int)f), __base_count(0) {}
    virtual ~__vmi_class_type_info();
};
__vmi_class_type_info::~__vmi_class_type_info() {}
}

extern "C" {
int __cxa_guard_acquire(uint64_t *guard)
{
    return (*(volatile unsigned char *)guard == 0) ? 1 : 0;
}

void __cxa_guard_release(uint64_t *guard)
{
    *(volatile unsigned char *)guard = 1;
}

void __cxa_guard_abort(uint64_t *guard)
{
    (void)guard;
}

void __cxa_deleted_virtual(void)
{
    abort();
}

void *__cxa_allocate_exception(size_t thrown_size)
{
    return malloc(thrown_size ? thrown_size : 1);
}

void __cxa_free_exception(void *thrown_exception)
{
    if (thrown_exception) free(thrown_exception);
}

void __cxa_throw(void *thrown_exception, void *tinfo, void (*dest)(void *))
{
    (void)thrown_exception;
    (void)tinfo;
    (void)dest;
    abort();
}

void *__cxa_begin_catch(void *exc)
{
    return exc;
}

void __cxa_end_catch(void)
{
}

void __cxa_rethrow(void)
{
    abort();
}

int __gxx_personality_sj0(int version, int actions, uint64_t exc_class, void *ue_header, void *context)
{
    (void)version; (void)actions; (void)exc_class; (void)ue_header; (void)context;
    return 8;
}

int __gxx_personality_v0(int version, int actions, uint64_t exc_class, void *ue_header, void *context)
{
    (void)version; (void)actions; (void)exc_class; (void)ue_header; (void)context;
    return 8;
}

void _Unwind_Resume(void *exc)
{
    (void)exc;
    abort();
}

void _Unwind_SjLj_Register(void *fc) { (void)fc; }
void _Unwind_SjLj_Unregister(void *fc) { (void)fc; }
void _Unwind_SjLj_Resume(void *exc) { (void)exc; abort(); }

void __cxa_call_terminate(void *ue_header)
{
    (void)ue_header;
    abort();
}

void __cxa_throw_bad_array_new_length(void)
{
    abort();
}

void *__dynamic_cast(const void *sub, const void *src, const void *dst, ptrdiff_t src2dst_offset)
{
    (void)sub; (void)src; (void)dst; (void)src2dst_offset;
    return 0;
}
}
