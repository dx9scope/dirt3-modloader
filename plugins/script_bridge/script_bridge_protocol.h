#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D3ML_SHM_NAME           "Local\\D3ML_ScriptBridge_v1"
#define D3ML_FRAME_EVENT0_NAME  "Local\\D3ML_FrameEvent0_v1"
#define D3ML_FRAME_EVENT1_NAME  "Local\\D3ML_FrameEvent1_v1"
#define D3ML_PHYSICS_EVENT_NAME "Local\\D3ML_PhysicsEvent_v1"
#define D3ML_SLOT_MUTEX_NAME    "Local\\D3ML_SlotMutex_v1"

#define D3ML_MAGIC              0x4C4D3344u /* "D3ML" */
#define D3ML_VERSION            3u
#define D3ML_MAX_CARS           16
#define D3ML_MAX_CLIENTS        16
#define D3ML_MAX_COMMANDS       128
#define D3ML_MAX_OVERLAY_CMDS   512
#define D3ML_MAX_WORLD_OBJS     128

enum D3MLCommandType {
    D3ML_CMD_NONE          = 0,
    D3ML_CMD_JUMP          = 1,  // car_idx, f[0]=upward_vel_mps, f[1]=lift_m
    D3ML_CMD_ADD_VEL       = 2,  // car_idx, f[0..2]=dvx,dvy,dvz
    D3ML_CMD_SET_VEL       = 3,  // car_idx, flags=xyz mask, f[0..2]=vx,vy,vz
    D3ML_CMD_ADD_ANG_VEL   = 4,  // car_idx, f[0..2]=wx,wy,wz
    D3ML_CMD_SET_ANG_VEL   = 5,  // car_idx, flags=xyz mask, f[0..2]=wx,wy,wz
    D3ML_CMD_ADD_POS       = 6,  // car_idx, f[0..2]=dx,dy,dz
    D3ML_CMD_SET_POS       = 7,  // car_idx, flags=xyz mask, f[0..2]=x,y,z
    D3ML_CMD_BOOST_FWD     = 8,  // car_idx, f[0]=dv_mps
    D3ML_CMD_SET_MASS      = 9,  // car_idx, f[0]=mass_kg
    D3ML_CMD_LEVEL_HORIZON = 10, // car_idx, f[0]=strength
    D3ML_CMD_CAMERA_SNAP   = 11, // snap chase camera to car
    D3ML_CMD_LOG           = 12, // flags: 0=info, 1=warn, 2=error; text
    D3ML_CMD_SCALE_VEL     = 13  // car_idx, f[0]=factor, flags&1=includeY
};

enum D3MLOverlayCmdType {
    D3ML_OV_NONE   = 0,
    D3ML_OV_RECT   = 1, // x, y, w, h, c0
    D3ML_OV_RECT_H = 2, // x, y, w, h, c0(left), c1(right)
    D3ML_OV_RECT_V = 3, // x, y, w, h, c0(top), c1(bottom)
    D3ML_OV_FRAME  = 4, // x, y, w, h, extra=thickness, c0
    D3ML_OV_TEXT   = 5, // x, y, extra=scale_px, c0, text
    D3ML_OV_TRI    = 6, // x=x0, y=y0, w=x1, h=y1, extra=x2, tri.y2, tri.c2, c0, c1
    D3ML_OV_QUAD   = 7  // x=x0, y=y0, w=x1, h=y1, extra=x2, quad.y2, quad.x3, quad.y3, quad.c2, quad.c3, c0, c1
};

typedef struct D3MLCarState {
    uint32_t valid;
    uint32_t is_player;
    uint64_t ptr_raw;

    float pos[3];
    float speed_mps;

    float vel[3];
    float mass;

    float ang_vel[3];
    float distance;

    float forward[3];
    float rpm;

    float right[3];
    float max_rpm;

    float up[3];
    float throttle;

    float accel[3];
    float brake;

    float steer;
    float clutch;
    int32_t gear;             // -1=R, 0=N, 1..9=gears
    uint32_t collision_state;

    uint8_t wheel_spin;
    uint8_t suspension_lock;
    int8_t tire_compound;     // 0=Standard/Dirt, 1=Tarmac, 2=Snow/Ice
    int8_t race_status;       // 0=InRace, 1=Finished, 2=DQ, 3=DNF, -1=Unknown

    char model[16];
    char name[64];

    float boost_multiplier;
    int32_t wheel_count;
    uint32_t pad0;
} D3MLCarState;

typedef struct D3MLCommand {
    uint32_t type;
    int32_t car_idx;          // -1 = player car, 0..15 = car index, -2 = all cars
    uint32_t flags;
    float f[4];
    char text[52];
} D3MLCommand;

typedef struct D3MLOverlayCmd {
    uint32_t type;
    uint32_t c0;
    uint32_t c1;
    float x;
    float y;
    float w;
    float h;
    float extra;
    union {
        char text[48];
        struct {
            float y2;
            uint32_t c2;
        } tri;
        struct {
            float y2;
            float x3;
            float y3;
            uint32_t c2;
            uint32_t c3;
        } quad;
    };
} D3MLOverlayCmd;

typedef struct D3MLWorldObj {
    uint8_t  type;            // ModWorld3DType: 0=Pad, 1=Missile, 2=Mine, 3=Shockwave, 4=Shield, 5=Lightning, 6=Lock
    uint8_t  flags;
    uint8_t  pad0[2];
    uint32_t color;           // ARGB 0xAARRGGBB
    float    pos[3];
    float    dir[3];
    float    scale;
    float    phase;
} D3MLWorldObj;

typedef struct D3MLClientSlot {
    volatile uint32_t active;
    volatile uint32_t pid;
    volatile uint64_t heartbeat_ms;

    uint8_t has_gravity;
    uint8_t has_noclip;
    uint8_t noclip;
    uint8_t has_freeze;

    uint8_t freeze;
    uint8_t has_fov;
    uint8_t has_lock_camera;
    uint8_t lock_camera;

    uint8_t has_throttle;
    uint8_t has_brake;
    uint8_t has_steer;
    uint8_t has_clutch;

    uint8_t has_accel;
    uint8_t has_vel_override;
    uint8_t has_ang_vel_override;
    uint8_t vel_noclip_step;

    uint8_t gravity_all;
    uint8_t pad_ov[3];

    float gravity;
    float fov_deg;
    float throttle;
    float brake;
    float steer;
    float clutch;
    float accel[3];
    float vel_override[3];
    float ang_vel_override[3];

    volatile uint32_t cmd_write;
    volatile uint32_t cmd_read;
    D3MLCommand cmds[D3ML_MAX_COMMANDS];

    volatile uint32_t overlay_seq;
    uint32_t overlay_count;
    D3MLOverlayCmd overlay_cmds[D3ML_MAX_OVERLAY_CMDS];

    volatile uint32_t world_seq;
    uint32_t world_count;
    D3MLWorldObj world_objs[D3ML_MAX_WORLD_OBJS];
} D3MLClientSlot;

typedef struct D3MLSharedMemory {
    uint32_t magic;
    uint32_t version;
    uint32_t struct_size;
    uint32_t game_pid;

    volatile uint64_t frame_seq;
    volatile uint64_t physics_seq;
    volatile uint64_t game_uptime_ms;

    float frame_dt;
    float physics_dt;
    float screen_w;
    float screen_h;

    uint8_t window_focused;
    uint8_t in_race;
    uint8_t pad_hdr[2];
    uint32_t car_count;

    uint8_t keys_down[256];
    uint8_t pad_connected;
    uint8_t pad_lt;
    uint8_t pad_rt;
    uint8_t pad_in0;
    uint16_t pad_buttons;
    int16_t pad_lx;
    int16_t pad_ly;
    int16_t pad_rx;
    int16_t pad_ry;
    uint16_t pad_in1;
    uint32_t pad_reserved[4];

    volatile uint32_t telemetry_seq;
    uint32_t cam_valid;

    float cam_fov_rad;
    float cam_pos[3];
    float cam_right[3];
    float cam_up[3];
    float cam_back[3];
    int32_t sr_discipline_id;
    uint32_t track_load_seq;
    uint32_t cam_vp_valid;

    char track_progress_path[192];
    char game_dir[192];
    float cam_vp[16];         // row-major GPU M_view * M_proj

    D3MLCarState cars[D3ML_MAX_CARS];

    D3MLClientSlot clients[D3ML_MAX_CLIENTS];
} D3MLSharedMemory;

#ifdef __cplusplus
}
#endif
