#include <apitest.h>
#include <string.h>

START_TEST(memcpy_s)
{
    const unsigned char Source[] = {0x19, 0, 0x80, 0xf4};
    unsigned char Exact[] = {0x11, 0x22, 0x33, 0x44, 0xa5};
    unsigned char Partial[] = {0x11, 0x22, 0x33, 0x44, 0x55};
    const unsigned char Expected[] = {0x19, 0, 0x33, 0x44, 0x55};

    errno_t Status = memcpy_s(Exact, sizeof(Source), Source, sizeof(Source));
    ok(Status == 0, "Exact byte copy returned %d\n", Status);
    ok(memcmp(Exact, Source, sizeof(Source)) == 0, "Exact copy lost byte data\n");
    ok(Exact[sizeof(Source)] == 0xa5, "Exact copy changed the neighboring byte\n");

    Status = memcpy_s(Partial, sizeof(Partial), Source, 2);
    ok(Status == 0, "Partial byte copy returned %d\n", Status);
    ok(memcmp(Partial, Expected, sizeof(Partial)) == 0, "Partial copy did not preserve the tail\n");

    Status = memcpy_s(Partial, sizeof(Partial), Source, 0);
    ok(Status == 0, "Zero-byte copy returned %d\n", Status);
    ok(memcmp(Partial, Expected, sizeof(Partial)) == 0, "Zero-byte copy changed the destination\n");
}
