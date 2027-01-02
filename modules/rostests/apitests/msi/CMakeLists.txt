
add_executable(msi_apitest basicui.c columnsize.c database.c estimatedsize.c exeaction.c filesource.c installend.c msgbox.c multisz.c packageshare.c protectedfile.c reboot.c rollback.c shareddll.c targetdir.c textcolor.c testlist.c uiphase.c)
set_module_type(msi_apitest win32cui)
add_importlibs(msi_apitest msi ole32 advapi32 user32 gdi32 shell32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET msi_apitest)
