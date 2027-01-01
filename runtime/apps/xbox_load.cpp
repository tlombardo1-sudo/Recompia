// SPDX-License-Identifier: GPL-3.0-or-later
// Xbox: the game's code, compiled on the console into <game>\xbuild\pkp.dll (tools/xbox-compiler), loaded by hand - an app
// can only LoadLibrary what is in its own package - into memory it may make executable (codeGeneration). The DLL imports
// the runtime's functions from "pkp_rt.dll": here they are in this exe. Stands in for pkp_stub.cpp's main.
#if defined(NXRT_UWP)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Only their addresses are used (game-build/src/pkp_rt.def).
extern "C" {
#define NX_EXPORT(n) extern char n[];
#include "nx_exports.inc"
#undef NX_EXPORT
}

namespace {

struct Export { const char* name; void* at; };
const Export kRuntime[] = {
#define NX_EXPORT(n) {#n, reinterpret_cast<void*>(n)},
#include "nx_exports.inc"
#undef NX_EXPORT
};

std::wstring g_notes;
void note(const char* fmt, ...) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_notes.c_str(), L"a") || !f) return;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fclose(f);
}

template <class Fn> Fn system_fn(const char* name) {
    MEMORY_BASIC_INFORMATION mbi{};
    VirtualQuery(reinterpret_cast<const void*>(&CloseHandle), &mbi, sizeof mbi);
    return reinterpret_cast<Fn>(GetProcAddress(static_cast<HMODULE>(mbi.AllocationBase), name));
}

// The mingw C runtime patches its own data references with VirtualProtect, and may ask for write + execute.
BOOL WINAPI app_virtual_protect(LPVOID at, SIZE_T size, DWORD protect, PDWORD old) {
    if (protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY) protect = PAGE_READWRITE;
    ULONG was = 0;
    const BOOL ok = VirtualProtectFromApp(at, size, protect, &was);
    if (old) *old = was;
    return ok;
}

unsigned char* load(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) { note("load: no pkp.dll (build it with Recompia Compiler first)"); return nullptr; }
    _fseeki64(f, 0, SEEK_END);
    std::vector<unsigned char> file(static_cast<size_t>(_ftelli64(f)));
    _fseeki64(f, 0, SEEK_SET);
    const bool read = std::fread(file.data(), 1, file.size(), f) == file.size();
    std::fclose(f);
    if (!read || file.size() < 4096) { note("load: cannot read pkp.dll"); return nullptr; }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data() + dos->e_lfanew);
    const auto& opt = nt->OptionalHeader;
    auto* base = static_cast<unsigned char*>(VirtualAllocFromApp(nullptr, opt.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!base) { note("load: no memory for %lu MB of code, error %lu", opt.SizeOfImage >> 20, GetLastError()); return nullptr; }
    std::memcpy(base, file.data(), opt.SizeOfHeaders);
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        if (sec[i].SizeOfRawData)
            std::memcpy(base + sec[i].VirtualAddress, file.data() + sec[i].PointerToRawData, sec[i].SizeOfRawData);

    const ptrdiff_t delta = base - reinterpret_cast<unsigned char*>(opt.ImageBase);
    const auto& rel = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    for (DWORD at = 0; at < rel.Size;) {
        const auto* block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(base + rel.VirtualAddress + at);
        if (!block->SizeOfBlock) break;
        const auto* entry = reinterpret_cast<const WORD*>(block + 1);
        for (DWORD i = 0; i < (block->SizeOfBlock - sizeof *block) / 2; ++i)
            if ((entry[i] >> 12) == IMAGE_REL_BASED_DIR64)
                *reinterpret_cast<ULONGLONG*>(base + block->VirtualAddress + (entry[i] & 0xFFF)) += delta;
        at += block->SizeOfBlock;
    }

    using LoadFn = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
    const auto load_library = system_fn<LoadFn>("LoadLibraryExW");
    const auto& imports = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int missing = 0;
    for (const auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); imports.Size && d->Name; ++d) {
        const char* from = reinterpret_cast<const char*>(base + d->Name);
        const bool runtime = !_stricmp(from, "pkp_rt.dll");
        HMODULE module = nullptr;
        if (!runtime) {
            const std::wstring wide(from, from + std::strlen(from));
            if (load_library) module = load_library(wide.c_str(), nullptr, 0x800 /* system32 only */);
            if (!module) module = LoadPackagedLibrary(wide.c_str(), 0);
            if (!module) { note("load: cannot load %s, error %lu", from, GetLastError()); ++missing; continue; }
        }
        const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        auto* slot = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot) {
            const bool ordinal = IMAGE_SNAP_BY_ORDINAL64(name->u1.Ordinal);
            const char* fn = ordinal ? reinterpret_cast<const char*>(IMAGE_ORDINAL64(name->u1.Ordinal))
                                     : reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name;
            void* at = nullptr;
            if (runtime) {
                for (const Export& e : kRuntime)
                    if (!ordinal && !std::strcmp(e.name, fn)) at = e.at;
            } else if (!ordinal && !std::strcmp(fn, "VirtualProtect")) {
                at = reinterpret_cast<void*>(&app_virtual_protect);
            } else {
                at = reinterpret_cast<void*>(GetProcAddress(module, fn));
            }
            if (!at) { note("load: %s has no %s", from, ordinal ? "(ordinal)" : fn); ++missing; }
            slot->u1.Function = reinterpret_cast<ULONGLONG>(at);
        }
    }
    if (missing) return nullptr;

    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const DWORD ch = sec[i].Characteristics;
        const DWORD protect = ch & IMAGE_SCN_MEM_EXECUTE ? PAGE_EXECUTE_READ : ch & IMAGE_SCN_MEM_WRITE ? PAGE_READWRITE : PAGE_READONLY;
        ULONG old = 0;
        if (!VirtualProtectFromApp(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, protect, &old)) {
            note("load: protecting a section failed, error %lu", GetLastError());
            return nullptr;
        }
    }
    FlushInstructionCache(GetCurrentProcess(), base, opt.SizeOfImage);

    // unwind data, for crash reports and for the runtime's catch across lifted frames
    const auto& pdata = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    using TableFn = BOOLEAN(__cdecl*)(PRUNTIME_FUNCTION, DWORD, DWORD64);
    const auto add_table = system_fn<TableFn>("RtlAddFunctionTable");
    if (!add_table || !add_table(reinterpret_cast<PRUNTIME_FUNCTION>(base + pdata.VirtualAddress),
                                 pdata.Size / sizeof(RUNTIME_FUNCTION), reinterpret_cast<DWORD64>(base)))
        note("load: no unwind table registered");
    const auto& tls = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    if (tls.Size) {
        const auto* t = reinterpret_cast<const IMAGE_TLS_DIRECTORY64*>(base + tls.VirtualAddress);
        note("load: thread-local template of %llu bytes (not set up)", t->EndAddressOfRawData - t->StartAddressOfRawData);
    }

    note("load: %lu MB mapped at %p, starting its C runtime", opt.SizeOfImage >> 20, base);
    using Entry = BOOL(WINAPI*)(HINSTANCE, DWORD, LPVOID);
    if (opt.AddressOfEntryPoint &&
        !reinterpret_cast<Entry>(base + opt.AddressOfEntryPoint)(reinterpret_cast<HINSTANCE>(base), DLL_PROCESS_ATTACH, nullptr)) {
        note("load: its C runtime did not start");
        return nullptr;
    }
    return base;
}

void* find_export(unsigned char* base, const char* want) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& data = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!data.Size) return nullptr;
    const auto* dir = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + data.VirtualAddress);
    const auto* names = reinterpret_cast<const DWORD*>(base + dir->AddressOfNames);
    for (DWORD i = 0; i < dir->NumberOfNames; ++i)
        if (!std::strcmp(reinterpret_cast<const char*>(base + names[i]), want)) {
            const auto ordinal = reinterpret_cast<const WORD*>(base + dir->AddressOfNameOrdinals)[i];
            return base + reinterpret_cast<const DWORD*>(base + dir->AddressOfFunctions)[ordinal];
        }
    return nullptr;
}

}  // namespace

// xbox_pkp.cpp calls this with "--game <folder>" as its first two arguments.
int pkp_stub_main(int argc, char** argv) {
    g_notes = std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path()) + L"\\xbox.txt";
    const std::wstring game{winrt::to_hstring(argc > 2 ? argv[2] : "")};
    unsigned char* base = load(game + L"\\xbuild\\pkp.dll");
    if (!base) return 100;
    auto main_fn = reinterpret_cast<int (*)(int, char**)>(find_export(base, "nx_game_main"));
    if (!main_fn) { note("load: pkp.dll has no nx_game_main"); return 101; }
    note("load: starting the game");
    return main_fn(argc, argv);
}
#endif
