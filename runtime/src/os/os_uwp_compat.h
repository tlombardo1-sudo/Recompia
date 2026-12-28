// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox / UWP builds only, force-included (runtime/CMakeLists.txt): the calls the SDK hides from apps.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <string>

// Exported by WindowsApp.lib and tested on Series X (write watching); only the declarations are hidden.
extern "C" __declspec(dllimport) PVOID WINAPI AddVectoredExceptionHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler);
extern "C" __declspec(dllimport) ULONG WINAPI RemoveVectoredExceptionHandler(PVOID handle);

// Tested on Series X at fixed addresses: not in the app import library, so it is looked up in the module that has it.
inline LPVOID WINAPI MapViewOfFileEx(HANDLE section, DWORD access, DWORD off_hi, DWORD off_lo, SIZE_T size, LPVOID at) {
    using Fn = LPVOID(WINAPI*)(HANDLE, DWORD, DWORD, DWORD, SIZE_T, LPVOID);
    static const Fn fn = [] {
        MEMORY_BASIC_INFORMATION mbi{};
        VirtualQuery(reinterpret_cast<const void*>(&CloseHandle), &mbi, sizeof mbi);
        return reinterpret_cast<Fn>(GetProcAddress(static_cast<HMODULE>(mbi.AllocationBase), "MapViewOfFileEx"));
    }();
    if (!fn) { SetLastError(ERROR_PROC_NOT_FOUND); return nullptr; }
    return fn(section, access, off_hi, off_lo, size, at);
}

inline HANDLE WINAPI CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                                 DWORD flags, HANDLE) {
    CREATEFILE2_EXTENDED_PARAMETERS p{};
    p.dwSize = sizeof p;
    p.dwFileAttributes = flags & 0xFFFF;
    p.dwFileFlags = flags & 0xFFFF0000;
    p.lpSecurityAttributes = sa;
    return CreateFile2(name, access, share, disposition, &p);
}

inline HANDLE WINAPI CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                                 DWORD flags, HANDLE tmpl) {
    wchar_t wide[1024];
    if (!MultiByteToWideChar(CP_ACP, 0, name, -1, wide, 1024)) return INVALID_HANDLE_VALUE;
    return CreateFileW(wide, access, share, sa, disposition, flags, tmpl);
}

// No message boxes: the text goes to the debugger (the runtime has already logged these errors).
#ifndef MB_OK
#define MB_OK 0x0u
#define MB_ICONERROR 0x10u
#define MB_SETFOREGROUND 0x10000u
#define MB_TOPMOST 0x40000u
#endif
inline int WINAPI MessageBoxA(HWND, LPCSTR text, LPCSTR, UINT) { OutputDebugStringA(text); return 1; }

inline BOOL WINAPI IsBadReadPtr(const void* p, UINT_PTR size) {
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return TRUE;
    return static_cast<const char*>(p) + size > static_cast<const char*>(m.BaseAddress) + m.RegionSize;
}

// Crash reports lose the reserved stack for overflows.
inline BOOL WINAPI SetThreadStackGuarantee(PULONG) { return TRUE; }
