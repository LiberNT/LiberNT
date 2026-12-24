
#define STANDALONE
#include <wine/test.h>

extern void func_descriptor_set_out_of_memory(void);
extern void func_descriptor_variable_count(void);
extern void func_driver_objects(void);
extern void func_loader(void);
extern void func_software_present(void);

const struct test winetest_testlist[] =
{
    { "descriptor_set_out_of_memory", func_descriptor_set_out_of_memory },
    { "descriptor_variable_count", func_descriptor_variable_count },
    { "driver_objects", func_driver_objects },
    { "loader", func_loader },
    { "software_present", func_software_present },
    { 0, 0 }
};
