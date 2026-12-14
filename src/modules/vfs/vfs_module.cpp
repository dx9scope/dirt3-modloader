#include "vfs_module.hpp"
#include "logger.hpp"
#include "hook_manager.hpp"
#include "module_manager.hpp"
#include <algorithm>
#include <filesystem>

namespace modloader {

void* VfsModule::origCreateFileA_ = nullptr;
void* VfsModule::origGetFileAttributesA_ = nullptr;
void* VfsModule::origGetFileAttributesExA_ = nullptr;
void* VfsModule::origFindFirstFileA_ = nullptr;
void* VfsModule::origCreateFileW_ = nullptr;
void* VfsModule::origGetFileAttributesW_ = nullptr;
void* VfsModule::origGetFileAttributesExW_ = nullptr;
void* VfsModule::origFindFirstFileW_ = nullptr;
std::mutex VfsModule::trackPathMutex_;
std::string VfsModule::lastProgressTrackPath_;
std::atomic<uint32_t> VfsModule::trackLoadSeq_{ 0 };

typedef HANDLE(WINAPI* PFN_CreateFileA)(
    LPCSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile
);

typedef DWORD(WINAPI* PFN_GetFileAttributesA)(LPCSTR lpFileName);

typedef BOOL(WINAPI* PFN_GetFileAttributesExA)(
    LPCSTR lpFileName,
    GET_FILEEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFileInformation
);

typedef HANDLE(WINAPI* PFN_FindFirstFileA)(
    LPCSTR lpFileName,
    LPWIN32_FIND_DATAA lpFindFileData
);

typedef HANDLE(WINAPI* PFN_CreateFileW)(
    LPCWSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile
);

typedef DWORD(WINAPI* PFN_GetFileAttributesW)(LPCWSTR lpFileName);

typedef BOOL(WINAPI* PFN_GetFileAttributesExW)(
    LPCWSTR lpFileName,
    GET_FILEEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFileInformation
);

typedef HANDLE(WINAPI* PFN_FindFirstFileW)(
    LPCWSTR lpFileName,
    LPWIN32_FIND_DATAW lpFindFileData
);

static std::string NormalizePath(std::string_view path) {
    std::string result;
    result.reserve(path.size());
    for (char c : path) {
        if (c == '\\') result.push_back('/');
        else result.push_back((char)::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

void VfsModule::RecordTrackFileOpen(const char* path) {
    if (!path || !*path) return;
    std::string norm = NormalizePath(path);
    constexpr std::string_view suffix = "progress_track.xml";
    if (norm.size() >= suffix.size() && norm.ends_with(suffix)) {
        std::lock_guard<std::mutex> lock(trackPathMutex_);
        lastProgressTrackPath_ = path;
        trackLoadSeq_.fetch_add(1, std::memory_order_release);
    }
}

void VfsModule::RecordTrackFileOpenW(const wchar_t* path) {
    if (!path || !*path) return;
    int len = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return;
    std::string mb(len - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, path, -1, mb.data(), len, nullptr, nullptr);
    RecordTrackFileOpen(mb.c_str());
}

uint32_t VfsModule::GetLastProgressTrack(char* outBuf, uint32_t bufSize) {
    if (outBuf && bufSize > 0) {
        std::lock_guard<std::mutex> lock(trackPathMutex_);
        size_t n = (std::min)(static_cast<size_t>(bufSize - 1), lastProgressTrackPath_.size());
        if (n > 0) std::memcpy(outBuf, lastProgressTrackPath_.data(), n);
        outBuf[n] = '\0';
    }
    return trackLoadSeq_.load(std::memory_order_acquire);
}

bool VfsModule::Initialize() {
    MOD_LOG_INFO("VfsModule", "Initializing Universal Loose File Redirection...");

    // Create mods/ directory if needed
    std::error_code ec;
    std::filesystem::create_directories("mods", ec);

    RescanMods();

    // Hook CreateFileA
    HMODULE hKernel32 = GetModuleHandleA("kernel32.dll");
    if (!hKernel32) {
        MOD_LOG_ERROR("VfsModule", "Failed to get kernel32.dll handle!");
        return false;
    }

    void* pCreateFileA = (void*)GetProcAddress(hKernel32, "CreateFileA");
    void* pGetFileAttributesA = (void*)GetProcAddress(hKernel32, "GetFileAttributesA");
    void* pGetFileAttributesExA = (void*)GetProcAddress(hKernel32, "GetFileAttributesExA");
    void* pFindFirstFileA = (void*)GetProcAddress(hKernel32, "FindFirstFileA");
    void* pCreateFileW = (void*)GetProcAddress(hKernel32, "CreateFileW");
    void* pGetFileAttributesW = (void*)GetProcAddress(hKernel32, "GetFileAttributesW");
    void* pGetFileAttributesExW = (void*)GetProcAddress(hKernel32, "GetFileAttributesExW");
    void* pFindFirstFileW = (void*)GetProcAddress(hKernel32, "FindFirstFileW");

    if (!pCreateFileA || !pGetFileAttributesA) {
        MOD_LOG_ERROR("VfsModule", "Failed to resolve Win32 file APIs!");
        return false;
    }

    bool hooked1 = HookManager::Instance().CreateHook(
        "CreateFileA",
        pCreateFileA,
        reinterpret_cast<void*>(HookedCreateFileA),
        &origCreateFileA_
    );

    bool hooked2 = HookManager::Instance().CreateHook(
        "GetFileAttributesA",
        pGetFileAttributesA,
        reinterpret_cast<void*>(HookedGetFileAttributesA),
        &origGetFileAttributesA_
    );

    if (pGetFileAttributesExA) {
        HookManager::Instance().CreateHook(
            "GetFileAttributesExA",
            pGetFileAttributesExA,
            reinterpret_cast<void*>(HookedGetFileAttributesExA),
            &origGetFileAttributesExA_
        );
    }

    if (pFindFirstFileA) {
        HookManager::Instance().CreateHook(
            "FindFirstFileA",
            pFindFirstFileA,
            reinterpret_cast<void*>(HookedFindFirstFileA),
            &origFindFirstFileA_
        );
    }

    if (pCreateFileW) {
        HookManager::Instance().CreateHook(
            "CreateFileW",
            pCreateFileW,
            reinterpret_cast<void*>(HookedCreateFileW),
            &origCreateFileW_
        );
    }

    if (pGetFileAttributesW) {
        HookManager::Instance().CreateHook(
            "GetFileAttributesW",
            pGetFileAttributesW,
            reinterpret_cast<void*>(HookedGetFileAttributesW),
            &origGetFileAttributesW_
        );
    }

    if (pGetFileAttributesExW) {
        HookManager::Instance().CreateHook(
            "GetFileAttributesExW",
            pGetFileAttributesExW,
            reinterpret_cast<void*>(HookedGetFileAttributesExW),
            &origGetFileAttributesExW_
        );
    }

    if (pFindFirstFileW) {
        HookManager::Instance().CreateHook(
            "FindFirstFileW",
            pFindFirstFileW,
            reinterpret_cast<void*>(HookedFindFirstFileW),
            &origFindFirstFileW_
        );
    }

    if (!hooked1 || !hooked2) {
        MOD_LOG_ERROR("VfsModule", "Failed to install Win32 file hooks!");
        return false;
    }

    MOD_LOG_INFO("VfsModule", "Universal File Redirection is ACTIVE (Hooks: CreateFileA/W, GetFileAttributesA/W, GetFileAttributesExA/W, FindFirstFileA/W)");
    return true;
}

void VfsModule::Shutdown() {
    activeModDirs_.clear();
    fileRedirectMap_.clear();
}

void VfsModule::RescanMods() {
    activeModDirs_.clear();
    fileRedirectMap_.clear();

    namespace fs = std::filesystem;
    std::error_code ec;

    if (!fs::exists("mods", ec)) {
        return;
    }

    // Collect mod directories (e.g. mods/autism)
    for (const auto& entry : fs::directory_iterator("mods", ec)) {
        if (entry.is_directory(ec)) {
            std::string modPath = entry.path().string();
            activeModDirs_.push_back(modPath);
            MOD_LOG_INFO("VfsModule", "Found mod folder: {}", modPath);
        }
    }

    // Index all loose files inside mod directories
    for (const auto& modDir : activeModDirs_) {
        for (const auto& fileEntry : fs::recursive_directory_iterator(modDir, ec)) {
            if (fileEntry.is_regular_file(ec)) {
                auto relPath = fs::relative(fileEntry.path(), modDir, ec);
                std::string relNormalized = NormalizePath(relPath.string());
                
                // Native Windows path for CreateFileA
                std::string redirectPath = fileEntry.path().string();

                fileRedirectMap_[relNormalized] = redirectPath;
                MOD_LOG_DEBUG("VfsModule", "Mapped asset: '{}' -> '{}'", relNormalized, redirectPath);
            }
        }
    }

    MOD_LOG_INFO("VfsModule", "Indexed {} redirected file(s) across {} mod(s)", fileRedirectMap_.size(), activeModDirs_.size());
}

bool VfsModule::OnResolveFilePath(const std::string& originalPath, std::string& outPath) {
    std::string normalized = NormalizePath(originalPath);

    // Don't redirect files already inside mods/ (both relative "mods/..." and absolute ".../mods/...")
    if (normalized.rfind("mods/", 0) == 0 || normalized.find("/mods/") != std::string::npos) {
        return false;
    }

    // Never redirect wildcard directory searches (e.g. FindFirstFileA("dir\\*"))
    if (normalized.find('*') != std::string::npos || normalized.find('?') != std::string::npos) {
        return false;
    }

    for (const auto& [relPath, redirectPath] : fileRedirectMap_) {
        if (normalized.size() >= relPath.size() && normalized.ends_with(relPath)) {
            if (normalized.size() == relPath.size() || normalized[normalized.size() - relPath.size() - 1] == '/') {
                outPath = redirectPath;
                return true;
            }
        }
    }
    return false;
}

HANDLE WINAPI VfsModule::HookedCreateFileA(
    LPCSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile
) {
    PFN_CreateFileA orig = reinterpret_cast<PFN_CreateFileA>(origCreateFileA_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        std::string redirected;
        if (ModuleManager::Instance().DispatchResolveFilePath(lpFileName, redirected)) {
            MOD_LOG_INFO("VFS", "CreateFileA >>> REDIRECTED: '{}' -> '{}'", lpFileName, redirected);
            RecordTrackFileOpen(redirected.c_str());
            return orig(redirected.c_str(), dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
        } else if (strstr(lpFileName, "tracks") || strstr(lpFileName, "battersea")) {
            MOD_LOG_INFO("VFS", "CreateFileA (passthrough): '{}'", lpFileName);
        }
        RecordTrackFileOpen(lpFileName);
    }

    return orig(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

DWORD WINAPI VfsModule::HookedGetFileAttributesA(LPCSTR lpFileName) {
    PFN_GetFileAttributesA orig = reinterpret_cast<PFN_GetFileAttributesA>(origGetFileAttributesA_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        std::string redirected;
        if (ModuleManager::Instance().DispatchResolveFilePath(lpFileName, redirected)) {
            MOD_LOG_INFO("VFS", "GetFileAttributesA >>> REDIRECTED: '{}' -> '{}'", lpFileName, redirected);
            return orig(redirected.c_str());
        } else if (strstr(lpFileName, "tracks") || strstr(lpFileName, "battersea")) {
            MOD_LOG_INFO("VFS", "GetFileAttributesA (passthrough): '{}'", lpFileName);
        }
    }

    return orig(lpFileName);
}

BOOL WINAPI VfsModule::HookedGetFileAttributesExA(
    LPCSTR lpFileName,
    GET_FILEEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFileInformation
) {
    PFN_GetFileAttributesExA orig = reinterpret_cast<PFN_GetFileAttributesExA>(origGetFileAttributesExA_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        std::string redirected;
        if (ModuleManager::Instance().DispatchResolveFilePath(lpFileName, redirected)) {
            MOD_LOG_INFO("VFS", "GetFileAttributesExA >>> REDIRECTED: '{}' -> '{}'", lpFileName, redirected);
            return orig(redirected.c_str(), fInfoLevelId, lpFileInformation);
        }
    }

    return orig(lpFileName, fInfoLevelId, lpFileInformation);
}

HANDLE WINAPI VfsModule::HookedFindFirstFileA(
    LPCSTR lpFileName,
    LPWIN32_FIND_DATAA lpFindFileData
) {
    PFN_FindFirstFileA orig = reinterpret_cast<PFN_FindFirstFileA>(origFindFirstFileA_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        std::string redirected;
        if (ModuleManager::Instance().DispatchResolveFilePath(lpFileName, redirected)) {
            MOD_LOG_INFO("VFS", "FindFirstFileA >>> REDIRECTED: '{}' -> '{}'", lpFileName, redirected);
            return orig(redirected.c_str(), lpFindFileData);
        }
    }

    return orig(lpFileName, lpFindFileData);
}

HANDLE WINAPI VfsModule::HookedCreateFileW(
    LPCWSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile
) {
    PFN_CreateFileW orig = reinterpret_cast<PFN_CreateFileW>(origCreateFileW_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        int len = WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string mb(len - 1, 0);
            WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, mb.data(), len, nullptr, nullptr);
            std::string redirected;
            if (ModuleManager::Instance().DispatchResolveFilePath(mb, redirected)) {
                MOD_LOG_INFO("VFS", "CreateFileW >>> REDIRECTED: '{}' -> '{}'", mb, redirected);
                RecordTrackFileOpen(redirected.c_str());
                int wlen = MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, nullptr, 0);
                if (wlen > 0) {
                    std::wstring wb(wlen - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, wb.data(), wlen);
                    return orig(wb.c_str(), dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
                }
            }
            RecordTrackFileOpen(mb.c_str());
        }
    }

    return orig(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

DWORD WINAPI VfsModule::HookedGetFileAttributesW(LPCWSTR lpFileName) {
    PFN_GetFileAttributesW orig = reinterpret_cast<PFN_GetFileAttributesW>(origGetFileAttributesW_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        int len = WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string mb(len - 1, 0);
            WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, mb.data(), len, nullptr, nullptr);
            std::string redirected;
            if (ModuleManager::Instance().DispatchResolveFilePath(mb, redirected)) {
                MOD_LOG_INFO("VFS", "GetFileAttributesW >>> REDIRECTED: '{}' -> '{}'", mb, redirected);
                int wlen = MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, nullptr, 0);
                if (wlen > 0) {
                    std::wstring wb(wlen - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, wb.data(), wlen);
                    return orig(wb.c_str());
                }
            }
        }
    }

    return orig(lpFileName);
}

BOOL WINAPI VfsModule::HookedGetFileAttributesExW(
    LPCWSTR lpFileName,
    GET_FILEEX_INFO_LEVELS fInfoLevelId,
    LPVOID lpFileInformation
) {
    PFN_GetFileAttributesExW orig = reinterpret_cast<PFN_GetFileAttributesExW>(origGetFileAttributesExW_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        int len = WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string mb(len - 1, 0);
            WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, mb.data(), len, nullptr, nullptr);
            std::string redirected;
            if (ModuleManager::Instance().DispatchResolveFilePath(mb, redirected)) {
                MOD_LOG_INFO("VFS", "GetFileAttributesExW >>> REDIRECTED: '{}' -> '{}'", mb, redirected);
                int wlen = MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, nullptr, 0);
                if (wlen > 0) {
                    std::wstring wb(wlen - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, wb.data(), wlen);
                    return orig(wb.c_str(), fInfoLevelId, lpFileInformation);
                }
            }
        }
    }

    return orig(lpFileName, fInfoLevelId, lpFileInformation);
}

HANDLE WINAPI VfsModule::HookedFindFirstFileW(
    LPCWSTR lpFileName,
    LPWIN32_FIND_DATAW lpFindFileData
) {
    PFN_FindFirstFileW orig = reinterpret_cast<PFN_FindFirstFileW>(origFindFirstFileW_);

    if (lpFileName && reinterpret_cast<uintptr_t>(lpFileName) > 0x10000) {
        int len = WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string mb(len - 1, 0);
            WideCharToMultiByte(CP_UTF8, 0, lpFileName, -1, mb.data(), len, nullptr, nullptr);
            std::string redirected;
            if (ModuleManager::Instance().DispatchResolveFilePath(mb, redirected)) {
                MOD_LOG_INFO("VFS", "FindFirstFileW >>> REDIRECTED: '{}' -> '{}'", mb, redirected);
                int wlen = MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, nullptr, 0);
                if (wlen > 0) {
                    std::wstring wb(wlen - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, redirected.c_str(), -1, wb.data(), wlen);
                    return orig(wb.c_str(), lpFindFileData);
                }
            }
        }
    }

    return orig(lpFileName, lpFindFileData);
}

} // namespace modloader
