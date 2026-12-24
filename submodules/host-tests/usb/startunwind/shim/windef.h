#ifndef HOSTSHIM_WINDEF_H
#define HOSTSHIM_WINDEF_H
/* minimal windef for kernel-adjacent usb headers */
#ifndef WINAPI
#define WINAPI __stdcall
#endif
#ifndef DECLSPEC_IMPORT
#define DECLSPEC_IMPORT
#endif
typedef uint32_t UINT;
typedef uint16_t US;
typedef void *HINSTANCE;
typedef int WINBOOL;
typedef uint16_t *PWSTR_WIN;
#endif
