// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox / UWP builds only, force-included (runtime/CMakeLists.txt): the calls the SDK hides from apps.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <string>
#include <cstring>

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

// [section] key=value, enough for the one setting read through this call.
inline DWORD WINAPI GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR def, LPSTR out, DWORD size, LPCSTR path) {
    std::string value = def ? def : "", line, data;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(f, buf, sizeof buf, &got, nullptr) && got) data.append(buf, got);
        CloseHandle(f);
    }
    auto trim = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    bool inside = false;
    if (data.rfind("\xEF\xBB\xBF", 0) == 0) data.erase(0, 3);
    for (size_t at = 0; at < data.size();) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        line = trim(data.substr(at, end - at));
        at = end + 1;
        if (line.size() > 1 && line.front() == '[' && line.back() == ']') {
            inside = !_stricmp(line.substr(1, line.size() - 2).c_str(), section);
        } else if (inside) {
            const size_t eq = line.find('=');
            if (eq != std::string::npos && !_stricmp(trim(line.substr(0, eq)).c_str(), key)) { value = trim(line.substr(eq + 1)); break; }
        }
    }
    if (!size) return 0;
    const DWORD n = static_cast<DWORD>(value.size() < size - 1 ? value.size() : size - 1);
    std::memcpy(out, value.data(), n);
    out[n] = 0;
    return n;
}

// Only the DLSS frame generation path asks for a window's instance, and that is not built for Xbox.
#ifndef GWLP_HINSTANCE
#define GWLP_HINSTANCE (-6)
#endif
inline LONG_PTR WINAPI GetWindowLongPtrW(HWND, int) { return 0; }

// Diagnostics and desktop conveniences an app cannot use: they report "nothing" and the callers carry on.
inline BOOL WINAPI QueryThreadCycleTime(HANDLE, PULONG64) { return FALSE; }
inline DWORD WINAPI GetGuiResources(HANDLE, DWORD) { return 0; }
#ifndef GR_GDIOBJECTS
#define GR_GDIOBJECTS 0
#define GR_USEROBJECTS 1
#endif
#ifndef TH32CS_SNAPTHREAD
#define TH32CS_SNAPTHREAD 0x4u
typedef struct tagTHREADENTRY32 {
    DWORD dwSize, cntUsage, th32ThreadID, th32OwnerProcessID;
    LONG tpBasePri, tpDeltaPri;
    DWORD dwFlags;
} THREADENTRY32, *LPTHREADENTRY32;
#endif
// Only ever called on the runtime's own process.
inline BOOL WINAPI ReadProcessMemory(HANDLE, LPCVOID from, LPVOID to, SIZE_T size, SIZE_T* done) {
    const bool ok = !IsBadReadPtr(from, size);
    if (ok) std::memcpy(to, from, size);
    if (done) *done = ok ? size : 0;
    return ok;
}
#ifndef UNDNAME_NO_ACCESS_SPECIFIERS
#define UNDNAME_NO_ALLOCATION_LANGUAGE 0x0010
#define UNDNAME_NO_ACCESS_SPECIFIERS 0x0080
#define UNDNAME_NO_MEMBER_TYPE 0x0200
#endif
inline DWORD WINAPI UnDecorateSymbolName(PCSTR, PSTR, DWORD, DWORD) { return 0; }
#ifndef HANDLE_FLAG_INHERIT
#define HANDLE_FLAG_INHERIT 0x1u
#endif
#ifndef STARTF_USESTDHANDLES
#define STARTF_USESTDHANDLES 0x100u
#endif
#ifndef SW_SHOWNORMAL
#define SW_SHOWNORMAL 1
#endif
inline HINSTANCE WINAPI ShellExecuteA(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT) { return nullptr; }
inline DWORD WINAPI CM_Get_Device_ID_List_SizeW(PULONG, PCWSTR, ULONG) { return 1; }
inline DWORD WINAPI CM_Get_Device_ID_ListW(PCWSTR, PWSTR, ULONG, ULONG) { return 1; }
// Timer resolution and the audio thread's priority class are left to the system.
inline UINT WINAPI timeBeginPeriod(UINT) { return 0; }
inline UINT WINAPI timeEndPeriod(UINT) { return 0; }
#ifndef AVRT_PRIORITY_HIGH
#define AVRT_PRIORITY_HIGH 1
#endif
inline HANDLE WINAPI AvSetMmThreadCharacteristicsW(LPCWSTR, LPDWORD) { return nullptr; }

// No thread snapshots: the per-thread reports come out empty. Priorities are left to the system.
inline HANDLE WINAPI CreateToolhelp32Snapshot(DWORD, DWORD) { return INVALID_HANDLE_VALUE; }
inline BOOL WINAPI Thread32First(HANDLE, THREADENTRY32*) { return FALSE; }
inline BOOL WINAPI Thread32Next(HANDLE, THREADENTRY32*) { return FALSE; }
inline BOOL WINAPI AvSetMmThreadPriority(HANDLE, int) { return FALSE; }
