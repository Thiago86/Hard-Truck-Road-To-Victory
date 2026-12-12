typedef unsigned long ULONG_PTR;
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
typedef struct { DWORD cb; LPSTR a, b, c; DWORD d[8]; WORD e, f; void *g; HANDLE hStdInput, hStdOutput, hStdError; DWORD dwFlags; } STARTUPINFOA;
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

unsigned timeBeginPeriod(unsigned);

typedef union { struct { unsigned LowPart; int HighPart; }; long long QuadPart; } LARGE_INTEGER;
int QueryPerformanceCounter(LARGE_INTEGER*); int QueryPerformanceFrequency(LARGE_INTEGER*);
typedef void *HDC; typedef void *HBITMAP; typedef void *HGDIOBJ;
typedef struct { unsigned biSize; int biWidth, biHeight; unsigned short biPlanes, biBitCount; unsigned biCompression, biSizeImage; int biXPelsPerMeter, biYPelsPerMeter; unsigned biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; } BITMAPINFO;
HDC GetDC(void*); HDC CreateCompatibleDC(HDC); HBITMAP CreateCompatibleBitmap(HDC,int,int); HGDIOBJ SelectObject(HDC,HGDIOBJ);
int BitBlt(HDC,int,int,int,int,HDC,int,int,unsigned); int GetDIBits(HDC,HBITMAP,unsigned,unsigned,void*,BITMAPINFO*,unsigned);
int DeleteObject(HGDIOBJ); int DeleteDC(HDC); int ReleaseDC(void*,HDC); int CreateDirectoryA(const char*,void*);
/* v30 extras (mock) */
#ifndef MOCK_V30
#define MOCK_V30
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FALSE 0
#define TRUE 1
typedef struct { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; } MONITORINFO; typedef void *HFONT, *HMONITOR, *HGDIOBJ;
#define LOWORD(l) ((WORD)((l) & 0xffff))
#define HIWORD(l) ((WORD)(((l) >> 16) & 0xffff))
#define MAKELONG(a,b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define WM_COMMAND 0x111
#define WM_CLOSE 0x10
#define WM_MOUSEACTIVATE 0x21
#define WM_SETFONT 0x30
#define MA_NOACTIVATE 3
#define CBN_SELCHANGE 1
#define CB_GETCURSEL 0x147
#define CB_ADDSTRING 0x143
#define CB_SETCURSEL 0x14e
#define SW_HIDE 0
#define SW_SHOWNOACTIVATE 4
#define WS_CHILD 0x40000000
#define WS_VISIBLE 0x10000000
#define WS_POPUP 0x80000000u
#define WS_CAPTION 0xC00000
#define WS_VSCROLL 0x200000
#define CBS_DROPDOWNLIST 3
#define BS_PUSHBUTTON 0
#define WS_EX_TOPMOST 8
#define WS_EX_NOACTIVATE 0x8000000
#define WS_EX_TOOLWINDOW 0x80
#define DEFAULT_GUI_FONT 17
#define BLACK_BRUSH 4
#define COLOR_BTNFACE 15
#define IDC_ARROW ((LPCSTR)32512)
#define VK_F5 0x74
#define PM_REMOVE 1
#define QS_ALLINPUT 0x4ff
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define GCL_HBRBACKGROUND (-10)
#define GWL_STYLE (-16)
#define HWND_TOP ((HWND)0)
#define HWND_TOPMOST ((HWND)-1)
#define SWP_NOMOVE 2
#define SWP_NOSIZE 1
#define SWP_NOACTIVATE 0x10
#define SWP_FRAMECHANGED 0x20
#define SWP_SHOWWINDOW 0x40
#define MONITOR_DEFAULTTONEAREST 2
HWND CreateWindowExA(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
LRESULT SendMessageA(HWND, UINT, WPARAM, LPARAM); BOOL ShowWindow(HWND, int); BOOL IsWindowVisible(HWND); BOOL IsWindow(HWND);
BOOL SetWindowPos(HWND, HWND, int, int, int, int, UINT); HGDIOBJ GetStockObject(int); LONG SetClassLongA(HWND, int, LONG);
BOOL InvalidateRect(HWND, const RECT *, BOOL); BOOL UpdateWindow(HWND); BOOL GetWindowRect(HWND, RECT *); int GetSystemMetrics(int);
BOOL GetMonitorInfoA(HMONITOR, MONITORINFO *); HMONITOR MonitorFromWindow(HWND, DWORD); HCURSOR LoadCursorA(HINSTANCE, LPCSTR);
UINT GetPrivateProfileIntA(LPCSTR, LPCSTR, int, LPCSTR); BOOL WritePrivateProfileStringA(LPCSTR, LPCSTR, LPCSTR, LPCSTR);
DWORD GetModuleFileNameA(HMODULE, LPSTR, DWORD); short GetAsyncKeyState(int); unsigned long long GetTickCount64(void); DWORD GetFileAttributesA(LPCSTR);
DWORD MsgWaitForMultipleObjects(DWORD, const HANDLE *, BOOL, DWORD, DWORD);
BOOL GetCursorPos(POINT *); BOOL SetCursorPos(int, int); int IsBadReadPtr(const void *, size_t);
#endif
#ifndef MOCK_L
#define MOCK_L
#define CREATE_NO_WINDOW 0x08000000
typedef void *HKEY; typedef unsigned char BYTE; typedef struct { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; } SECURITY_ATTRIBUTES;
#define HKEY_CURRENT_USER ((HKEY)0x80000001) 
#define KEY_SET_VALUE 2
#define ERROR_SUCCESS 0
#define REG_SZ 1
#define MB_OK 0
#define MB_ICONERROR 0x10
#define STARTF_USESTDHANDLES 0x100
#define STD_INPUT_HANDLE ((DWORD)-10)
#define GENERIC_WRITE 0x40000000
#define FILE_SHARE_READ 1
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
long RegCreateKeyExA(HKEY, LPCSTR, DWORD, LPSTR, DWORD, DWORD, void *, HKEY *, DWORD *); long RegSetValueExA(HKEY, LPCSTR, DWORD, DWORD, const BYTE *, DWORD); long RegCloseKey(HKEY);
int MessageBoxA(HWND, LPCSTR, LPCSTR, UINT); HANDLE CreateFileA(LPCSTR, DWORD, DWORD, SECURITY_ATTRIBUTES *, DWORD, DWORD, HANDLE); HANDLE GetStdHandle(DWORD);
BOOL CreateProcessA(LPCSTR, LPSTR, void *, void *, BOOL, DWORD, void *, LPCSTR, STARTUPINFOA *, PROCESS_INFORMATION *);
#define WINAPI
typedef struct { DWORD dwFileAttributes; DWORD a[6]; DWORD nFileSizeHigh, nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
enum { GetFileExInfoStandard };
BOOL GetFileAttributesExA(const char*, int, void*);
#define BM_GETCHECK 0xF0
#define BM_SETCHECK 0xF1
#define BST_CHECKED 1
#define BST_UNCHECKED 0
#define BS_AUTOCHECKBOX 3
#endif
#ifndef MOCK_TLH
#define MOCK_TLH
#endif
#define MB_ICONWARNING 0x30
#define MB_TOPMOST 0x40000
#define MB_SETFOREGROUND 0x10000
#define PROCESS_TERMINATE 1
#define WS_EX_WINDOWEDGE 0x100
#define WS_EX_CLIENTEDGE 0x200
#define WS_EX_DLGMODALFRAME 1
#define WS_EX_STATICEDGE 0x20000
#define GWL_EXSTYLE (-20)
#define SWP_NOZORDER 4
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_ESCAPE 0x1B
typedef struct { DWORD type; struct { WORD wVk, wScan; DWORD dwFlags, time; ULONG_PTR dwExtraInfo; } ki; } INPUT;
#define INPUT_KEYBOARD 1
#define KEYEVENTF_EXTENDEDKEY 1
#define KEYEVENTF_KEYUP 2
UINT SendInput(UINT, INPUT*, int);
