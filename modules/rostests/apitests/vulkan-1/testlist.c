
#define STANDALONE
#include <wine/test.h>

extern void func_descriptor_set_out_of_memory(void);
extern void func_descriptor_variable_count(void);
extern void func_driver_objects(void);

const struct test winetest_testlist[] =
{
    { "descriptor_set_out_of_memory", func_descriptor_set_out_of_memory },
    { "descriptor_variable_count", func_descriptor_variable_count },
    { "driver_objects", func_driver_objects },
    { 0, 0 }
};
