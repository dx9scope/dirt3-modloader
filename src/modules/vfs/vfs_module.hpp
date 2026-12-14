#pragma once

#include "module.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <windows.h>

namespace modloader {

class VfsModule : public IModule {
public:
    const char* GetName() const override { return "VfsModule"; }
    const char* GetDescription() const override { return "Universal loose file redirection for DiRT 3 (mods/ folder)"; }

    bool Initialize() override;
    void Shutdown() override;

    bool OnResolveFilePath(const std::string& originalPath, std::string& outPath) override;

    void RescanMods();

    static uint32_t GetLastProgressTrack(char* outBuf, uint32_t bufSize);

private:
    static void RecordTrackFileOpen(const char* path);
    static void RecordTrackFileOpenW(const wchar_t* path);

    static std::mutex trackPathMutex_;
    static std::string lastProgressTrackPath_;
    static std::atomic<uint32_t> trackLoadSeq_;

    std::vector<std::string> activeModDirs_;
    std::unordered_map<std::string, std::string> fileRedirectMap_;

    static void* origCreateFileA_;
    static void* origGetFileAttributesA_;
    static void* origGetFileAttributesExA_;
    static void* origFindFirstFileA_;
    static void* origCreateFileW_;
    static void* origGetFileAttributesW_;
    static void* origGetFileAttributesExW_;
    static void* origFindFirstFileW_;

    static HANDLE WINAPI HookedCreateFileA(
        LPCSTR lpFileName,
        DWORD dwDesiredAccess,
        DWORD dwShareMode,
        LPSECURITY_ATTRIBUTES lpSecurityAttributes,
        DWORD dwCreationDisposition,
        DWORD dwFlagsAndAttributes,
        HANDLE hTemplateFile
    );

    static DWORD WINAPI HookedGetFileAttributesA(LPCSTR lpFileName);

    static BOOL WINAPI HookedGetFileAttributesExA(
        LPCSTR lpFileName,
        GET_FILEEX_INFO_LEVELS fInfoLevelId,
        LPVOID lpFileInformation
    );

    static HANDLE WINAPI HookedFindFirstFileA(
        LPCSTR lpFileName,
        LPWIN32_FIND_DATAA lpFindFileData
    );

    static HANDLE WINAPI HookedCreateFileW(
        LPCWSTR lpFileName,
        DWORD dwDesiredAccess,
        DWORD dwShareMode,
        LPSECURITY_ATTRIBUTES lpSecurityAttributes,
        DWORD dwCreationDisposition,
        DWORD dwFlagsAndAttributes,
        HANDLE hTemplateFile
    );

    static DWORD WINAPI HookedGetFileAttributesW(LPCWSTR lpFileName);

    static BOOL WINAPI HookedGetFileAttributesExW(
        LPCWSTR lpFileName,
        GET_FILEEX_INFO_LEVELS fInfoLevelId,
        LPVOID lpFileInformation
    );

    static HANDLE WINAPI HookedFindFirstFileW(
        LPCWSTR lpFileName,
        LPWIN32_FIND_DATAW lpFindFileData
    );
};

} // namespace modloader
