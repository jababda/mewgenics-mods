/* Just enough of windows.h to compile src/main.c on Linux for test/test_process.c. */
#ifndef FAKE_WINDOWS_H
#define FAKE_WINDOWS_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define __cdecl
#define APIENTRY
#define TRUE 1
#define MAX_PATH 260
#define DLL_PROCESS_ATTACH 1
typedef int BOOL; typedef uint32_t DWORD; typedef void* HMODULE; typedef void* LPVOID; typedef const void* LPCVOID;
typedef uintptr_t UINT_PTR; typedef size_t SIZE_T; typedef long long (*FARPROC)(void);
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_WRITECOPY 0x08
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_WRITECOPY 0x80
#define PAGE_GUARD 0x100
#define MEM_COMMIT 0x1000
typedef struct { void* BaseAddress; void* AllocationBase; DWORD AllocationProtect; SIZE_T RegionSize; DWORD State; DWORD Protect; DWORD Type; } MEMORY_BASIC_INFORMATION;
typedef struct { uint16_t e_magic; uint16_t pad[29]; int32_t e_lfanew; } IMAGE_DOS_HEADER;
typedef struct { uint16_t Machine, NumberOfSections; DWORD TimeDateStamp, a, b; uint16_t c, d; } IMAGE_FILE_HEADER;
typedef struct { uint8_t pad[56]; DWORD SizeOfImage; } IMAGE_OPTIONAL_HEADER64;
typedef struct { DWORD Signature; IMAGE_FILE_HEADER FileHeader; IMAGE_OPTIONAL_HEADER64 OptionalHeader; } IMAGE_NT_HEADERS64;
SIZE_T VirtualQuery(LPCVOID p, MEMORY_BASIC_INFORMATION* m, SIZE_T n);
DWORD GetTickCount(void);
DWORD GetModuleFileNameA(HMODULE h, char* b, DWORD n);
unsigned GetPrivateProfileIntA(const char* s, const char* k, int d, const char* f);
HMODULE GetModuleHandleA(const char* n);
FARPROC GetProcAddress(HMODULE h, const char* n);
BOOL DisableThreadLibraryCalls(HMODULE h);
#endif
