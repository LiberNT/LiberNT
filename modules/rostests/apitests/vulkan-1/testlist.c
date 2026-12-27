
#define STANDALONE
#include <wine/test.h>

extern void func_compute(void);
extern void func_descriptor_set_out_of_memory(void);
extern void func_descriptor_variable_count(void);
extern void func_driver_objects(void);
extern void func_software_present(void);
extern void func_triangle(void);

const struct test winetest_testlist[] =
{
    { "compute", func_compute },
    { "descriptor_set_out_of_memory", func_descriptor_set_out_of_memory },
    { "descriptor_variable_count", func_descriptor_variable_count },
    { "driver_objects", func_driver_objects },
    { "software_present", func_software_present },
    { "triangle", func_triangle },
    { 0, 0 }
};
