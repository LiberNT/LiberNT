
add_executable(mssign32_apitest SignerSign.c SubjectProvider.c testlist.c)
set_module_type(mssign32_apitest win32cui)
add_importlibs(mssign32_apitest wintrust crypt32 ncrypt advapi32 msvcrt kernel32)
add_rostests_file(TARGET mssign32_apitest)
