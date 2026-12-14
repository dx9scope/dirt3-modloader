#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "overlay_host.hpp"
#include "hook_manager.hpp"
#include "logger.hpp"

namespace modloader {
namespace {

struct Vertex {
    float x, y;
    uint32_t color;
};

struct TextCmd {
    std::string text;
    float x, y;
    float scalePx;
    uint32_t color;
};

struct DrawList {
    std::vector<Vertex> verts;
    std::vector<TextCmd> texts;
    bool deferText = false;

    void Clear() {
        verts.clear();
        texts.clear();
    }

    void Tri(float x0, float y0, uint32_t c0,
             float x1, float y1, uint32_t c1,
             float x2, float y2, uint32_t c2) {
        verts.push_back({ x0, y0, c0 });
        verts.push_back({ x1, y1, c1 });
        verts.push_back({ x2, y2, c2 });
    }

    void Quad(float x0, float y0, uint32_t c0,
              float x1, float y1, uint32_t c1,
              float x2, float y2, uint32_t c2,
              float x3, float y3, uint32_t c3) {
        Tri(x0, y0, c0, x1, y1, c1, x2, y2, c2);
        Tri(x0, y0, c0, x2, y2, c2, x3, y3, c3);
    }

    void Rect(float x, float y, float w, float h, uint32_t c) {
        Quad(x, y, c, x + w, y, c, x + w, y + h, c, x, y + h, c);
    }

    void RectH(float x, float y, float w, float h, uint32_t cl, uint32_t cr) {
        Quad(x, y, cl, x + w, y, cr, x + w, y + h, cr, x, y + h, cl);
    }

    void RectV(float x, float y, float w, float h, uint32_t ct, uint32_t cb) {
        Quad(x, y, ct, x + w, y, ct, x + w, y + h, cb, x, y + h, cb);
    }

    void Frame(float x, float y, float w, float h, float t, uint32_t c) {
        Rect(x, y, w, t, c);
        Rect(x, y + h - t, w, t, c);
        Rect(x, y + t, t, h - 2 * t, c);
        Rect(x + w - t, y + t, t, h - 2 * t, c);
    }
};

// Compact 5x7 ASCII font bitmaps (5 columns x 7 rows, MSB = top-left bit 4 of each 5-bit row)
static const uint8_t* GetGlyph5x7(unsigned char ch) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<unsigned char>(ch - 'a' + 'A');
    switch (ch) {
    case '0': { static const uint8_t g[7] = { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E }; return g; }
    case '1': { static const uint8_t g[7] = { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E }; return g; }
    case '2': { static const uint8_t g[7] = { 0x0E,0x11,0x01,0x02,0x04,0x08,0x1F }; return g; }
    case '3': { static const uint8_t g[7] = { 0x1F,0x02,0x04,0x02,0x01,0x11,0x0E }; return g; }
    case '4': { static const uint8_t g[7] = { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 }; return g; }
    case '5': { static const uint8_t g[7] = { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E }; return g; }
    case '6': { static const uint8_t g[7] = { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E }; return g; }
    case '7': { static const uint8_t g[7] = { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 }; return g; }
    case '8': { static const uint8_t g[7] = { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E }; return g; }
    case '9': { static const uint8_t g[7] = { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C }; return g; }
    case 'A': { static const uint8_t g[7] = { 0x0E,0x11,0x11,0x1F,0x11,0x11,0x11 }; return g; }
    case 'B': { static const uint8_t g[7] = { 0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E }; return g; }
    case 'C': { static const uint8_t g[7] = { 0x0E,0x11,0x10,0x10,0x10,0x11,0x0E }; return g; }
    case 'D': { static const uint8_t g[7] = { 0x1C,0x12,0x11,0x11,0x11,0x12,0x1C }; return g; }
    case 'E': { static const uint8_t g[7] = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F }; return g; }
    case 'F': { static const uint8_t g[7] = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x10 }; return g; }
    case 'G': { static const uint8_t g[7] = { 0x0E,0x11,0x10,0x17,0x11,0x11,0x0F }; return g; }
    case 'H': { static const uint8_t g[7] = { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 }; return g; }
    case 'I': { static const uint8_t g[7] = { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E }; return g; }
    case 'J': { static const uint8_t g[7] = { 0x07,0x02,0x02,0x02,0x02,0x12,0x0C }; return g; }
    case 'K': { static const uint8_t g[7] = { 0x11,0x12,0x14,0x18,0x14,0x12,0x11 }; return g; }
    case 'L': { static const uint8_t g[7] = { 0x10,0x10,0x10,0x10,0x10,0x10,0x1F }; return g; }
    case 'M': { static const uint8_t g[7] = { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 }; return g; }
    case 'N': { static const uint8_t g[7] = { 0x11,0x11,0x19,0x15,0x13,0x11,0x11 }; return g; }
    case 'O': { static const uint8_t g[7] = { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E }; return g; }
    case 'P': { static const uint8_t g[7] = { 0x1E,0x11,0x11,0x1E,0x10,0x10,0x10 }; return g; }
    case 'Q': { static const uint8_t g[7] = { 0x0E,0x11,0x11,0x11,0x15,0x12,0x0D }; return g; }
    case 'R': { static const uint8_t g[7] = { 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11 }; return g; }
    case 'S': { static const uint8_t g[7] = { 0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E }; return g; }
    case 'T': { static const uint8_t g[7] = { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 }; return g; }
    case 'U': { static const uint8_t g[7] = { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E }; return g; }
    case 'V': { static const uint8_t g[7] = { 0x11,0x11,0x11,0x11,0x11,0x0A,0x04 }; return g; }
    case 'W': { static const uint8_t g[7] = { 0x11,0x11,0x11,0x15,0x15,0x1B,0x11 }; return g; }
    case 'X': { static const uint8_t g[7] = { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 }; return g; }
    case 'Y': { static const uint8_t g[7] = { 0x11,0x11,0x0A,0x04,0x04,0x04,0x04 }; return g; }
    case 'Z': { static const uint8_t g[7] = { 0x1F,0x01,0x02,0x04,0x08,0x10,0x1F }; return g; }
    case ':': { static const uint8_t g[7] = { 0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00 }; return g; }
    case ';': { static const uint8_t g[7] = { 0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08 }; return g; }
    case '.': { static const uint8_t g[7] = { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C }; return g; }
    case ',': { static const uint8_t g[7] = { 0x00,0x00,0x00,0x00,0x00,0x0C,0x08 }; return g; }
    case '-': { static const uint8_t g[7] = { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 }; return g; }
    case '_': { static const uint8_t g[7] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x1F }; return g; }
    case '+': { static const uint8_t g[7] = { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 }; return g; }
    case '=': { static const uint8_t g[7] = { 0x00,0x00,0x1F,0x00,0x1F,0x00,0x00 }; return g; }
    case '/': { static const uint8_t g[7] = { 0x01,0x02,0x02,0x04,0x08,0x08,0x10 }; return g; }
    case '\\':{ static const uint8_t g[7] = { 0x10,0x08,0x08,0x04,0x02,0x02,0x01 }; return g; }
    case '%': { static const uint8_t g[7] = { 0x19,0x1A,0x02,0x04,0x08,0x0B,0x13 }; return g; }
    case '!': { static const uint8_t g[7] = { 0x04,0x04,0x04,0x04,0x04,0x00,0x04 }; return g; }
    case '?': { static const uint8_t g[7] = { 0x0E,0x11,0x01,0x02,0x04,0x00,0x04 }; return g; }
    case '(': { static const uint8_t g[7] = { 0x02,0x04,0x08,0x08,0x08,0x04,0x02 }; return g; }
    case ')': { static const uint8_t g[7] = { 0x08,0x04,0x02,0x02,0x02,0x04,0x08 }; return g; }
    case '[': { static const uint8_t g[7] = { 0x0E,0x08,0x08,0x08,0x08,0x08,0x0E }; return g; }
    case ']': { static const uint8_t g[7] = { 0x0E,0x02,0x02,0x02,0x02,0x02,0x0E }; return g; }
    case '<': { static const uint8_t g[7] = { 0x02,0x04,0x08,0x10,0x08,0x04,0x02 }; return g; }
    case '>': { static const uint8_t g[7] = { 0x08,0x04,0x02,0x01,0x02,0x04,0x08 }; return g; }
    case '|': { static const uint8_t g[7] = { 0x04,0x04,0x04,0x04,0x04,0x04,0x04 }; return g; }
    case '*': { static const uint8_t g[7] = { 0x00,0x15,0x0E,0x1F,0x0E,0x15,0x00 }; return g; }
    case '#': { static const uint8_t g[7] = { 0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A }; return g; }
    case '\'':{ static const uint8_t g[7] = { 0x04,0x04,0x08,0x00,0x00,0x00,0x00 }; return g; }
    case '"': { static const uint8_t g[7] = { 0x0A,0x0A,0x00,0x00,0x00,0x00,0x00 }; return g; }
    default:  return nullptr;
    }
}

void DrawTextToList(DrawList& list, const char* text, float x, float y, float scalePx, uint32_t color) {
    if (!text || scalePx <= 0.0f) return;
    float curX = x;
    float curY = y;
    for (const char* p = text; *p; ++p) {
        unsigned char ch = static_cast<unsigned char>(*p);
        if (ch == '\n') {
            curX = x;
            curY += scalePx * 9.0f;
            continue;
        }
        if (ch == ' ') {
            curX += scalePx * 4.0f;
            continue;
        }
        const uint8_t* rows = GetGlyph5x7(ch);
        if (rows) {
            for (int r = 0; r < 7; ++r) {
                uint8_t mask = rows[r];
                for (int c = 0; c < 5; ++c) {
                    if (mask & (1 << (4 - c))) {
                        list.Rect(curX + c * scalePx, curY + r * scalePx, scalePx, scalePx, color);
                    }
                }
            }
        }
        curX += scalePx * 6.0f;
    }
}

// C-ABI forwarding shims
void CtxDrawTri(void* userCtx, float x0, float y0, uint32_t c0, float x1, float y1, uint32_t c1, float x2, float y2, uint32_t c2) {
    static_cast<DrawList*>(userCtx)->Tri(x0, y0, c0, x1, y1, c1, x2, y2, c2);
}
void CtxDrawQuad(void* userCtx, float x0, float y0, uint32_t c0, float x1, float y1, uint32_t c1, float x2, float y2, uint32_t c2, float x3, float y3, uint32_t c3) {
    static_cast<DrawList*>(userCtx)->Quad(x0, y0, c0, x1, y1, c1, x2, y2, c2, x3, y3, c3);
}
void CtxDrawRect(void* userCtx, float x, float y, float w, float h, uint32_t c) {
    static_cast<DrawList*>(userCtx)->Rect(x, y, w, h, c);
}
void CtxDrawRectH(void* userCtx, float x, float y, float w, float h, uint32_t cl, uint32_t cr) {
    static_cast<DrawList*>(userCtx)->RectH(x, y, w, h, cl, cr);
}
void CtxDrawRectV(void* userCtx, float x, float y, float w, float h, uint32_t ct, uint32_t cb) {
    static_cast<DrawList*>(userCtx)->RectV(x, y, w, h, ct, cb);
}
void CtxDrawFrame(void* userCtx, float x, float y, float w, float h, float t, uint32_t c) {
    static_cast<DrawList*>(userCtx)->Frame(x, y, w, h, t, c);
}
void CtxDrawText(void* userCtx, const char* text, float x, float y, float scalePx, uint32_t c) {
    DrawList* list = static_cast<DrawList*>(userCtx);
    if (!text || !*text || scalePx <= 0.0f) return;
    if (list->deferText) {
        list->texts.push_back({ text, x, y, scalePx, c });
    } else {
        DrawTextToList(*list, text, x, y, scalePx, c);
    }
}

std::mutex g_CallbackMutex;
std::vector<PFN_OverlayDrawCallback> g_Callbacks;
std::vector<PFN_World3DGatherCallback> g_World3DCallbacks;
std::atomic<bool> g_Started{ false };
std::atomic<bool> g_Stop{ false };
std::atomic<int> g_Backend{ 0 };
LARGE_INTEGER g_Freq{}, g_LastTick{};

SRWLOCK g_CamLock = SRWLOCK_INIT;
bool g_HasRenderCam = false;
float g_CamVP[16]{};
float g_CamProj[16]{};
float g_CamPos[3]{};

void GatherWorld3D(std::vector<ModWorld3DObject>& out) {
    out.clear();
    std::vector<PFN_World3DGatherCallback> cbs;
    {
        std::lock_guard<std::mutex> lock(g_CallbackMutex);
        cbs = g_World3DCallbacks;
    }
    if (cbs.empty()) return;
    ModWorld3DObject buf[128];
    for (auto cb : cbs) {
        if (!cb) continue;
        uint32_t cnt = 0;
        cb(buf, 128, &cnt);
        if (cnt > 128) cnt = 128;
        for (uint32_t i = 0; i < cnt; ++i) out.push_back(buf[i]);
    }
}

float FrameDt() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    float dt = 0.016f;
    if (g_LastTick.QuadPart != 0 && g_Freq.QuadPart != 0) {
        dt = static_cast<float>(now.QuadPart - g_LastTick.QuadPart) / static_cast<float>(g_Freq.QuadPart);
    }
    g_LastTick = now;
    if (dt < 0.0001f) dt = 0.0001f;
    if (dt > 0.1f) dt = 0.1f;
    return dt;
}

void DispatchCallbacks(DrawList& list, float w, float h, bool deferText) {
    list.Clear();
    list.deferText = deferText;
    float dt = FrameDt();
    OverlayDrawContext ctx{};
    ctx.structSize = sizeof(OverlayDrawContext);
    ctx.screenW = w;
    ctx.screenH = h;
    ctx.deltaTime = dt;
    ctx.userCtx = &list;
    ctx.DrawTri = CtxDrawTri;
    ctx.DrawQuad = CtxDrawQuad;
    ctx.DrawRect = CtxDrawRect;
    ctx.DrawRectH = CtxDrawRectH;
    ctx.DrawRectV = CtxDrawRectV;
    ctx.DrawFrame = CtxDrawFrame;
    ctx.DrawText = CtxDrawText;

    std::vector<PFN_OverlayDrawCallback> localCbs;
    {
        std::lock_guard<std::mutex> lock(g_CallbackMutex);
        localCbs = g_Callbacks;
    }
    for (auto cb : localCbs) {
        if (cb) cb(&ctx);
    }
}

HWND CreateDummyWindow() {
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "D3MLOverlayDummyWnd";
    RegisterClassExA(&wc);
    return CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                           nullptr, nullptr, wc.hInstance, nullptr);
}

// ============================================================================
// Shared overlay state
// ============================================================================
std::atomic<bool> g_Faulted9{ false };
std::atomic<bool> g_Faulted11{ false };
std::atomic<bool> g_LoggedFirst9{ false };
std::atomic<bool> g_LoggedFirst11{ false };
std::atomic<bool> g_LoggedStateBlockFail{ false };
std::atomic<bool> g_LoggedPureStrip{ false };
std::atomic<bool> g_LoggedRtvFail{ false };
std::atomic<bool> g_D3D9Done{ false };
std::mutex g_InstallMutex;

bool HasCallbacks() {
    std::lock_guard<std::mutex> lock(g_CallbackMutex);
    return !g_Callbacks.empty();
}

struct HookSlot {
    void* target = nullptr;
    void* orig = nullptr;
};
constexpr int kMaxSlots = 4;

bool InstallSlot(HookSlot* slots, void* const* detours, const char* name, void* target) {
    if (!target) return false;
    for (int i = 0; i < kMaxSlots; ++i) {
        if (slots[i].target == target) return true;
    }
    for (int i = 0; i < kMaxSlots; ++i) {
        if (!slots[i].target) {
            slots[i].target = target;
            if (!HookManager::Instance().CreateHook(name, target, detours[i], &slots[i].orig)) {
                slots[i].target = nullptr;
                return false;
            }
            return true;
        }
    }
    return false;
}

// ============================================================================
// Direct3D 9 / 9Ex backend
// ============================================================================
typedef HRESULT(WINAPI* PFN_Present9)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(WINAPI* PFN_Present9Ex)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
typedef HRESULT(WINAPI* PFN_CreateDevice9)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
                                           D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef HRESULT(WINAPI* PFN_CreateDevice9Ex)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD,
                                             D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex**);

HookSlot g_PresentSlots[kMaxSlots];
HookSlot g_PresentExSlots[kMaxSlots];
PFN_CreateDevice9 g_OrigCreateDevice9 = nullptr;
PFN_CreateDevice9Ex g_OrigCreateDevice9Ex = nullptr;
bool g_CreateDevice9Hooked = false;
bool g_CreateDevice9ExHooked = false;
thread_local bool tl_inPresent9 = false;
DrawList g_List9;

struct Vtx9 {
    float x, y, z, rhw;
    DWORD color;
};

void DrawOverlay9(IDirect3DDevice9* dev) {
    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    D3DSURFACE_DESC desc{};
    bb->GetDesc(&desc);
    if (desc.Width == 0 || desc.Height == 0) { bb->Release(); return; }

    DispatchCallbacks(g_List9, static_cast<float>(desc.Width), static_cast<float>(desc.Height), false);
    if (g_List9.verts.empty()) { bb->Release(); return; }

    // Snapshot everything we are about to touch (not possible on a PUREDEVICE -> best-effort fallback below)
    IDirect3DStateBlock9* sb = nullptr;
    bool haveSb = SUCCEEDED(dev->CreateStateBlock(D3DSBT_ALL, &sb)) && sb;
    if (!haveSb) {
        sb = nullptr;
        if (!g_LoggedStateBlockFail.exchange(true)) {
            MOD_LOG_WARN("OverlayHost", "CreateStateBlock failed (pure device?) - drawing without state snapshot");
        }
    }

    IDirect3DSurface9* oldRt = nullptr;
    dev->GetRenderTarget(0, &oldRt);
    IDirect3DSurface9* oldDs = nullptr;
    dev->GetDepthStencilSurface(&oldDs);
    dev->SetRenderTarget(0, bb);
    dev->SetDepthStencilSurface(nullptr);

    D3DVIEWPORT9 vp{ 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
    dev->SetViewport(&vp);

    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetVertexDeclaration(nullptr);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    dev->SetTexture(0, nullptr);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_CLIPPING, FALSE);
    dev->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    dev->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

    static std::vector<Vtx9> tmp;
    tmp.resize(g_List9.verts.size());
    for (size_t i = 0; i < tmp.size(); ++i) {
        const Vertex& v = g_List9.verts[i];
        tmp[i] = { v.x - 0.5f, v.y - 0.5f, 0.0f, 1.0f, v.color };
    }

    HRESULT drawHr = E_FAIL;
    if (SUCCEEDED(dev->BeginScene())) {
        drawHr = dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(tmp.size() / 3), tmp.data(), sizeof(Vtx9));
        dev->EndScene();
    }

    if (haveSb) {
        sb->Apply();
        sb->Release();
    } else {
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_ZENABLE, TRUE);
        dev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        dev->SetRenderState(D3DRS_CLIPPING, TRUE);
    }
    if (oldRt) { dev->SetRenderTarget(0, oldRt); oldRt->Release(); }
    dev->SetDepthStencilSurface(oldDs);
    if (oldDs) oldDs->Release();
    bb->Release();

    if (SUCCEEDED(drawHr) && !g_LoggedFirst9.exchange(true)) {
        MOD_LOG_INFO("OverlayHost", "DX9 overlay first frame drawn: {}x{} fmt={} msaa={} stateBlock={}",
                     desc.Width, desc.Height, static_cast<int>(desc.Format),
                     static_cast<int>(desc.MultiSampleType), haveSb ? "yes" : "no");
    } else if (FAILED(drawHr) && !g_LoggedFirst9.load()) {
        static std::atomic<int> s_failCount{ 0 };
        if (s_failCount.fetch_add(1) < 3) {
            MOD_LOG_WARN("OverlayHost", "DX9 overlay draw failed: hr=0x{:08X}", static_cast<unsigned>(drawHr));
        }
    }
}

DWORD DrawOverlay9Guarded(IDirect3DDevice9* dev) {
    __try {
        DrawOverlay9(dev);
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

void SafeDraw9(IDirect3DDevice9* dev) {
    DWORD code = DrawOverlay9Guarded(dev);
    if (code != 0) {
        g_Faulted9.store(true);
        MOD_LOG_ERROR("OverlayHost", "DX9 overlay exception 0x{:08X}, disabling DX9 overlay", static_cast<unsigned>(code));
    } else {
        g_Backend.store(9);
    }
}

HRESULT PresentImpl9(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d, void* orig) {
    bool outer = !tl_inPresent9;
    if (outer) {
        tl_inPresent9 = true;
        if (!g_Faulted9.load() && HasCallbacks()) SafeDraw9(dev);
    }
    HRESULT hr = reinterpret_cast<PFN_Present9>(orig)(dev, a, b, c, d);
    if (outer) tl_inPresent9 = false;
    return hr;
}

HRESULT PresentImpl9Ex(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d, DWORD flags, void* orig) {
    bool outer = !tl_inPresent9;
    if (outer) {
        tl_inPresent9 = true;
        if (!g_Faulted9.load() && HasCallbacks()) SafeDraw9(dev);
    }
    HRESULT hr = reinterpret_cast<PFN_Present9Ex>(orig)(dev, a, b, c, d, flags);
    if (outer) tl_inPresent9 = false;
    return hr;
}

template <int N>
HRESULT WINAPI Hook_Present9_T(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d) {
    return PresentImpl9(dev, a, b, c, d, g_PresentSlots[N].orig);
}

template <int N>
HRESULT WINAPI Hook_Present9Ex_T(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d, DWORD flags) {
    return PresentImpl9Ex(dev, a, b, c, d, flags, g_PresentExSlots[N].orig);
}

void* const kPresent9Detours[kMaxSlots] = {
    reinterpret_cast<void*>(Hook_Present9_T<0>), reinterpret_cast<void*>(Hook_Present9_T<1>),
    reinterpret_cast<void*>(Hook_Present9_T<2>), reinterpret_cast<void*>(Hook_Present9_T<3>),
};
void* const kPresent9ExDetours[kMaxSlots] = {
    reinterpret_cast<void*>(Hook_Present9Ex_T<0>), reinterpret_cast<void*>(Hook_Present9Ex_T<1>),
    reinterpret_cast<void*>(Hook_Present9Ex_T<2>), reinterpret_cast<void*>(Hook_Present9Ex_T<3>),
};

void HookPresentsFromDevice(IDirect3DDevice9* dev, bool isEx, const char* how) {
    void** vt = *reinterpret_cast<void***>(dev);
    bool ok = InstallSlot(g_PresentSlots, kPresent9Detours, "OverlayHost::D3D9Present", vt[17]);
    bool okEx = true;
    if (isEx) okEx = InstallSlot(g_PresentExSlots, kPresent9ExDetours, "OverlayHost::D3D9PresentEx", vt[121]);
    MOD_LOG_INFO("OverlayHost", "Hooked IDirect3DDevice9{}::Present{} via {} (Present={}, PresentEx={})",
                 isEx ? "Ex" : "", isEx ? "/PresentEx" : "", how, ok ? "ok" : "fail", isEx ? (okEx ? "ok" : "fail") : "n/a");
}

HRESULT WINAPI Hook_CreateDevice9(IDirect3D9* self, UINT adapter, D3DDEVTYPE type, HWND wnd, DWORD flags,
                                  D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    DWORD patched = flags & ~static_cast<DWORD>(D3DCREATE_PUREDEVICE);
    if (patched != flags && !g_LoggedPureStrip.exchange(true)) {
        MOD_LOG_INFO("OverlayHost", "Stripped D3DCREATE_PUREDEVICE from game device creation (flags 0x{:X} -> 0x{:X})",
                     static_cast<unsigned>(flags), static_cast<unsigned>(patched));
    }
    HRESULT hr = g_OrigCreateDevice9(self, adapter, type, wnd, patched, pp, out);
    if (SUCCEEDED(hr) && out && *out) HookPresentsFromDevice(*out, false, "game CreateDevice");
    return hr;
}

HRESULT WINAPI Hook_CreateDevice9Ex(IDirect3D9Ex* self, UINT adapter, D3DDEVTYPE type, HWND wnd, DWORD flags,
                                    D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* fsMode, IDirect3DDevice9Ex** out) {
    DWORD patched = flags & ~static_cast<DWORD>(D3DCREATE_PUREDEVICE);
    if (patched != flags && !g_LoggedPureStrip.exchange(true)) {
        MOD_LOG_INFO("OverlayHost", "Stripped D3DCREATE_PUREDEVICE from game Ex device creation (flags 0x{:X} -> 0x{:X})",
                     static_cast<unsigned>(flags), static_cast<unsigned>(patched));
    }
    HRESULT hr = g_OrigCreateDevice9Ex(self, adapter, type, wnd, patched, pp, fsMode, out);
    if (SUCCEEDED(hr) && out && *out) HookPresentsFromDevice(*out, true, "game CreateDeviceEx");
    return hr;
}

bool InstallD3D9() {
    std::lock_guard<std::mutex> lk(g_InstallMutex);
    if (g_D3D9Done.load()) return true;

    HMODULE mod = GetModuleHandleA("d3d9.dll");
    if (!mod) return false;

    HWND wnd = CreateDummyWindow();
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.hDeviceWindow = wnd;
    const DWORD dummyFlags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_NOWINDOWCHANGES;

    // --- IDirect3D9 (plain) ---
    typedef IDirect3D9*(WINAPI * PFN_Create9)(UINT);
    auto create = reinterpret_cast<PFN_Create9>(GetProcAddress(mod, "Direct3DCreate9"));
    if (create) {
        IDirect3D9* d3d = create(D3D_SDK_VERSION);
        if (d3d) {
            void** vt = *reinterpret_cast<void***>(d3d);
            if (!g_CreateDevice9Hooked) {
                g_CreateDevice9Hooked = HookManager::Instance().CreateHook(
                    "OverlayHost::D3D9CreateDevice", vt[16],
                    reinterpret_cast<void*>(Hook_CreateDevice9), reinterpret_cast<void**>(&g_OrigCreateDevice9));
            }
            IDirect3DDevice9* dummy = nullptr;
            HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, wnd, dummyFlags, &pp, &dummy);
            if (SUCCEEDED(hr) && dummy) {
                HookPresentsFromDevice(dummy, false, "dummy device");
                dummy->Release();
            } else {
                MOD_LOG_WARN("OverlayHost", "Dummy D3D9 device failed: hr=0x{:08X} (relying on CreateDevice hook)",
                             static_cast<unsigned>(hr));
            }
            d3d->Release();
        }
    }

    // --- IDirect3D9Ex (optional; the game prefers it when available) ---
    typedef HRESULT(WINAPI * PFN_Create9Ex)(UINT, IDirect3D9Ex**);
    auto createEx = reinterpret_cast<PFN_Create9Ex>(GetProcAddress(mod, "Direct3DCreate9Ex"));
    if (createEx) {
        IDirect3D9Ex* d3dex = nullptr;
        if (SUCCEEDED(createEx(D3D_SDK_VERSION, &d3dex)) && d3dex) {
            void** vt = *reinterpret_cast<void***>(d3dex);
            if (!g_CreateDevice9ExHooked) {
                g_CreateDevice9ExHooked = HookManager::Instance().CreateHook(
                    "OverlayHost::D3D9CreateDeviceEx", vt[20],
                    reinterpret_cast<void*>(Hook_CreateDevice9Ex), reinterpret_cast<void**>(&g_OrigCreateDevice9Ex));
            }
            IDirect3DDevice9Ex* dummyEx = nullptr;
            HRESULT hr = d3dex->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, wnd, dummyFlags, &pp, nullptr, &dummyEx);
            if (SUCCEEDED(hr) && dummyEx) {
                HookPresentsFromDevice(dummyEx, true, "dummy Ex device");
                dummyEx->Release();
            }
            d3dex->Release();
        }
    }

    if (wnd) DestroyWindow(wnd);
    bool done = g_CreateDevice9Hooked;
    if (done) g_D3D9Done.store(true);
    return done;
}

// ============================================================================
// Direct3D 11 backend (+ Native 3D Lit Mesh Scene Pass & Anti-Aliased Font)
// ============================================================================
typedef HRESULT(STDMETHODCALLTYPE* PFN_Present11)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* PFN_Present11_1)(IDXGISwapChain*, UINT, UINT, const void*);
typedef void(STDMETHODCALLTYPE* PFN_OMSetRenderTargets11)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);
typedef void(STDMETHODCALLTYPE* PFN_ClearDepthStencilView11)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8);
typedef HRESULT(WINAPI* PFN_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

PFN_Present11 g_OrigPresent11 = nullptr;
PFN_Present11_1 g_OrigPresent11_1 = nullptr;
PFN_OMSetRenderTargets11 g_OrigOMSetRenderTargets11 = nullptr;
PFN_ClearDepthStencilView11 g_OrigClearDepthStencilView11 = nullptr;
bool g_Present11Hooked = false;
bool g_Present11_1Hooked = false;
bool g_CtxHooksInstalled = false;
thread_local bool tl_inPresent11 = false;
thread_local bool tl_in3DPass = false;
DrawList g_List11;

const GUID kIID_IDXGISwapChain1 = { 0x790a45f7, 0x0d42, 0x4876, { 0x98, 0x3a, 0x0a, 0x55, 0xcf, 0xe6, 0xf4, 0xaa } };

constexpr UINT kVbInitialVerts = 32768;
constexpr UINT kVbMaxVerts = 262144;
constexpr UINT kTexVbMaxVerts = 32768;

struct TexVertex {
    float x, y, u, v;
    uint32_t color;
};

struct Vertex3D {
    float x, y, z;
    float nx, ny, nz;
    uint32_t color;
};

struct GlyphInfo {
    float u0, v0, u1, v1;
    float w, h, adv;
    bool valid;
};

struct MeshRange {
    UINT start;
    UINT count;
};

struct alignas(16) Cb3DData {
    float vp[16];
    float world[16];
    float tint[4];
    float camPos[4];   // xyz = camera world pos, w = emissiveBoost
    float zParams[4];  // x = glZ (1->0.5*(z+w)), y = invZ (1->w-z)
};

struct Dx11Res {
    ID3D11Device* dev = nullptr;
    // 2D untextured HUD
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11InputLayout* il = nullptr;
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* cb = nullptr;
    ID3D11BlendState* bs = nullptr;
    ID3D11RasterizerState* rs = nullptr;
    ID3D11DepthStencilState* ds = nullptr;
    UINT vbCapacity = 0;

    // 2D textured font atlas
    ID3D11VertexShader* vsTex = nullptr;
    ID3D11PixelShader* psTex = nullptr;
    ID3D11InputLayout* ilTex = nullptr;
    ID3D11Buffer* vbTex = nullptr;
    ID3D11Texture2D* fontTex = nullptr;
    ID3D11ShaderResourceView* fontSrv = nullptr;
    ID3D11SamplerState* fontSamp = nullptr;
    GlyphInfo glyphs[128]{};
    float fontCapHeight = 28.0f;
    float fontInternalLead = 4.0f;
    bool texReady = false;

    // 3D scene pass
    ID3D11VertexShader* vs3d = nullptr;
    ID3D11PixelShader* ps3d = nullptr;
    ID3D11InputLayout* il3d = nullptr;
    ID3D11Buffer* vb3d = nullptr;
    ID3D11Buffer* cb3d = nullptr;
    ID3D11RasterizerState* rs3d = nullptr;
    ID3D11DepthStencilState* ds3dLess = nullptr;
    ID3D11DepthStencilState* ds3dGreater = nullptr;
    ID3D11DepthStencilState* ds3dReadLess = nullptr;
    ID3D11DepthStencilState* ds3dReadGreater = nullptr;
    MeshRange meshes[MOD_W3D_TYPE_COUNT]{};
    bool mesh3dReady = false;
};
Dx11Res g_R11;

UINT g_ScreenW = 0;
UINT g_ScreenH = 0;
float g_LastDepthClear = 1.0f;
ID3D11DepthStencilView* g_SceneDsv = nullptr;
UINT g_SceneDsvSamples = 0;
UINT g_SceneDsvW = 0;
UINT g_SceneDsvH = 0;
std::atomic<bool> g_Logged3DScene{ false };

template <class T> void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

// Precompiled with D3DCompile (vs_4_0 / ps_4_0) from:
//   cbuffer cb : register(b0) { float2 screen; float2 pad; };
//   struct VSIn { float2 pos : POSITION; float4 col : COLOR; };
//   struct PSIn { float4 pos : SV_POSITION; float4 col : COLOR; };
//   PSIn vs_main(VSIn i) { ... pixel -> NDC ... }   float4 ps_main(PSIn i) : SV_Target { return i.col; }
// Embedded so no d3dcompiler_*.dll is needed at runtime.
static const uint8_t kVsBytecode[] = {
    0x44, 0x58, 0x42, 0x43, 0x7A, 0xFF, 0x26, 0xB6, 0x9B, 0xC1, 0xED, 0xAD, 0x78, 0x56, 0x7B, 0x11,
    0x61, 0xC7, 0x09, 0x39, 0x01, 0x00, 0x00, 0x00, 0x28, 0x03, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
    0x34, 0x00, 0x00, 0x00, 0x08, 0x01, 0x00, 0x00, 0x58, 0x01, 0x00, 0x00, 0xAC, 0x01, 0x00, 0x00,
    0xAC, 0x02, 0x00, 0x00, 0x52, 0x44, 0x45, 0x46, 0xCC, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x1C, 0x00, 0x00, 0x00, 0x00, 0x04, 0xFE, 0xFF,
    0x00, 0x01, 0x00, 0x00, 0xA4, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x63, 0x62, 0x00, 0xAB, 0x3C, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x58, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x88, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA0, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x90, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x73, 0x63, 0x72, 0x65, 0x65, 0x6E, 0x00, 0xAB, 0x01, 0x00, 0x03, 0x00,
    0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0x61, 0x64, 0x00,
    0x4D, 0x69, 0x63, 0x72, 0x6F, 0x73, 0x6F, 0x66, 0x74, 0x20, 0x28, 0x52, 0x29, 0x20, 0x48, 0x4C,
    0x53, 0x4C, 0x20, 0x53, 0x68, 0x61, 0x64, 0x65, 0x72, 0x20, 0x43, 0x6F, 0x6D, 0x70, 0x69, 0x6C,
    0x65, 0x72, 0x20, 0x31, 0x30, 0x2E, 0x31, 0x00, 0x49, 0x53, 0x47, 0x4E, 0x48, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x03, 0x00, 0x00,
    0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00, 0x50, 0x4F, 0x53, 0x49, 0x54, 0x49, 0x4F, 0x4E,
    0x00, 0x43, 0x4F, 0x4C, 0x4F, 0x52, 0x00, 0xAB, 0x4F, 0x53, 0x47, 0x4E, 0x4C, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00,
    0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x53, 0x56, 0x5F, 0x50, 0x4F, 0x53, 0x49, 0x54,
    0x49, 0x4F, 0x4E, 0x00, 0x43, 0x4F, 0x4C, 0x4F, 0x52, 0x00, 0xAB, 0xAB, 0x53, 0x48, 0x44, 0x52,
    0xF8, 0x00, 0x00, 0x00, 0x40, 0x00, 0x01, 0x00, 0x3E, 0x00, 0x00, 0x00, 0x59, 0x00, 0x00, 0x04,
    0x46, 0x8E, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5F, 0x00, 0x00, 0x03,
    0x32, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5F, 0x00, 0x00, 0x03, 0xF2, 0x10, 0x10, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x67, 0x00, 0x00, 0x04, 0xF2, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x65, 0x00, 0x00, 0x03, 0xF2, 0x20, 0x10, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x68, 0x00, 0x00, 0x02, 0x01, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x08, 0xC2, 0x20, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x02, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x0E, 0x00, 0x00, 0x08, 0x32, 0x00, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x46, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46, 0x80, 0x20, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x00, 0x00, 0x09, 0x12, 0x20, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x01, 0x40, 0x00, 0x00, 0x00, 0x00, 0x80, 0xBF, 0x32, 0x00, 0x00, 0x0A,
    0x22, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x00, 0x10, 0x80, 0x41, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x01, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x80, 0x3F, 0x36, 0x00, 0x00, 0x05, 0xF2, 0x20, 0x10, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x46, 0x1E, 0x10, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3E, 0x00, 0x00, 0x01, 0x53, 0x54, 0x41, 0x54,
    0x74, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x04, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t kPsBytecode[] = {
    0x44, 0x58, 0x42, 0x43, 0x5A, 0xCD, 0xBD, 0x85, 0x23, 0x21, 0x20, 0x23, 0x0F, 0x35, 0x62, 0x85,
    0x15, 0x77, 0x9A, 0x46, 0x01, 0x00, 0x00, 0x00, 0xC4, 0x01, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
    0x34, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0xD4, 0x00, 0x00, 0x00, 0x08, 0x01, 0x00, 0x00,
    0x48, 0x01, 0x00, 0x00, 0x52, 0x44, 0x45, 0x46, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1C, 0x00, 0x00, 0x00, 0x00, 0x04, 0xFF, 0xFF,
    0x00, 0x01, 0x00, 0x00, 0x1C, 0x00, 0x00, 0x00, 0x4D, 0x69, 0x63, 0x72, 0x6F, 0x73, 0x6F, 0x66,
    0x74, 0x20, 0x28, 0x52, 0x29, 0x20, 0x48, 0x4C, 0x53, 0x4C, 0x20, 0x53, 0x68, 0x61, 0x64, 0x65,
    0x72, 0x20, 0x43, 0x6F, 0x6D, 0x70, 0x69, 0x6C, 0x65, 0x72, 0x20, 0x31, 0x30, 0x2E, 0x31, 0x00,
    0x49, 0x53, 0x47, 0x4E, 0x4C, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0F, 0x0F, 0x00, 0x00,
    0x53, 0x56, 0x5F, 0x50, 0x4F, 0x53, 0x49, 0x54, 0x49, 0x4F, 0x4E, 0x00, 0x43, 0x4F, 0x4C, 0x4F,
    0x52, 0x00, 0xAB, 0xAB, 0x4F, 0x53, 0x47, 0x4E, 0x2C, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x53, 0x56, 0x5F, 0x54,
    0x61, 0x72, 0x67, 0x65, 0x74, 0x00, 0xAB, 0xAB, 0x53, 0x48, 0x44, 0x52, 0x38, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00, 0x62, 0x10, 0x00, 0x03, 0xF2, 0x10, 0x10, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x65, 0x00, 0x00, 0x03, 0xF2, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x36, 0x00, 0x00, 0x05, 0xF2, 0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46, 0x1E, 0x10, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x3E, 0x00, 0x00, 0x01, 0x53, 0x54, 0x41, 0x54, 0x74, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
};


void ReleaseRes11() {
    SafeRelease(g_SceneDsv);
    g_SceneDsvSamples = 0; g_SceneDsvW = 0; g_SceneDsvH = 0;
    SafeRelease(g_R11.vs); SafeRelease(g_R11.ps); SafeRelease(g_R11.il); SafeRelease(g_R11.vb);
    SafeRelease(g_R11.cb); SafeRelease(g_R11.bs); SafeRelease(g_R11.rs); SafeRelease(g_R11.ds);
    SafeRelease(g_R11.vsTex); SafeRelease(g_R11.psTex); SafeRelease(g_R11.ilTex); SafeRelease(g_R11.vbTex);
    SafeRelease(g_R11.fontTex); SafeRelease(g_R11.fontSrv); SafeRelease(g_R11.fontSamp);
    SafeRelease(g_R11.vs3d); SafeRelease(g_R11.ps3d); SafeRelease(g_R11.il3d);
    SafeRelease(g_R11.vb3d); SafeRelease(g_R11.cb3d); SafeRelease(g_R11.rs3d);
    SafeRelease(g_R11.ds3dLess); SafeRelease(g_R11.ds3dGreater);
    SafeRelease(g_R11.ds3dReadLess); SafeRelease(g_R11.ds3dReadGreater);
    g_R11.dev = nullptr;
    g_R11.vbCapacity = 0;
    g_R11.texReady = false;
    g_R11.mesh3dReady = false;
}

bool Fail11(const char* step, HRESULT hr) {
    MOD_LOG_ERROR("OverlayHost", "DX11 overlay resource step '{}' failed: hr=0x{:08X} - disabling DX11 overlay",
                  step, static_cast<unsigned>(hr));
    ReleaseRes11();
    g_Faulted11.store(true);
    return false;
}

PFN_D3DCompile LoadD3DCompile() {
    static PFN_D3DCompile s_fn = nullptr;
    static bool s_tried = false;
    if (s_tried) return s_fn;
    s_tried = true;
    const char* dlls[] = { "d3dcompiler_47.dll", "d3dcompiler_43.dll" };
    for (const char* name : dlls) {
        HMODULE mod = GetModuleHandleA(name);
        if (!mod) mod = LoadLibraryA(name);
        if (mod) {
            s_fn = reinterpret_cast<PFN_D3DCompile>(GetProcAddress(mod, "D3DCompile"));
            if (s_fn) {
                MOD_LOG_INFO("OverlayHost", "Loaded D3DCompile from {}", name);
                return s_fn;
            }
        }
    }
    MOD_LOG_WARN("OverlayHost", "d3dcompiler_47/43 unavailable; native 3D/font shaders disabled");
    return nullptr;
}

bool CompileHlsl(const char* src, const char* entry, const char* target, ID3DBlob** outBlob) {
    PFN_D3DCompile fn = LoadD3DCompile();
    if (!fn) return false;
    ID3DBlob* err = nullptr;
    HRESULT hr = fn(src, strlen(src), "d3ml_shader.hlsl", nullptr, nullptr, entry, target, 0, 0, outBlob, &err);
    if (FAILED(hr) || !*outBlob) {
        const char* msg = (err && err->GetBufferPointer()) ? static_cast<const char*>(err->GetBufferPointer()) : "unknown";
        MOD_LOG_WARN("OverlayHost", "HLSL compile {} ({}) failed: {}", entry, target, msg);
        SafeRelease(err);
        return false;
    }
    SafeRelease(err);
    return true;
}

const char* kTexShaderSrc = R"(
cbuffer cb2D : register(b0) { float2 screen; float2 pad; };
struct VSIn { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR; };
struct PSIn { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; float4 col : COLOR; };
PSIn vs_tex(VSIn i) {
    PSIn o;
    o.pos = float4((i.pos.x / screen.x) * 2.0f - 1.0f, 1.0f - (i.pos.y / screen.y) * 2.0f, 0.0f, 1.0f);
    o.uv = i.uv;
    o.col = i.col;
    return o;
}
Texture2D fontTex : register(t0);
SamplerState fontSamp : register(s0);
float4 ps_tex(PSIn i) : SV_Target {
    float a = fontTex.Sample(fontSamp, i.uv).r;
    return float4(i.col.rgb, i.col.a * a);
}
)";

const char* kWorld3DShaderSrc = R"(
cbuffer cb3D : register(b0) {
    row_major float4x4 vp;
    row_major float4x4 world;
    float4 tint;
    float4 camPos;
    float4 zParams;
};
struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float4 col : COLOR; };
struct PSIn { float4 pos : SV_POSITION; float3 nrm : TEXCOORD0; float3 wpos : TEXCOORD1; float4 col : COLOR; };
PSIn vs_3d(VSIn i) {
    PSIn o;
    float4 wp = mul(float4(i.pos, 1.0f), world);
    float4 cp = mul(wp, vp);
    if (zParams.x > 0.5f) cp.z = 0.5f * (cp.z + cp.w);
    if (zParams.y > 0.5f) cp.z = cp.w - cp.z;
    o.pos = cp;
    o.nrm = normalize(mul(float4(i.nrm, 0.0f), world).xyz);
    o.wpos = wp.xyz;
    o.col = i.col * tint;
    return o;
}
float4 ps_3d(PSIn i) : SV_Target {
    float3 N = normalize(i.nrm);
    float3 V = normalize(camPos.xyz - i.wpos);
    if (camPos.w > 1.5f) {
        float fresnel = pow(1.0f - saturate(abs(dot(N, V))), 1.7f);
        float3 rgb = i.col.rgb * (0.75f + 0.95f * fresnel) + float3(0.20f, 0.30f, 0.20f) * fresnel;
        float a = saturate(i.col.a * (0.18f + 0.95f * fresnel));
        return float4(rgb, a);
    }
    float3 L1 = normalize(float3(0.45f, 0.85f, 0.30f));
    float3 L2 = normalize(float3(-0.65f, 0.25f, -0.70f));
    float diff1 = saturate(dot(N, L1) * 0.60f + 0.40f);
    float diff2 = saturate(abs(dot(N, L2))) * 0.25f;
    float3 H = normalize(L1 + V);
    float spec = pow(saturate(dot(N, H)), 24.0f) * 0.42f;
    float rim = pow(1.0f - saturate(abs(dot(N, V))), 2.2f) * 0.38f;
    float light = 0.45f + diff1 * 0.65f + diff2;
    float3 rgb = i.col.rgb * lerp(light, 1.30f, camPos.w) + spec + i.col.rgb * rim;
    return float4(rgb, i.col.a);
}
)";

bool BuildFontAtlas11(ID3D11Device* dev) {
    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    if (!CompileHlsl(kTexShaderSrc, "vs_tex", "vs_4_0", &vsBlob) ||
        !CompileHlsl(kTexShaderSrc, "ps_tex", "ps_4_0", &psBlob)) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }

    if (FAILED(dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_R11.vsTex)) ||
        FAILED(dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_R11.psTex))) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }
    D3D11_INPUT_ELEMENT_DESC el[3] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,   0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,   0, 8,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (FAILED(dev->CreateInputLayout(el, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_R11.ilTex))) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }
    SafeRelease(vsBlob); SafeRelease(psBlob);

    constexpr int kAtlasW = 512, kAtlasH = 512;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kAtlasW;
    bmi.bmiHeader.biHeight = -kAtlasH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = dc ? CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    if (!dc || !bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    memset(bits, 0, kAtlasW * kAtlasH * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));

    LOGFONTA lf{};
    lf.lfHeight = -36;
    lf.lfWeight = FW_BOLD;
    lf.lfItalic = FALSE;
    lf.lfCharSet = ANSI_CHARSET;
    lf.lfQuality = ANTIALIASED_QUALITY;
    strncpy_s(lf.lfFaceName, "Arial", _TRUNCATE);
    HFONT font = CreateFontIndirectA(&lf);
    HGDIOBJ oldFont = font ? SelectObject(dc, font) : nullptr;

    TEXTMETRICA tm{};
    GetTextMetricsA(dc, &tm);
    int capPx = tm.tmAscent - tm.tmInternalLeading;
    g_R11.fontCapHeight = static_cast<float>(capPx > 10 ? capPx : 26);
    g_R11.fontInternalLead = static_cast<float>(tm.tmInternalLeading);

    int penX = 4, penY = 4;
    int rowH = (tm.tmHeight > 0 ? tm.tmHeight : 38) + 8;
    for (int ch = 32; ch <= 126; ++ch) {
        char c = static_cast<char>(ch);
        SIZE sz{};
        GetTextExtentPoint32A(dc, &c, 1, &sz);
        int cellW = sz.cx + 8;
        if (penX + cellW + 4 >= kAtlasW) {
            penX = 4;
            penY += rowH;
        }
        if (penY + rowH >= kAtlasH) break;
        TextOutA(dc, penX + 2, penY + 2, &c, 1);

        GlyphInfo& g = g_R11.glyphs[ch];
        g.u0 = static_cast<float>(penX + 1) / kAtlasW;
        g.v0 = static_cast<float>(penY + 1) / kAtlasH;
        g.u1 = static_cast<float>(penX + sz.cx + 3) / kAtlasW;
        g.v1 = static_cast<float>(penY + tm.tmHeight + 3) / kAtlasH;
        g.w = static_cast<float>(sz.cx + 2);
        g.h = static_cast<float>(tm.tmHeight + 2);
        g.adv = static_cast<float>(sz.cx > 0 ? sz.cx : 8) + 0.5f;
        g.valid = true;

        penX += cellW;
    }
    GdiFlush();

    std::vector<uint8_t> alphaBuf(kAtlasW * kAtlasH);
    const uint32_t* px = static_cast<const uint32_t*>(bits);
    for (int i = 0; i < kAtlasW * kAtlasH; ++i) {
        uint32_t v = px[i];
        uint32_t r = (v >> 16) & 0xFF, g = (v >> 8) & 0xFF, b = v & 0xFF;
        uint32_t lum = (r + g + b) / 3;
        alphaBuf[i] = static_cast<uint8_t>(lum > 255 ? 255 : lum);
    }

    if (oldFont) SelectObject(dc, oldFont);
    if (font) DeleteObject(font);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = kAtlasW; td.Height = kAtlasH; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{ alphaBuf.data(), kAtlasW, 0 };
    if (FAILED(dev->CreateTexture2D(&td, &init, &g_R11.fontTex))) return false;
    if (FAILED(dev->CreateShaderResourceView(g_R11.fontTex, nullptr, &g_R11.fontSrv))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&sd, &g_R11.fontSamp))) return false;

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = kTexVbMaxVerts * sizeof(TexVertex);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, &g_R11.vbTex))) return false;

    g_R11.texReady = true;
    MOD_LOG_INFO("OverlayHost", "DX11 GDI anti-aliased font atlas initialized (capH={:.1f})", g_R11.fontCapHeight);
    return true;
}

struct V3 { float x, y, z; };
inline V3 V3Sub(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V3 V3Cross(V3 a, V3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline V3 V3Norm(V3 a) {
    float l = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
    return l > 1e-6f ? V3{ a.x / l, a.y / l, a.z / l } : V3{ 0, 1, 0 };
}

void PushTri3D(std::vector<Vertex3D>& out, V3 a, V3 b, V3 c, uint32_t col) {
    V3 n = V3Norm(V3Cross(V3Sub(b, a), V3Sub(c, a)));
    out.push_back({ a.x, a.y, a.z, n.x, n.y, n.z, col });
    out.push_back({ b.x, b.y, b.z, n.x, n.y, n.z, col });
    out.push_back({ c.x, c.y, c.z, n.x, n.y, n.z, col });
}

void PushQuad3D(std::vector<Vertex3D>& out, V3 a, V3 b, V3 c, V3 d, uint32_t col) {
    PushTri3D(out, a, b, c, col);
    PushTri3D(out, a, c, d, col);
}

void PushBox3D(std::vector<Vertex3D>& out, float x0, float y0, float z0, float x1, float y1, float z1, uint32_t col) {
    V3 p000{ x0, y0, z0 }, p100{ x1, y0, z0 }, p110{ x1, y1, z0 }, p010{ x0, y1, z0 };
    V3 p001{ x0, y0, z1 }, p101{ x1, y0, z1 }, p111{ x1, y1, z1 }, p011{ x0, y1, z1 };
    PushQuad3D(out, p001, p101, p111, p011, col);
    PushQuad3D(out, p100, p000, p010, p110, col);
    PushQuad3D(out, p000, p001, p011, p010, col);
    PushQuad3D(out, p101, p100, p110, p111, col);
    PushQuad3D(out, p011, p111, p110, p010, col);
    PushQuad3D(out, p000, p100, p101, p001, col);
}

void PushRing3D(std::vector<Vertex3D>& out, int segs, float rIn, float rOut, float yLo, float yHi, uint32_t colTop, uint32_t colSide) {
    constexpr float kTwoPi = 6.2831853f;
    for (int i = 0; i < segs; ++i) {
        float a0 = (i * kTwoPi) / segs, a1 = ((i + 1) * kTwoPi) / segs;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        V3 it0{ c0 * rIn, yHi, s0 * rIn }, it1{ c1 * rIn, yHi, s1 * rIn };
        V3 ot0{ c0 * rOut, yHi, s0 * rOut }, ot1{ c1 * rOut, yHi, s1 * rOut };
        V3 ib0{ c0 * rIn, yLo, s0 * rIn }, ib1{ c1 * rIn, yLo, s1 * rIn };
        V3 ob0{ c0 * rOut, yLo, s0 * rOut }, ob1{ c1 * rOut, yLo, s1 * rOut };
        PushQuad3D(out, ot0, ot1, it1, it0, colTop);
        PushQuad3D(out, ot0, ob0, ob1, ot1, colSide);
        PushQuad3D(out, it1, ib1, ib0, it0, colSide);
        PushQuad3D(out, ib0, ib1, ob1, ob0, colSide);
    }
}

void BuildMeshes3D(std::vector<Vertex3D>& verts, MeshRange ranges[MOD_W3D_TYPE_COUNT]) {
    verts.clear();
    constexpr float kTwoPi = 6.2831853f;
    auto beginMesh = [&](ModWorld3DType t) { ranges[t].start = static_cast<UINT>(verts.size()); };
    auto endMesh = [&](ModWorld3DType t) { ranges[t].count = static_cast<UINT>(verts.size()) - ranges[t].start; };

    // 0. PAD: Ground chevron base ring + glowing rotating octahedron crystal
    beginMesh(MOD_W3D_PAD);
    PushRing3D(verts, 18, 0.72f, 1.00f, 0.02f, 0.14f, 0xFFFFFFFF, 0xFF343A46);
    PushRing3D(verts, 18, 0.28f, 0.48f, 0.03f, 0.09f, 0xFFEAEFFF, 0xFF505868);
    {
        float yMid = 0.95f, rC = 0.52f, yTop = 1.58f, yBot = 0.32f;
        V3 top{ 0, yTop, 0 }, bot{ 0, yBot, 0 };
        for (int i = 0; i < 6; ++i) {
            float a0 = (i * kTwoPi) / 6.0f, a1 = ((i + 1) * kTwoPi) / 6.0f;
            V3 p0{ cosf(a0) * rC, yMid, sinf(a0) * rC };
            V3 p1{ cosf(a1) * rC, yMid, sinf(a1) * rC };
            PushTri3D(verts, top, p1, p0, 0xFFFFFFFF);
            PushTri3D(verts, bot, p0, p1, 0xFFDDE6FF);
        }
    }
    endMesh(MOD_W3D_PAD);

    // 1. MISSILE: +Z rocket fuselage, nose cone, 4 tail fins, glowing rear plume
    beginMesh(MOD_W3D_MISSILE);
    {
        const int segs = 12;
        float rBody = 0.18f, zTail = -0.68f, zNoseBase = 0.55f, zTip = 1.08f, zPlume = -1.12f;
        V3 tip{ 0, 0, zTip }, tailEnd{ 0, 0, zPlume };
        for (int i = 0; i < segs; ++i) {
            float a0 = (i * kTwoPi) / segs, a1 = ((i + 1) * kTwoPi) / segs;
            V3 f0{ cosf(a0) * rBody, sinf(a0) * rBody, zNoseBase };
            V3 f1{ cosf(a1) * rBody, sinf(a1) * rBody, zNoseBase };
            V3 b0{ cosf(a0) * rBody, sinf(a0) * rBody, zTail };
            V3 b1{ cosf(a1) * rBody, sinf(a1) * rBody, zTail };
            PushTri3D(verts, f0, f1, tip, 0xFFFFFFFF);
            PushQuad3D(verts, b0, b1, f1, f0, 0xFFE6ECF5);
            PushTri3D(verts, b1, b0, tailEnd, 0xFFFFE066);
        }
        // 4 tail fins (X-configuration)
        for (int f = 0; f < 4; ++f) {
            float ang = f * (kTwoPi / 4.0f) + 0.785398f;
            float ca = cosf(ang), sa = sinf(ang);
            float tx = -sa * 0.025f, ty = ca * 0.025f;
            V3 i0{ ca * rBody, sa * rBody, -0.22f };
            V3 i1{ ca * rBody, sa * rBody, zTail };
            V3 o0{ ca * 0.42f, sa * 0.42f, -0.45f };
            V3 o1{ ca * 0.42f, sa * 0.42f, zTail - 0.06f };
            PushQuad3D(verts, { i0.x + tx, i0.y + ty, i0.z }, { i1.x + tx, i1.y + ty, i1.z },
                       { o1.x + tx, o1.y + ty, o1.z }, { o0.x + tx, o0.y + ty, o0.z }, 0xFF3A404E);
            PushQuad3D(verts, { i1.x - tx, i1.y - ty, i1.z }, { i0.x - tx, i0.y - ty, i0.z },
                       { o0.x - tx, o0.y - ty, o0.z }, { o1.x - tx, o1.y - ty, o1.z }, 0xFF3A404E);
        }
    }
    endMesh(MOD_W3D_MISSILE);

    // 2. MINE: Octagonal armored disc + perimeter spikes + bright center beacon dome
    beginMesh(MOD_W3D_MINE);
    PushRing3D(verts, 10, 0.36f, 0.92f, 0.04f, 0.24f, 0xFF424854, 0xFF2B303A);
    {
        V3 domeTop{ 0, 0.50f, 0 };
        for (int i = 0; i < 10; ++i) {
            float a0 = (i * kTwoPi) / 10.0f, a1 = ((i + 1) * kTwoPi) / 10.0f;
            V3 p0{ cosf(a0) * 0.38f, 0.24f, sinf(a0) * 0.38f };
            V3 p1{ cosf(a1) * 0.38f, 0.24f, sinf(a1) * 0.38f };
            PushTri3D(verts, p0, domeTop, p1, 0xFFFFFFFF);
            // Spike
            float am = 0.5f * (a0 + a1);
            float cm = cosf(am), sm = sinf(am);
            V3 tip{ cm * 1.18f, 0.14f, sm * 1.18f };
            V3 b0{ cosf(am - 0.15f) * 0.88f, 0.06f, sinf(am - 0.15f) * 0.88f };
            V3 b1{ cosf(am + 0.15f) * 0.88f, 0.06f, sinf(am + 0.15f) * 0.88f };
            V3 b2{ cm * 0.88f, 0.22f, sm * 0.88f };
            PushTri3D(verts, b0, b2, tip, 0xFF282C34);
            PushTri3D(verts, b2, b1, tip, 0xFF282C34);
            PushTri3D(verts, b1, b0, tip, 0xFF282C34);
        }
    }
    endMesh(MOD_W3D_MINE);

    // 3. SHOCKWAVE: Wide beveled energy torus ring
    beginMesh(MOD_W3D_SHOCKWAVE);
    PushRing3D(verts, 36, 0.78f, 1.00f, 0.04f, 0.38f, 0xFFFFFFFF, 0xFFD8F0FF);
    PushRing3D(verts, 36, 0.62f, 0.78f, 0.08f, 0.22f, 0xCCFFFFFF, 0xAAFFFFFF);
    endMesh(MOD_W3D_SHOCKWAVE);

    // 4. SHIELD: Faceted energy dome shell (radius 1.0)
    beginMesh(MOD_W3D_SHIELD);
    {
        const int slices = 14, stacks = 6;
        for (int st = 0; st < stacks; ++st) {
            float phi0 = -0.35f + (1.5708f + 0.35f) * (static_cast<float>(st) / stacks);
            float phi1 = -0.35f + (1.5708f + 0.35f) * (static_cast<float>(st + 1) / stacks);
            float y0 = sinf(phi0), r0 = cosf(phi0);
            float y1 = sinf(phi1), r1 = cosf(phi1);
            for (int sl = 0; sl < slices; ++sl) {
                float t0 = (sl * kTwoPi) / slices, t1 = ((sl + 1) * kTwoPi) / slices;
                V3 a{ cosf(t0) * r0, y0, sinf(t0) * r0 };
                V3 b{ cosf(t1) * r0, y0, sinf(t1) * r0 };
                V3 c{ cosf(t1) * r1, y1, sinf(t1) * r1 };
                V3 d{ cosf(t0) * r1, y1, sinf(t0) * r1 };
                PushQuad3D(verts, a, b, c, d, 0xFFFFFFFF);
            }
        }
    }
    endMesh(MOD_W3D_SHIELD);

    // 5. LIGHTNING: Volumetric jagged 3D bolt
    beginMesh(MOD_W3D_LIGHTNING);
    {
        auto boltSeg = [&](float x0, float y0, float x1, float y1, float w0, float w1, float zT) {
            V3 a{ x0 - w0, y0,  zT }, b{ x0 + w0, y0,  zT }, c{ x1 + w1, y1,  zT }, d{ x1 - w1, y1,  zT };
            V3 e{ x0 - w0, y0, -zT }, f{ x0 + w0, y0, -zT }, g{ x1 + w1, y1, -zT }, h{ x1 - w1, y1, -zT };
            PushQuad3D(verts, a, b, c, d, 0xFFFFFFFF);
            PushQuad3D(verts, f, e, h, g, 0xFFFFFFFF);
            PushQuad3D(verts, b, f, g, c, 0xFFEAF6FF);
            PushQuad3D(verts, e, a, d, h, 0xFFEAF6FF);
        };
        boltSeg( 0.25f,  1.00f, -0.18f,  0.22f, 0.22f, 0.18f, 0.11f);
        boltSeg(-0.18f,  0.22f,  0.26f,  0.12f, 0.24f, 0.16f, 0.11f);
        boltSeg( 0.26f,  0.12f, -0.24f, -1.00f, 0.20f, 0.04f, 0.11f);
    }
    endMesh(MOD_W3D_LIGHTNING);

    // 6. LOCK: 4-prong rotating target lock bracket ring
    beginMesh(MOD_W3D_LOCK);
    for (int i = 0; i < 4; ++i) {
        float ang = i * (kTwoPi / 4.0f) + 0.785398f;
        float ca = cosf(ang), sa = sinf(ang);
        float px = ca * 0.92f, py = sa * 0.92f;
        PushBox3D(verts, px - 0.16f, py - 0.07f, -0.07f, px + 0.16f, py + 0.07f, 0.07f, 0xFFFFFFFF);
        PushBox3D(verts, px - 0.07f, py - 0.16f, -0.07f, px + 0.07f, py + 0.16f, 0.07f, 0xFFFFFFFF);
    }
    endMesh(MOD_W3D_LOCK);
}

bool BuildMesh3DRes11(ID3D11Device* dev) {
    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* psBlob = nullptr;
    if (!CompileHlsl(kWorld3DShaderSrc, "vs_3d", "vs_4_0", &vsBlob) ||
        !CompileHlsl(kWorld3DShaderSrc, "ps_3d", "ps_4_0", &psBlob)) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }
    if (FAILED(dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &g_R11.vs3d)) ||
        FAILED(dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &g_R11.ps3d))) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }
    D3D11_INPUT_ELEMENT_DESC el[3] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_B8G8R8A8_UNORM,  0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (FAILED(dev->CreateInputLayout(el, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &g_R11.il3d))) {
        SafeRelease(vsBlob); SafeRelease(psBlob);
        return false;
    }
    SafeRelease(vsBlob); SafeRelease(psBlob);

    std::vector<Vertex3D> verts;
    BuildMeshes3D(verts, g_R11.meshes);
    D3D11_BUFFER_DESC vbd{};
    vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(Vertex3D));
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vinit{ verts.data(), 0, 0 };
    if (FAILED(dev->CreateBuffer(&vbd, &vinit, &g_R11.vb3d))) return false;

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(Cb3DData);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&cbd, nullptr, &g_R11.cb3d))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.MultisampleEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, &g_R11.rs3d))) return false;

    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, &g_R11.ds3dLess))) return false;

    dd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, &g_R11.ds3dGreater))) return false;

    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, &g_R11.ds3dReadLess))) return false;

    dd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, &g_R11.ds3dReadGreater))) return false;

    g_R11.mesh3dReady = true;
    MOD_LOG_INFO("OverlayHost", "DX11 native 3D lit mesh pipeline initialized ({} verts)", verts.size());
    return true;
}

void STDMETHODCALLTYPE Hook_OMSetRenderTargets11(
    ID3D11DeviceContext* ctx, UINT numViews, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv);
void STDMETHODCALLTYPE Hook_ClearDepthStencilView11(
    ID3D11DeviceContext* ctx, ID3D11DepthStencilView* dsv, UINT clearFlags, FLOAT depth, UINT8 stencil);

bool EnsureRes11(ID3D11Device* dev) {
    if (g_R11.dev == dev && g_R11.vs) return true;
    if (g_R11.dev) ReleaseRes11();

    HRESULT hr = dev->CreateVertexShader(kVsBytecode, sizeof(kVsBytecode), nullptr, &g_R11.vs);
    if (FAILED(hr)) return Fail11("CreateVertexShader", hr);
    hr = dev->CreatePixelShader(kPsBytecode, sizeof(kPsBytecode), nullptr, &g_R11.ps);
    if (FAILED(hr)) return Fail11("CreatePixelShader", hr);

    D3D11_INPUT_ELEMENT_DESC el[2] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    hr = dev->CreateInputLayout(el, 2, kVsBytecode, sizeof(kVsBytecode), &g_R11.il);
    if (FAILED(hr)) return Fail11("CreateInputLayout", hr);

    {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = 16;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        hr = dev->CreateBuffer(&bd, nullptr, &g_R11.cb);
        if (FAILED(hr)) return Fail11("CreateBuffer(cb)", hr);
    }
    {
        g_R11.vbCapacity = kVbInitialVerts;
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = g_R11.vbCapacity * sizeof(Vertex);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        hr = dev->CreateBuffer(&bd, nullptr, &g_R11.vb);
        if (FAILED(hr)) return Fail11("CreateBuffer(vb)", hr);
    }
    {
        D3D11_BLEND_DESC bl{};
        bl.RenderTarget[0].BlendEnable = TRUE;
        bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        hr = dev->CreateBlendState(&bl, &g_R11.bs);
        if (FAILED(hr)) return Fail11("CreateBlendState", hr);
    }
    {
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = FALSE;
        hr = dev->CreateRasterizerState(&rd, &g_R11.rs);
        if (FAILED(hr)) return Fail11("CreateRasterizerState", hr);
    }
    {
        D3D11_DEPTH_STENCIL_DESC dd{};
        dd.DepthEnable = FALSE;
        dd.StencilEnable = FALSE;
        hr = dev->CreateDepthStencilState(&dd, &g_R11.ds);
        if (FAILED(hr)) return Fail11("CreateDepthStencilState", hr);
    }
    g_R11.dev = dev;
    BuildFontAtlas11(dev);
    BuildMesh3DRes11(dev);

    // Hook immediate context OMSetRenderTargets & ClearDepthStencilView once for native depth-occluded 3D pass
    if (!g_CtxHooksInstalled) {
        ID3D11DeviceContext* imm = nullptr;
        dev->GetImmediateContext(&imm);
        if (imm) {
            void** cvt = *reinterpret_cast<void***>(imm);
            std::lock_guard<std::mutex> lk(g_InstallMutex);
            if (!g_CtxHooksInstalled && cvt) {
                bool okOm = HookManager::Instance().CreateHook(
                    "OverlayHost::D3D11OMSetRenderTargets", cvt[33],
                    reinterpret_cast<void*>(Hook_OMSetRenderTargets11),
                    reinterpret_cast<void**>(&g_OrigOMSetRenderTargets11));
                bool okClr = HookManager::Instance().CreateHook(
                    "OverlayHost::D3D11ClearDepthStencilView", cvt[53],
                    reinterpret_cast<void*>(Hook_ClearDepthStencilView11),
                    reinterpret_cast<void**>(&g_OrigClearDepthStencilView11));
                g_CtxHooksInstalled = (okOm || okClr);
                MOD_LOG_INFO("OverlayHost", "Hooked DX11 Context: OMSetRenderTargets={}, ClearDSV={}",
                             okOm ? "yes" : "no", okClr ? "yes" : "no");
            }
            imm->Release();
        }
    }
    return true;
}

void DrawWorld3DScene(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv, UINT w, UINT h, UINT bbSamples) {
    if (!g_R11.mesh3dReady || !rtv || w == 0 || h == 0) return;

    float vpMat[16]{}, projMat[16]{}, camPos[3]{};
    {
        AcquireSRWLockShared(&g_CamLock);
        bool valid = g_HasRenderCam;
        if (valid) {
            memcpy(vpMat, g_CamVP, sizeof(vpMat));
            memcpy(projMat, g_CamProj, sizeof(projMat));
            memcpy(camPos, g_CamPos, sizeof(camPos));
        }
        ReleaseSRWLockShared(&g_CamLock);
        if (!valid) return;
    }

    static std::vector<ModWorld3DObject> objs;
    GatherWorld3D(objs);
    if (objs.empty()) return;

    const bool useDepth = (dsv != nullptr);
    const bool invZ = (g_LastDepthClear < 0.5f);
    // OpenGL NDC Z [-1,1] has mProj[10] = (n+f)/(n-f) < -1.0, mProj[11] = -1.0, mProj[14] = 2*n*f/(n-f) < 0.0
    const bool glZ = (projMat[11] < -0.5f && projMat[10] < -0.95f && projMat[14] < 0.0f);

    if (!g_Logged3DScene.exchange(true)) {
        MOD_LOG_INFO("OverlayHost", "DX11 native 3D pass on backbuffer ({}x{}, objs={}, depth={}, dsvSamples={}, bbSamples={}, depthClear={:.2f}, glZ={}, invZ={})",
                     w, h, objs.size(), useDepth ? "yes" : "no", g_SceneDsvSamples, bbSamples, g_LastDepthClear, glZ ? "yes" : "no", invZ ? "yes" : "no");
    }

    // Save full DX11 state touched by 3D pass
    ID3D11RenderTargetView* oldRtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* oldDsv = nullptr;
    ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, &oldDsv);
    ID3D11BlendState* oldBs = nullptr; FLOAT oldBf[4] = {}; UINT oldMask = 0;
    ctx->OMGetBlendState(&oldBs, oldBf, &oldMask);
    ID3D11DepthStencilState* oldDs = nullptr; UINT oldRef = 0;
    ctx->OMGetDepthStencilState(&oldDs, &oldRef);
    ID3D11RasterizerState* oldRs = nullptr;
    ctx->RSGetState(&oldRs);
    D3D11_VIEWPORT oldVp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]; UINT nVp = ARRAYSIZE(oldVp);
    ctx->RSGetViewports(&nVp, oldVp);
    ID3D11InputLayout* oldIl = nullptr; ctx->IAGetInputLayout(&oldIl);
    D3D11_PRIMITIVE_TOPOLOGY oldTopo; ctx->IAGetPrimitiveTopology(&oldTopo);
    ID3D11Buffer* oldVb = nullptr; UINT oldStride = 0, oldOff = 0;
    ctx->IAGetVertexBuffers(0, 1, &oldVb, &oldStride, &oldOff);
    ID3D11VertexShader* oldVs = nullptr; ctx->VSGetShader(&oldVs, nullptr, nullptr);
    ID3D11PixelShader* oldPs = nullptr; ctx->PSGetShader(&oldPs, nullptr, nullptr);
    ID3D11GeometryShader* oldGs = nullptr; ctx->GSGetShader(&oldGs, nullptr, nullptr);
    ID3D11HullShader* oldHs = nullptr; ctx->HSGetShader(&oldHs, nullptr, nullptr);
    ID3D11DomainShader* oldDomain = nullptr; ctx->DSGetShader(&oldDomain, nullptr, nullptr);
    ID3D11Buffer* oldVsCb = nullptr; ctx->VSGetConstantBuffers(0, 1, &oldVsCb);
    ID3D11Buffer* oldPsCb = nullptr; ctx->PSGetConstantBuffers(0, 1, &oldPsCb);

    ctx->OMSetRenderTargets(1, &rtv, dsv);
    ctx->OMSetBlendState(g_R11.bs, nullptr, 0xFFFFFFFF);
    ctx->RSSetState(g_R11.rs3d);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f };
    ctx->RSSetViewports(1, &vp);
    ctx->IASetInputLayout(g_R11.il3d);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = sizeof(Vertex3D), off = 0;
    ctx->IASetVertexBuffers(0, 1, &g_R11.vb3d, &stride, &off);
    ctx->VSSetShader(g_R11.vs3d, nullptr, 0);
    ctx->PSSetShader(g_R11.ps3d, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->HSSetShader(nullptr, nullptr, 0);
    ctx->DSSetShader(nullptr, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &g_R11.cb3d);
    ctx->PSSetConstantBuffers(0, 1, &g_R11.cb3d);

    auto drawOne = [&](const ModWorld3DObject& obj, ID3D11DepthStencilState* dsState) {
        if (obj.type >= MOD_W3D_TYPE_COUNT) return;
        const MeshRange& mr = g_R11.meshes[obj.type];
        if (mr.count == 0) return;

        ctx->OMSetDepthStencilState(dsState, 0);

        V3 right{ 1, 0, 0 }, up{ 0, 1, 0 }, fwd{ 0, 0, 1 };
        if (obj.type == MOD_W3D_MISSILE || obj.type == MOD_W3D_LOCK) {
            float l = sqrtf(obj.dir[0] * obj.dir[0] + obj.dir[1] * obj.dir[1] + obj.dir[2] * obj.dir[2]);
            fwd = l > 1e-4f ? V3{ obj.dir[0] / l, obj.dir[1] / l, obj.dir[2] / l } : V3{ 0, 0, 1 };
            V3 refUp = (fabsf(fwd.y) > 0.92f) ? V3{ 0, 0, 1 } : V3{ 0, 1, 0 };
            right = V3Norm(V3Cross(refUp, fwd));
            up = V3Cross(fwd, right);
            if (obj.type == MOD_W3D_MISSILE) {
                float ca = cosf(obj.phase * 4.0f), sa = sinf(obj.phase * 4.0f);
                V3 r2{ right.x * ca + up.x * sa, right.y * ca + up.y * sa, right.z * ca + up.z * sa };
                V3 u2{ up.x * ca - right.x * sa, up.y * ca - right.y * sa, up.z * ca - right.z * sa };
                right = r2; up = u2;
            }
        } else if (obj.type == MOD_W3D_LIGHTNING) {
            float dx = camPos[0] - obj.pos[0];
            float dz = camPos[2] - obj.pos[2];
            float l = sqrtf(dx * dx + dz * dz);
            fwd = l > 1e-4f ? V3{ dx / l, 0.0f, dz / l } : V3{ 0, 0, 1 };
            up = V3{ 0, 1, 0 };
            right = V3Cross(up, fwd);
        } else {
            float ang = obj.phase;
            float ca = cosf(ang), sa = sinf(ang);
            fwd = V3{ sa, 0.0f, ca };
            up = V3{ 0, 1, 0 };
            right = V3{ ca, 0.0f, -sa };
        }

        float s = obj.scale > 0.01f ? obj.scale : 1.0f;
        Cb3DData cb{};
        memcpy(cb.vp, vpMat, sizeof(cb.vp));
        cb.world[0]  = right.x * s; cb.world[1]  = right.y * s; cb.world[2]  = right.z * s; cb.world[3]  = 0.0f;
        cb.world[4]  = up.x * s;    cb.world[5]  = up.y * s;    cb.world[6]  = up.z * s;    cb.world[7]  = 0.0f;
        cb.world[8]  = fwd.x * s;   cb.world[9]  = fwd.y * s;   cb.world[10] = fwd.z * s;   cb.world[11] = 0.0f;
        cb.world[12] = obj.pos[0];  cb.world[13] = obj.pos[1];  cb.world[14] = obj.pos[2];  cb.world[15] = 1.0f;

        uint32_t c = obj.color;
        cb.tint[0] = ((c >> 16) & 0xFF) / 255.0f;
        cb.tint[1] = ((c >> 8)  & 0xFF) / 255.0f;
        cb.tint[2] = (c         & 0xFF) / 255.0f;
        cb.tint[3] = ((c >> 24) & 0xFF) / 255.0f;

        float mode = 0.20f;
        if (obj.type == MOD_W3D_SHIELD) {
            mode = 2.0f;
        } else if (obj.type == MOD_W3D_SHOCKWAVE || obj.type == MOD_W3D_LIGHTNING || obj.type == MOD_W3D_LOCK) {
            mode = 0.55f;
        }
        cb.camPos[0] = camPos[0]; cb.camPos[1] = camPos[1]; cb.camPos[2] = camPos[2];
        cb.camPos[3] = mode;
        cb.zParams[0] = glZ ? 1.0f : 0.0f;
        cb.zParams[1] = invZ ? 1.0f : 0.0f;

        D3D11_MAPPED_SUBRESOURCE m{};
        if (SUCCEEDED(ctx->Map(g_R11.cb3d, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            memcpy(m.pData, &cb, sizeof(cb));
            ctx->Unmap(g_R11.cb3d, 0);
            ctx->Draw(mr.count, mr.start);
        }
    };

    auto isTranslucent = [](const ModWorld3DObject& o) {
        return (o.type == MOD_W3D_SHIELD || o.type == MOD_W3D_SHOCKWAVE || o.type == MOD_W3D_LOCK || ((o.color >> 24) < 235));
    };

    ID3D11DepthStencilState* opaqueDs = useDepth ? (invZ ? g_R11.ds3dGreater : g_R11.ds3dLess) : g_R11.ds;
    ID3D11DepthStencilState* transDs  = useDepth ? (invZ ? g_R11.ds3dReadGreater : g_R11.ds3dReadLess) : g_R11.ds;

    // Pass 1: opaque meshes (depth-write enabled)
    for (const auto& o : objs) {
        if (!isTranslucent(o)) drawOne(o, opaqueDs);
    }

    // Pass 2: translucent meshes sorted back-to-front (depth-read only)
    std::vector<const ModWorld3DObject*> trans;
    trans.reserve(objs.size());
    for (const auto& o : objs) {
        if (isTranslucent(o)) trans.push_back(&o);
    }
    std::sort(trans.begin(), trans.end(), [&](const ModWorld3DObject* a, const ModWorld3DObject* b) {
        float da = (a->pos[0] - camPos[0]) * (a->pos[0] - camPos[0]) + (a->pos[1] - camPos[1]) * (a->pos[1] - camPos[1]) + (a->pos[2] - camPos[2]) * (a->pos[2] - camPos[2]);
        float db = (b->pos[0] - camPos[0]) * (b->pos[0] - camPos[0]) + (b->pos[1] - camPos[1]) * (b->pos[1] - camPos[1]) + (b->pos[2] - camPos[2]) * (b->pos[2] - camPos[2]);
        return da > db;
    });
    for (const auto* o : trans) drawOne(*o, transDs);

    // Restore DX11 pipeline state
    ctx->VSSetConstantBuffers(0, 1, &oldVsCb);
    ctx->PSSetConstantBuffers(0, 1, &oldPsCb);
    ctx->DSSetShader(oldDomain, nullptr, 0);
    ctx->HSSetShader(oldHs, nullptr, 0);
    ctx->GSSetShader(oldGs, nullptr, 0);
    ctx->PSSetShader(oldPs, nullptr, 0);
    ctx->VSSetShader(oldVs, nullptr, 0);
    ctx->IASetVertexBuffers(0, 1, &oldVb, &oldStride, &oldOff);
    ctx->IASetPrimitiveTopology(oldTopo);
    ctx->IASetInputLayout(oldIl);
    ctx->RSSetViewports(nVp, oldVp);
    ctx->RSSetState(oldRs);
    ctx->OMSetDepthStencilState(oldDs, oldRef);
    ctx->OMSetBlendState(oldBs, oldBf, oldMask);
    ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, oldDsv);

    SafeRelease(oldPsCb); SafeRelease(oldVsCb); SafeRelease(oldDomain); SafeRelease(oldHs); SafeRelease(oldGs);
    SafeRelease(oldPs); SafeRelease(oldVs); SafeRelease(oldVb); SafeRelease(oldIl);
    SafeRelease(oldRs); SafeRelease(oldDs); SafeRelease(oldBs); SafeRelease(oldDsv);
    for (auto& r : oldRtv) SafeRelease(r);
}

void OnOMSetRenderTargets11(ID3D11DeviceContext* ctx, UINT numViews, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv) {
    if (g_Faulted11.load() || tl_in3DPass || g_ScreenW == 0 || g_ScreenH == 0) return;
    if (ctx->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
    (void)numViews; (void)rtvs;

    if (dsv) {
        ID3D11Resource* res = nullptr;
        dsv->GetResource(&res);
        if (res) {
            ID3D11Texture2D* tex = nullptr;
            if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex) {
                D3D11_TEXTURE2D_DESC td{};
                tex->GetDesc(&td);
                if (td.Width == g_ScreenW && td.Height == g_ScreenH) {
                    SafeRelease(g_SceneDsv);
                    g_SceneDsv = dsv;
                    g_SceneDsv->AddRef();
                    g_SceneDsvSamples = td.SampleDesc.Count;
                    g_SceneDsvW = td.Width;
                    g_SceneDsvH = td.Height;
                }
                tex->Release();
            }
            res->Release();
        }
    }
}

void STDMETHODCALLTYPE Hook_OMSetRenderTargets11(
    ID3D11DeviceContext* ctx, UINT numViews, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv) {
    __try {
        OnOMSetRenderTargets11(ctx, numViews, rtvs, dsv);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        tl_in3DPass = false;
    }
    g_OrigOMSetRenderTargets11(ctx, numViews, rtvs, dsv);
}

void STDMETHODCALLTYPE Hook_ClearDepthStencilView11(
    ID3D11DeviceContext* ctx, ID3D11DepthStencilView* dsv, UINT clearFlags, FLOAT depth, UINT8 stencil) {
    if (dsv && (clearFlags & D3D11_CLEAR_DEPTH) && g_ScreenW > 0 && g_ScreenH > 0) {
        __try {
            ID3D11Resource* res = nullptr;
            dsv->GetResource(&res);
            if (res) {
                ID3D11Texture2D* tex = nullptr;
                if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex) {
                    D3D11_TEXTURE2D_DESC td{};
                    tex->GetDesc(&td);
                    if (td.Width == g_ScreenW && td.Height == g_ScreenH) {
                        g_LastDepthClear = depth;
                    }
                    tex->Release();
                }
                res->Release();
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    g_OrigClearDepthStencilView11(ctx, dsv, clearFlags, depth, stencil);
}

void BuildTextAtlasVerts11(const std::vector<TextCmd>& texts, std::vector<TexVertex>& out) {
    out.clear();
    if (!g_R11.texReady || texts.empty()) return;
    for (const auto& cmd : texts) {
        if (cmd.scalePx <= 0.0f) continue;
        float scale = (cmd.scalePx * 7.4f) / g_R11.fontCapHeight;
        uint32_t col = cmd.color;
        uint8_t alpha = static_cast<uint8_t>((col >> 24) & 0xFF);
        uint32_t shCol = (static_cast<uint32_t>((alpha * 170) / 255) << 24);
        float shOff = (cmd.scalePx >= 2.0f) ? 1.5f : 1.0f;

        auto emitPass = [&](float ox, float oy, uint32_t c) {
            float curX = cmd.x + ox;
            float curY = cmd.y + oy;
            for (unsigned char ch : cmd.text) {
                if (ch == '\n') {
                    curX = cmd.x + ox;
                    curY += cmd.scalePx * 9.0f;
                    continue;
                }
                if (ch < 32 || ch >= 127 || !g_R11.glyphs[ch].valid) {
                    curX += cmd.scalePx * 4.5f;
                    continue;
                }
                const GlyphInfo& g = g_R11.glyphs[ch];
                if (ch != ' ') {
                    float x0 = curX, y0 = curY - (g_R11.fontInternalLead * scale);
                    float x1 = x0 + g.w * scale, y1 = y0 + g.h * scale;
                    out.push_back({ x0, y0, g.u0, g.v0, c });
                    out.push_back({ x1, y0, g.u1, g.v0, c });
                    out.push_back({ x1, y1, g.u1, g.v1, c });
                    out.push_back({ x0, y0, g.u0, g.v0, c });
                    out.push_back({ x1, y1, g.u1, g.v1, c });
                    out.push_back({ x0, y1, g.u0, g.v1, c });
                }
                curX += g.adv * scale;
            }
        };
        emitPass(shOff, shOff, shCol);
        emitPass(0.0f, 0.0f, col);
    }
}

bool GrowVb11(UINT needed) {
    if (needed <= g_R11.vbCapacity) return true;
    UINT newCap = g_R11.vbCapacity;
    while (newCap < needed && newCap < kVbMaxVerts) newCap *= 2;
    if (newCap > kVbMaxVerts) newCap = kVbMaxVerts;
    if (newCap <= g_R11.vbCapacity) return false;

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = newCap * sizeof(Vertex);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer* nb = nullptr;
    if (FAILED(g_R11.dev->CreateBuffer(&bd, nullptr, &nb)) || !nb) return false;
    SafeRelease(g_R11.vb);
    g_R11.vb = nb;
    g_R11.vbCapacity = newCap;
    return true;
}

DXGI_FORMAT ToUnormView(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS: return DXGI_FORMAT_B8G8R8X8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return f;
    }
}

bool HasWorld3DGathers() {
    std::lock_guard<std::mutex> lock(g_CallbackMutex);
    return !g_World3DCallbacks.empty();
}

void DrawOverlay11(IDXGISwapChain* sc) {
    ID3D11Device* dev = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&dev))) || !dev) return;
    ID3D11DeviceContext* ctx = nullptr;
    dev->GetImmediateContext(&ctx);
    if (!ctx) { dev->Release(); return; }

    ID3D11Texture2D* bb = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    do {
        if (!EnsureRes11(dev)) break;
        if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb))) || !bb) break;
        D3D11_TEXTURE2D_DESC td{};
        bb->GetDesc(&td);
        if (td.Width == 0 || td.Height == 0) break;
        g_ScreenW = td.Width;
        g_ScreenH = td.Height;

        DispatchCallbacks(g_List11, static_cast<float>(td.Width), static_cast<float>(td.Height), g_R11.texReady);
        static std::vector<TexVertex> textVerts;
        BuildTextAtlasVerts11(g_List11.texts, textVerts);

        UINT count = static_cast<UINT>(g_List11.verts.size());
        UINT texCount = static_cast<UINT>(textVerts.size());
        if (texCount > kTexVbMaxVerts) texCount = (kTexVbMaxVerts / 6) * 6;
        if (count > g_R11.vbCapacity) GrowVb11(count);
        if (count > g_R11.vbCapacity) count = (g_R11.vbCapacity / 3) * 3;

        const bool want3d = HasWorld3DGathers();
        if (!want3d && count == 0 && texCount == 0) {
            g_Backend.store(11);
            break;
        }

        HRESULT rhr = dev->CreateRenderTargetView(bb, nullptr, &rtv);
        if (FAILED(rhr) || !rtv) {
            rtv = nullptr;
            D3D11_RENDER_TARGET_VIEW_DESC rd{};
            rd.Format = ToUnormView(td.Format);
            rd.ViewDimension = (td.SampleDesc.Count > 1) ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
            rhr = dev->CreateRenderTargetView(bb, &rd, &rtv);
            if (FAILED(rhr) || !rtv) {
                rtv = nullptr;
                if (!g_LoggedRtvFail.exchange(true)) {
                    MOD_LOG_WARN("OverlayHost", "DX11 CreateRenderTargetView failed: hr=0x{:08X} fmt={} samples={}",
                                 static_cast<unsigned>(rhr), static_cast<int>(td.Format), td.SampleDesc.Count);
                }
                break;
            }
        }

        // Draw native 3D powerups directly onto the backbuffer (with scene depth if MSAA & dims match)
        if (want3d && rtv) {
            bool canUseDepth = (g_SceneDsv != nullptr && g_SceneDsvW == td.Width &&
                                g_SceneDsvH == td.Height && g_SceneDsvSamples == td.SampleDesc.Count);
            DrawWorld3DScene(ctx, rtv, canUseDepth ? g_SceneDsv : nullptr, td.Width, td.Height, td.SampleDesc.Count);
        }

        if (count == 0 && texCount == 0) {
            g_Backend.store(11);
            break;
        }

        D3D11_MAPPED_SUBRESOURCE m{};
        if (SUCCEEDED(ctx->Map(g_R11.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            float* f = static_cast<float*>(m.pData);
            f[0] = static_cast<float>(td.Width); f[1] = static_cast<float>(td.Height); f[2] = f[3] = 0.0f;
            ctx->Unmap(g_R11.cb, 0);
        }
        if (count > 0) {
            if (FAILED(ctx->Map(g_R11.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) count = 0;
            else {
                memcpy(m.pData, g_List11.verts.data(), count * sizeof(Vertex));
                ctx->Unmap(g_R11.vb, 0);
            }
        }
        if (texCount > 0) {
            if (FAILED(ctx->Map(g_R11.vbTex, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) texCount = 0;
            else {
                memcpy(m.pData, textVerts.data(), texCount * sizeof(TexVertex));
                ctx->Unmap(g_R11.vbTex, 0);
            }
        }
        if (count == 0 && texCount == 0) break;

        ID3D11RenderTargetView* oldRtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
        ID3D11DepthStencilView* oldDsv = nullptr;
        ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, &oldDsv);
        ID3D11BlendState* oldBs = nullptr; FLOAT oldBf[4] = {}; UINT oldMask = 0;
        ctx->OMGetBlendState(&oldBs, oldBf, &oldMask);
        ID3D11DepthStencilState* oldDs = nullptr; UINT oldRef = 0;
        ctx->OMGetDepthStencilState(&oldDs, &oldRef);
        ID3D11RasterizerState* oldRs = nullptr;
        ctx->RSGetState(&oldRs);
        D3D11_VIEWPORT oldVp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]; UINT nVp = ARRAYSIZE(oldVp);
        ctx->RSGetViewports(&nVp, oldVp);
        ID3D11InputLayout* oldIl = nullptr; ctx->IAGetInputLayout(&oldIl);
        D3D11_PRIMITIVE_TOPOLOGY oldTopo; ctx->IAGetPrimitiveTopology(&oldTopo);
        ID3D11Buffer* oldVb = nullptr; UINT oldStride = 0, oldOff = 0;
        ctx->IAGetVertexBuffers(0, 1, &oldVb, &oldStride, &oldOff);
        ID3D11VertexShader* oldVs = nullptr; ctx->VSGetShader(&oldVs, nullptr, nullptr);
        ID3D11PixelShader* oldPs = nullptr; ctx->PSGetShader(&oldPs, nullptr, nullptr);
        ID3D11GeometryShader* oldGs = nullptr; ctx->GSGetShader(&oldGs, nullptr, nullptr);
        ID3D11HullShader* oldHs = nullptr; ctx->HSGetShader(&oldHs, nullptr, nullptr);
        ID3D11DomainShader* oldDomain = nullptr; ctx->DSGetShader(&oldDomain, nullptr, nullptr);
        ID3D11Buffer* oldCb = nullptr; ctx->VSGetConstantBuffers(0, 1, &oldCb);
        ID3D11ShaderResourceView* oldPsSrv = nullptr; ctx->PSGetShaderResources(0, 1, &oldPsSrv);
        ID3D11SamplerState* oldPsSamp = nullptr; ctx->PSGetSamplers(0, 1, &oldPsSamp);

        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->OMSetBlendState(g_R11.bs, nullptr, 0xFFFFFFFF);
        ctx->OMSetDepthStencilState(g_R11.ds, 0);
        ctx->RSSetState(g_R11.rs);
        D3D11_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(td.Width), static_cast<float>(td.Height), 0.0f, 1.0f };
        ctx->RSSetViewports(1, &vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->GSSetShader(nullptr, nullptr, 0);
        ctx->HSSetShader(nullptr, nullptr, 0);
        ctx->DSSetShader(nullptr, nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, &g_R11.cb);

        if (count > 0) {
            ctx->IASetInputLayout(g_R11.il);
            UINT stride = sizeof(Vertex), off = 0;
            ctx->IASetVertexBuffers(0, 1, &g_R11.vb, &stride, &off);
            ctx->VSSetShader(g_R11.vs, nullptr, 0);
            ctx->PSSetShader(g_R11.ps, nullptr, 0);
            ctx->Draw(count, 0);
        }
        if (texCount > 0 && g_R11.texReady) {
            ctx->IASetInputLayout(g_R11.ilTex);
            UINT stride = sizeof(TexVertex), off = 0;
            ctx->IASetVertexBuffers(0, 1, &g_R11.vbTex, &stride, &off);
            ctx->VSSetShader(g_R11.vsTex, nullptr, 0);
            ctx->PSSetShader(g_R11.psTex, nullptr, 0);
            ctx->PSSetShaderResources(0, 1, &g_R11.fontSrv);
            ctx->PSSetSamplers(0, 1, &g_R11.fontSamp);
            ctx->Draw(texCount, 0);
        }

        ctx->PSSetSamplers(0, 1, &oldPsSamp);
        ctx->PSSetShaderResources(0, 1, &oldPsSrv);
        ctx->VSSetConstantBuffers(0, 1, &oldCb);
        ctx->DSSetShader(oldDomain, nullptr, 0);
        ctx->HSSetShader(oldHs, nullptr, 0);
        ctx->GSSetShader(oldGs, nullptr, 0);
        ctx->PSSetShader(oldPs, nullptr, 0);
        ctx->VSSetShader(oldVs, nullptr, 0);
        ctx->IASetVertexBuffers(0, 1, &oldVb, &oldStride, &oldOff);
        ctx->IASetPrimitiveTopology(oldTopo);
        ctx->IASetInputLayout(oldIl);
        ctx->RSSetViewports(nVp, oldVp);
        ctx->RSSetState(oldRs);
        ctx->OMSetDepthStencilState(oldDs, oldRef);
        ctx->OMSetBlendState(oldBs, oldBf, oldMask);
        ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, oldRtv, oldDsv);

        SafeRelease(oldPsSamp); SafeRelease(oldPsSrv);
        SafeRelease(oldCb); SafeRelease(oldDomain); SafeRelease(oldHs); SafeRelease(oldGs);
        SafeRelease(oldPs); SafeRelease(oldVs); SafeRelease(oldVb); SafeRelease(oldIl);
        SafeRelease(oldRs); SafeRelease(oldDs); SafeRelease(oldBs); SafeRelease(oldDsv);
        for (auto& r : oldRtv) SafeRelease(r);

        if (!g_LoggedFirst11.exchange(true)) {
            MOD_LOG_INFO("OverlayHost", "DX11 overlay first frame drawn: {}x{} fmt={} samples={}",
                         td.Width, td.Height, static_cast<int>(td.Format), td.SampleDesc.Count);
        }
        g_Backend.store(11);
    } while (false);

    // Reset per-frame scene depth capture
    SafeRelease(g_SceneDsv);
    g_SceneDsvSamples = 0;
    g_SceneDsvW = 0;
    g_SceneDsvH = 0;

    SafeRelease(rtv);
    SafeRelease(bb);
    ctx->Release();
    dev->Release();
}

DWORD DrawOverlay11Guarded(IDXGISwapChain* sc) {
    __try {
        DrawOverlay11(sc);
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

void SafeDraw11(IDXGISwapChain* sc) {
    DWORD code = DrawOverlay11Guarded(sc);
    if (code != 0) {
        g_Faulted11.store(true);
        MOD_LOG_ERROR("OverlayHost", "DX11 overlay exception 0x{:08X}, disabling DX11 overlay", static_cast<unsigned>(code));
    }
}

bool HasAnyWork11() {
    std::lock_guard<std::mutex> lock(g_CallbackMutex);
    return !g_Callbacks.empty() || !g_World3DCallbacks.empty();
}

HRESULT STDMETHODCALLTYPE Hook_Present11(IDXGISwapChain* sc, UINT sync, UINT flags) {
    bool outer = !tl_inPresent11;
    if (outer) {
        tl_inPresent11 = true;
        if (!(flags & DXGI_PRESENT_TEST) && !g_Faulted11.load() && HasAnyWork11()) SafeDraw11(sc);
    }
    HRESULT hr = g_OrigPresent11(sc, sync, flags);
    if (outer) tl_inPresent11 = false;
    return hr;
}

HRESULT STDMETHODCALLTYPE Hook_Present11_1(IDXGISwapChain* sc, UINT sync, UINT flags, const void* params) {
    bool outer = !tl_inPresent11;
    if (outer) {
        tl_inPresent11 = true;
        if (!(flags & DXGI_PRESENT_TEST) && !g_Faulted11.load() && HasAnyWork11()) SafeDraw11(sc);
    }
    HRESULT hr = g_OrigPresent11_1(sc, sync, flags, params);
    if (outer) tl_inPresent11 = false;
    return hr;
}

bool InstallD3D11() {
    std::lock_guard<std::mutex> lk(g_InstallMutex);
    if (g_Present11Hooked) return true;

    HMODULE mod = GetModuleHandleA("d3d11.dll");
    if (!mod) return false;
    typedef HRESULT(WINAPI * PFN_Create)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT,
                                         UINT, const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D11Device**,
                                         D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
    auto create = reinterpret_cast<PFN_Create>(GetProcAddress(mod, "D3D11CreateDeviceAndSwapChain"));
    if (!create) return false;

    HWND wnd = CreateDummyWindow();
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = 64;
    sd.BufferDesc.Height = 64;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = wnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl{};
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr = create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, ARRAYSIZE(levels),
                        D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
    if (FAILED(hr) || !sc) {
        MOD_LOG_WARN("OverlayHost", "Dummy D3D11 HARDWARE device failed: hr=0x{:08X}, retrying with WARP", static_cast<unsigned>(hr));
        SafeRelease(ctx); SafeRelease(dev); SafeRelease(sc);
        hr = create(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, ARRAYSIZE(levels),
                    D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
    }

    bool ok = false;
    if (SUCCEEDED(hr) && sc) {
        void** vt = *reinterpret_cast<void***>(sc);
        ok = HookManager::Instance().CreateHook("OverlayHost::D3D11Present", vt[8],
                                                reinterpret_cast<void*>(Hook_Present11),
                                                reinterpret_cast<void**>(&g_OrigPresent11));
        if (ok) {
            g_Present11Hooked = true;
            MOD_LOG_INFO("OverlayHost", "Hooked IDXGISwapChain::Present (DX11)");
        }

        void* sc1 = nullptr;
        if (SUCCEEDED(sc->QueryInterface(kIID_IDXGISwapChain1, &sc1)) && sc1) {
            void** vt1 = *reinterpret_cast<void***>(sc1);
            if (!g_Present11_1Hooked && vt1[22] != vt[8]) {
                g_Present11_1Hooked = HookManager::Instance().CreateHook(
                    "OverlayHost::D3D11Present1", vt1[22],
                    reinterpret_cast<void*>(Hook_Present11_1), reinterpret_cast<void**>(&g_OrigPresent11_1));
                if (g_Present11_1Hooked) MOD_LOG_INFO("OverlayHost", "Hooked IDXGISwapChain1::Present1 (DX11)");
            }
            reinterpret_cast<IUnknown*>(sc1)->Release();
        }
    } else {
        MOD_LOG_WARN("OverlayHost", "Dummy D3D11 device creation failed: hr=0x{:08X}", static_cast<unsigned>(hr));
    }
    SafeRelease(ctx); SafeRelease(dev); SafeRelease(sc);
    if (wnd) DestroyWindow(wnd);
    return ok;
}

DWORD WINAPI InstallThread(LPVOID) {
    for (int i = 0; !g_Stop.load(); ++i) {
        if (!g_D3D9Done.load() && GetModuleHandleA("d3d9.dll")) InstallD3D9();
        if (!g_Present11Hooked && GetModuleHandleA("d3d11.dll") && GetModuleHandleA("dxgi.dll")) InstallD3D11();
        if (g_D3D9Done.load() && g_Present11Hooked) break;
        if (g_D3D9Done.load() && g_Backend.load() != 0) break;
        Sleep(i < 100 ? 100 : 250);
    }
    MOD_LOG_INFO("OverlayHost", "Overlay hooks ready: DX9={}, DX11={}, backend={}",
                 g_D3D9Done.load() ? "yes" : "no", g_Present11Hooked ? "yes" : "no",
                 g_Backend.load() == 9 ? "DX9" : (g_Backend.load() == 11 ? "DX11" : "pending"));
    return 0;
}

} // namespace

OverlayHost& OverlayHost::Instance() {
    static OverlayHost instance;
    return instance;
}

void OverlayHost::EarlyInstallHooks() {
    // Hook IDirect3D9::CreateDevice / CreateDeviceEx before the game creates its device
    // (d3d9.dll is a static import of the game so it is already loaded here).
    if (GetModuleHandleA("d3d9.dll")) InstallD3D9();
    EnsureStarted();
}

void OverlayHost::EnsureStarted() {
    bool expected = false;
    if (!g_Started.compare_exchange_strong(expected, true)) {
        return;
    }
    QueryPerformanceFrequency(&g_Freq);
    HANDLE h = CreateThread(nullptr, 0, InstallThread, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
}

bool OverlayHost::RegisterCallback(PFN_OverlayDrawCallback cb) {
    if (!cb) return false;
    {
        std::lock_guard<std::mutex> lock(g_CallbackMutex);
        g_Callbacks.push_back(cb);
    }
    EnsureStarted();
    return true;
}

bool OverlayHost::RegisterWorld3DGather(PFN_World3DGatherCallback cb) {
    if (!cb) return false;
    {
        std::lock_guard<std::mutex> lock(g_CallbackMutex);
        g_World3DCallbacks.push_back(cb);
    }
    EnsureStarted();
    return true;
}

void OverlayHost::UpdateRenderCamera(const float* view16, const float* mProj16, const float* camPos3) {
    if (!view16 || !mProj16 || !camPos3) return;
    float proj[16]{};
    memcpy(proj, mProj16, sizeof(proj));
    if (g_ScreenW > 0 && g_ScreenH > 0) {
        proj[0] = proj[5] * (static_cast<float>(g_ScreenH) / static_cast<float>(g_ScreenW));
    }
    float vp[16]{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) {
                s += view16[r * 4 + k] * proj[k * 4 + c];
            }
            vp[r * 4 + c] = s;
        }
    }
    AcquireSRWLockExclusive(&g_CamLock);
    memcpy(g_CamVP, vp, sizeof(g_CamVP));
    memcpy(g_CamProj, proj, sizeof(g_CamProj));
    memcpy(g_CamPos, camPos3, sizeof(g_CamPos));
    g_HasRenderCam = true;
    ReleaseSRWLockExclusive(&g_CamLock);
}

bool OverlayHost::GetRenderCameraVP(float* outVp16, float* outCamPos3) const {
    AcquireSRWLockShared(&g_CamLock);
    bool valid = g_HasRenderCam;
    if (valid) {
        if (outVp16) memcpy(outVp16, g_CamVP, sizeof(g_CamVP));
        if (outCamPos3) memcpy(outCamPos3, g_CamPos, sizeof(g_CamPos));
    }
    ReleaseSRWLockShared(&g_CamLock);
    return valid;
}

void OverlayHost::Shutdown() {
    g_Stop.store(true);
    std::lock_guard<std::mutex> lock(g_CallbackMutex);
    g_Callbacks.clear();
    g_World3DCallbacks.clear();
}

const char* OverlayHost::ActiveBackendName() const {
    switch (g_Backend.load()) {
    case 9: return "DX9";
    case 11: return "DX11";
    default: return "none";
    }
}

} // namespace modloader

