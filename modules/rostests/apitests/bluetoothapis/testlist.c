#define STANDALONE
#include <apitest.h>

extern void func_BluetoothAuthenticateDeviceEx(void);

const struct test winetest_testlist[] =
{
    { "BluetoothAuthenticateDeviceEx", func_BluetoothAuthenticateDeviceEx },
    { 0, 0 }
};
