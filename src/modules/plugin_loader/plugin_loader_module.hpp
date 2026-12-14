#pragma once

#include "module.hpp"
#include "dirt3_modloader_api.h"
#include <vector>
#include <string>
#include <filesystem>
#include <mutex>
#include <windows.h>

namespace modloader {

struct LoadedPlugin {
    std::wstring fileName;
    std::filesystem::path filePath;
    HMODULE handle{ nullptr };
    PFN_ModInit initFn{ nullptr };
    bool isNativePlugin{ false };
};

class PluginLoaderModule : public IModule {
public:
    static PluginLoaderModule& Instance();

    const char* GetName() const override { return "PluginLoader"; }
    bool Initialize() override;
    void Shutdown() override;
    void OnFrameTick(float deltaTime) override;

    // Dispatch car physics step to registered plugin callbacks
    void OnPreCarPhysicsStep(void* carPtr, float deltaTime);
    void OnCarPhysicsStep(void* carPtr, float deltaTime);

    // Registration APIs exposed via ModloaderAPI
    bool RegisterFrameTick(PFN_FrameTickCallback callback);
    bool RegisterCarPhysicsStep(PFN_CarPhysicsCallback callback);
    bool RegisterPreCarPhysicsStep(PFN_CarPhysicsCallback callback);
    bool RegisterChaseCamUpdate(PFN_ChaseCamCallback callback);
    bool RegisterOverlayDraw(PFN_OverlayDrawCallback callback);
    bool RegisterCameraFovUpdate(PFN_CameraFovCallback callback);

    // Helpers
    static void* GetPlayerCar();
    static void* GetPlayerVehicle();
    const std::string& GetGameDirectory() const { return gameDirStr_; }
    const std::string& GetModsDirectory() const { return modsDirStr_; }

    const ModloaderAPI& GetApi() const { return api_; }

private:
    PluginLoaderModule();
    ~PluginLoaderModule() override = default;

    void ScanAndLoadPlugins();
    void LoadPluginFile(const std::filesystem::path& path);
    void InitApiStruct();
    bool EnsureChaseCamHook();
    bool EnsureCameraApplyViewHook();

    // Hook for neon::vehiclePhysics::Car::update
    static int __fastcall HookedCarUpdate(void* thisPtr, void* edx, float dt);
    static void* origCarUpdate_;

    // Hook for ChaseCameraView::update (0x00B31120)
    static void __fastcall HookedChaseCamUpdate(void* thisPtr, void* edx, float* pDt, void* pState);
    static void* origChaseCamUpdate_;
    bool chaseCamHooked_{ false };

    // Hook for CameraController::applyViewOutput (0x00B03D80)
    static int __fastcall HookedCameraApplyView(void* thisPtr, void* edx, void* viewOutput);
    static void* origCameraApplyView_;
    bool cameraApplyViewHooked_{ false };
    std::vector<PFN_CameraFovCallback> cameraFovCallbacks_;

    // Hook for GPU RenderCamera submission sub_9D6160 (0x009D6160)
    static bool __fastcall HookedSetRenderCamera(void* thisPtr, void* edx, uint32_t count, const float* camData);
    static void* origSetRenderCamera_;

    std::mutex callbackMutex_;
    std::vector<LoadedPlugin> plugins_;
    std::vector<PFN_FrameTickCallback> frameCallbacks_;
    std::vector<PFN_CarPhysicsCallback> prePhysicsCallbacks_;
    std::vector<PFN_CarPhysicsCallback> physicsCallbacks_;
    std::vector<PFN_ChaseCamCallback> chaseCamCallbacks_;

    std::string gameDirStr_;
    std::string modsDirStr_;
    ModloaderAPI api_{};
};

} // namespace modloader
