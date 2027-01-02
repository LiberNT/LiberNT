
add_executable(wininet_apitest FtpListing.c HeadCache.c InternetOpen.c KeepAliveQuery.c MiscExports.c PasswordDialog.c ProxyTunnel.c QueryNumber.c RequestFragment.c StatusCodeSize.c UrlCacheSyncTime.c UrlScheme.c testlist.c)
target_link_libraries(wininet_apitest wine)
set_module_type(wininet_apitest win32cui)
#add_delay_importlibs(wininet_apitest wininet)
add_delay_importlibs(wininet_apitest wininet ws2_32)
add_importlibs(wininet_apitest advapi32 shell32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET wininet_apitest)
