/* mock minimo de windows.h, so para checar a sintaxe do winshim.c no Linux */
#ifndef MOCK_WINDOWS_H
#define MOCK_WINDOWS_H
#include <stdint.h>
#include <stddef.h>
#define WINAPI
#define CALLBACK
#define MAX_PATH 260
typedef void *HANDLE; typedef HANDLE HMODULE, HWND, HDC, HICON, HCURSOR, HBRUSH, HACCEL, HKEY, HRSRC, HGLOBAL, HINSTANCE, HMENU;
typedef unsigned int UINT, DWORD; typedef int BOOL; typedef long LONG; typedef unsigned long ULONG;
typedef uintptr_t WPARAM; typedef intptr_t LPARAM, LRESULT, LONG_PTR; typedef unsigned short ATOM, WORD; typedef void *LPVOID;
typedef const char *LPCSTR; typedef char *LPSTR; typedef DWORD *LPDWORD; typedef void *PVOID;
typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef DWORD (WINAPI *LPTHREAD_START_ROUTINE)(LPVOID);
typedef struct { LONG x, y; } POINT; typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { HWND hwnd; HWND hwndInsertAfter; int x, y, cx, cy; UINT flags; } WINDOWPOS;
typedef struct { LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style; LPCSTR lpszName; LPCSTR lpszClass; DWORD dwExStyle; } CREATESTRUCTA;
typedef struct { UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName; LPCSTR lpszClassName; } WNDCLASSA;
typedef struct { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore; BOOL fIncUpdate; unsigned char rgbReserved[32]; } PAINTSTRUCT;
#define WM_CREATE 0x0001
#define WM_NCCREATE 0x0081
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_WINDOWPOSCHANGED 0x0047
#define GWL_WNDPROC (-4)
#define GWLP_WNDPROC (-4)
#define LOAD_LIBRARY_AS_DATAFILE 0x2
typedef int (*FARPROC)(void);
HMODULE LoadLibraryA(LPCSTR); HMODULE LoadLibraryExA(LPCSTR, HANDLE, DWORD); FARPROC GetProcAddress(HMODULE, LPCSTR); HMODULE GetModuleHandleA(LPCSTR);
DWORD GetCurrentDirectoryA(DWORD, LPSTR); DWORD GetFullPathNameA(LPCSTR, DWORD, LPSTR, LPSTR *);
HRSRC FindResourceA(HMODULE, LPCSTR, LPCSTR); HGLOBAL LoadResource(HMODULE, HRSRC); LPVOID LockResource(HGLOBAL); DWORD SizeofResource(HMODULE, HRSRC);
LONG RegCreateKeyExA(HKEY, LPCSTR, DWORD, LPSTR, DWORD, DWORD, void *, HKEY *, LPDWORD); LONG RegOpenKeyExA(HKEY, LPCSTR, DWORD, DWORD, HKEY *);
ATOM RegisterClassA(const WNDCLASSA *); BOOL GetMessageA(MSG *, HWND, UINT, UINT); BOOL PeekMessageA(MSG *, HWND, UINT, UINT, UINT);
LRESULT DispatchMessageA(const MSG *); BOOL TranslateMessage(const MSG *); int TranslateAcceleratorA(HWND, HACCEL, MSG *); BOOL IsDialogMessageA(HWND, MSG *);
LRESULT DefWindowProcA(HWND, UINT, WPARAM, LPARAM); LRESULT CallWindowProcA(WNDPROC, HWND, UINT, WPARAM, LPARAM);
LONG_PTR SetWindowLongPtrA(HWND, int, LONG_PTR); LONG_PTR GetWindowLongPtrA(HWND, int); LONG SetWindowLongA(HWND, int, LONG); LONG GetWindowLongA(HWND, int);
HDC BeginPaint(HWND, PAINTSTRUCT *); BOOL EndPaint(HWND, const PAINTSTRUCT *); BOOL PtInRect(const RECT *, POINT); HWND WindowFromPoint(POINT);
HANDLE CreateThread(void *, size_t, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD);
typedef HANDLE HHOOK; typedef LRESULT (CALLBACK *HOOKPROC)(int, WPARAM, LPARAM);
typedef struct { CREATESTRUCTA *lpcs; HWND hwndInsertAfter; } CBT_CREATEWNDA;
HHOOK SetWindowsHookExA(int, HOOKPROC, HINSTANCE, DWORD); LRESULT CallNextHookEx(HHOOK, int, WPARAM, LPARAM);
void SetLastError(DWORD); BOOL GetClassInfoA(HINSTANCE, LPCSTR, WNDCLASSA *); BOOL UnregisterClassA(LPCSTR, HINSTANCE);
#endif
#ifndef VK_LBUTTON
#define VK_LBUTTON 1
#define VK_RBUTTON 2
#define VK_MBUTTON 4
#define VK_RCONTROL 0xA3
#define VK_RMENU 0xA5
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_HOME 0x24
#define VK_END 0x23
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_LEFT 0x25
#define VK_RIGHT 0x27
#define VK_UP 0x26
#define VK_DOWN 0x28
short GetAsyncKeyState(int);
unsigned MapVirtualKeyA(unsigned, unsigned);
unsigned GetTickCount(void);
#endif
char *_strdup(const char*); int _stricmp(const char*,const char*);
#ifndef MEM_RESERVE
#define MEM_RESERVE 0x2000
#define MEM_COMMIT 0x1000
#define PAGE_EXECUTE_READWRITE 0x40
#define INFINITE 0xFFFFFFFFu
#define TRUE 1
typedef struct { DWORD cb; } STARTUPINFOA;
typedef struct { HANDLE hProcess; HANDLE hThread; } PROCESS_INFORMATION;
int CreateProcessA(LPCSTR, char*, void*, void*, int, DWORD, void*, LPCSTR, STARTUPINFOA*, PROCESS_INFORMATION*);
LPCSTR GetCommandLineA(void); int SetEnvironmentVariableA(LPCSTR, LPCSTR); DWORD GetEnvironmentVariableA(LPCSTR, char*, DWORD);
DWORD WaitForSingleObject(HANDLE, DWORD); int GetExitCodeProcess(HANDLE, DWORD*); void ExitProcess(unsigned);
#endif
#ifndef MEMORY_BASIC_INFORMATION
typedef struct { void *BaseAddress, *AllocationBase; DWORD AllocationProtect; unsigned long RegionSize; DWORD State, Protect, Type; } MEMORY_BASIC_INFORMATION;
typedef unsigned long SIZE_T;
SIZE_T VirtualQuery(const void*, MEMORY_BASIC_INFORMATION*, SIZE_T);
DWORD GetLastError(void);
#endif
#define CREATE_SUSPENDED 4
void *VirtualAllocEx(HANDLE, void*, unsigned long, DWORD, DWORD); DWORD ResumeThread(HANDLE); int TerminateProcess(HANDLE, unsigned);
#ifndef EXCEPTION_POINTERS_DEFINED
#define EXCEPTION_POINTERS_DEFINED
typedef long LONG;
typedef struct { DWORD Eip, Esp, Ebp, Eax, Ebx, Ecx, Edx, Esi, Edi; } CONTEXT;
typedef struct { DWORD ExceptionCode; void *ExceptionAddress; DWORD NumberParameters; unsigned long ExceptionInformation[15]; } EXCEPTION_RECORD;
typedef struct { EXCEPTION_RECORD *ExceptionRecord; CONTEXT *ContextRecord; } EXCEPTION_POINTERS;
#define EXCEPTION_ACCESS_VIOLATION 0xC0000005
#define EXCEPTION_EXECUTE_HANDLER 1
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 4
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 2
typedef LONG (*PTOP_LEVEL_EXCEPTION_FILTER)(EXCEPTION_POINTERS*);
void *SetUnhandledExceptionFilter(PTOP_LEVEL_EXCEPTION_FILTER);
int GetModuleHandleExA(DWORD, LPCSTR, HMODULE*); DWORD GetModuleFileNameA(HMODULE, char*, DWORD);
#endif
int IsBadReadPtr(const void*, unsigned long);
