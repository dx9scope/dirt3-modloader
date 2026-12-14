#include "plugin_loader_module.hpp"
#include "logger.hpp"
#include "hook_manager.hpp"
#include "memory.hpp"
#include "../overlay/overlay_host.hpp"
#include "../vfs/vfs_module.hpp"

#include <algorithm>
#include <cmath>
#include <cfloat>

namespace modloader {

void* PluginLoaderModule::origCarUpdate_ = nullptr;
void* PluginLoaderModule::origChaseCamUpdate_ = nullptr;
void* PluginLoaderModule::origCameraApplyView_ = nullptr;
void* PluginLoaderModule::origSetRenderCamera_ = nullptr;
typedef int (__thiscall* PFN_CameraApplyView)(void* thisPtr, void* viewOutput);
typedef bool (__thiscall* PFN_SetRenderCamera)(void* thisPtr, uint32_t count, const float* camData);
typedef int (__thiscall* PFN_CarUpdate)(void* thisPtr, float dt);
typedef void (__thiscall* PFN_ChaseCamUpdate)(void* thisPtr, float* pDt, void* pState);

PluginLoaderModule::PluginLoaderModule() {
    char currentDir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, currentDir);
    gameDirStr_ = currentDir;
    modsDirStr_ = (std::filesystem::path(currentDir) / "mods").string();

    InitApiStruct();
}

PluginLoaderModule& PluginLoaderModule::Instance() {
    static PluginLoaderModule instance;
    return instance;
}

void PluginLoaderModule::InitApiStruct() {
    api_.structSize = sizeof(ModloaderAPI);
    api_.apiVersion = DIRT3_MODLOADER_API_VERSION;
    api_.gameBaseAddress = Memory::GetBaseAddress();

    api_.LogInfo = [](const char* tag, const char* message) {
        Logger::Instance().Log(LogLevel::Info, tag, message);
    };
    api_.LogWarn = [](const char* tag, const char* message) {
        Logger::Instance().Log(LogLevel::Warn, tag, message);
    };
    api_.LogError = [](const char* tag, const char* message) {
        Logger::Instance().Log(LogLevel::Error, tag, message);
    };

    api_.Rva = [](uintptr_t staticAddr) {
        return Memory::Rva(staticAddr);
    };
    api_.PatchMemory = [](uintptr_t addr, const void* data, size_t size) {
        return Memory::Patch(addr, data, size);
    };
    api_.CreateHook = [](const char* name, uintptr_t target, void* detour, void** original) {
        return HookManager::Instance().CreateHook(name, target, detour, original);
    };

    api_.RegisterFrameTick = [](PFN_FrameTickCallback callback) {
        return PluginLoaderModule::Instance().RegisterFrameTick(callback);
    };
    api_.RegisterCarPhysicsStep = [](PFN_CarPhysicsCallback callback) {
        return PluginLoaderModule::Instance().RegisterCarPhysicsStep(callback);
    };

    api_.GetPlayerCar = []() {
        return PluginLoaderModule::GetPlayerCar();
    };

    api_.GetGameDirectory = []() {
        return PluginLoaderModule::Instance().GetGameDirectory().c_str();
    };
    api_.GetModsDirectory = []() {
        return PluginLoaderModule::Instance().GetModsDirectory().c_str();
    };

    api_.RegisterPreCarPhysicsStep = [](PFN_CarPhysicsCallback callback) {
        return PluginLoaderModule::Instance().RegisterPreCarPhysicsStep(callback);
    };
    api_.RegisterChaseCamUpdate = [](PFN_ChaseCamCallback callback) {
        return PluginLoaderModule::Instance().RegisterChaseCamUpdate(callback);
    };
    api_.RegisterOverlayDraw = [](PFN_OverlayDrawCallback callback) {
        return PluginLoaderModule::Instance().RegisterOverlayDraw(callback);
    };
    api_.GetPlayerVehicle = []() {
        return PluginLoaderModule::GetPlayerVehicle();
    };
    api_.RegisterCameraFovUpdate = [](PFN_CameraFovCallback callback) {
        return PluginLoaderModule::Instance().RegisterCameraFovUpdate(callback);
    };
    api_.GetLastProgressTrack = [](char* outBuf, uint32_t bufSize) {
        return VfsModule::GetLastProgressTrack(outBuf, bufSize);
    };
    api_.GetRenderCameraVP = [](float* outVp16, float* outCamPos3) {
        return OverlayHost::Instance().GetRenderCameraVP(outVp16, outCamPos3);
    };
    api_.RegisterWorld3DGather = [](PFN_World3DGatherCallback callback) {
        return OverlayHost::Instance().RegisterWorld3DGather(callback);
    };
}

bool PluginLoaderModule::Initialize() {
    // 1. Install physics hook on neon::vehiclePhysics::Car::update (0x008007B0)
    uintptr_t carUpdateAddr = Memory::Rva(0x008007B0);
    MOD_LOG_INFO("PluginLoader", "Installing core Car::update hook at 0x{:08X}...", carUpdateAddr);

    bool hooked = HookManager::Instance().CreateHook(
        "neon::vehiclePhysics::Car::update",
        carUpdateAddr,
        reinterpret_cast<void*>(HookedCarUpdate),
        &origCarUpdate_
    );

    if (!hooked) {
        MOD_LOG_ERROR("PluginLoader", "Failed to hook Car::update!");
    } else {
        MOD_LOG_INFO("PluginLoader", "Core vehicle physics hook installed successfully");
    }

    // 1b. Install render camera hook on sub_9D6160 (0x009D6160) to capture exact GPU M_view * M_proj
    uintptr_t renderCamAddr = Memory::Rva(0x009D6160);
    if (HookManager::Instance().CreateHook(
            "RenderCamera::submit",
            renderCamAddr,
            reinterpret_cast<void*>(HookedSetRenderCamera),
            &origSetRenderCamera_)) {
        MOD_LOG_INFO("PluginLoader", "Hooked RenderCamera::submit at 0x{:08X}", renderCamAddr);
    } else {
        MOD_LOG_WARN("PluginLoader", "Failed to hook RenderCamera::submit at 0x{:08X}", renderCamAddr);
    }

    // 2. Scan and load all plugins from mods/ directory
    ScanAndLoadPlugins();

    return true;
}

void PluginLoaderModule::Shutdown() {
    OverlayHost::Instance().Shutdown();
    origCarUpdate_ = nullptr;
    origChaseCamUpdate_ = nullptr;
    chaseCamHooked_ = false;
    origCameraApplyView_ = nullptr;
    cameraApplyViewHooked_ = false;
    origSetRenderCamera_ = nullptr;
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        frameCallbacks_.clear();
        prePhysicsCallbacks_.clear();
        physicsCallbacks_.clear();
        chaseCamCallbacks_.clear();
        cameraFovCallbacks_.clear();
    }

    // Free loaded plugins in reverse order
    for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
        if (it->handle) {
            FreeLibrary(it->handle);
            it->handle = nullptr;
        }
    }
    plugins_.clear();
}

bool PluginLoaderModule::RegisterFrameTick(PFN_FrameTickCallback callback) {
    if (!callback) return false;
    std::lock_guard<std::mutex> lock(callbackMutex_);
    frameCallbacks_.push_back(callback);
    return true;
}

bool PluginLoaderModule::RegisterCarPhysicsStep(PFN_CarPhysicsCallback callback) {
    if (!callback) return false;
    std::lock_guard<std::mutex> lock(callbackMutex_);
    physicsCallbacks_.push_back(callback);
    return true;
}

bool PluginLoaderModule::RegisterPreCarPhysicsStep(PFN_CarPhysicsCallback callback) {
    if (!callback) return false;
    std::lock_guard<std::mutex> lock(callbackMutex_);
    prePhysicsCallbacks_.push_back(callback);
    return true;
}

bool PluginLoaderModule::EnsureChaseCamHook() {
    if (chaseCamHooked_) return true;
    uintptr_t targetAddr = Memory::Rva(0x00B31120);
    bool ok = HookManager::Instance().CreateHook(
        "ChaseCameraView::update",
        targetAddr,
        reinterpret_cast<void*>(HookedChaseCamUpdate),
        &origChaseCamUpdate_
    );
    if (ok) {
        chaseCamHooked_ = true;
    } else {
        MOD_LOG_ERROR("PluginLoader", "Failed to hook ChaseCameraView::update at 0x{:08X}", targetAddr);
    }
    return ok;
}

bool PluginLoaderModule::RegisterChaseCamUpdate(PFN_ChaseCamCallback callback) {
    if (!callback) return false;
    std::lock_guard<std::mutex> lock(callbackMutex_);
    if (!EnsureChaseCamHook()) return false;
    chaseCamCallbacks_.push_back(callback);
    return true;
}

bool PluginLoaderModule::EnsureCameraApplyViewHook() {
    if (cameraApplyViewHooked_) return true;
    uintptr_t targetAddr = Memory::Rva(0x00B03D80);
    bool ok = HookManager::Instance().CreateHook(
        "CameraController::applyViewOutput",
        targetAddr,
        reinterpret_cast<void*>(HookedCameraApplyView),
        &origCameraApplyView_
    );
    if (ok) {
        cameraApplyViewHooked_ = true;
    } else {
        MOD_LOG_ERROR("PluginLoader", "Failed to hook CameraController::applyViewOutput at 0x{:08X}", targetAddr);
    }
    return ok;
}

bool PluginLoaderModule::RegisterCameraFovUpdate(PFN_CameraFovCallback callback) {
    if (!callback) return false;
    std::lock_guard<std::mutex> lock(callbackMutex_);
    if (!EnsureCameraApplyViewHook()) return false;
    cameraFovCallbacks_.push_back(callback);
    return true;
}

bool PluginLoaderModule::RegisterOverlayDraw(PFN_OverlayDrawCallback callback) {
    return OverlayHost::Instance().RegisterCallback(callback);
}

void PluginLoaderModule::OnFrameTick(float deltaTime) {
    for (auto cb : frameCallbacks_) {
        if (cb) {
            cb(deltaTime);
        }
    }
}

void PluginLoaderModule::OnPreCarPhysicsStep(void* carPtr, float deltaTime) {
    for (auto cb : prePhysicsCallbacks_) {
        if (cb) {
            cb(carPtr, deltaTime);
        }
    }
}

void PluginLoaderModule::OnCarPhysicsStep(void* carPtr, float deltaTime) {
    for (auto cb : physicsCallbacks_) {
        if (cb) {
            cb(carPtr, deltaTime);
        }
    }
}

int __fastcall PluginLoaderModule::HookedCarUpdate(void* thisPtr, void* edx, float dt) {
    Instance().OnPreCarPhysicsStep(thisPtr, dt);

    PFN_CarUpdate orig = reinterpret_cast<PFN_CarUpdate>(origCarUpdate_);
    int result = orig(thisPtr, dt);

    Instance().OnCarPhysicsStep(thisPtr, dt);

    return result;
}

void __fastcall PluginLoaderModule::HookedChaseCamUpdate(void* thisPtr, void* edx, float* pDt, void* pState) {
    auto& inst = Instance();
    for (auto cb : inst.chaseCamCallbacks_) {
        if (cb) cb(thisPtr, pDt, pState, false);
    }

    if (origChaseCamUpdate_) {
        PFN_ChaseCamUpdate orig = reinterpret_cast<PFN_ChaseCamUpdate>(origChaseCamUpdate_);
        orig(thisPtr, pDt, pState);
    }

    for (auto cb : inst.chaseCamCallbacks_) {
        if (cb) cb(thisPtr, pDt, pState, true);
    }
}

static inline bool IsValidUserPtr(uintptr_t ptr) {
    return (ptr >= 0x00010000 && ptr < 0x7FFE0000);
}

int __fastcall PluginLoaderModule::HookedCameraApplyView(void* thisPtr, void* edx, void* viewOutput) {
    PFN_CameraApplyView orig = reinterpret_cast<PFN_CameraApplyView>(origCameraApplyView_);
    int result = orig ? orig(thisPtr, viewOutput) : 0;

    if (IsValidUserPtr(reinterpret_cast<uintptr_t>(thisPtr))) {
        float* pFovRad = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(thisPtr) + 0x1A0);
        auto& inst = Instance();
        for (auto cb : inst.cameraFovCallbacks_) {
            if (cb) cb(thisPtr, pFovRad);
        }
    }
    return result;
}

static bool ExtractRenderCamVP(const float* camData, float* outView, float* outProj, float* outPos) {
    __try {
        const float* mWorld = camData;
        const float* mProj  = camData + 32;
        if (!IsValidUserPtr(reinterpret_cast<uintptr_t>(camData))) return false;
        // Require a true perspective projection (exclude ortho/UI/empty matrices)
        if (fabsf(mProj[0]) < 0.05f || fabsf(mProj[5]) < 0.05f || fabsf(mProj[11]) < 0.5f) {
            return false;
        }

        // DiRT 3 world (+Y up, +Z fwd, +X left): negate Row 0 so screen +X aligns with true right
        float rx = -mWorld[0], ry = -mWorld[1], rz = -mWorld[2];
        float ux =  mWorld[4], uy =  mWorld[5], uz =  mWorld[6];
        float bx =  mWorld[8], by =  mWorld[9], bz =  mWorld[10];
        float px =  mWorld[12], py = mWorld[13], pz = mWorld[14];

        outPos[0] = px; outPos[1] = py; outPos[2] = pz;

        outView[0]  = rx; outView[1]  = ux; outView[2]  = bx; outView[3]  = 0.0f;
        outView[4]  = ry; outView[5]  = uy; outView[6]  = by; outView[7]  = 0.0f;
        outView[8]  = rz; outView[9]  = uz; outView[10] = bz; outView[11] = 0.0f;
        outView[12] = -(px * rx + py * ry + pz * rz);
        outView[13] = -(px * ux + py * uy + pz * uz);
        outView[14] = -(px * bx + py * by + pz * bz);
        outView[15] = 1.0f;

        for (int i = 0; i < 16; ++i) {
            outProj[i] = mProj[i];
            if (!_finite(outView[i]) || !_finite(outProj[i])) return false;
        }
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool __fastcall PluginLoaderModule::HookedSetRenderCamera(void* thisPtr, void* edx, uint32_t count, const float* camData) {
    if (count >= 1 && camData) {
        float view[16]{};
        float proj[16]{};
        float pos[3]{};
        if (ExtractRenderCamVP(camData, view, proj, pos)) {
            static bool s_loggedFirst = false;
            if (!s_loggedFirst) {
                s_loggedFirst = true;
                MOD_LOG_INFO("PluginLoader",
                    "RenderCamera first valid capture: pos=({:.2f},{:.2f},{:.2f}) proj=[0]={:.3f} [5]={:.3f} [10]={:.4f} [11]={:.3f} [14]={:.4f} [15]={:.3f}",
                    pos[0], pos[1], pos[2], proj[0], proj[5], proj[10], proj[11], proj[14], proj[15]);
            }
            OverlayHost::Instance().UpdateRenderCamera(view, proj, pos);
        }
    }
    PFN_SetRenderCamera orig = reinterpret_cast<PFN_SetRenderCamera>(origSetRenderCamera_);
    return orig ? orig(thisPtr, count, camData) : false;
}

// Scans neRacing::VehicleSystem::m_playerVehicles (+0x68..+0x6C) for the local human vehicle.
static void* FindLocalVehicleInSystem(uintptr_t vm) {
    if (!IsValidUserPtr(vm)) return nullptr;
    uintptr_t vecBegin = *reinterpret_cast<uintptr_t*>(vm + 0x68);
    uintptr_t vecEnd   = *reinterpret_cast<uintptr_t*>(vm + 0x6C);
    if (!IsValidUserPtr(vecBegin) || vecEnd <= vecBegin || (vecEnd - vecBegin) > 256 || ((vecEnd - vecBegin) & 3) != 0) {
        return nullptr;
    }
    for (uintptr_t cur = vecBegin; cur < vecEnd; cur += sizeof(uintptr_t)) {
        uintptr_t pVehicle = *reinterpret_cast<uintptr_t*>(cur);
        if (!IsValidUserPtr(pVehicle)) continue;
        uint32_t vehType = *reinterpret_cast<uint32_t*>(pVehicle + 0x88);
        if (vehType == 0) {
            return reinterpret_cast<void*>(pVehicle);
        }
    }
    return nullptr;
}

void* PluginLoaderModule::GetPlayerVehicle() {
    __try {
        uintptr_t appPtrAddr = Memory::Rva(0x00FF6900);
        if (!IsValidUserPtr(appPtrAddr)) return nullptr;

        uintptr_t app = *reinterpret_cast<uintptr_t*>(appPtrAddr);
        if (!IsValidUserPtr(app)) return nullptr;

        // Verified chain: Application -> UpdateTask (+0xA4) -> VehicleSystem (+0x10B8)
        uintptr_t updateTask = *reinterpret_cast<uintptr_t*>(app + 0xA4);
        if (IsValidUserPtr(updateTask)) {
            uintptr_t vm = *reinterpret_cast<uintptr_t*>(updateTask + 0x10B8);
            if (void* v = FindLocalVehicleInSystem(vm)) return v;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return nullptr;
}

void* PluginLoaderModule::GetPlayerCar() {
    __try {
        uintptr_t pVehicle = reinterpret_cast<uintptr_t>(GetPlayerVehicle());
        if (!IsValidUserPtr(pVehicle)) return nullptr;
        uintptr_t pCar = *reinterpret_cast<uintptr_t*>(pVehicle + 0x30);
        if (IsValidUserPtr(pCar)) {
            return reinterpret_cast<void*>(pCar);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return nullptr;
}

void PluginLoaderModule::ScanAndLoadPlugins() {
    namespace fs = std::filesystem;
    fs::path modsPath = "mods";

    if (!fs::exists(modsPath) || !fs::is_directory(modsPath)) {
        MOD_LOG_INFO("PluginLoader", "Directory 'mods' does not exist. Creating it...");
        fs::create_directories(modsPath);
        return;
    }

    MOD_LOG_INFO("PluginLoader", "Scanning for plugins in '{}'...", modsPath.string());

    std::vector<fs::path> candidateFiles;

    // Scan mods/ directly
    for (const auto& entry : fs::directory_iterator(modsPath)) {
        if (entry.is_regular_file()) {
            auto ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (ext == ".dll" || ext == ".asi") {
                candidateFiles.push_back(entry.path());
            }
        } else if (entry.is_directory()) {
            // Also scan immediate subdirectories (e.g. mods/gravity_mod/gravity_mod.dll)
            for (const auto& subEntry : fs::directory_iterator(entry.path())) {
                if (subEntry.is_regular_file()) {
                    auto ext = subEntry.path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    if (ext == ".dll" || ext == ".asi") {
                        candidateFiles.push_back(subEntry.path());
                    }
                }
            }
        }
    }

    for (const auto& filePath : candidateFiles) {
        LoadPluginFile(filePath);
    }

    MOD_LOG_INFO("PluginLoader", "Plugin scanning complete. Total loaded: {}", plugins_.size());
}

void PluginLoaderModule::LoadPluginFile(const std::filesystem::path& path) {
    std::string filename = path.filename().string();
    std::string lowerFilename = filename;
    std::transform(lowerFilename.begin(), lowerFilename.end(), lowerFilename.begin(), [](unsigned char c) { return (char)std::tolower(c); });

    // Ignore self and dinput8
    if (lowerFilename == "dinput8.dll") {
        return;
    }

    MOD_LOG_INFO("PluginLoader", "Loading plugin: '{}'...", path.string());

    HMODULE hMod = LoadLibraryW(path.wstring().c_str());
    if (!hMod) {
        DWORD err = GetLastError();
        MOD_LOG_ERROR("PluginLoader", "Failed to load '{}' (Error: 0x{:08X})", path.string(), err);
        return;
    }

    LoadedPlugin lp;
    lp.fileName = path.filename().wstring();
    lp.filePath = path;
    lp.handle = hMod;

    PFN_ModInit initFn = reinterpret_cast<PFN_ModInit>(GetProcAddress(hMod, "ModInit"));
    if (initFn) {
        lp.initFn = initFn;
        lp.isNativePlugin = true;
        MOD_LOG_INFO("PluginLoader", "Found ModInit in '{}', initializing native plugin...", filename);

        bool ok = initFn(&api_);
        if (ok) {
            MOD_LOG_INFO("PluginLoader", "Plugin '{}' initialized successfully!", filename);
        } else {
            MOD_LOG_WARN("PluginLoader", "Plugin '{}' reported initialization failure!", filename);
        }
    } else {
        lp.isNativePlugin = false;
        MOD_LOG_INFO("PluginLoader", "Loaded external library/ASI '{}' (no ModInit export)", filename);
    }

    plugins_.push_back(lp);
}

} // namespace modloader
