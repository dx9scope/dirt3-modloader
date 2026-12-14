#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DIRT3_MODLOADER_API_VERSION 1

typedef void (*PFN_LogCallback)(const char* tag, const char* message);
typedef void (*PFN_FrameTickCallback)(float deltaTime);
typedef void (*PFN_CarPhysicsCallback)(void* carPtr, float deltaTime);

// Called before (afterOrig == false) and after (afterOrig == true) ChaseCameraView::update
typedef void (*PFN_ChaseCamCallback)(void* chaseCamPtr, float* pDt, void* pViewState, bool afterOrig);

// Called after CameraController::applyViewOutput (0x00B03D80) for all active cameras.
// pFovRad points to the active vertical FOV in radians (*(float*)(camCtrlPtr + 0x1A0)).
typedef void (*PFN_CameraFovCallback)(void* camCtrlPtr, float* pFovRad);

// Immediate-mode C-ABI overlay drawing context passed to PFN_OverlayDrawCallback
typedef struct OverlayDrawContext {
    uint32_t structSize;
    float screenW;
    float screenH;
    float deltaTime;
    void* userCtx;

    void (*DrawTri)(void* userCtx,
                    float x0, float y0, uint32_t c0,
                    float x1, float y1, uint32_t c1,
                    float x2, float y2, uint32_t c2);
    void (*DrawQuad)(void* userCtx,
                     float x0, float y0, uint32_t c0,
                     float x1, float y1, uint32_t c1,
                     float x2, float y2, uint32_t c2,
                     float x3, float y3, uint32_t c3);
    void (*DrawRect)(void* userCtx, float x, float y, float w, float h, uint32_t color);
    void (*DrawRectH)(void* userCtx, float x, float y, float w, float h, uint32_t colLeft, uint32_t colRight);
    void (*DrawRectV)(void* userCtx, float x, float y, float w, float h, uint32_t colTop, uint32_t colBottom);
    void (*DrawFrame)(void* userCtx, float x, float y, float w, float h, float thickness, uint32_t color);
    void (*DrawText)(void* userCtx, const char* text, float x, float y, float scalePx, uint32_t color);
} OverlayDrawContext;

typedef void (*PFN_OverlayDrawCallback)(const OverlayDrawContext* draw);

typedef enum ModWorld3DType {
    MOD_W3D_PAD       = 0,
    MOD_W3D_MISSILE   = 1,
    MOD_W3D_MINE      = 2,
    MOD_W3D_SHOCKWAVE = 3,
    MOD_W3D_SHIELD    = 4,
    MOD_W3D_LIGHTNING = 5,
    MOD_W3D_LOCK      = 6,
    MOD_W3D_TYPE_COUNT
} ModWorld3DType;

typedef struct ModWorld3DObject {
    uint8_t  type;
    uint8_t  flags;
    uint8_t  pad0[2];
    uint32_t color;
    float    pos[3];
    float    dir[3];
    float    scale;
    float    phase;
} ModWorld3DObject;

typedef void (*PFN_World3DGatherCallback)(ModWorld3DObject* outObjs, uint32_t maxObjs, uint32_t* outCount);

struct ModloaderAPI {
    uint32_t structSize;
    uint32_t apiVersion;

    // Base address of dirt3_game.exe in current process (accounting for ASLR)
    uintptr_t gameBaseAddress;

    // Logging functions
    void (*LogInfo)(const char* tag, const char* message);
    void (*LogWarn)(const char* tag, const char* message);
    void (*LogError)(const char* tag, const char* message);

    // Memory manipulation helpers
    uintptr_t (*Rva)(uintptr_t staticAddr);
    bool (*PatchMemory)(uintptr_t addr, const void* data, size_t size);
    bool (*CreateHook)(const char* name, uintptr_t target, void* detour, void** original);

    // Engine Event Callbacks
    bool (*RegisterFrameTick)(PFN_FrameTickCallback callback);
    bool (*RegisterCarPhysicsStep)(PFN_CarPhysicsCallback callback);

    // Vehicle helpers
    void* (*GetPlayerCar)();

    // Directories
    const char* (*GetGameDirectory)();
    const char* (*GetModsDirectory)();

    // Extended v1.1+ capabilities (always check DIRT3_MODLOADER_API_HAS_FIELD before calling)
    bool (*RegisterPreCarPhysicsStep)(PFN_CarPhysicsCallback callback);
    bool (*RegisterChaseCamUpdate)(PFN_ChaseCamCallback callback);
    bool (*RegisterOverlayDraw)(PFN_OverlayDrawCallback callback);

    // Local human neRacing::Vehicle* (nullptr if none) and camera FOV hook
    void* (*GetPlayerVehicle)();
    bool (*RegisterCameraFovUpdate)(PFN_CameraFovCallback callback);

    // Most recently opened progress_track.xml path (returns sequence counter incremented per track open)
    uint32_t (*GetLastProgressTrack)(char* outBuf, uint32_t bufSize);

    // Exact GPU render camera VP (row-major M_view * M_proj) & camera world position
    bool (*GetRenderCameraVP)(float* outVp16, float* outCamPos3);

    // Register a per-frame callback returning native 3D scene objects to render inside the DX11 pass
    bool (*RegisterWorld3DGather)(PFN_World3DGatherCallback callback);
};

typedef struct ModloaderAPI ModloaderAPI;

#define DIRT3_MODLOADER_API_HAS_FIELD(api, field) \
    ((api) != NULL && (api)->structSize >= (offsetof(ModloaderAPI, field) + sizeof((api)->field)) && (api)->field != NULL)

// Exported function required from mod plugins in mods/*.dll
// Return true on successful initialization.
typedef bool (*PFN_ModInit)(const ModloaderAPI* api);

#ifdef __cplusplus
}
#endif
