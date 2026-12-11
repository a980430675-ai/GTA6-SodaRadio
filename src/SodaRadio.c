#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// GTA 6 (Xbox Series 1.0.2.1 / ViceHook 0.3.2) native hashes
// Note: In RAGE 9 (GTA 6), Entity handles ('e') occupy 128 bits (two 64-bit native slots).
#define HASH_PLAYER_PED_ID                  0x6471f11ff69d8a77ULL // () -> e
#define HASH_IS_PED_IN_ANY_VEHICLE          0xe2da35f466854298ULL // (ebbb) -> b
#define HASH_GET_VEHICLE_PED_IS_USING       0xe5d157829f6b52feULL // (eb) -> e
#define HASH_DOES_PLAYER_VEH_HAVE_RADIO     0x0045375eef69681dULL // () -> b
#define HASH_GET_PLAYER_RADIO_STATION_INDEX 0x3f95236c1750883bULL // () -> i

#define CONTROLLER_HOST "127.0.0.1"
#define CONTROLLER_PORT 27654

typedef void (*ScriptMainFn)(void);
typedef void (*KeyboardHandlerFn)(DWORD key, WORD repeats, BYTE scanCode, BOOL isExtended, BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow);

typedef void      (*fn_scriptRegister)(HMODULE module, ScriptMainFn lpScriptMain);
typedef void      (*fn_scriptUnregister)(HMODULE module);
typedef void      (*fn_scriptWait)(DWORD time);
typedef void      (*fn_nativeInit)(uint64_t hash);
typedef void      (*fn_nativePush64)(uint64_t val);
typedef uint64_t* (*fn_nativeCall)(void);
typedef bool      (*fn_nativeExists)(uint64_t hash);
typedef void      (*fn_logLine)(const char* msg);
typedef void      (*fn_showNotification)(const char* msg);
typedef void      (*fn_keyboardHandlerRegister)(KeyboardHandlerFn handler);
typedef void      (*fn_keyboardHandlerUnregister)(KeyboardHandlerFn handler);

static fn_scriptRegister             p_scriptRegister = NULL;
static fn_scriptUnregister           p_scriptUnregister = NULL;
static fn_scriptWait                 p_scriptWait = NULL;
static fn_nativeInit                 p_nativeInit = NULL;
static fn_nativePush64               p_nativePush64 = NULL;
static fn_nativeCall                 p_nativeCall = NULL;
static fn_nativeExists               p_nativeExists = NULL;
static fn_logLine                    p_logLine = NULL;
static fn_showNotification           p_showNotification = NULL;
static fn_keyboardHandlerRegister    p_keyboardHandlerRegister = NULL;
static fn_keyboardHandlerUnregister  p_keyboardHandlerUnregister = NULL;

static SOCKET g_sock = INVALID_SOCKET;
static struct sockaddr_in g_dest;
static volatile LONG g_enabled = 1;
static volatile LONG g_pendingCmd = 0; // 1=next, 2=prev, 3=toggle

typedef struct {
    uint64_t lo;
    uint64_t hi;
} Entity128;

static void v_log(const char* msg) {
    if (p_logLine) p_logLine(msg);
}

static void v_notify(const char* msg) {
    if (p_showNotification) p_showNotification(msg);
}

static void udp_init(void) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock == INVALID_SOCKET) return;
    u_long nonblock = 1;
    ioctlsocket(g_sock, FIONBIO, &nonblock);
    memset(&g_dest, 0, sizeof(g_dest));
    g_dest.sin_family = AF_INET;
    g_dest.sin_port = htons(CONTROLLER_PORT);
    inet_pton(AF_INET, CONTROLLER_HOST, &g_dest.sin_addr);
}

static void udp_send(const char* json) {
    if (g_sock == INVALID_SOCKET) return;
    sendto(g_sock, json, (int)strlen(json), 0, (struct sockaddr*)&g_dest, sizeof(g_dest));
}

static void udp_close(void) {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
    WSACleanup();
}

static uint64_t native_call0(uint64_t hash) {
    p_nativeInit(hash);
    uint64_t* r = p_nativeCall();
    return r ? r[0] : 0;
}

static Entity128 native_call0_e128(uint64_t hash) {
    Entity128 e = {0, 0};
    p_nativeInit(hash);
    uint64_t* r = p_nativeCall();
    if (r) { e.lo = r[0]; e.hi = r[1]; }
    return e;
}

static Entity128 native_call_eb_e128(uint64_t hash, Entity128 ent, uint64_t b0) {
    Entity128 e = {0, 0};
    p_nativeInit(hash);
    p_nativePush64(ent.lo);
    p_nativePush64(ent.hi);
    p_nativePush64(b0);
    uint64_t* r = p_nativeCall();
    if (r) { e.lo = r[0]; e.hi = r[1]; }
    return e;
}

static uint32_t native_call_ebbb_bool(uint64_t hash, Entity128 ent, uint64_t b0, uint64_t b1, uint64_t b2) {
    p_nativeInit(hash);
    p_nativePush64(ent.lo);
    p_nativePush64(ent.hi);
    p_nativePush64(b0);
    p_nativePush64(b1);
    p_nativePush64(b2);
    uint64_t* r = p_nativeCall();
    return r ? (uint32_t)(r[0] & 0xFFFFFFFFULL) : 0;
}

static void OnKeyboardMessage(DWORD key, WORD repeats, BYTE scanCode, BOOL isExtended, BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow) {
    (void)repeats; (void)scanCode; (void)isExtended; (void)isWithAlt;
    if (isUpNow || wasDownBefore) return;
    if (key == VK_F8) {
        InterlockedExchange(&g_pendingCmd, 3);
    } else if (key == VK_OEM_6 || key == VK_NEXT) { // ']' or PageDown -> Next track
        InterlockedExchange(&g_pendingCmd, 1);
    } else if (key == VK_OEM_4 || key == VK_PRIOR) { // '[' or PageUp -> Prev track
        InterlockedExchange(&g_pendingCmd, 2);
    }
}

static void ScriptMain(void) {
    v_log("[SodaRadio] ScriptMain started (UDP 127.0.0.1:27654)");
    bool has_ped_id = p_nativeExists && p_nativeExists(HASH_PLAYER_PED_ID);
    bool has_in_veh = p_nativeExists && p_nativeExists(HASH_IS_PED_IN_ANY_VEHICLE);
    bool has_veh_using = p_nativeExists && p_nativeExists(HASH_GET_VEHICLE_PED_IS_USING);
    bool has_veh_radio = p_nativeExists && p_nativeExists(HASH_DOES_PLAYER_VEH_HAVE_RADIO);
    bool has_station = p_nativeExists && p_nativeExists(HASH_GET_PLAYER_RADIO_STATION_INDEX);

    char init_log[224];
    snprintf(init_log, sizeof(init_log),
        "[SodaRadio] natives: ped=%d in_veh=%d veh_using=%d veh_radio=%d station=%d",
        has_ped_id, has_in_veh, has_veh_using, has_veh_radio, has_station);
    v_log(init_log);

    if (!has_ped_id || !has_in_veh) {
        v_log("[SodaRadio] Required natives missing; plugin idling.");
        while (true) { p_scriptWait(1000); }
    }

    bool prev_in_veh = false;
    int prev_station = -1;
    DWORD last_heartbeat = 0;
    DWORD last_skip_ms = 0;

    while (true) {
        DWORD now = GetTickCount();

        LONG cmd = InterlockedExchange(&g_pendingCmd, 0);
        if (cmd == 3) {
            LONG next_state = (InterlockedCompareExchange(&g_enabled, 0, 1) == 1) ? 0 : 1;
            if (next_state == 0) {
                udp_send("{\"event\":\"disable\"}");
                v_notify("SodaRadio: OFF");
            } else {
                udp_send("{\"event\":\"enable\"}");
                v_notify("SodaRadio: ON");
            }
        } else if (cmd == 1 && InterlockedCompareExchange(&g_enabled, 1, 1) == 1) {
            udp_send("{\"event\":\"next_track\"}");
            v_notify("SodaRadio: Next Track");
            last_skip_ms = now;
        } else if (cmd == 2 && InterlockedCompareExchange(&g_enabled, 1, 1) == 1) {
            udp_send("{\"event\":\"prev_track\"}");
            v_notify("SodaRadio: Prev Track");
            last_skip_ms = now;
        }

        Entity128 ped = native_call0_e128(HASH_PLAYER_PED_ID);
        uint32_t in_veh_raw = 0;
        Entity128 veh_using = {0, 0};
        bool in_veh = false;
        bool veh_radio = false;
        int station = -1;

        if (ped.lo != 0 || ped.hi != 0) {
            if (has_in_veh) {
                in_veh_raw = native_call_ebbb_bool(HASH_IS_PED_IN_ANY_VEHICLE, ped, 0, 0, 0);
            }
            if (has_veh_using) {
                veh_using = native_call_eb_e128(HASH_GET_VEHICLE_PED_IS_USING, ped, 0);
            }
            in_veh = (in_veh_raw != 0) || (veh_using.lo != 0 || veh_using.hi != 0);
            if (in_veh) {
                veh_radio = has_veh_radio ? ((native_call0(HASH_DOES_PLAYER_VEH_HAVE_RADIO) & 0xFF) != 0) : true;
                if (has_station) {
                    station = (int)(native_call0(HASH_GET_PLAYER_RADIO_STATION_INDEX) & 0xFFFFFFFF);
                }
            }
        }

        bool enabled = (InterlockedCompareExchange(&g_enabled, 1, 1) == 1);
        char buf[224];

        if (in_veh && !prev_in_veh) {
            if (enabled) {
                snprintf(buf, sizeof(buf),
                    "{\"event\":\"enter_vehicle\",\"has_radio\":%d,\"station\":%d}",
                    veh_radio ? 1 : 0, station);
                udp_send(buf);
            }
            prev_station = station;
            last_skip_ms = now + 2500; // Ignore automatic radio station init after vehicle entry
            last_heartbeat = now;
        } else if (!in_veh && prev_in_veh) {
            if (enabled) {
                udp_send("{\"event\":\"exit_vehicle\"}");
            }
            prev_station = -1;
            last_heartbeat = now;
        } else if (in_veh && prev_in_veh && enabled) {
            if (has_station && station != prev_station && prev_station >= 0 && prev_station != 255 &&
                station >= 0 && station != 255 && (int)(now - last_skip_ms) > 700) {
                snprintf(buf, sizeof(buf),
                    "{\"event\":\"station_change\",\"station\":%d,\"prev\":%d}",
                    station, prev_station);
                udp_send(buf);
                last_skip_ms = now;
            }
            prev_station = station;
        }

        if (now - last_heartbeat >= 2000) {
            snprintf(buf, sizeof(buf),
                "{\"event\":\"heartbeat\",\"enabled\":%d,\"in_vehicle\":%d,\"has_radio\":%d,\"station\":%d}",
                enabled ? 1 : 0, in_veh ? 1 : 0, veh_radio ? 1 : 0, station);
            udp_send(buf);
            last_heartbeat = now;
        }

        prev_in_veh = in_veh;
        p_scriptWait(100);
    }
}

static bool bind_vicehook(void) {
    HMODULE vh = GetModuleHandleA("ViceHook.dll");
    if (!vh) return false;
    p_scriptRegister            = (fn_scriptRegister)GetProcAddress(vh, "scriptRegister");
    p_scriptUnregister          = (fn_scriptUnregister)GetProcAddress(vh, "scriptUnregister");
    p_scriptWait                = (fn_scriptWait)GetProcAddress(vh, "scriptWait");
    p_nativeInit                = (fn_nativeInit)GetProcAddress(vh, "nativeInit");
    p_nativePush64              = (fn_nativePush64)GetProcAddress(vh, "nativePush64");
    p_nativeCall                = (fn_nativeCall)GetProcAddress(vh, "nativeCall");
    p_nativeExists              = (fn_nativeExists)GetProcAddress(vh, "nativeExists");
    p_logLine                   = (fn_logLine)GetProcAddress(vh, "logLine");
    p_showNotification          = (fn_showNotification)GetProcAddress(vh, "showNotification");
    p_keyboardHandlerRegister   = (fn_keyboardHandlerRegister)GetProcAddress(vh, "keyboardHandlerRegister");
    p_keyboardHandlerUnregister = (fn_keyboardHandlerUnregister)GetProcAddress(vh, "keyboardHandlerUnregister");
    return p_scriptRegister && p_scriptUnregister && p_scriptWait && p_nativeInit && p_nativePush64 && p_nativeCall;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        if (bind_vicehook()) {
            udp_init();
            p_scriptRegister(hModule, ScriptMain);
            if (p_keyboardHandlerRegister) {
                p_keyboardHandlerRegister(OnKeyboardMessage);
            }
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        udp_send("{\"event\":\"shutdown\"}");
        if (p_keyboardHandlerUnregister) {
            p_keyboardHandlerUnregister(OnKeyboardMessage);
        }
        if (p_scriptUnregister) {
            p_scriptUnregister(hModule);
        }
        udp_close();
    }
    return TRUE;
}
