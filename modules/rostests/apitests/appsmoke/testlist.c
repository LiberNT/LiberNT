#define STANDALONE
#include <apitest.h>

extern void func_alert_wait(void);
extern void func_child_start(void);
extern void func_claude_code(void);
extern void func_d3d12_device(void);
extern void func_d3dkmt(void);
extern void func_dc_from_memory(void);
extern void func_display_mode(void);
extern void func_dll_directory(void);
extern void func_environment(void);
extern void func_file_dialog(void);
extern void func_file_dialog_rename(void);
extern void func_file_dialog_save_rename(void);
extern void func_opencl(void);
extern void func_opengl(void);
extern void func_opengl_mode_change(void);
extern void func_profile_appdata(void);
extern void func_profile_ntuser(void);
extern void func_program_folders(void);
extern void func_registry_security(void);
extern void func_saved_bitmap(void);
extern void func_shell_clipboard_paste(void);
extern void func_shell_drag_pixels(void);
extern void func_shell_drag_preview(void);
extern void func_shell_links(void);
extern void func_shell_namespace(void);
extern void func_shell_open_select(void);
extern void func_shell_paste_lifetime(void);
extern void func_shell_rename_backspace(void);
extern void func_shell_windows(void);
extern void func_os_version(void);
extern void func_sockets(void);
extern void func_suite(void);
extern void func_swap_chain(void);
extern void func_task_dialog(void);
extern void func_thread_start(void);
extern void func_window_dc(void);
extern void func_yield_fairness(void);

extern void func_DwmSettingsRussian(void);
extern void func_SettingsSidebarReselect(void);

const struct test winetest_testlist[] =
{
    { "DwmSettingsRussian", func_DwmSettingsRussian },
    { "SettingsSidebarReselect", func_SettingsSidebarReselect },
    { "alert_wait", func_alert_wait },
    { "child_start", func_child_start },
    { "claude_code", func_claude_code },
    { "d3d12_device", func_d3d12_device },
    { "d3dkmt", func_d3dkmt },
    { "dc_from_memory", func_dc_from_memory },
    { "display_mode", func_display_mode },
    { "dll_directory", func_dll_directory },
    { "environment", func_environment },
    { "file_dialog", func_file_dialog },
    { "file_dialog_rename", func_file_dialog_rename },
    { "file_dialog_save_rename", func_file_dialog_save_rename },
    { "opencl", func_opencl },
    { "opengl", func_opengl },
    { "opengl_mode_change", func_opengl_mode_change },
    { "os_version", func_os_version },
    { "profile_appdata", func_profile_appdata },
    { "profile_ntuser", func_profile_ntuser },
    { "program_folders", func_program_folders },
    { "registry_security", func_registry_security },
    { "saved_bitmap", func_saved_bitmap },
    { "shell_clipboard_paste", func_shell_clipboard_paste },
    { "shell_drag_pixels", func_shell_drag_pixels },
    { "shell_drag_preview", func_shell_drag_preview },
    { "shell_links", func_shell_links },
    { "shell_namespace", func_shell_namespace },
    { "shell_open_select", func_shell_open_select },
    { "shell_paste_lifetime", func_shell_paste_lifetime },
    { "shell_rename_backspace", func_shell_rename_backspace },
    { "shell_windows", func_shell_windows },
    { "sockets", func_sockets },
    { "suite", func_suite },
    { "swap_chain", func_swap_chain },
    { "task_dialog", func_task_dialog },
    { "thread_start", func_thread_start },
    { "window_dc", func_window_dc },
    { "yield_fairness", func_yield_fairness },
    { 0, 0 }
};
