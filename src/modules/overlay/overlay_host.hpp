#pragma once

#include "dirt3_modloader_api.h"

namespace modloader {

class OverlayHost {
public:
    static OverlayHost& Instance();

    bool RegisterCallback(PFN_OverlayDrawCallback cb);
    bool RegisterWorld3DGather(PFN_World3DGatherCallback cb);
    void UpdateRenderCamera(const float* view16, const float* mProj16, const float* camPos3);
    bool GetRenderCameraVP(float* outVp16, float* outCamPos3) const;
    void EarlyInstallHooks();
    void Shutdown();
    const char* ActiveBackendName() const;

private:
    OverlayHost() = default;
    ~OverlayHost() = default;

    void EnsureStarted();
};

} // namespace modloader
