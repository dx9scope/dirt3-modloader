#include "net_checksum_module.hpp"
#include "logger.hpp"
#include "hook_manager.hpp"
#include "memory.hpp"

#include <atomic>
#include <cstring>

namespace modloader {

namespace {

// Deterministic non-zero digest emitted when modded/custom files are active so all
// modloader peers report the exact same NetPlayerChecksum and never send 0.
constexpr uint32_t kModdedChecksumDigest = 0x44334D4Cu; // "D3ML"

using PFN_AllChecksumsValid = uint8_t(__thiscall*)(void* thisPtr);
using PFN_AllChecksumsValidDigest = uint8_t(__thiscall*)(void* thisPtr, uint32_t* outDigest);

void* s_OrigAllChecksumsValid = nullptr;
void* s_OrigAllChecksumsValidDigest = nullptr;
std::atomic<bool> s_LoggedValidBypass{ false };
std::atomic<bool> s_LoggedDigestBypass{ false };

// Hook for neRacing::CSManager::allChecksumsValid() (IDA 0x00AF1C30)
// Called by NetChecksumDataValidationInterface::allDataIsValid() (0x006AD580)
// inside NetPlayerStateWaitingForRaceStart::update() (0x006C5FC0).
uint8_t __fastcall HookedAllChecksumsValid(void* thisPtr, void* /*edx*/) {
    auto orig = reinterpret_cast<PFN_AllChecksumsValid>(s_OrigAllChecksumsValid);
    uint8_t origResult = orig ? orig(thisPtr) : 1;
    if (!origResult && !s_LoggedValidBypass.exchange(true)) {
        MOD_LOG_INFO("NetChecksum", "Bypassed CSManager::allChecksumsValid() failure (custom/modded assets active in MP)");
    }
    return 1;
}

// Hook for neRacing::CSManager::allChecksumsValid(uint32_t* outDigest) (IDA 0x00AF1BF0)
// Called by NetMiscInterface::allChecksumsValid() (0x006B4830)
// inside NetPlayerStateWaitingForRaceStart::onEnter() (0x006CD4B0) when clicking Ready.
uint8_t __fastcall HookedAllChecksumsValidDigest(void* thisPtr, void* /*edx*/, uint32_t* outDigest) {
    auto orig = reinterpret_cast<PFN_AllChecksumsValidDigest>(s_OrigAllChecksumsValidDigest);
    uint32_t realDigest = 0;
    uint8_t origResult = orig ? orig(thisPtr, &realDigest) : 1;

    uint32_t finalDigest = (origResult && realDigest != 0) ? realDigest : kModdedChecksumDigest;
    if (outDigest) {
        *outDigest = finalDigest;
    }

    if (!origResult && !s_LoggedDigestBypass.exchange(true)) {
        MOD_LOG_INFO("NetChecksum",
            "Bypassed CSManager::allChecksumsValid(digest) failure (real=0x{:08X} -> reported=0x{:08X})",
            realDigest, finalDigest);
    }
    return 1;
}

} // namespace

bool NetChecksumModule::Initialize() {
    MOD_LOG_INFO("NetChecksum", "Initializing Multiplayer Checksum Bypass (Custom Track / Mod MP Support)...");

    // 1. Hook CSManager::allChecksumsValid() @ IDA 0x00AF1C30
    // Expected prologue: 53 56 8B F1 57 (push ebx; push esi; mov esi, ecx; push edi)
    uintptr_t addrValid = Memory::Rva(0x00AF1C30);
    uint8_t bufValid[5]{};
    const uint8_t expectedValid[5] = { 0x53, 0x56, 0x8B, 0xF1, 0x57 };
    if (Memory::Read(addrValid, bufValid, sizeof(bufValid)) &&
        std::memcmp(bufValid, expectedValid, sizeof(expectedValid)) == 0) {
        if (HookManager::Instance().CreateHook(
                "CSManager::allChecksumsValid",
                addrValid,
                reinterpret_cast<void*>(HookedAllChecksumsValid),
                &s_OrigAllChecksumsValid)) {
            MOD_LOG_INFO("NetChecksum", "Hooked CSManager::allChecksumsValid() at 0x{:08X}", addrValid);
        } else {
            MOD_LOG_ERROR("NetChecksum", "Failed to hook CSManager::allChecksumsValid() at 0x{:08X}", addrValid);
        }
    } else {
        MOD_LOG_WARN("NetChecksum", "Prologue mismatch at 0x{:08X} (CSManager::allChecksumsValid), skipping hook", addrValid);
    }

    // 2. Hook CSManager::allChecksumsValid(uint32_t*) @ IDA 0x00AF1BF0
    // Expected prologue: 55 8B EC 53 56 8B F1
    uintptr_t addrDigest = Memory::Rva(0x00AF1BF0);
    uint8_t bufDigest[7]{};
    const uint8_t expectedDigest[7] = { 0x55, 0x8B, 0xEC, 0x53, 0x56, 0x8B, 0xF1 };
    if (Memory::Read(addrDigest, bufDigest, sizeof(bufDigest)) &&
        std::memcmp(bufDigest, expectedDigest, sizeof(expectedDigest)) == 0) {
        if (HookManager::Instance().CreateHook(
                "CSManager::allChecksumsValid(digest)",
                addrDigest,
                reinterpret_cast<void*>(HookedAllChecksumsValidDigest),
                &s_OrigAllChecksumsValidDigest)) {
            MOD_LOG_INFO("NetChecksum", "Hooked CSManager::allChecksumsValid(digest) at 0x{:08X}", addrDigest);
        } else {
            MOD_LOG_ERROR("NetChecksum", "Failed to hook CSManager::allChecksumsValid(digest) at 0x{:08X}", addrDigest);
        }
    } else {
        MOD_LOG_WARN("NetChecksum", "Prologue mismatch at 0x{:08X} (CSManager::allChecksumsValidDigest), skipping hook", addrDigest);
    }

    // 3. Patch Host peer-checksum mismatch kick @ IDA 0x006C8627 (inside sub_6CB680)
    // Original: 0F 86 ED 01 00 00  (jbe loc_6C881A)
    // Patched:  E9 EE 01 00 00 90  (jmp loc_6C881A; nop)
    // Prevents a modded host from kicking peers whose optional cosmetic mods differ.
    uintptr_t addrHostKick = Memory::Rva(0x006C8627);
    uint8_t bufHost[6]{};
    const uint8_t expectedHost[6] = { 0x0F, 0x86, 0xED, 0x01, 0x00, 0x00 };
    const uint8_t patchHost[6]    = { 0xE9, 0xEE, 0x01, 0x00, 0x00, 0x90 };
    if (Memory::Read(addrHostKick, bufHost, sizeof(bufHost)) &&
        std::memcmp(bufHost, expectedHost, sizeof(expectedHost)) == 0) {
        if (Memory::Patch(addrHostKick, patchHost, sizeof(patchHost))) {
            MOD_LOG_INFO("NetChecksum", "Patched host peer-checksum kick at 0x{:08X} -> peers with cosmetic/mod diffs won't be kicked", addrHostKick);
        } else {
            MOD_LOG_ERROR("NetChecksum", "Failed to patch host peer-checksum kick at 0x{:08X}", addrHostKick);
        }
    } else {
        MOD_LOG_WARN("NetChecksum", "Byte mismatch at 0x{:08X} (host peer-checksum kick), skipping patch", addrHostKick);
    }

    return true;
}

void NetChecksumModule::Shutdown() {
}

} // namespace modloader
