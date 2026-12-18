#pragma once
#include <openxr/openxr.h>
#include <stdint.h>

// Local game IPC and Quest wire layout. arm64 / x86_64, IEEE754 little endian.
// Network lengths and AEAD counters are big endian. Poses are in LOCAL.
struct Eye { XrPosef pose; XrFovf fov; };
struct Hand {
    XrPosef aim, grip;
    float trigger, squeeze, x, y;
    uint32_t buttons; // bit 0 primary, 1 secondary, 2 thumb, 3 aim valid, 4 grip valid
};
struct Tracking { Eye eye[2]; Hand hand[2]; };
static_assert(sizeof(Tracking)==240);
#if defined(__APPLE__)
#include <cstdlib>
#include <atomic>
inline const int initialHz=[]{
    auto str=std::getenv("LUMEN_HZ");int n=str?std::atoi(str):72;
    return n==80||n==90||n==120?n:72;
}();
inline std::atomic<int> liveMbps{0};
inline std::atomic<bool> screenshotRequested{false},forceRecovery{false};
inline const bool foveaEnabled=getenv("LUMEN_FOVEA")&&atoi(getenv("LUMEN_FOVEA"));
inline const bool dynamicEnabled=getenv("LUMEN_DYNAMIC")&&atoi(getenv("LUMEN_DYNAMIC"));
inline std::atomic<int> liveHz{initialHz};
// Immutable per game process. Keep pose packets independent of the selected image size.
inline const int W=[]{
    const char* raw=std::getenv("LUMEN_EYE_PX");
    int n=raw?std::atoi(raw):1920;
    return n==1024||n==1280||n==1536||n==1832||n==2064?n:1920;
}();
inline const int H=W==2064?2208:W==1832?1920:W;
inline const bool wideHEVC=W==2064||(getenv("LUMEN_HEVC")&&atoi(getenv("LUMEN_HEVC"))==1);
#endif

// v2 tracking retains the entire legacy prefix. Velocity vectors are in
// Quest LOCAL, in m/s and rad/s. Do not equate missing data with valid zero.
struct Motion { XrVector3f linear,angular; uint32_t valid; };
enum : uint32_t { HasFloor=1, HasStage=2, HasBounds=4, Seated=8, HasHaptics=16, MenuFocus=32 };
struct Spatial {
    Motion head, aim[2], grip[2];
    XrPosef stage;
    XrExtent2Df bounds;
    float floorY;
    uint32_t flags, revision;
    float lift;
};
struct Tracking14 { Tracking input; Spatial space; };
// Host sets this bit on the private process socket only, based on authenticated
// packet length. This also works for launchers that pass only selected env vars.
constexpr uint32_t spatialBit=1u<<31;
constexpr uint32_t jointBit=1u<<30;
struct JointSample { XrPosef pose; float radius; uint32_t flags; };
struct Fingers {JointSample hands[2][26];};
struct Tracking19 {Tracking14 prefix;Fingers fingers;};
static_assert(sizeof(Tracking19)==2304);
struct Rumble { uint32_t mask; float amplitude,frequency; uint32_t micros; };
static_assert(sizeof(Tracking14)==432 && sizeof(Rumble)==16);
