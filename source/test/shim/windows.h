// Linux 上で host.cpp を試験するための最小限の windows.h 代替
#pragma once
#include <cstdint>
#include <cwchar>
typedef uint32_t DWORD; typedef int BOOL; typedef unsigned int UINT; typedef unsigned char BYTE; typedef long HRESULT;
typedef const wchar_t* LPCWSTR; typedef const char* LPCSTR; typedef void* HWND; typedef void* HINSTANCE; typedef void* LPCVOID;
typedef void* HMENU; typedef void* HMODULE; typedef wchar_t* LPWSTR; typedef void* HANDLE; typedef void* LPVOID;
typedef uintptr_t WPARAM; typedef intptr_t LPARAM; typedef intptr_t LRESULT; typedef intptr_t LONG_PTR; typedef intptr_t INT_PTR;
typedef uint64_t ULONGLONG; typedef int64_t LONGLONG; typedef long LONG; typedef unsigned short WORD; typedef int INT;
#define WM_APP 0x8000
#define TRUE 1
#define FALSE 0
inline BOOL PostMessageW(HWND, UINT, WPARAM, LPARAM) { return TRUE; }
