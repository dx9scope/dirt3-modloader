#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "dirt3_modloader_api.h"
#include "script_bridge_protocol.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace {

static_assert(sizeof(D3MLCarState) == 240, "D3MLCarState size mismatch");
static_assert(sizeof(D3MLCommand) == 80, "D3MLCommand size mismatch");
static_assert(sizeof(D3MLOverlayCmd) == 80, "D3MLOverlayCmd size mismatch");
static_assert(sizeof(D3MLWorldObj) == 40, "D3MLWorldObj size mismatch");
static_assert(sizeof(D3MLClientSlot) == 56440, "D3MLClientSlot size mismatch");
static_assert((sizeof(D3MLClientSlot) % 8) == 0, "D3MLClientSlot alignment mismatch");
static_assert(offsetof(D3MLSharedMemory, cam_vp) == 808, "D3MLSharedMemory cam_vp offset mismatch");
static_assert(offsetof(D3MLSharedMemory, cars) == 872, "D3MLSharedMemory cars offset mismatch");
static_assert(offsetof(D3MLSharedMemory, clients) == 4712, "D3MLSharedMemory clients offset mismatch");
static_assert(sizeof(D3MLSharedMemory) == 907752, "D3MLSharedMemory size mismatch");
static_assert((sizeof(D3MLSharedMemory) % 8) == 0, "D3MLSharedMemory alignment mismatch");

const ModloaderAPI* g_Api = nullptr;

// Offsets in neon::vehiclePhysics::Car (see REVERSING_NOTES_PHYSICS_VEHICLES.md & telemetry_mod)
static constexpr uintptr_t OFF_COLLISION_STATE = 0x021C;
static constexpr uintptr_t OFF_WHEEL_SPIN      = 0x0220;
static constexpr uintptr_t OFF_ACCEL           = 0x02A0;
static constexpr uintptr_t OFF_STEER           = 0x1308;
static constexpr uintptr_t OFF_CLUTCH          = 0x130C;
static constexpr uintptr_t OFF_SUSPENSION_LOCK = 0x1620;
static constexpr uintptr_t OFF_MASS            = 0x19C0;
static constexpr uintptr_t OFF_INV_MASS        = 0x19C4;
static constexpr uintptr_t OFF_WORLD_VEL       = 0x19E0;
static constexpr uintptr_t OFF_ANGULAR_VEL     = 0x19F0;
static constexpr uintptr_t OFF_TRANSFORM_RIGHT = 0x1A00;
static constexpr uintptr_t OFF_TRANSFORM_UP    = 0x1A10;
static constexpr uintptr_t OFF_TRANSFORM_FWD   = 0x1A20;
static constexpr uintptr_t OFF_TRANSFORM_POS   = 0x1A30;
static constexpr uintptr_t OFF_DISTANCE        = 0x1A40;
static constexpr uintptr_t OFF_BOOST_MULT      = 0x1B30;
static constexpr uintptr_t OFF_BRAKE           = 0x1B64;
static constexpr uintptr_t OFF_WHEEL_COUNT     = 0x1B6C;
static constexpr uintptr_t OFF_MAX_RPM_RADS    = 0x1C18;
static constexpr uintptr_t OFF_RPM_RADS        = 0x1C80;
static constexpr uintptr_t OFF_THROTTLE        = 0x1CB0;
static constexpr uintptr_t OFF_GEAR            = 0x1D58;
static constexpr uintptr_t OFF_SPEED_MPS       = 0x2404;
static constexpr uintptr_t OFF_TIRE_COMPOUND   = 0x259C;

constexpr float STANDARD_G   = 9.8100004f;
constexpr float RADS_TO_RPM  = 9.54929658551f;
constexpr float DEG2RAD      = 3.14159265358979323846f / 180.0f;

// Shared Memory & Sync Handles
HANDLE g_MapFile        = nullptr;
D3MLSharedMemory* g_Shm = nullptr;
HANDLE g_FrameEvents[2] = { nullptr, nullptr };
HANDLE g_PhysicsEvent   = nullptr;
HANDLE g_SlotMutex      = nullptr;
HANDLE g_RunnerJob      = nullptr;
HANDLE g_RunnerProc     = nullptr;

uint64_t g_StartTickMs = 0;

struct Config {
    bool autoRunScripts = true;
    std::string pythonExe;
};
Config g_Cfg;

// XInput dynamic loader
struct XInputGamepadLite {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
};
struct XInputStateLite {
    DWORD dwPacketNumber;
    XInputGamepadLite Gamepad;
};
typedef DWORD(WINAPI* PFN_XInputGetState)(DWORD, XInputStateLite*);
PFN_XInputGetState g_XInputGetState = nullptr;

void LoadXInput() {
    const char* dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (const char* name : dlls) {
        HMODULE h = LoadLibraryA(name);
        if (h) {
            g_XInputGetState = reinterpret_cast<PFN_XInputGetState>(GetProcAddress(h, "XInputGetState"));
            if (g_XInputGetState) return;
        }
    }
}

static inline bool IsValidUserPtr(uintptr_t ptr) {
    return (ptr >= 0x00010000 && ptr < 0x7FFE0000);
}

static inline uint64_t NowMs() {
    return static_cast<uint64_t>(GetTickCount64());
}

void LogInfo(const std::string& msg) {
    if (g_Api) g_Api->LogInfo("ScriptBridge", msg.c_str());
}
void LogWarn(const std::string& msg) {
    if (g_Api) g_Api->LogWarn("ScriptBridge", msg.c_str());
}
void LogError(const std::string& msg) {
    if (g_Api) g_Api->LogError("ScriptBridge", msg.c_str());
}

// ============================================================================
// Car & Vehicle Tracking + Pending Command Queues (protected by g_StateMutex)
// ============================================================================
struct PendingCmd {
    D3MLCommand cmd;
    uint64_t queuedAtMs;
};

struct CarSlot {
    void* ptr = nullptr;
    uint64_t lastSeenMs = 0;
    D3MLCarState state{};
    std::vector<PendingCmd> queue;
};

struct ActiveOverrides {
    bool hasGravity = false;
    bool gravityAll = false;
    float gravity = 1.0f;
    bool hasNoclip = false;
    bool noclip = false;
    bool hasFreeze = false;
    bool freeze = false;
    bool hasFov = false;
    float fovDeg = 65.0f;
    bool hasLockCam = false;
    bool lockCam = false;
    bool hasThrottle = false;
    float throttle = 0.0f;
    bool hasBrake = false;
    float brake = 0.0f;
    bool hasSteer = false;
    float steer = 0.0f;
    bool hasClutch = false;
    float clutch = 0.0f;
    bool hasAccel = false;
    float accel[3] = { 0.0f, 0.0f, 0.0f };
    bool hasVelOverride = false;
    bool velNoclipStep = false;
    float velOverride[3] = { 0.0f, 0.0f, 0.0f };
    bool hasAngVelOverride = false;
    float angVelOverride[3] = { 0.0f, 0.0f, 0.0f };
};

std::mutex g_StateMutex;
std::array<CarSlot, D3ML_MAX_CARS> g_Cars;
ActiveOverrides g_Overrides;
bool g_PrevScriptNoclip = false;
std::atomic<uint64_t> g_LastPlayerPhysicsMs{ 0 };
std::atomic<float> g_LastPhysicsDt{ 0.016f };
std::atomic<float> g_ScreenW{ 1280.0f };
std::atomic<float> g_ScreenH{ 720.0f };
std::atomic<int32_t> g_SrDisciplineId{ -1 };

struct CameraSnapshot {
    uint32_t valid = 0;
    float fovRad = 1.0f;
    float pos[3]{};
    float right[3]{};
    float up[3]{};
    float back[3]{};
};
std::mutex g_CamMutex;
CameraSnapshot g_CamSnapshot;

// Snapshot of active overlay commands & 3D world objects copied on FrameTick for render thread
std::mutex g_OverlayMutex;
std::vector<D3MLOverlayCmd> g_OverlayRenderCmds;
std::vector<ModWorld3DObject> g_World3DObjs;

uintptr_t GetPlayerVehiclePtr() {
    if (!g_Api) return 0;
    if (DIRT3_MODLOADER_API_HAS_FIELD(g_Api, GetPlayerVehicle)) {
        return reinterpret_cast<uintptr_t>(g_Api->GetPlayerVehicle());
    }
    __try {
        uintptr_t appPtrAddr = g_Api->Rva(0x00FF6900);
        if (!IsValidUserPtr(appPtrAddr)) return 0;
        uintptr_t app = *reinterpret_cast<uintptr_t*>(appPtrAddr);
        if (!IsValidUserPtr(app)) return 0;
        uintptr_t updateTask = *reinterpret_cast<uintptr_t*>(app + 0xA4);
        if (!IsValidUserPtr(updateTask)) return 0;
        uintptr_t vm = *reinterpret_cast<uintptr_t*>(updateTask + 0x10B8);
        if (!IsValidUserPtr(vm)) return 0;
        uintptr_t vecBegin = *reinterpret_cast<uintptr_t*>(vm + 0x68);
        uintptr_t vecEnd = *reinterpret_cast<uintptr_t*>(vm + 0x6C);
        if (!IsValidUserPtr(vecBegin) || vecEnd <= vecBegin || (vecEnd - vecBegin) > 256) return 0;
        for (uintptr_t cur = vecBegin; cur < vecEnd; cur += sizeof(uintptr_t)) {
            uintptr_t pVehicle = *reinterpret_cast<uintptr_t*>(cur);
            if (!IsValidUserPtr(pVehicle)) continue;
            if (*reinterpret_cast<uint32_t*>(pVehicle + 0x88) == 0) return pVehicle;
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void RequestCameraSnap() {
    __try {
        uintptr_t pVehicle = GetPlayerVehiclePtr();
        if (!IsValidUserPtr(pVehicle)) return;
        uintptr_t pViewManager = *reinterpret_cast<uintptr_t*>(pVehicle + 9444);
        if (!IsValidUserPtr(pViewManager)) return;
        uintptr_t viewArray = *reinterpret_cast<uintptr_t*>(pViewManager);
        int activeIdx = *reinterpret_cast<int*>(pViewManager + 320);
        if (!IsValidUserPtr(viewArray) || activeIdx < 0) return;
        uintptr_t pViewState = viewArray + (640 * activeIdx) + 16;
        if (IsValidUserPtr(pViewState)) {
            *reinterpret_cast<uint8_t*>(pViewState + 588) = 1;
            *reinterpret_cast<uint8_t*>(pViewState + 589) = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

int FindOrAllocCarSlotLocked(void* carPtr, bool isPlayer, uint64_t now) {
    if (isPlayer) {
        if (g_Cars[0].ptr != carPtr) {
            // If player car moved from another slot, clear old slot
            for (int i = 1; i < D3ML_MAX_CARS; ++i) {
                if (g_Cars[i].ptr == carPtr) {
                    g_Cars[i] = CarSlot{};
                }
            }
            g_Cars[0].ptr = carPtr;
            g_Cars[0].queue.clear();
        }
        g_Cars[0].lastSeenMs = now;
        return 0;
    }

    for (int i = 1; i < D3ML_MAX_CARS; ++i) {
        if (g_Cars[i].ptr == carPtr) {
            g_Cars[i].lastSeenMs = now;
            return i;
        }
    }
    for (int i = 1; i < D3ML_MAX_CARS; ++i) {
        if (!g_Cars[i].ptr || (now - g_Cars[i].lastSeenMs) > 1000) {
            g_Cars[i] = CarSlot{};
            g_Cars[i].ptr = carPtr;
            g_Cars[i].lastSeenMs = now;
            return i;
        }
    }
    return -1;
}

bool ReadCarStateSafe(uintptr_t car, bool isPlayer, D3MLCarState& out) {
    __try {
        std::memset(&out, 0, sizeof(out));
        out.valid = 1;
        out.is_player = isPlayer ? 1 : 0;
        out.ptr_raw = static_cast<uint64_t>(car);

        const float* pos = reinterpret_cast<const float*>(car + OFF_TRANSFORM_POS);
        const float* vel = reinterpret_cast<const float*>(car + OFF_WORLD_VEL);
        const float* ang = reinterpret_cast<const float*>(car + OFF_ANGULAR_VEL);
        const float* fwd = reinterpret_cast<const float*>(car + OFF_TRANSFORM_FWD);
        const float* rgt = reinterpret_cast<const float*>(car + OFF_TRANSFORM_RIGHT);
        const float* up  = reinterpret_cast<const float*>(car + OFF_TRANSFORM_UP);
        const float* acc = reinterpret_cast<const float*>(car + OFF_ACCEL);

        out.pos[0] = pos[0]; out.pos[1] = pos[1]; out.pos[2] = pos[2];
        out.vel[0] = vel[0]; out.vel[1] = vel[1]; out.vel[2] = vel[2];
        out.ang_vel[0] = ang[0]; out.ang_vel[1] = ang[1]; out.ang_vel[2] = ang[2];
        out.forward[0] = fwd[0]; out.forward[1] = fwd[1]; out.forward[2] = fwd[2];
        out.right[0] = rgt[0]; out.right[1] = rgt[1]; out.right[2] = rgt[2];
        out.up[0] = up[0]; out.up[1] = up[1]; out.up[2] = up[2];
        out.accel[0] = acc[0]; out.accel[1] = acc[1]; out.accel[2] = acc[2];

        out.speed_mps = *reinterpret_cast<const float*>(car + OFF_SPEED_MPS);
        out.mass = *reinterpret_cast<const float*>(car + OFF_MASS);
        out.distance = *reinterpret_cast<const float*>(car + OFF_DISTANCE);

        float rpm = *reinterpret_cast<const float*>(car + OFF_RPM_RADS) * RADS_TO_RPM;
        float maxRpm = *reinterpret_cast<const float*>(car + OFF_MAX_RPM_RADS) * RADS_TO_RPM;
        if (maxRpm < 2000.0f || !std::isfinite(maxRpm)) maxRpm = 8500.0f;
        out.rpm = std::max(0.0f, rpm);
        out.max_rpm = maxRpm;

        out.throttle = *reinterpret_cast<const float*>(car + OFF_THROTTLE);
        out.brake = *reinterpret_cast<const float*>(car + OFF_BRAKE);
        out.steer = -(*reinterpret_cast<const float*>(car + OFF_STEER));
        out.clutch = *reinterpret_cast<const float*>(car + OFF_CLUTCH);

        int rawGear = *reinterpret_cast<const int*>(car + OFF_GEAR);
        if (rawGear == 10) out.gear = -1;
        else if (rawGear >= 0 && rawGear <= 9) out.gear = rawGear;
        else out.gear = 0;

        out.collision_state = static_cast<uint32_t>(*reinterpret_cast<const int*>(car + OFF_COLLISION_STATE));
        out.wheel_spin = *reinterpret_cast<const uint8_t*>(car + OFF_WHEEL_SPIN);
        out.suspension_lock = *reinterpret_cast<const uint8_t*>(car + OFF_SUSPENSION_LOCK);
        out.tire_compound = static_cast<int8_t>(*reinterpret_cast<const int*>(car + OFF_TIRE_COMPOUND));
        out.boost_multiplier = *reinterpret_cast<const float*>(car + OFF_BOOST_MULT);
        out.wheel_count = *reinterpret_cast<const int*>(car + OFF_WHEEL_COUNT);
        out.race_status = -1;

        if (isPlayer) {
            uintptr_t pVeh = GetPlayerVehiclePtr();
            if (IsValidUserPtr(pVeh)) {
                uintptr_t vehCar = *reinterpret_cast<const uintptr_t*>(pVeh + 48);
                if (vehCar == car) {
                    const char* modelPtr = reinterpret_cast<const char*>(pVeh + 0x0039);
                    strncpy_s(out.model, sizeof(out.model), modelPtr, _TRUNCATE);

                    const char* namePtr = reinterpret_cast<const char*>(pVeh + 0x2564);
                    strncpy_s(out.name, sizeof(out.name), namePtr, _TRUNCATE);

                    int rStatus = *reinterpret_cast<const int*>(pVeh + 0x2508);
                    if (rStatus >= 0 && rStatus <= 3) {
                        out.race_status = static_cast<int8_t>(rStatus);
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyOneShotCommand(uintptr_t car, const D3MLCommand& cmd) {
    __try {
        float* vel = reinterpret_cast<float*>(car + OFF_WORLD_VEL);
        float* angVel = reinterpret_cast<float*>(car + OFF_ANGULAR_VEL);
        float* pos = reinterpret_cast<float*>(car + OFF_TRANSFORM_POS);
        const float* fwd = reinterpret_cast<const float*>(car + OFF_TRANSFORM_FWD);
        const float* up = reinterpret_cast<const float*>(car + OFF_TRANSFORM_UP);

        switch (cmd.type) {
        case D3ML_CMD_JUMP: {
            float power = cmd.f[0];
            float lift = cmd.f[1];
            if (std::abs(lift) > 0.0001f) pos[1] += lift;
            vel[1] += power;
            break;
        }
        case D3ML_CMD_ADD_VEL: {
            vel[0] += cmd.f[0];
            vel[1] += cmd.f[1];
            vel[2] += cmd.f[2];
            break;
        }
        case D3ML_CMD_SET_VEL: {
            if (cmd.flags & 1) vel[0] = cmd.f[0];
            if (cmd.flags & 2) vel[1] = cmd.f[1];
            if (cmd.flags & 4) vel[2] = cmd.f[2];
            if ((cmd.flags & 7) == 7 && cmd.f[0] == 0.0f && cmd.f[1] == 0.0f && cmd.f[2] == 0.0f) {
                *reinterpret_cast<float*>(car + OFF_SPEED_MPS) = 0.0f;
            }
            break;
        }
        case D3ML_CMD_ADD_ANG_VEL: {
            angVel[0] += cmd.f[0];
            angVel[1] += cmd.f[1];
            angVel[2] += cmd.f[2];
            break;
        }
        case D3ML_CMD_SET_ANG_VEL: {
            if (cmd.flags & 1) angVel[0] = cmd.f[0];
            if (cmd.flags & 2) angVel[1] = cmd.f[1];
            if (cmd.flags & 4) angVel[2] = cmd.f[2];
            break;
        }
        case D3ML_CMD_ADD_POS: {
            pos[0] += cmd.f[0];
            pos[1] += cmd.f[1];
            pos[2] += cmd.f[2];
            break;
        }
        case D3ML_CMD_SET_POS: {
            if (cmd.flags & 1) pos[0] = cmd.f[0];
            if (cmd.flags & 2) pos[1] = cmd.f[1];
            if (cmd.flags & 4) pos[2] = cmd.f[2];
            break;
        }
        case D3ML_CMD_BOOST_FWD: {
            float flen = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
            if (flen > 0.2f && std::isfinite(flen)) {
                float dv = cmd.f[0] / flen;
                vel[0] += fwd[0] * dv;
                vel[1] += fwd[1] * dv;
                vel[2] += fwd[2] * dv;
            }
            break;
        }
        case D3ML_CMD_SET_MASS: {
            float m = std::clamp(cmd.f[0], 10.0f, 1000000.0f);
            *reinterpret_cast<float*>(car + OFF_MASS) = m;
            *reinterpret_cast<float*>(car + OFF_INV_MASS) = 1.0f / m;
            break;
        }
        case D3ML_CMD_LEVEL_HORIZON: {
            float strength = (cmd.f[0] > 0.0f) ? cmd.f[0] : 6.0f;
            // Cross(up, (0, 1, 0)) = (up.z, 0, -up.x)
            float cx = up[2];
            float cz = -up[0];
            float len = std::sqrt(cx * cx + cz * cz);
            if (len > 0.005f) {
                float mag = std::min(len * strength, 8.0f) / len;
                angVel[0] = cx * mag;
                angVel[1] = 0.0f;
                angVel[2] = cz * mag;
            } else {
                angVel[0] = 0.0f;
                angVel[2] = 0.0f;
            }
            break;
        }
        case D3ML_CMD_SCALE_VEL: {
            float s = std::clamp(cmd.f[0], 0.0f, 4.0f);
            vel[0] *= s;
            vel[2] *= s;
            if (cmd.flags & 1) {
                vel[1] *= s;
            }
            break;
        }
        default:
            break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ============================================================================
// Physics Callbacks (Pre and Post Car::update)
// ============================================================================
void ApplyPreControlsSafe(uintptr_t car, const ActiveOverrides& ov) {
    __try {
        if (ov.hasThrottle) *reinterpret_cast<float*>(car + OFF_THROTTLE) = std::clamp(ov.throttle, 0.0f, 1.0f);
        if (ov.hasBrake)    *reinterpret_cast<float*>(car + OFF_BRAKE)    = std::clamp(ov.brake, 0.0f, 1.0f);
        if (ov.hasSteer)    *reinterpret_cast<float*>(car + OFF_STEER)    = -std::clamp(ov.steer, -1.0f, 1.0f);
        if (ov.hasClutch)   *reinterpret_cast<float*>(car + OFF_CLUTCH)   = std::clamp(ov.clutch, 0.0f, 1.0f);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void ApplyContinuousOverridesSafe(uintptr_t car, float dt, bool isPlayer, const ActiveOverrides& ov, bool turnOffNoclip) {
    __try {
        float* vel = reinterpret_cast<float*>(car + OFF_WORLD_VEL);
        float* angVel = reinterpret_cast<float*>(car + OFF_ANGULAR_VEL);
        float* pos = reinterpret_cast<float*>(car + OFF_TRANSFORM_POS);

        if (!isPlayer) {
            if (ov.hasGravity && ov.gravityAll && std::abs(ov.gravity - 1.0f) > 0.001f) {
                float deltaVy = (1.0f - ov.gravity) * STANDARD_G * dt;
                vel[1] += deltaVy;
                pos[1] += deltaVy * dt * 0.5f;
            }
            return;
        }

        if (ov.hasNoclip && ov.noclip) {
            *reinterpret_cast<bool*>(car + OFF_SUSPENSION_LOCK) = true;
            *reinterpret_cast<int*>(car + OFF_COLLISION_STATE) = 0;
        } else if (turnOffNoclip) {
            *reinterpret_cast<bool*>(car + OFF_SUSPENSION_LOCK) = false;
        }

        if (ov.hasFreeze && ov.freeze) {
            vel[0] = 0.0f;
            vel[1] = STANDARD_G * dt;
            vel[2] = 0.0f;
            vel[3] = 0.0f;
            angVel[0] = 0.0f;
            angVel[1] = 0.0f;
            angVel[2] = 0.0f;
            angVel[3] = 0.0f;
            *reinterpret_cast<float*>(car + OFF_SPEED_MPS) = 0.0f;
        } else {
            if (ov.hasVelOverride) {
                float vx = ov.velOverride[0];
                float vy = ov.velOverride[1];
                float vz = ov.velOverride[2];
                float spd = std::sqrt(vx * vx + vy * vy + vz * vz);
                if (ov.velNoclipStep && spd > 0.001f) {
                    pos[0] += vx * dt * 0.5f;
                    pos[1] += vy * dt * 0.5f;
                    pos[2] += vz * dt * 0.5f;
                    vel[0] = vx * 0.5f;
                    vel[1] = vy * 0.5f + (STANDARD_G * dt);
                    vel[2] = vz * 0.5f;
                } else {
                    vel[0] = vx;
                    vel[1] = vy + (STANDARD_G * dt);
                    vel[2] = vz;
                }
                vel[3] = 0.0f;
                *reinterpret_cast<float*>(car + OFF_SPEED_MPS) = spd;
            } else {
                if (ov.hasGravity && std::abs(ov.gravity - 1.0f) > 0.001f) {
                    float deltaVy = (1.0f - ov.gravity) * STANDARD_G * dt;
                    vel[1] += deltaVy;
                    pos[1] += deltaVy * dt * 0.5f;
                }
                if (ov.hasAccel) {
                    vel[0] += ov.accel[0] * dt;
                    vel[1] += ov.accel[1] * dt;
                    vel[2] += ov.accel[2] * dt;
                }
            }

            if (ov.hasAngVelOverride) {
                angVel[0] = ov.angVelOverride[0];
                angVel[1] = ov.angVelOverride[1];
                angVel[2] = ov.angVelOverride[2];
                angVel[3] = 0.0f;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void OnPreCarPhysics(void* carPtr, float dt) {
    if (!carPtr || !g_Api || dt <= 0.0f || dt > 0.2f) return;
    uintptr_t car = reinterpret_cast<uintptr_t>(carPtr);
    if (!IsValidUserPtr(car)) return;

    void* playerCar = g_Api->GetPlayerCar();
    if (carPtr != playerCar) return;

    ActiveOverrides ov;
    {
        std::lock_guard<std::mutex> lock(g_StateMutex);
        ov = g_Overrides;
    }

    ApplyPreControlsSafe(car, ov);
}

void OnCarPhysics(void* carPtr, float dt) {
    if (!carPtr || !g_Api || dt <= 0.0f || dt > 0.2f) return;
    uintptr_t car = reinterpret_cast<uintptr_t>(carPtr);
    if (!IsValidUserPtr(car)) return;

    void* playerCar = g_Api->GetPlayerCar();
    bool isPlayer = (playerCar != nullptr && carPtr == playerCar);

    uint64_t now = NowMs();
    std::vector<PendingCmd> localCmds;
    ActiveOverrides ov;
    bool turnOffNoclip = false;

    {
        std::lock_guard<std::mutex> lock(g_StateMutex);
        int slot = FindOrAllocCarSlotLocked(carPtr, isPlayer, now);
        if (slot >= 0) {
            ReadCarStateSafe(car, isPlayer, g_Cars[slot].state);
            if (!g_Cars[slot].queue.empty()) {
                localCmds.swap(g_Cars[slot].queue);
            }
        }
        ov = g_Overrides;
        if (isPlayer) {
            if (ov.hasNoclip && ov.noclip) {
                g_PrevScriptNoclip = true;
            } else if (g_PrevScriptNoclip) {
                g_PrevScriptNoclip = false;
                turnOffNoclip = true;
            }
        }
    }

    // Execute queued one-shot commands for this car
    for (const auto& item : localCmds) {
        if ((now - item.queuedAtMs) <= 500) {
            ApplyOneShotCommand(car, item.cmd);
        }
    }

    // Apply continuous overrides (all cars for global gravity, player car for full overrides)
    if (isPlayer || (ov.hasGravity && ov.gravityAll)) {
        ApplyContinuousOverridesSafe(car, dt, isPlayer, ov, turnOffNoclip);
    }

    if (isPlayer) {
        g_LastPlayerPhysicsMs.store(now);
        g_LastPhysicsDt.store(dt);

        // Refresh snapshot after commands/overrides modified velocity/pos
        {
            std::lock_guard<std::mutex> lock(g_StateMutex);
            if (g_Cars[0].ptr == carPtr) {
                ReadCarStateSafe(car, true, g_Cars[0].state);
            }
        }

        if (g_Shm) {
            g_Shm->physics_seq += 1;
            g_Shm->physics_dt = dt;
        }
        if (g_PhysicsEvent) {
            SetEvent(g_PhysicsEvent);
        }
    }
}

// ============================================================================
// ChaseCam & Overlay Hooks
// ============================================================================
typedef void(__thiscall* PFN_ChaseCamUpdate)(void* thisPtr, float* pDt, void* pState);
PFN_ChaseCamUpdate g_OrigChaseCamFallback = nullptr;

void ApplyChaseCamSafe(void* thisPtr, void* pState, bool afterOrig, const ActiveOverrides& ov) {
    __try {
        if (!afterOrig) {
            if (ov.hasLockCam && ov.lockCam && pState) {
                *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pState) + 588) = 1;
                *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pState) + 589) = 1;
            }
            return;
        }

        // FOV is applied in OnCameraFov (CameraController::applyViewOutput hook).
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void ApplyCameraFovSafe(float* pFovRad, const ActiveOverrides& ov) {
    __try {
        if (ov.hasFov && pFovRad && IsValidUserPtr(reinterpret_cast<uintptr_t>(pFovRad))) {
            *pFovRad = std::clamp(ov.fovDeg, 15.0f, 165.0f) * DEG2RAD;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

uintptr_t GetMainCameraControllerPtr() {
    if (!g_Api) return 0;
    __try {
        uintptr_t appPtrAddr = g_Api->Rva(0x00FF6900);
        if (!IsValidUserPtr(appPtrAddr)) return 0;
        uintptr_t app = *reinterpret_cast<uintptr_t*>(appPtrAddr);
        if (!IsValidUserPtr(app)) return 0;
        uintptr_t updateTask = *reinterpret_cast<uintptr_t*>(app + 0xA4);
        if (!IsValidUserPtr(updateTask)) return 0;
        uintptr_t camCtrl = *reinterpret_cast<uintptr_t*>(updateTask + 0x11B4);
        return IsValidUserPtr(camCtrl) ? camCtrl : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool ReadCameraSnapshotRaw(void* camCtrlPtr, float* pFovRad, CameraSnapshot& out) {
    __try {
        uintptr_t base = reinterpret_cast<uintptr_t>(camCtrlPtr);
        if (!IsValidUserPtr(base) || !pFovRad || !IsValidUserPtr(reinterpret_cast<uintptr_t>(pFovRad))) return false;
        float fov = *pFovRad;
        if (!std::isfinite(fov) || fov <= 0.05f || fov >= 3.1f) return false;

        // Verified from CameraController::applyViewOutput (0x00B03D80) + 0x005BF430:
        // +0x160 = UP, +0x170 = RIGHT, +0x180 = +FORWARD, +0x190 = POS
        const float* up    = reinterpret_cast<const float*>(base + 0x160);
        const float* right = reinterpret_cast<const float*>(base + 0x170);
        const float* fwd   = reinterpret_cast<const float*>(base + 0x180);
        const float* pos   = reinterpret_cast<const float*>(base + 0x190);

        for (int i = 0; i < 3; ++i) {
            if (!std::isfinite(right[i]) || !std::isfinite(up[i]) || !std::isfinite(fwd[i]) || !std::isfinite(pos[i])) {
                return false;
            }
        }

        out.valid = 1;
        out.fovRad = fov;
        for (int i = 0; i < 3; ++i) {
            out.right[i] = right[i];
            out.up[i]    = up[i];
            out.back[i]  = -fwd[i];
            out.pos[i]   = pos[i];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CaptureCameraSnapshotSafe(void* camCtrlPtr, float* pFovRad) {
    uintptr_t mainCam = GetMainCameraControllerPtr();
    if (mainCam != 0 && reinterpret_cast<uintptr_t>(camCtrlPtr) != mainCam) {
        CameraSnapshot tmp{};
        if (ReadCameraSnapshotRaw(reinterpret_cast<void*>(mainCam), reinterpret_cast<float*>(mainCam + 0x1A0), tmp)) {
            return;
        }
    }
    CameraSnapshot snap{};
    if (ReadCameraSnapshotRaw(camCtrlPtr, pFovRad, snap)) {
        {
            std::lock_guard<std::mutex> lock(g_CamMutex);
            g_CamSnapshot = snap;
        }
        static bool s_LoggedFirstCam = false;
        if (!s_LoggedFirstCam) {
            s_LoggedFirstCam = true;
            std::ostringstream ss;
            ss << "Camera snapshot active: camCtrl=0x" << std::hex << reinterpret_cast<uintptr_t>(camCtrlPtr)
               << " mainCam=0x" << mainCam << std::dec
               << " fov=" << snap.fovRad
               << " pos=(" << snap.pos[0] << "," << snap.pos[1] << "," << snap.pos[2] << ")"
               << " right=(" << snap.right[0] << "," << snap.right[1] << "," << snap.right[2] << ")"
               << " up=(" << snap.up[0] << "," << snap.up[1] << "," << snap.up[2] << ")"
               << " back=(" << snap.back[0] << "," << snap.back[1] << "," << snap.back[2] << ")";
            LogInfo(ss.str());
        }
    }
}

void OnCameraFov(void* camCtrlPtr, float* pFovRad) {
    ActiveOverrides ov;
    {
        std::lock_guard<std::mutex> lock(g_StateMutex);
        ov = g_Overrides;
    }
    ApplyCameraFovSafe(pFovRad, ov);
    CaptureCameraSnapshotSafe(camCtrlPtr, pFovRad);
}

typedef int(__thiscall* PFN_CameraApplyView)(void* thisPtr, void* viewOutput);
PFN_CameraApplyView g_OrigCameraApplyViewFallback = nullptr;

int __fastcall HookedCameraApplyViewFallback(void* thisPtr, void* /*edx*/, void* viewOutput) {
    int r = g_OrigCameraApplyViewFallback ? g_OrigCameraApplyViewFallback(thisPtr, viewOutput) : 0;
    if (IsValidUserPtr(reinterpret_cast<uintptr_t>(thisPtr))) {
        OnCameraFov(thisPtr, reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(thisPtr) + 0x1A0));
    }
    return r;
}

void OnChaseCam(void* thisPtr, float* /*pDt*/, void* pState, bool afterOrig) {
    ActiveOverrides ov;
    {
        std::lock_guard<std::mutex> lock(g_StateMutex);
        ov = g_Overrides;
    }

    ApplyChaseCamSafe(thisPtr, pState, afterOrig, ov);
}

void __fastcall HookedChaseCamFallback(void* thisPtr, void* /*edx*/, float* pDt, void* pState) {
    OnChaseCam(thisPtr, pDt, pState, false);
    if (g_OrigChaseCamFallback) g_OrigChaseCamFallback(thisPtr, pDt, pState);
    OnChaseCam(thisPtr, pDt, pState, true);
}

void OnOverlayDraw(const OverlayDrawContext* ctx) {
    if (!ctx) return;
    g_ScreenW.store(ctx->screenW);
    g_ScreenH.store(ctx->screenH);

    std::vector<D3MLOverlayCmd> cmds;
    {
        std::lock_guard<std::mutex> lock(g_OverlayMutex);
        cmds = g_OverlayRenderCmds;
    }
    if (cmds.empty()) return;

    for (const auto& cmd : cmds) {
        switch (cmd.type) {
        case D3ML_OV_RECT:
            ctx->DrawRect(ctx->userCtx, cmd.x, cmd.y, cmd.w, cmd.h, cmd.c0);
            break;
        case D3ML_OV_RECT_H:
            ctx->DrawRectH(ctx->userCtx, cmd.x, cmd.y, cmd.w, cmd.h, cmd.c0, cmd.c1);
            break;
        case D3ML_OV_RECT_V:
            ctx->DrawRectV(ctx->userCtx, cmd.x, cmd.y, cmd.w, cmd.h, cmd.c0, cmd.c1);
            break;
        case D3ML_OV_FRAME:
            ctx->DrawFrame(ctx->userCtx, cmd.x, cmd.y, cmd.w, cmd.h, cmd.extra, cmd.c0);
            break;
        case D3ML_OV_TEXT: {
            char buf[49]{};
            std::memcpy(buf, cmd.text, 48);
            ctx->DrawText(ctx->userCtx, buf, cmd.x, cmd.y, cmd.extra, cmd.c0);
            break;
        }
        case D3ML_OV_TRI:
            if (ctx->DrawTri) {
                ctx->DrawTri(ctx->userCtx,
                    cmd.x, cmd.y, cmd.c0,
                    cmd.w, cmd.h, cmd.c1,
                    cmd.extra, cmd.tri.y2, cmd.tri.c2);
            }
            break;
        case D3ML_OV_QUAD:
            if (ctx->DrawQuad) {
                ctx->DrawQuad(ctx->userCtx,
                    cmd.x, cmd.y, cmd.c0,
                    cmd.w, cmd.h, cmd.c1,
                    cmd.extra, cmd.quad.y2, cmd.quad.c2,
                    cmd.quad.x3, cmd.quad.y3, cmd.quad.c3);
            }
            break;
        default:
            break;
        }
    }
}

// ============================================================================
// Client Management & Frame Tick
// ============================================================================
bool IsProcessAlive(uint32_t pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD exitCode = 0;
    BOOL ok = GetExitCodeProcess(h, &exitCode);
    CloseHandle(h);
    return ok && (exitCode == STILL_ACTIVE);
}

void ReapDeadClients(uint64_t now) {
    static uint64_t s_LastCheckMs = 0;
    if ((now - s_LastCheckMs) < 500) return;
    s_LastCheckMs = now;

    if (!g_Shm) return;
    if (g_SlotMutex) WaitForSingleObject(g_SlotMutex, 5);
    for (int i = 0; i < D3ML_MAX_CLIENTS; ++i) {
        D3MLClientSlot& cl = g_Shm->clients[i];
        if (cl.active) {
            if (!IsProcessAlive(cl.pid)) {
                std::memset(const_cast<D3MLClientSlot*>(&cl), 0, sizeof(D3MLClientSlot));
            }
        }
    }
    if (g_SlotMutex) ReleaseMutex(g_SlotMutex);
}

void OnWorld3DGather(ModWorld3DObject* outObjs, uint32_t maxObjs, uint32_t* outCount) {
    if (!outObjs || !outCount) return;
    std::lock_guard<std::mutex> lock(g_OverlayMutex);
    uint32_t n = static_cast<uint32_t>(std::min<size_t>(g_World3DObjs.size(), maxObjs));
    if (n > 0) std::memcpy(outObjs, g_World3DObjs.data(), n * sizeof(ModWorld3DObject));
    *outCount = n;
}

void DrainClientsAndPublish(float dt) {
    if (!g_Shm) return;
    uint64_t now = NowMs();

    ActiveOverrides merged{};
    std::vector<D3MLOverlayCmd> nextOverlay;
    std::vector<ModWorld3DObject> nextWorldObjs;
    std::vector<PendingCmd> batchCmds;
    bool snapCam = false;

    for (int i = 0; i < D3ML_MAX_CLIENTS; ++i) {
        D3MLClientSlot& cl = g_Shm->clients[i];

        // Drain any one-shot commands even if client exited right after queuing
        uint32_t w = cl.cmd_write;
        uint32_t r = cl.cmd_read;
        int guard = 0;
        while (r != w && guard++ < D3ML_MAX_COMMANDS) {
            D3MLCommand cmd = cl.cmds[r % D3ML_MAX_COMMANDS];
            r += 1;
            if (cmd.type == D3ML_CMD_LOG) {
                char txt[53]{};
                std::memcpy(txt, cmd.text, 52);
                if (cmd.flags == 2) LogError(txt);
                else if (cmd.flags == 1) LogWarn(txt);
                else LogInfo(txt);
            } else if (cmd.type == D3ML_CMD_CAMERA_SNAP) {
                snapCam = true;
            } else if (cmd.type != D3ML_CMD_NONE) {
                batchCmds.push_back({ cmd, now });
            }
        }
        cl.cmd_read = r;

        if (!cl.active) continue;

        if (cl.has_gravity)     { merged.hasGravity = true;  merged.gravity = cl.gravity; if (cl.gravity_all) merged.gravityAll = true; }
        if (cl.has_noclip)      { merged.hasNoclip = true;   merged.noclip = (cl.noclip != 0); }
        if (cl.has_freeze)      { merged.hasFreeze = true;   merged.freeze = (cl.freeze != 0); }
        if (cl.has_fov)         { merged.hasFov = true;      merged.fovDeg = cl.fov_deg; }
        if (cl.has_lock_camera) { merged.hasLockCam = true;  merged.lockCam = (cl.lock_camera != 0); }
        if (cl.has_throttle)    { merged.hasThrottle = true; merged.throttle = cl.throttle; }
        if (cl.has_brake)       { merged.hasBrake = true;    merged.brake = cl.brake; }
        if (cl.has_steer)       { merged.hasSteer = true;    merged.steer = cl.steer; }
        if (cl.has_clutch)      { merged.hasClutch = true;   merged.clutch = cl.clutch; }
        if (cl.has_accel) {
            merged.hasAccel = true;
            merged.accel[0] += cl.accel[0];
            merged.accel[1] += cl.accel[1];
            merged.accel[2] += cl.accel[2];
        }
        if (cl.has_vel_override) {
            merged.hasVelOverride = true;
            merged.velNoclipStep = (cl.vel_noclip_step != 0);
            merged.velOverride[0] = cl.vel_override[0];
            merged.velOverride[1] = cl.vel_override[1];
            merged.velOverride[2] = cl.vel_override[2];
        }
        if (cl.has_ang_vel_override) {
            merged.hasAngVelOverride = true;
            merged.angVelOverride[0] = cl.ang_vel_override[0];
            merged.angVelOverride[1] = cl.ang_vel_override[1];
            merged.angVelOverride[2] = cl.ang_vel_override[2];
        }

        // Snapshot overlay commands if sequence is stable (even)
        uint32_t ovSeq1 = cl.overlay_seq;
        if ((ovSeq1 & 1u) == 0u) {
            uint32_t cnt = std::min<uint32_t>(cl.overlay_count, D3ML_MAX_OVERLAY_CMDS);
            if (cnt > 0) {
                std::vector<D3MLOverlayCmd> temp(cnt);
                std::memcpy(temp.data(), const_cast<const D3MLOverlayCmd*>(cl.overlay_cmds), cnt * sizeof(D3MLOverlayCmd));
                if (cl.overlay_seq == ovSeq1) {
                    nextOverlay.insert(nextOverlay.end(), temp.begin(), temp.end());
                }
            }
        }

        // Snapshot native 3D world objects if sequence is stable (even)
        uint32_t wSeq1 = cl.world_seq;
        if ((wSeq1 & 1u) == 0u) {
            uint32_t cnt = std::min<uint32_t>(cl.world_count, D3ML_MAX_WORLD_OBJS);
            if (cnt > 0) {
                std::vector<D3MLWorldObj> tempW(cnt);
                std::memcpy(tempW.data(), const_cast<const D3MLWorldObj*>(cl.world_objs), cnt * sizeof(D3MLWorldObj));
                if (cl.world_seq == wSeq1) {
                    for (uint32_t wi = 0; wi < cnt && nextWorldObjs.size() < D3ML_MAX_WORLD_OBJS; ++wi) {
                        ModWorld3DObject mo{};
                        mo.type  = tempW[wi].type;
                        mo.flags = tempW[wi].flags;
                        mo.color = tempW[wi].color;
                        std::memcpy(mo.pos, tempW[wi].pos, sizeof(mo.pos));
                        std::memcpy(mo.dir, tempW[wi].dir, sizeof(mo.dir));
                        mo.scale = tempW[wi].scale;
                        mo.phase = tempW[wi].phase;
                        nextWorldObjs.push_back(mo);
                    }
                }
            }
        }
    }

    // Reap dead clients AFTER draining pending one-shot commands
    ReapDeadClients(now);

    if (snapCam) RequestCameraSnap();

    {
        std::lock_guard<std::mutex> lock(g_OverlayMutex);
        g_OverlayRenderCmds.swap(nextOverlay);
        g_World3DObjs.swap(nextWorldObjs);
    }

    // Input snapshot (keys + XInput)
    DWORD fgPid = 0;
    HWND fgWnd = GetForegroundWindow();
    if (fgWnd) GetWindowThreadProcessId(fgWnd, &fgPid);
    bool focused = (fgPid == GetCurrentProcessId());
    g_Shm->window_focused = focused ? 1 : 0;

    for (int vk = 1; vk < 256; ++vk) {
        g_Shm->keys_down[vk] = ((GetAsyncKeyState(vk) & 0x8000) != 0) ? 1 : 0;
    }
    g_Shm->keys_down[0] = 0;

    bool gotPad = false;
    if (g_XInputGetState) {
        for (DWORD idx = 0; idx < 4; ++idx) {
            XInputStateLite st{};
            if (g_XInputGetState(idx, &st) == ERROR_SUCCESS) {
                g_Shm->pad_connected = 1;
                g_Shm->pad_buttons = st.Gamepad.wButtons;
                g_Shm->pad_lt = st.Gamepad.bLeftTrigger;
                g_Shm->pad_rt = st.Gamepad.bRightTrigger;
                g_Shm->pad_lx = st.Gamepad.sThumbLX;
                g_Shm->pad_ly = st.Gamepad.sThumbLY;
                g_Shm->pad_rx = st.Gamepad.sThumbRX;
                g_Shm->pad_ry = st.Gamepad.sThumbRY;
                gotPad = true;
                break;
            }
        }
    }
    if (!gotPad) {
        g_Shm->pad_connected = 0;
        g_Shm->pad_buttons = 0;
        g_Shm->pad_lt = g_Shm->pad_rt = 0;
        g_Shm->pad_lx = g_Shm->pad_ly = g_Shm->pad_rx = g_Shm->pad_ry = 0;
    }

    // Update car state + distribute pending commands
    bool inRace = ((now - g_LastPlayerPhysicsMs.load()) <= 250);
    g_Shm->in_race = inRace ? 1 : 0;
    g_Shm->frame_dt = dt;
    g_Shm->physics_dt = g_LastPhysicsDt.load();
    g_Shm->screen_w = g_ScreenW.load();
    g_Shm->screen_h = g_ScreenH.load();
    g_Shm->game_uptime_ms = now - g_StartTickMs;
    g_Shm->sr_discipline_id = g_SrDisciplineId.load();

    {
        uintptr_t mainCam = GetMainCameraControllerPtr();
        if (mainCam != 0) {
            CaptureCameraSnapshotSafe(reinterpret_cast<void*>(mainCam), reinterpret_cast<float*>(mainCam + 0x1A0));
        }

        CameraSnapshot cam;
        {
            std::lock_guard<std::mutex> lock(g_CamMutex);
            cam = g_CamSnapshot;
        }
        g_Shm->cam_valid = cam.valid;
        g_Shm->cam_fov_rad = cam.fovRad;
        std::memcpy(g_Shm->cam_pos, cam.pos, sizeof(cam.pos));
        std::memcpy(g_Shm->cam_right, cam.right, sizeof(cam.right));
        std::memcpy(g_Shm->cam_up, cam.up, sizeof(cam.up));
        std::memcpy(g_Shm->cam_back, cam.back, sizeof(cam.back));

        if (g_Api && DIRT3_MODLOADER_API_HAS_FIELD(g_Api, GetRenderCameraVP)) {
            float vp[16]{}, rpos[3]{};
            if (g_Api->GetRenderCameraVP(vp, rpos)) {
                std::memcpy(g_Shm->cam_vp, vp, sizeof(vp));
                g_Shm->cam_vp_valid = 1;
                // Prefer exact GPU camera world position so distance scaling/depth sorting match render view
                std::memcpy(g_Shm->cam_pos, rpos, sizeof(rpos));
            } else {
                g_Shm->cam_vp_valid = 0;
            }
        }
    }

    if (g_Api && DIRT3_MODLOADER_API_HAS_FIELD(g_Api, GetLastProgressTrack)) {
        char pathBuf[192]{};
        uint32_t seq = g_Api->GetLastProgressTrack(pathBuf, sizeof(pathBuf));
        if (seq != g_Shm->track_load_seq) {
            std::memcpy(g_Shm->track_progress_path, pathBuf, sizeof(g_Shm->track_progress_path));
            g_Shm->track_load_seq = seq;
        }
    }

    std::array<D3MLCarState, D3ML_MAX_CARS> snapshot{};
    uint32_t activeCars = 0;

    {
        std::lock_guard<std::mutex> lock(g_StateMutex);
        g_Overrides = merged;

        // Expire stale car slots
        for (int i = 0; i < D3ML_MAX_CARS; ++i) {
            if (g_Cars[i].ptr && (now - g_Cars[i].lastSeenMs) > 500) {
                g_Cars[i] = CarSlot{};
            }
        }

        // Dispatch pending commands to target cars
        if (inRace) {
            for (const auto& pc : batchCmds) {
                if (pc.cmd.car_idx == -2) {
                    for (int i = 0; i < D3ML_MAX_CARS; ++i) {
                        if (g_Cars[i].ptr && g_Cars[i].queue.size() < D3ML_MAX_COMMANDS) {
                            g_Cars[i].queue.push_back(pc);
                        }
                    }
                } else if (pc.cmd.car_idx == -1) {
                    if (g_Cars[0].ptr && g_Cars[0].queue.size() < D3ML_MAX_COMMANDS) {
                        g_Cars[0].queue.push_back(pc);
                    }
                } else if (pc.cmd.car_idx >= 0 && pc.cmd.car_idx < D3ML_MAX_CARS) {
                    if (g_Cars[pc.cmd.car_idx].ptr && g_Cars[pc.cmd.car_idx].queue.size() < D3ML_MAX_COMMANDS) {
                        g_Cars[pc.cmd.car_idx].queue.push_back(pc);
                    }
                }
            }
        }

        for (int i = 0; i < D3ML_MAX_CARS; ++i) {
            if (g_Cars[i].ptr) {
                snapshot[i] = g_Cars[i].state;
                activeCars = static_cast<uint32_t>(i + 1);
            }
        }
    }

    g_Shm->telemetry_seq += 1; // odd = writing
    MemoryBarrier();
    std::memcpy(g_Shm->cars, snapshot.data(), sizeof(snapshot));
    g_Shm->car_count = activeCars;
    MemoryBarrier();
    g_Shm->telemetry_seq += 1; // even = stable

    uint64_t nextSeq = g_Shm->frame_seq + 1;
    if (g_FrameEvents[(nextSeq + 1) & 1]) {
        ResetEvent(g_FrameEvents[(nextSeq + 1) & 1]);
    }
    MemoryBarrier();
    g_Shm->frame_seq = nextSeq;
    MemoryBarrier();
    if (g_FrameEvents[nextSeq & 1]) {
        SetEvent(g_FrameEvents[nextSeq & 1]);
    }
}

void OnFrame(float dt) {
    DrainClientsAndPublish(dt);
}

// ============================================================================
// Auto-Script Runner Launcher (Optional, Job-Object guarded)
// ============================================================================
void LoadConfig() {
    if (!g_Api) return;
    std::string path = std::string(g_Api->GetModsDirectory()) + "\\script_bridge.ini";
    std::ifstream file(path);
    if (!file.is_open()) return;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        auto Trim = [](std::string& s) {
            size_t b = s.find_first_not_of(" \t\r\n");
            size_t e = s.find_last_not_of(" \t\r\n");
            s = (b == std::string::npos) ? "" : s.substr(b, e - b + 1);
        };
        Trim(key);
        Trim(val);

        if (key == "AutoRunMods" || key == "AutoRunScripts") {
            g_Cfg.autoRunScripts = (val == "1" || _stricmp(val.c_str(), "true") == 0 || _stricmp(val.c_str(), "yes") == 0);
        } else if (key == "PythonExe") {
            g_Cfg.pythonExe = val;
        }
    }
}

void LaunchRunnerProcess(const std::wstring& cmdLine, const std::wstring& workDir, const std::string& label) {
    if (!g_RunnerJob) {
        g_RunnerJob = CreateJobObjectW(nullptr, nullptr);
        if (g_RunnerJob) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(g_RunnerJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        }
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    BOOL ok = CreateProcessW(
        nullptr,
        cmdBuf.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        workDir.c_str(),
        &si,
        &pi
    );

    if (ok) {
        if (g_RunnerJob) AssignProcessToJobObject(g_RunnerJob, pi.hProcess);
        g_RunnerProc = pi.hProcess;
        CloseHandle(pi.hThread);
        LogInfo("Started " + label);
    } else {
        LogWarn("Failed to launch " + label + " (Win32 error " + std::to_string(GetLastError()) + ")");
    }
}

void MaybeStartScriptRunner() {
    namespace fs = std::filesystem;
    if (!g_Api) return;

    fs::path modsRoot = fs::path(g_Api->GetModsDirectory());
    fs::path dotnetDir = modsRoot / "dotnet";
    fs::path looseSrcDir = dotnetDir / "src";
    std::error_code ec;
    fs::create_directories(dotnetDir, ec);
    fs::create_directories(looseSrcDir, ec);

    if (!g_Cfg.autoRunScripts) return;

    fs::path hostExe = dotnetDir / "D3ML.Host.exe";
    fs::path hostDll = dotnetDir / "D3ML.Host.dll";
    if (!fs::exists(hostExe, ec) && !fs::exists(hostDll, ec)) {
        LogInfo("mods/dotnet/D3ML.Host.exe not found (external C#/.NET hosts can still connect anytime)");
        return;
    }

    bool hasModDlls = false;
    for (const auto& entry : fs::directory_iterator(dotnetDir, ec)) {
        if (!entry.is_regular_file()) continue;
        std::string fname = entry.path().filename().string();
        if (_stricmp(entry.path().extension().string().c_str(), ".dll") == 0 &&
            _stricmp(fname.c_str(), "D3ML.dll") != 0 &&
            _stricmp(fname.c_str(), "D3ML.Host.dll") != 0) {
            hasModDlls = true;
            break;
        }
    }

    bool hasLooseCs = false;
    for (const auto& entry : fs::directory_iterator(looseSrcDir, ec)) {
        if (!entry.is_regular_file()) continue;
        std::string fname = entry.path().filename().string();
        if (!fname.empty() && fname[0] != '_' && _stricmp(entry.path().extension().string().c_str(), ".cs") == 0) {
            hasLooseCs = true;
            break;
        }
    }

    if (!hasModDlls && !hasLooseCs) {
        LogInfo("No C# mod assemblies or loose *.cs ModSystem files in mods/dotnet/");
        return;
    }

    if (fs::exists(hostExe, ec)) {
        std::wstring cmd = L"\"" + hostExe.wstring() + L"\" --mods-dir \"" + dotnetDir.wstring() + L"\" --loose-dir \"" + looseSrcDir.wstring() + L"\"";
        LaunchRunnerProcess(cmd, dotnetDir.wstring(), "C# ModSystem host (D3ML.Host.exe)");
    } else {
        std::wstring cmd = L"dotnet \"" + hostDll.wstring() + L"\" --mods-dir \"" + dotnetDir.wstring() + L"\" --loose-dir \"" + looseSrcDir.wstring() + L"\"";
        LaunchRunnerProcess(cmd, dotnetDir.wstring(), "C# ModSystem host (dotnet D3ML.Host.dll)");
    }
}

bool InitSharedMemory() {
    g_SlotMutex = CreateMutexA(nullptr, FALSE, D3ML_SLOT_MUTEX_NAME);
    g_FrameEvents[0] = CreateEventA(nullptr, TRUE, FALSE, D3ML_FRAME_EVENT0_NAME);
    g_FrameEvents[1] = CreateEventA(nullptr, TRUE, FALSE, D3ML_FRAME_EVENT1_NAME);
    g_PhysicsEvent = CreateEventA(nullptr, FALSE, FALSE, D3ML_PHYSICS_EVENT_NAME);

    g_MapFile = CreateFileMappingA(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        static_cast<DWORD>(sizeof(D3MLSharedMemory)),
        D3ML_SHM_NAME
    );
    if (!g_MapFile) {
        LogError("CreateFileMappingA failed: " + std::to_string(GetLastError()));
        return false;
    }

    void* view = MapViewOfFile(g_MapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(D3MLSharedMemory));
    if (!view) {
        LogError("MapViewOfFile failed: " + std::to_string(GetLastError()));
        CloseHandle(g_MapFile);
        g_MapFile = nullptr;
        return false;
    }

    g_Shm = reinterpret_cast<D3MLSharedMemory*>(view);
    std::memset(g_Shm, 0, sizeof(D3MLSharedMemory));
    g_Shm->magic = D3ML_MAGIC;
    g_Shm->version = D3ML_VERSION;
    g_Shm->struct_size = static_cast<uint32_t>(sizeof(D3MLSharedMemory));
    g_Shm->game_pid = GetCurrentProcessId();
    g_Shm->screen_w = 1280.0f;
    g_Shm->screen_h = 720.0f;
    g_Shm->sr_discipline_id = -1;
    if (g_Api && DIRT3_MODLOADER_API_HAS_FIELD(g_Api, GetGameDirectory)) {
        const char* gd = g_Api->GetGameDirectory();
        if (gd) strncpy_s(g_Shm->game_dir, sizeof(g_Shm->game_dir), gd, _TRUNCATE);
    }
    g_StartTickMs = NowMs();
    return true;
}

typedef int (__thiscall* PFN_SrWidgetChanged)(void* thisPtr, int widgetPtr);
PFN_SrWidgetChanged g_OrigSrWidgetChanged = nullptr;

typedef int (__thiscall* PFN_DbReadInt)(void* dbCtx, int* outVal, const char* tableName, int rowPtr, const char* colName);

int __fastcall HookedSrWidgetChanged(void* thisPtr, void* /*edx*/, int widgetPtr) {
    int res = g_OrigSrWidgetChanged ? g_OrigSrWidgetChanged(thisPtr, widgetPtr) : 0;
    __try {
        if (g_Api && IsValidUserPtr(reinterpret_cast<uintptr_t>(thisPtr)) && IsValidUserPtr(static_cast<uintptr_t>(widgetPtr))) {
            const char* wName = reinterpret_cast<const char*>(widgetPtr + 0x15);
            if (std::strcmp(wName, "sr_discipline") == 0) {
                typedef int (__thiscall* PFN_GetSelIdx)(int);
                uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(widgetPtr);
                PFN_GetSelIdx getSelIdx = reinterpret_cast<PFN_GetSelIdx>(vtbl[0x54 / 4]);
                int idx = getSelIdx(widgetPtr);
                uintptr_t vecBegin = *reinterpret_cast<uintptr_t*>(widgetPtr + 0x118);
                uintptr_t vecEnd = *reinterpret_cast<uintptr_t*>(widgetPtr + 0x11C);
                int rowPtr = 0;
                if (idx >= 0 && IsValidUserPtr(vecBegin) && vecEnd >= vecBegin) {
                    int count = static_cast<int>((vecEnd - vecBegin) >> 2);
                    if (idx < count) {
                        rowPtr = *reinterpret_cast<int*>(vecBegin + idx * 4);
                    }
                }
                if (rowPtr != 0) {
                    uintptr_t unkFe44F8 = *reinterpret_cast<uintptr_t*>(g_Api->Rva(0x00FE44F8));
                    uintptr_t ctxArr = *reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(reinterpret_cast<uintptr_t>(thisPtr) + 8) + 4);
                    uintptr_t dbHolder = *reinterpret_cast<uintptr_t*>(ctxArr + unkFe44F8 * 4);
                    uintptr_t dbCtx = (*reinterpret_cast<uint8_t*>(dbHolder + 0x20) != 0) ? *reinterpret_cast<uintptr_t*>(dbHolder + 0x0C) : 0;
                    PFN_DbReadInt dbReadInt = reinterpret_cast<PFN_DbReadInt>(g_Api->Rva(0x0098D870));
                    int discId = -1;
                    if (dbReadInt(reinterpret_cast<void*>(dbCtx), &discId, "single_race_discipline", rowPtr, "id") == 0 && discId >= 0) {
                        g_SrDisciplineId.store(discId);
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return res;
}

} // namespace

extern "C" __declspec(dllexport) bool ModInit(const ModloaderAPI* api) {
    if (!api || api->apiVersion != DIRT3_MODLOADER_API_VERSION) {
        return false;
    }

    g_Api = api;
    LogInfo("ScriptBridge v1.0.0 initializing...");

    LoadConfig();
    LoadXInput();

    if (!InitSharedMemory()) {
        return false;
    }

    // Track Single Race discipline ID selection via sub_50CC80
    api->CreateHook("ScriptBridge::SrWidgetChanged", api->Rva(0x0050CC80),
                    reinterpret_cast<void*>(HookedSrWidgetChanged),
                    reinterpret_cast<void**>(&g_OrigSrWidgetChanged));

    if (DIRT3_MODLOADER_API_HAS_FIELD(api, RegisterPreCarPhysicsStep)) {
        api->RegisterPreCarPhysicsStep(OnPreCarPhysics);
    }
    api->RegisterCarPhysicsStep(OnCarPhysics);
    api->RegisterFrameTick(OnFrame);

    if (DIRT3_MODLOADER_API_HAS_FIELD(api, RegisterChaseCamUpdate)) {
        api->RegisterChaseCamUpdate(OnChaseCam);
    } else {
        uintptr_t targetChaseCam = api->Rva(0x00B31120);
        api->CreateHook("ScriptBridge::ChaseCam", targetChaseCam,
                        reinterpret_cast<void*>(HookedChaseCamFallback),
                        reinterpret_cast<void**>(&g_OrigChaseCamFallback));
    }

    if (DIRT3_MODLOADER_API_HAS_FIELD(api, RegisterCameraFovUpdate)) {
        api->RegisterCameraFovUpdate(OnCameraFov);
    } else {
        api->CreateHook("ScriptBridge::CameraApplyView", api->Rva(0x00B03D80),
                        reinterpret_cast<void*>(HookedCameraApplyViewFallback),
                        reinterpret_cast<void**>(&g_OrigCameraApplyViewFallback));
    }

    if (DIRT3_MODLOADER_API_HAS_FIELD(api, RegisterOverlayDraw)) {
        api->RegisterOverlayDraw(OnOverlayDraw);
    }
    if (DIRT3_MODLOADER_API_HAS_FIELD(api, RegisterWorld3DGather)) {
        api->RegisterWorld3DGather(OnWorld3DGather);
    }

    MaybeStartScriptRunner();

    std::ostringstream ss;
    ss << "Ready! SharedMemory='" << D3ML_SHM_NAME << "' (" << sizeof(D3MLSharedMemory) << " bytes). "
       << "Run any Python script using `from d3ml import Game, Vec3, Key, Car`!";
    LogInfo(ss.str());
    return true;
}
