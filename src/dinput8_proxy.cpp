#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <unknwn.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>

// ============================================================================
// NBA 2K14 LAN Multiplayer Mod v2.6 (dinput8.dll proxy)
//
// Features:
//  1. Clean DirectInput8Create forwarding to System32\dinput8.dll
//  2. Skips startup Age/DOB check screens (0x0054ad80 + 0x00b57c00..0x00b57cf0)
//     & startup intro/logos (0x0054ac40 + 0x0054b494 + OpenMovie 0x005e2ab9)
//  3. Skips dead 2K MyPLAYER Account creation & underage popup/gate
//  4. Unlocks NBA 2K14 Online menu without hanging the LeBron title screen
//  5. Populates local PRIVATE_USER_ACCOUNT player_id & username
//  6. Disables dead 2K relay servers -> 100% direct P2P UDP gameplay
//  7. Hooks VCSessionCreate / VCSessionSearch / VCSessionDelete + local IP/port
//     with automatic LAN UDP broadcast discovery + optional direct host_ip
//  8. Fixes the vanilla 15 FPS online cap (0x005ba2a0) -> 60 FPS lockstep!
//  9. Native Online Blacktop Draft (v2.6):
//     - Repurposes Online -> QUICK MATCH TEAM-UP (0x0059aaf0) as LAN BLACKTOP!
//     - Opens NBA 2K14's native Blacktop selection menu (0x00f522f0): pick
//       1v1 / 2v2 / 3v3 / 4v4 / 5v5, target score, rules, and ANY players
//       from ANY teams (including custom Kuroko .ROS rosters!).
//     - Intercepts Blacktop launch (0x009dd390), syncs exact drafted roster
//       indices + rules over LAN beacon (2K14LAN4), and launches over P2P!
// 10. Custom Roster (.ROS) support in LAN Online (preserves loaded custom roster
//     instead of resetting to roster.iff in Online Quick Match / Blacktop)
// 11. Gameplay & Roster Mod Sync Check between Host & Client (verifies active
//     roster + gameplay animation/AI files; ignores visual-only .iff/.cdf mods!)
// ============================================================================

typedef HRESULT (WINAPI *DirectInput8Create_t)(
    HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID *ppvOut, LPUNKNOWN punkOuter);

typedef void (__attribute__((fastcall)) *Thiscall0_t)(void *thisPtr);
typedef uint32_t (__attribute__((fastcall)) *FieldListSetInt64_t)(
    void *fl, uint32_t key, uint32_t lo, uint32_t hi, int idx);
typedef uint32_t (__attribute__((fastcall)) *FieldListSetString_t)(
    void *fl, uint32_t key, const char *str, int idx);
typedef uint64_t (__attribute__((fastcall)) *FieldListGetInt64_t)(
    void *fl, uint32_t key, int idx);
typedef const char * (__attribute__((fastcall)) *FieldListGetString_t)(
    void *fl, uint32_t key, int idx);

#pragma pack(push, 1)
struct VCSessionInfo {
    uint64_t sessionId;       // +0x00
    uint32_t hostExternalIp;  // +0x08 (host byte order)
    uint32_t hostLocalIp;     // +0x0c (host byte order)
    uint16_t hostPort;        // +0x10 (host byte order)
    uint16_t pad1;            // +0x12
    uint32_t pad2;            // +0x14
}; // 24 bytes (0x18)

struct VCSearchResult {
    VCSessionInfo info;       // +0x00 (24 bytes)
    uint32_t openPublicSlots; // +0x18
    uint32_t openPrivateSlots;// +0x1c
    uint32_t filledPublic;    // +0x20
    uint32_t filledPrivate;   // +0x24
    uint32_t propertyCount;   // +0x28
    uint32_t pad1;            // +0x2c
    uint32_t pProperties;     // +0x30 (32-bit pointer)
    uint32_t pad2;            // +0x34
}; // 56 bytes (0x38)

struct LanBeaconPacket {
    char     magic[8];        // "2K14LAN4"
    uint8_t  type;            // 1 = QUERY, 2 = ANNOUNCE
    uint8_t  gameMode;        // 0=quickmatch, 1=bt1v1, 2=bt2v2, 3=bt3v3
    uint8_t  btScore;         // Blacktop target score (e.g. 21)
    uint8_t  btFlags;         // bit 0 = player_lock (1=on), bits 1..3 = court preset (0=street,1=street2,2=arena,3=custom)
    uint64_t sessionId;
    uint64_t hostPlayerId;
    uint32_t hostIpHostOrder;
    uint16_t hostP2PPort;
    uint16_t btCustomStadium; // custom stadium ID if court preset == 3 (e.g. 614 for s614.iff)
    uint16_t openPublicSlots;
    uint8_t  onlineFps;       // Target online lockstep FPS (default 60)
    uint8_t  btSlotsPacked;   // low nibble=homeSlot, high nibble=awaySlot
    uint32_t rosterHash;      // Deterministic hash of active loaded roster (teams/players/attributes)
    uint32_t gameplayModHash; // Hash of gameplay-affecting files (animations/AI; ignores visual .iff)
    uint16_t rosterPlayerCount;
    uint16_t rosterTeamCount;
    // v2.6 Native Blacktop Draft sync (exact roster indices, 0xFFFF = unused)
    uint8_t  draftActive;         // 1 = drafted in native Blacktop UI!
    uint8_t  draftPlayersPerSide; // 1..5 (1v1..5v5)
    uint8_t  draftFlags;          // bit 0 = makeItTakeIt, bit 1 = isFullCourt
    uint8_t  draftReserved;
    uint16_t draftHomeIdx[5];
    uint16_t draftAwayIdx[5];
    char     hostName[48];
};
#pragma pack(pop)

static_assert(sizeof(VCSessionInfo) == 0x18, "VCSessionInfo must be 0x18 bytes");
static_assert(sizeof(VCSearchResult) == 0x38, "VCSearchResult must be 0x38 bytes");

typedef uint32_t (__attribute__((fastcall)) *VCSessionCreate_t)(
    uint32_t flags, uint32_t unusedEdx,
    uint32_t publicSlots, uint32_t privateSlots,
    void *pNonce, VCSessionInfo *pSessionInfo,
    void *pOverlapped, void **pOutHandle);

typedef uint32_t (__attribute__((fastcall)) *VCSessionDelete_t)(void *sessionHandle);
typedef void * (__attribute__((fastcall)) *RankedVsCreateMode_t)(void *thisPtr);
typedef void (__attribute__((fastcall)) *LoadRoster_t)(void *thisPtr, const wchar_t *filename);
typedef uint8_t * (__cdecl *GetActiveRoster_t)();
typedef void * (__attribute__((fastcall)) *OpenMovie_t)(
    const wchar_t *filename, uint32_t edxArg, uint32_t a1, uint32_t a2);
typedef int (__attribute__((fastcall)) *OfflineBlacktopLaunch_t)(int btMode, int ctrlSlot);
typedef void (__attribute__((fastcall)) *OnlineMenuAction_t)(void *uiMgr);
typedef void (__attribute__((fastcall)) *PushScreen_t)(void *uiMgr, void *screenDesc);
typedef void * (__cdecl *GetUiManager_t)();

enum LanGameMode : uint8_t {
    MODE_QUICKMATCH = 0,
    MODE_BLACKTOP_1V1 = 1,
    MODE_BLACKTOP_2V2 = 2,
    MODE_BLACKTOP_3V3 = 3,
};

static HMODULE g_realDInput8 = nullptr;
static DirectInput8Create_t g_realDirectInput8Create = nullptr;
static FILE *g_log = nullptr;
static CRITICAL_SECTION g_logCs;
static CRITICAL_SECTION g_lanCs;

// Trampolines to original functions
static VCSessionCreate_t g_origVCSessionCreate = nullptr;
static VCSessionDelete_t g_origVCSessionDelete = nullptr;
static RankedVsCreateMode_t g_origRankedVsCreateMode = nullptr;
static LoadRoster_t g_origLoadRoster = nullptr;
static OpenMovie_t g_origOpenMovieNonNull = nullptr;
static OfflineBlacktopLaunch_t g_origOfflineBlacktopLaunch = nullptr;
static OnlineMenuAction_t g_origOnlineQuickMatch = nullptr;
static OnlineMenuAction_t g_origEnterNbaBlacktopHub = nullptr;
typedef void (__cdecl *UpdateLockedPlayer_t)();
static OnlineMenuAction_t g_origTeamSelectUpdate = nullptr;
static UpdateLockedPlayer_t g_origUpdateLockedPlayer = nullptr;
static void *g_lastOnlineUiMgr = nullptr;

struct DraftedBlacktopMatch {
    uint8_t  active;         // 1 = drafted in native Blacktop UI
    uint8_t  playersPerSide; // 1..5
    uint8_t  scoreToWin;     // 5..99
    uint8_t  makeItTakeIt;   // 0 or 1
    uint8_t  isFullCourt;    // 0 = half-court (1v1..3v3), 1 = full-court (4v4..5v5)
    uint16_t homeIdx[5];     // roster array indices (0xFFFF = unused)
    uint16_t awayIdx[5];
};

static volatile bool g_lanBlacktopDraftPending = false;
static volatile bool g_lanBlacktopClientPickMode = false;
static volatile bool g_blacktopOpenedFromOnline = false;
static volatile bool g_enteringBlacktopFromOnline = false;
static volatile bool g_forceHostOnce = false;
static bool g_patchedOnlineMenuLabel = false;
static uint8_t *g_englishBase = nullptr;
static DraftedBlacktopMatch g_localDraft = {};
static DraftedBlacktopMatch g_activeDraft = {};
static LanBeaconPacket g_pendingHostBeacon = {};
static uint32_t g_pendingHostIp = 0;

// Per-player gameplay stat block (ALL 270 non-pointer gameplay/animation/body/rating/tendency bytes
// inside NBA 2K14's 0x1E4 Player struct — covers height/weight, flags, hotzones, signature skills,
// ALL dribble/iso/crossover/spin/hesitation/shot/dunk/layup animations, wingspan/body/OVR/playstyles,
// all 43 ratings, and all 57 tendencies!).
// Synced over UDP before tip-off (single unfragmented packet) and restored on match exit.
#pragma pack(push, 1)
struct PlayerStatBlock {
    uint8_t valid;          // 1 = valid synced stats present
    uint8_t phys[8];        // +0x00c..+0x013: Height (float cm) + Weight (float lbs)
    uint8_t extra0[6];      // +0x01e..+0x023: Packed position / handedness / physical bits
    uint8_t extra1[8];      // +0x034..+0x03b: Gameplay / tendency bitfields
    uint8_t extra1b[8];     // +0x040..+0x047: Player gameplay flags
    uint8_t flags78[8];     // +0x078..+0x07f: Player bitfields (preserves +0x78 street team bits 0xC00)
    uint8_t anim1[100];     // +0x094..+0x0f7: Pos, handedness, hotzones, sig skills, ALL dribble/iso/shot/dunk/layup anims!
    uint8_t extra2[8];      // +0x140..+0x147: Gameplay bitfields
    uint8_t body[24];       // +0x158..+0x16f: Wingspan, shoulder width, body type, OVR, durability, playstyles
    uint8_t ratings[100];   // +0x180..+0x1e3: ALL 43 Attribute Ratings (+0x180..+0x1aa) + ALL 57 Tendencies (+0x1ab..+0x1e3)
}; // 271 bytes

struct LanStatsPacket {
    char magic[8];          // "2K14STS2"
    uint8_t type;           // 6 = CLIENT_STATS_EXCHANGE (Client->Host), 7 = HOST_STATS_ACK (Host->Client)
    uint8_t playersPerSide; // 1..5
    uint64_t sessionId;
    uint64_t senderPlayerId;
    PlayerStatBlock stats[5]; // For type 6: P2's Away stats; for type 7: P1's Home stats
}; // 1381 bytes (< 1472 Ethernet UDP MTU, zero fragmentation!)
#pragma pack(pop)

static_assert(sizeof(PlayerStatBlock) == 271, "PlayerStatBlock must be 271 bytes");
static_assert(sizeof(LanStatsPacket) <= 1472, "LanStatsPacket must fit in single unfragmented UDP packet");

struct PlayerStatBackup {
    uint8_t *playerPtr;
    PlayerStatBlock orig;
};

static PlayerStatBlock  g_syncedHomeStats[5] = {};
static PlayerStatBlock  g_syncedAwayStats[5] = {};
static PlayerStatBackup g_statBackups[10] = {};
static int              g_statBackupCount = 0;

// Exact NBA 2K14 Roster Player pools (5 contiguous arrays, stride = 0x1E4 = 484 bytes; verified at 0x005f5a50 & 0x005f76ec)
static const size_t kPlayerPoolCountOffs[5] = { 0x18, 0x24, 0x30, 0x3c, 0x48 };
static const size_t kPlayerPoolPtrOffs[5]   = { 0x1c, 0x28, 0x34, 0x40, 0x4c };
static const size_t kPlayerStructStride     = 0x1E4;

static uint16_t EncodeRosterPlayer(uint8_t *roster, uint8_t *playerPtr) {
    if (!roster || !playerPtr) return 0xFFFF;
    uintptr_t pv = (uintptr_t)playerPtr;
    for (int pool = 0; pool < 5; pool++) {
        int cnt = *(int *)(roster + kPlayerPoolCountOffs[pool]);
        uint8_t *base = *(uint8_t **)(roster + kPlayerPoolPtrOffs[pool]);
        if (!base || cnt <= 0 || cnt > 8191) continue;
        uintptr_t b = (uintptr_t)base;
        uintptr_t e = b + (uintptr_t)cnt * kPlayerStructStride;
        if (pv >= b && pv < e && ((pv - b) % kPlayerStructStride) == 0) {
            uint32_t idx = (uint32_t)((pv - b) / kPlayerStructStride);
            return (uint16_t)(((uint32_t)pool << 13) | (idx & 0x1FFFu));
        }
    }
    return 0xFFFF;
}

static uint8_t *DecodeRosterPlayer(uint8_t *roster, uint16_t code) {
    if (!roster || code == 0xFFFF) return nullptr;
    int pool = (int)(code >> 13);
    int idx  = (int)(code & 0x1FFFu);
    if (pool < 0 || pool >= 5) return nullptr;
    int cnt = *(int *)(roster + kPlayerPoolCountOffs[pool]);
    uint8_t *base = *(uint8_t **)(roster + kPlayerPoolPtrOffs[pool]);
    if (!base || idx < 0 || idx >= cnt) return nullptr;
    return base + (size_t)idx * kPlayerStructStride;
}

// LAN Config (configured locally)
static char     g_role[16] = "auto";      // auto | host | client
static char     g_hostIpStr[64] = "";     // optional direct host IP
static char     g_localIpStr[64] = "";    // optional local IP override
static char     g_playerName[48] = "";
static uint64_t g_playerId = 0;
static uint32_t g_localIpHostOrder = 0x7F000001; // 127.0.0.1 fallback
static uint16_t g_p2pPort = 12311;
static uint16_t g_discoveryPort = 12312;
static int      g_localSlotIndex = 0;
static SOCKET   g_slotSock = INVALID_SOCKET;

enum BlacktopCourtPreset : uint8_t {
    COURT_STREET = 0,         // Default outdoor Blacktop streetball court (streetHome->stadium)
    COURT_STREET_ALT = 1,     // Alternate Blacktop court (streetAway->stadium)
    COURT_NBA_ARENA = 2,      // Keep selected NBA Home team's indoor arena
    COURT_CUSTOM_ID = 3,      // Lookup stadium ID via FindStadiumById (e.g. 70 = s070.iff)
};

enum BlacktopSlotSpecial : uint8_t {
    SLOT_STAR1 = 13,  // Team's #1 featured star (Team+0x15c, shown on Team Select!)
    SLOT_STAR2 = 14,  // Team's #2 featured star (Team+0x160)
    SLOT_STAR3 = 15,  // Team's #3 featured star (Team+0x164)
};

// Configured gameplay & QoL settings
static int      g_cfgOnlineFps = 60;
static uint8_t  g_cfgMode = MODE_QUICKMATCH;
static uint8_t  g_cfgBtScore = 21;
static uint8_t  g_cfgBtCourtPreset = COURT_STREET;
static uint16_t g_cfgBtCustomStadium = 0;
static uint8_t  g_cfgBtPlayerLock = 1; // 1 = force Player Lock on all Blacktop modes (1v1..5v5), 0 = disabled (free switch)
static int      g_cfgBtCameraId = 6;   // -1 = game default, 6 = behind-player Blacktop, 20 = Player Lock, 5 = 2K, 7 = Turbo, 2 = Broadcast
static int      g_liveBtCameraId = 6;  // live runtime camera ID (updated by F7/F8 hotkey)
static uint8_t  g_cfgBtHomeSlot = SLOT_STAR1; // star, star2, star3, pg, sg, sf, pf, c, or 0..11
static uint8_t  g_cfgBtAwaySlot = SLOT_STAR1;
static volatile bool g_inOnlineBlacktopMatch = false;
static uint8_t  g_cfgSkipIntro = 1;        // 1 = skip 2K/NBA copyright splash & boot_movie.mov
static uint8_t  g_cfgSkipAgeCheck = 1;     // 1 = skip startup birthdate / age verification screen
static uint8_t  g_cfgKeepCustomRoster = 1; // 1 = keep loaded custom .ROS roster in Online Quick Match/Blacktop
static uint8_t  g_cfgCheckModSync = 1;     // 1 = check roster & gameplay-affecting mod hashes between Host & Client
static uint8_t  g_cfgStrictModSync = 1;    // 1 = block joining Host if roster or gameplay mods mismatch
static uint8_t  g_cfgSyncPlayerStats = 1;  // 1 = sync each player's own RAM character stats over UDP & restore after match!

// Cached gameplay-affecting files hash (computed once on startup; ignores visual-only .iff/.cdf mods)
static volatile uint32_t g_gameplayModHash = 0;
static DWORD g_lastMismatchPopupTick = 0;

// Active session gameplay settings (synced from Host -> Client on LAN join!)
static volatile int      g_activeOnlineFps = 60;
static volatile uint8_t  g_activeMode = MODE_QUICKMATCH;
static volatile uint8_t  g_activeBtScore = 21;
static volatile uint8_t  g_activeBtCourtPreset = COURT_STREET;
static volatile uint16_t g_activeBtCustomStadium = 0;
static volatile uint8_t  g_activeBtPlayerLock = 1;
static volatile uint8_t  g_activeBtHomeSlot = 2;
static volatile uint8_t  g_activeBtAwaySlot = 2;

// Active LAN hosting state
static volatile bool g_hostingActive = false;
static LanBeaconPacket g_hostBeacon = {};

// Cached LAN host discovered passively
static bool g_hasCachedHost = false;
static DWORD g_cachedHostTick = 0;
static LanBeaconPacket g_cachedHost = {};
static uint32_t g_cachedHostRealIp = 0;

static void Log(const char *fmt, ...) {
    EnterCriticalSection(&g_logCs);
    if (!g_log) {
        g_log = fopen("nba2k14_lan.log", "a");
    }
    if (g_log) {
        DWORD ticks = GetTickCount();
        fprintf(g_log, "[%08lu] ", (unsigned long)ticks);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fprintf(g_log, "\n");
        fflush(g_log);
    }
    LeaveCriticalSection(&g_logCs);
}

static void FormatIpHostOrder(uint32_t ip, char *buf, size_t len) {
    snprintf(buf, len, "%u.%u.%u.%u",
        (ip >> 24) & 0xFF, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
}

static bool ParseIpHostOrder(const char *str, uint32_t *outIp) {
    if (!str || !str[0]) return false;
    unsigned long addr = inet_addr(str);
    if (addr == INADDR_NONE) return false;
    *outIp = ntohl(addr);
    return true;
}

static uint32_t DetectLocalLanIpHostOrder() {
    // UDP connect trick: asks OS routing table which local LAN IP reaches external networks
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in dst = {};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(53);
        dst.sin_addr.s_addr = inet_addr("192.168.1.1");
        if (connect(s, (sockaddr *)&dst, sizeof(dst)) == 0) {
            sockaddr_in local = {};
            int len = sizeof(local);
            if (getsockname(s, (sockaddr *)&local, &len) == 0) {
                uint32_t ip = ntohl(local.sin_addr.s_addr);
                if (ip != 0 && (ip >> 24) != 127) {
                    closesocket(s);
                    return ip;
                }
            }
        }
        // Try public DNS IP in case subnet isn't 192.168.x.x
        dst.sin_addr.s_addr = inet_addr("8.8.8.8");
        if (connect(s, (sockaddr *)&dst, sizeof(dst)) == 0) {
            sockaddr_in local = {};
            int len = sizeof(local);
            if (getsockname(s, (sockaddr *)&local, &len) == 0) {
                uint32_t ip = ntohl(local.sin_addr.s_addr);
                if (ip != 0 && (ip >> 24) != 127) {
                    closesocket(s);
                    return ip;
                }
            }
        }
        closesocket(s);
    }
    // Fallback to gethostbyname
    char host[256] = {};
    if (gethostname(host, sizeof(host) - 1) == 0) {
        hostent *he = gethostbyname(host);
        if (he && he->h_addr_list) {
            for (int i = 0; he->h_addr_list[i]; i++) {
                uint32_t ip = ntohl(*(uint32_t *)he->h_addr_list[i]);
                if (ip != 0 && (ip >> 24) != 127) {
                    return ip;
                }
            }
        }
    }
    return 0x7F000001; // 127.0.0.1
}

static uint64_t HashString64(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) {
        h ^= (uint8_t)*s;
        h *= 1099511628211ULL;
    }
    return h;
}

static uint8_t ParseGameModeStr(const char *s) {
    if (!s) return MODE_QUICKMATCH;
    if (_stricmp(s, "blacktop_1v1") == 0 || _stricmp(s, "1v1") == 0 || _stricmp(s, "blacktop") == 0)
        return MODE_BLACKTOP_1V1;
    if (_stricmp(s, "blacktop_2v2") == 0 || _stricmp(s, "2v2") == 0)
        return MODE_BLACKTOP_2V2;
    if (_stricmp(s, "blacktop_3v3") == 0 || _stricmp(s, "3v3") == 0)
        return MODE_BLACKTOP_3V3;
    return MODE_QUICKMATCH;
}

static const char *GameModeName(uint8_t m) {
    switch (m) {
        case MODE_BLACKTOP_1V1: return "blacktop_1v1";
        case MODE_BLACKTOP_2V2: return "blacktop_2v2";
        case MODE_BLACKTOP_3V3: return "blacktop_3v3";
        default: return "quickmatch";
    }
}

static uint8_t ParseSlotStr(const char *s, uint8_t defVal) {
    if (!s || !s[0]) return defVal;
    if (_stricmp(s, "star") == 0 || _stricmp(s, "star1") == 0 || _stricmp(s, "best") == 0 || _stricmp(s, "ace") == 0)
        return SLOT_STAR1;
    if (_stricmp(s, "star2") == 0) return SLOT_STAR2;
    if (_stricmp(s, "star3") == 0) return SLOT_STAR3;
    if (_stricmp(s, "pg") == 0) return 0;
    if (_stricmp(s, "sg") == 0) return 1;
    if (_stricmp(s, "sf") == 0) return 2;
    if (_stricmp(s, "pf") == 0) return 3;
    if (_stricmp(s, "c") == 0)  return 4;
    int v = atoi(s);
    if (v < 0) v = 0;
    if (v > 11) v = 11;
    return (uint8_t)v;
}

static uint8_t *PickBlacktopPlayer(uint8_t *origTeam, int origCount, int slotSpec, int *outResolvedIdx) {
    if (!origTeam || origCount < 1) {
        if (outResolvedIdx) *outResolvedIdx = -1;
        return nullptr;
    }
    uint8_t **roster = (uint8_t **)origTeam;
    if (slotSpec == SLOT_STAR1 || slotSpec == SLOT_STAR2 || slotSpec == SLOT_STAR3) {
        size_t off = (slotSpec == SLOT_STAR1) ? 0x15c : ((slotSpec == SLOT_STAR2) ? 0x160 : 0x164);
        uint8_t *starPtr = *(uint8_t **)(origTeam + off);
        if (starPtr != nullptr) {
            for (int j = 0; j < origCount && j < 20; j++) {
                if (roster[j] == starPtr) {
                    if (outResolvedIdx) *outResolvedIdx = j;
                    return starPtr;
                }
            }
        }
        // Fallback to star1 if star2/star3 unset, else slot 0
        uint8_t *fallbackStar = *(uint8_t **)(origTeam + 0x15c);
        if (fallbackStar != nullptr) {
            for (int j = 0; j < origCount && j < 20; j++) {
                if (roster[j] == fallbackStar) {
                    if (outResolvedIdx) *outResolvedIdx = j;
                    return fallbackStar;
                }
            }
        }
        if (outResolvedIdx) *outResolvedIdx = 0;
        return roster[0];
    }
    int idx = slotSpec % origCount;
    if (outResolvedIdx) *outResolvedIdx = idx;
    return roster[idx];
}

static void LoadConfig() {
    const char *iniPath = ".\\nba2k14_lan.ini";
    // Create default INI if it does not exist
    if (GetFileAttributesA(iniPath) == INVALID_FILE_ATTRIBUTES) {
        FILE *f = fopen(iniPath, "w");
        if (f) {
            fprintf(f,
                "[LAN]\n"
                "; auto = search LAN for host first (~1.5s), become host if none found\n"
                "; host = immediately host a LAN match when clicking Quick Match\n"
                "; client = search LAN/host_ip for a host (waits up to 4s)\n"
                "role=auto\n"
                "\n"
                "; Online gameplay FPS target (default 60; fixes vanilla 15 FPS lock!)\n"
                "online_fps=60\n"
                "\n"
                "; Match mode when clicking Quick Match (Host setting is synced to Client!):\n"
                ";   quickmatch   = Standard 5v5 NBA match\n"
                ";   blacktop_1v1 = 1v1 Half-Court Blacktop\n"
                ";   blacktop_2v2 = 2v2 Half-Court Blacktop\n"
                ";   blacktop_3v3 = 3v3 Half-Court Blacktop\n"
                "mode=quickmatch\n"
                "\n"
                "; Blacktop options (when mode=blacktop_1v1 / 2v2 / 3v3):\n"
                "blacktop_score=21\n"
                "; Court: outdoor / street (default streetball court), street2 (alt blacktop court),\n"
                ";        arena / indoor (NBA arena), or a stadium ID number (e.g. 70 for s070.iff, 551..562)\n"
                "blacktop_court=outdoor\n"
                "; Lock each player's controller to their Blacktop player (1 = enables Player Lock camera in Options->Camera)\n"
                "blacktop_player_lock=1\n"
                "; Which player to pick from each selected team in 1v1:\n"
                ";   star = team's #1 featured star (the player shown on Team Select!), star2, star3\n"
                ";   pg, sg, sf, pf, c, or 0..11 = exact roster slot\n"
                "blacktop_home_slot=star\n"
                "blacktop_away_slot=star\n"
                "\n"
                "; QoL & Custom Roster / Mod Support:\n"
                "; Skip startup 2K/NBA intro logos & boot_movie.mov (1=skip, 0=vanilla)\n"
                "skip_intro=1\n"
                "; Skip startup birthdate / age check screen (1=skip, 0=vanilla)\n"
                "skip_age_check=1\n"
                "; Keep custom .ROS roster loaded in Options->Load/Save when entering Online (1=keep, 0=reset to roster.iff)\n"
                "keep_custom_roster=1\n"
                "; Verify Host & Client share the same roster & gameplay-affecting files (animations/AI; ignores visual .iff mods!)\n"
                "check_mod_sync=1\n"
                "; If 1, refuse to join a Host with a mismatched roster/gameplay mod and show a warning popup (0 = log warning only)\n"
                "strict_mod_sync=1\n"
                "\n"
                "; Optional: direct IP of Host machine (for VPN/ZeroTier/Radmin or blocked broadcasts)\n"
                "host_ip=\n"
                "\n"
                "; Optional: override your advertised local IP (leave blank for auto-detect)\n"
                "local_ip=\n"
                "\n"
                "; Player name (leave blank to use PC hostname)\n"
                "player_name=\n"
                "\n"
                "; Unique non-zero 64-bit player ID (0 = auto-generate per PC)\n"
                "player_id=0\n"
                "\n"
                "; UDP port for NBA 2K14 P2P gameplay (auto-offset when running 2 copies on 1 PC)\n"
                "p2p_port=12311\n"
                "\n"
                "; UDP port for LAN host discovery beacons (must match on both PCs)\n"
                "discovery_port=12312\n");
            fclose(f);
            Log("Created default nba2k14_lan.ini");
        }
    }

    GetPrivateProfileStringA("LAN", "role", "auto", g_role, sizeof(g_role), iniPath);
    GetPrivateProfileStringA("LAN", "host_ip", "", g_hostIpStr, sizeof(g_hostIpStr), iniPath);
    GetPrivateProfileStringA("LAN", "local_ip", "", g_localIpStr, sizeof(g_localIpStr), iniPath);
    GetPrivateProfileStringA("LAN", "player_name", "", g_playerName, sizeof(g_playerName), iniPath);
    char idBuf[64] = {};
    GetPrivateProfileStringA("LAN", "player_id", "0", idBuf, sizeof(idBuf), iniPath);
    g_playerId = strtoull(idBuf, nullptr, 0);
    g_p2pPort = (uint16_t)GetPrivateProfileIntA("LAN", "p2p_port", 12311, iniPath);
    g_discoveryPort = (uint16_t)GetPrivateProfileIntA("LAN", "discovery_port", 12312, iniPath);

    g_cfgOnlineFps = (int)GetPrivateProfileIntA("LAN", "online_fps", 60, iniPath);
    if (g_cfgOnlineFps < 30) g_cfgOnlineFps = 30;
    if (g_cfgOnlineFps > 120) g_cfgOnlineFps = 120;

    char modeBuf[32] = {};
    GetPrivateProfileStringA("LAN", "mode", "quickmatch", modeBuf, sizeof(modeBuf), iniPath);
    g_cfgMode = ParseGameModeStr(modeBuf);

    int btScore = (int)GetPrivateProfileIntA("LAN", "blacktop_score", 21, iniPath);
    if (btScore < 5) btScore = 5;
    if (btScore > 99) btScore = 99;
    g_cfgBtScore = (uint8_t)btScore;

    char courtBuf[32] = {};
    GetPrivateProfileStringA("LAN", "blacktop_court", "outdoor", courtBuf, sizeof(courtBuf), iniPath);
    if (_stricmp(courtBuf, "outdoor") == 0 || _stricmp(courtBuf, "street") == 0 ||
        _stricmp(courtBuf, "blacktop") == 0 || _stricmp(courtBuf, "default") == 0 || courtBuf[0] == '\0') {
        g_cfgBtCourtPreset = COURT_STREET;
        g_cfgBtCustomStadium = 0;
    } else if (_stricmp(courtBuf, "street2") == 0 || _stricmp(courtBuf, "alt") == 0) {
        g_cfgBtCourtPreset = COURT_STREET_ALT;
        g_cfgBtCustomStadium = 0;
    } else if (_stricmp(courtBuf, "arena") == 0 || _stricmp(courtBuf, "indoor") == 0 || _stricmp(courtBuf, "nba") == 0) {
        g_cfgBtCourtPreset = COURT_NBA_ARENA;
        g_cfgBtCustomStadium = 0;
    } else {
        int sid = atoi(courtBuf);
        if (sid > 0 && sid < 65535) {
            g_cfgBtCourtPreset = COURT_CUSTOM_ID;
            g_cfgBtCustomStadium = (uint16_t)sid;
        } else {
            g_cfgBtCourtPreset = COURT_STREET;
            g_cfgBtCustomStadium = 0;
        }
    }

    g_cfgBtPlayerLock = (uint8_t)(GetPrivateProfileIntA("LAN", "blacktop_player_lock", 1, iniPath) != 0 ? 1 : 0);

    char camBuf[32] = {};
    GetPrivateProfileStringA("LAN", "blacktop_camera", "behind", camBuf, sizeof(camBuf), iniPath);
    if (_stricmp(camBuf, "behind") == 0 || _stricmp(camBuf, "bt_lock") == 0 ||
        _stricmp(camBuf, "drive") == 0 || _stricmp(camBuf, "high") == 0) {
        g_cfgBtCameraId = 6;  // cam 6: Half-Court Blacktop behind-the-player camera (HalfCourt[2])!
    } else if (_stricmp(camBuf, "street_alt") == 0) {
        g_cfgBtCameraId = 18; // cam 18: Half-Court alternate camera (HalfCourt[1])
    } else if (_stricmp(camBuf, "player_lock") == 0 || _stricmp(camBuf, "playerlock") == 0 ||
               _stricmp(camBuf, "plock") == 0 || _stricmp(camBuf, "mycareer") == 0) {
        g_cfgBtCameraId = 20; // cam 20 (0x14): native Online Player Lock camera (OnlinePLock[0])!
    } else if (_stricmp(camBuf, "2k") == 0) {
        g_cfgBtCameraId = 5;  // cam 5: classic 2K camera
    } else if (_stricmp(camBuf, "turbo") == 0) {
        g_cfgBtCameraId = 7;  // cam 7: Turbo camera
    } else if (_stricmp(camBuf, "broadcast") == 0) {
        g_cfgBtCameraId = 2;  // cam 2: Broadcast camera
    } else if (_stricmp(camBuf, "default") == 0 || _stricmp(camBuf, "none") == 0 ||
               _stricmp(camBuf, "off") == 0 || _stricmp(camBuf, "0") == 0 || camBuf[0] == '\0') {
        g_cfgBtCameraId = -1; // use game's saved camera setting
    } else {
        int cid = atoi(camBuf);
        g_cfgBtCameraId = (cid >= 1 && cid <= 25) ? cid : -1;
    }
    g_liveBtCameraId = g_cfgBtCameraId;

    char slotBuf[32] = {};
    GetPrivateProfileStringA("LAN", "blacktop_home_slot", "star", slotBuf, sizeof(slotBuf), iniPath);
    g_cfgBtHomeSlot = ParseSlotStr(slotBuf, SLOT_STAR1);
    GetPrivateProfileStringA("LAN", "blacktop_away_slot", "star", slotBuf, sizeof(slotBuf), iniPath);
    g_cfgBtAwaySlot = ParseSlotStr(slotBuf, SLOT_STAR1);

    g_cfgSkipIntro = (uint8_t)(GetPrivateProfileIntA("LAN", "skip_intro", 1, iniPath) != 0 ? 1 : 0);
    g_cfgSkipAgeCheck = (uint8_t)(GetPrivateProfileIntA("LAN", "skip_age_check", 1, iniPath) != 0 ? 1 : 0);
    g_cfgKeepCustomRoster = (uint8_t)(GetPrivateProfileIntA("LAN", "keep_custom_roster", 1, iniPath) != 0 ? 1 : 0);
    g_cfgCheckModSync = (uint8_t)(GetPrivateProfileIntA("LAN", "check_mod_sync", 1, iniPath) != 0 ? 1 : 0);
    g_cfgStrictModSync = (uint8_t)(GetPrivateProfileIntA("LAN", "strict_mod_sync", 1, iniPath) != 0 ? 1 : 0);
    g_cfgSyncPlayerStats = (uint8_t)(GetPrivateProfileIntA("LAN", "sync_player_stats", 1, iniPath) != 0 ? 1 : 0);

    g_activeOnlineFps = g_cfgOnlineFps;
    g_activeMode = g_cfgMode;
    g_activeBtScore = g_cfgBtScore;
    g_activeBtCourtPreset = g_cfgBtCourtPreset;
    g_activeBtCustomStadium = g_cfgBtCustomStadium;
    g_activeBtPlayerLock = g_cfgBtPlayerLock;
    g_activeBtHomeSlot = g_cfgBtHomeSlot;
    g_activeBtAwaySlot = g_cfgBtAwaySlot;

    WSADATA wsa = {};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    // Claim a per-machine instance slot via an exclusive localhost UDP socket (12320 + slot)
    // Works across separate Wine prefixes / Bottles bwrap sandboxes AND Windows!
    for (int slot = 0; slot < 8; slot++) {
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s != INVALID_SOCKET) {
            sockaddr_in sa = {};
            sa.sin_family = AF_INET;
            sa.sin_addr.s_addr = htonl(0x7F000001);
            sa.sin_port = htons((uint16_t)(12320 + slot));
            if (bind(s, (sockaddr *)&sa, sizeof(sa)) == 0) {
                g_localSlotIndex = slot;
                g_slotSock = s; // keep bound for lifetime of process
                break;
            }
            closesocket(s);
        }
    }
    if (g_localSlotIndex > 0) {
        uint16_t candidate = (uint16_t)(g_p2pPort + g_localSlotIndex);
        if (candidate == g_discoveryPort) candidate++;
        g_p2pPort = candidate;
    }

    if (!ParseIpHostOrder(g_localIpStr, &g_localIpHostOrder)) {
        g_localIpHostOrder = DetectLocalLanIpHostOrder();
    }

    if (g_playerName[0] == '\0') {
        DWORD sz = sizeof(g_playerName) - 8;
        if (!GetComputerNameA(g_playerName, &sz) || g_playerName[0] == '\0') {
            snprintf(g_playerName, sizeof(g_playerName), "Player_%u", (unsigned)(g_localIpHostOrder & 0xFF));
        }
        if (g_localSlotIndex > 0) {
            char suffix[16];
            snprintf(suffix, sizeof(suffix), "_P%d", g_localSlotIndex + 1);
            strncat(g_playerName, suffix, sizeof(g_playerName) - strlen(g_playerName) - 1);
        }
    }

    if (g_playerId == 0) {
        char seed[128] = {};
        snprintf(seed, sizeof(seed), "%s_%08x_%u_%lu_%lu",
            g_playerName, g_localIpHostOrder, (unsigned)g_p2pPort,
            (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
        g_playerId = HashString64(seed) & 0x0000FFFFFFFFFFFFULL;
        if (g_playerId == 0) g_playerId = 10001 + g_localSlotIndex;
    }

    char ipStr[32];
    FormatIpHostOrder(g_localIpHostOrder, ipStr, sizeof(ipStr));
    Log("Config: slot=%d role=%s mode=%s fps=%d bt_score=%u bt_court=%u(%u) bt_plock=%u bt_cam=%d bt_slots=%u/%u skip_intro=%u skip_age=%u custom_ros=%u mod_sync=%u(strict=%u) local_ip=%s host_ip='%s' name='%s' player_id=%llu p2p_port=%u disc_port=%u",
        g_localSlotIndex, g_role, GameModeName(g_cfgMode), g_cfgOnlineFps,
        (unsigned)g_cfgBtScore, (unsigned)g_cfgBtCourtPreset, (unsigned)g_cfgBtCustomStadium,
        (unsigned)g_cfgBtPlayerLock, g_cfgBtCameraId,
        (unsigned)g_cfgBtHomeSlot, (unsigned)g_cfgBtAwaySlot,
        (unsigned)g_cfgSkipIntro, (unsigned)g_cfgSkipAgeCheck, (unsigned)g_cfgKeepCustomRoster,
        (unsigned)g_cfgCheckModSync, (unsigned)g_cfgStrictModSync,
        ipStr, g_hostIpStr, g_playerName, (unsigned long long)g_playerId,
        (unsigned)g_p2pPort, (unsigned)g_discoveryPort);
}

// ============================================================================
// Gameplay Mod & Active Roster Sync Hashing (ignores visual-only .iff/.cdf!)
// ============================================================================
static inline uint32_t Fnv1aUpdate(uint32_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static inline uint32_t Fnv1aU32(uint32_t h, uint32_t v) {
    return Fnv1aUpdate(h, &v, sizeof(v));
}

// Hashes ONLY gameplay-affecting files (animations & AI logic).
// Visual-only mods (cyberfaces png*.iff, jerseys u*.iff, courts f*/s*.iff,
// balls, portraits, logos, shoes, shaders) are intentionally excluded!
static uint32_t ComputeGameplayModHash() {
    static const char *kGameplayFiles[] = {
        "nba_animations.iff",
        "siganims_generic.iff",
        "aistreet.bin",
        "aostreet.bin",
        "asstreet.bin",
        "coaches.bin",
    };

    uint32_t totalHash = 2166136261u;
    uint8_t *buf = (uint8_t *)HeapAlloc(GetProcessHeap(), 0, 65536);
    if (!buf) return 0;

    char summary[512] = {};
    size_t sumLen = 0;

    for (size_t i = 0; i < sizeof(kGameplayFiles) / sizeof(kGameplayFiles[0]); i++) {
        const char *fname = kGameplayFiles[i];
        totalHash = Fnv1aUpdate(totalHash, fname, strlen(fname));

        FILE *f = fopen(fname, "rb");
        if (!f) {
            totalHash = Fnv1aU32(totalHash, 0);
            sumLen += (size_t)snprintf(summary + sumLen, sizeof(summary) - sumLen,
                "%s%s=MISSING", (i ? ", " : ""), fname);
            continue;
        }
        uint32_t fHash = 2166136261u;
        uint32_t fSize = 0;
        size_t n = 0;
        while ((n = fread(buf, 1, 65536, f)) > 0) {
            fHash = Fnv1aUpdate(fHash, buf, n);
            fSize += (uint32_t)n;
        }
        fclose(f);

        totalHash = Fnv1aU32(totalHash, fSize);
        totalHash = Fnv1aU32(totalHash, fHash);
        if (sumLen < sizeof(summary) - 64) {
            sumLen += (size_t)snprintf(summary + sumLen, sizeof(summary) - sumLen,
                "%s%s=%uB:%08x", (i ? ", " : ""), fname, (unsigned)fSize, (unsigned)fHash);
        }
    }

    HeapFree(GetProcessHeap(), 0, buf);
    Log("[ModCheck] Gameplay mod hash = 0x%08x (%s)", (unsigned)totalHash, summary);
    return totalHash;
}

// Hashes the currently active loaded roster in RAM (GetActiveRoster @ 0x00a09d00)
// in a 100% deterministic, heap/ASLR-independent way:
//  - Team count, player count, stadium count
//  - Every non-scratch team's teamId, roster size, and ordered player indices/IDs
//  - Every player's 0x90-byte gameplay/attribute record with pointer fields normalized
//    and transient Blacktop scratch fields (+0x14 Team*, +0x78 street jersey flags) skipped.
static uint32_t ComputeActiveRosterHash(uint16_t *outPlayers, uint16_t *outTeams) {
    if (outPlayers) *outPlayers = 0;
    if (outTeams) *outTeams = 0;

    auto GetActiveRoster = (GetActiveRoster_t)0x00a09d00;
    uint8_t *roster = GetActiveRoster();
    if (!roster || IsBadReadPtr(roster, 0x140)) {
        return 0;
    }

    int teamCount = *(int *)(roster + 0x6c);
    uint8_t *teams = *(uint8_t **)(roster + 0x70);
    int playerCount = *(int *)(roster + 0xc0);
    uint8_t *players = *(uint8_t **)(roster + 0xc4);
    int stadiumCount = *(int *)(roster + 0x12c);

    if (teamCount <= 0 || teamCount > 1024 || playerCount <= 0 || playerCount > 16384 ||
        !teams || !players ||
        IsBadReadPtr(teams, (size_t)teamCount * 0x2f8) ||
        IsBadReadPtr(players, (size_t)playerCount * 0x90))
    {
        return 0;
    }

    if (outPlayers) *outPlayers = (uint16_t)playerCount;
    if (outTeams) *outTeams = (uint16_t)teamCount;

    uintptr_t rosterBase = (uintptr_t)roster;
    uintptr_t rosterEnd  = rosterBase + 0x28C800u;
    uintptr_t teamsBase  = (uintptr_t)teams;
    uintptr_t teamsEnd   = teamsBase + (uintptr_t)teamCount * 0x2f8u;
    uintptr_t playersBase = (uintptr_t)players;
    uintptr_t playersEnd  = playersBase + (uintptr_t)playerCount * 0x90u;

    uint32_t h = 2166136261u;
    h = Fnv1aU32(h, (uint32_t)teamCount);
    h = Fnv1aU32(h, (uint32_t)playerCount);
    h = Fnv1aU32(h, (uint32_t)stadiumCount);

    // 1. Hash team composition (teamId, count, ordered player indices & IDs)
    for (int t = 0; t < teamCount; t++) {
        uint8_t *tm = teams + (size_t)t * 0x2f8;
        uint16_t teamId = *(uint16_t *)(tm + 0x74);
        // Skip Blacktop transient scratch teams (0x25a / 0x25b) which change each match
        if (teamId == 0x25a || teamId == 0x25b) continue;

        uint8_t rSize = tm[0x7d];
        h = Fnv1aU32(h, ((uint32_t)teamId << 8) | (uint32_t)rSize);

        int nSlots = (rSize > 15) ? 15 : (int)rSize;
        for (int s = 0; s < nSlots; s++) {
            uint8_t *p = ((uint8_t **)tm)[s];
            uintptr_t pv = (uintptr_t)p;
            if (pv >= playersBase && pv < playersEnd && ((pv - playersBase) % 0x90u) == 0) {
                uint32_t pIdx = (uint32_t)((pv - playersBase) / 0x90u);
                uint32_t pId = (*(uint32_t *)(p + 0x7c) >> 8) & 0x1fffu;
                h = Fnv1aU32(h, (pIdx << 16) | pId);
            } else {
                h = Fnv1aU32(h, 0xFFFFFFFFu);
            }
        }
    }

    // 2. Hash every player's 0x90-byte record (normalizing any intra-arena pointers,
    //    skipping +0x14 Team* and +0x78 transient street flags)
    for (int i = 0; i < playerCount; i++) {
        const uint32_t *words = (const uint32_t *)(players + (size_t)i * 0x90);
        for (int wIdx = 0; wIdx < (0x90 / 4); wIdx++) {
            int byteOff = wIdx * 4;
            if (byteOff == 0x14 || byteOff == 0x78) continue;
            uint32_t w = words[wIdx];
            if (w >= rosterBase && w < rosterEnd) {
                w = (uint32_t)(w - rosterBase) ^ 0xA5000000u;
            } else if (w >= teamsBase && w < teamsEnd) {
                w = (uint32_t)(w - teamsBase) ^ 0xA6000000u;
            } else if (w >= playersBase && w < playersEnd) {
                w = (uint32_t)(w - playersBase) ^ 0xA7000000u;
            }
            h = Fnv1aU32(h, w);
        }
    }

    return h;
}

struct MismatchPopupArgs {
    char text[768];
};

static DWORD WINAPI MismatchPopupThread(LPVOID param) {
    MismatchPopupArgs *args = (MismatchPopupArgs *)param;
    if (args) {
        MessageBoxA(nullptr, args->text, "NBA 2K14 LAN Mod - Roster / Mod Mismatch",
            MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
        HeapFree(GetProcessHeap(), 0, args);
    }
    return 0;
}

static void ShowMismatchPopupAsync(const char *msg) {
    DWORD now = GetTickCount();
    if (g_lastMismatchPopupTick != 0 && (now - g_lastMismatchPopupTick) < 15000) {
        return; // rate limit popup to once per 15s
    }
    g_lastMismatchPopupTick = now;
    MismatchPopupArgs *args = (MismatchPopupArgs *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(MismatchPopupArgs));
    if (!args) return;
    strncpy(args->text, msg, sizeof(args->text) - 1);
    HANDLE h = CreateThread(nullptr, 0, MismatchPopupThread, args, 0, nullptr);
    if (h) CloseHandle(h);
    else HeapFree(GetProcessHeap(), 0, args);
}

// ============================================================================
// DirectInput8 Proxy
// ============================================================================
static bool LoadRealDInput8() {
    if (g_realDirectInput8Create) return true;
    char sysDir[MAX_PATH] = {};
    GetSystemDirectoryA(sysDir, MAX_PATH);
    char dllPath[MAX_PATH] = {};
    snprintf(dllPath, MAX_PATH, "%s\\dinput8.dll", sysDir);
    g_realDInput8 = LoadLibraryA(dllPath);
    if (!g_realDInput8) {
        Log("ERROR: Failed to load real dinput8.dll from %s (err=%lu)", dllPath, GetLastError());
        return false;
    }
    g_realDirectInput8Create = (DirectInput8Create_t)GetProcAddress(g_realDInput8, "DirectInput8Create");
    if (!g_realDirectInput8Create) {
        Log("ERROR: DirectInput8Create not found in real dinput8.dll");
        return false;
    }
    Log("Loaded real dinput8.dll from %s", dllPath);
    return true;
}

extern "C" HRESULT WINAPI ProxyDirectInput8Create(
    HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID *ppvOut, LPUNKNOWN punkOuter)
{
    if (!LoadRealDInput8()) {
        return E_FAIL;
    }
    return g_realDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
}

// ============================================================================
// Memory & Trampoline Helpers
// ============================================================================
static bool WriteMem(uintptr_t addr, const void *data, size_t len) {
    DWORD oldProt = 0;
    if (!VirtualProtect((LPVOID)addr, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        Log("ERROR: VirtualProtect failed at 0x%08x (err=%lu)", (unsigned)addr, GetLastError());
        return false;
    }
    memcpy((void *)addr, data, len);
    DWORD tmp = 0;
    VirtualProtect((LPVOID)addr, len, oldProt, &tmp);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)addr, len);
    return true;
}

static bool WriteJmpHook(uintptr_t targetAddr, void *detourFn) {
    uint8_t jmp[5];
    jmp[0] = 0xE9;
    int32_t rel = (int32_t)((uintptr_t)detourFn - (targetAddr + 5));
    memcpy(&jmp[1], &rel, 4);
    return WriteMem(targetAddr, jmp, 5);
}

static void *CreateTrampolineHook(uintptr_t targetAddr, size_t stolenLen, void *detourFn) {
    uint8_t *tramp = (uint8_t *)VirtualAlloc(nullptr, stolenLen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return nullptr;
    memcpy(tramp, (const void *)targetAddr, stolenLen);
    tramp[stolenLen] = 0xE9;
    int32_t backRel = (int32_t)((targetAddr + stolenLen) - ((uintptr_t)tramp + stolenLen + 5));
    memcpy(&tramp[stolenLen + 1], &backRel, 4);
    FlushInstructionCache(GetCurrentProcess(), tramp, stolenLen + 5);
    WriteJmpHook(targetAddr, detourFn);
    return tramp;
}

// ============================================================================
// Populate Local PRIVATE_USER_ACCOUNT (0x01b3c620 / FIELDLIST @ 0x01b3c628)
// ============================================================================
static void EnsureLocalAccountPopulated() {
    // Also populate WIN32DX_CONTROL_SESSION local IP so VCNETMARE knows our LAN IP
    *(uint32_t *)(0x01adc358 + 0x11088) = g_localIpHostOrder;
    *(uint32_t *)0x02119d14 = g_localIpHostOrder;

    void *fl = (void *)0x01b3c628;
    FieldListGetInt64_t getI64 = (FieldListGetInt64_t)0x00654f20;
    FieldListGetString_t getStr = (FieldListGetString_t)0x00655020;
    FieldListSetInt64_t setI64 = (FieldListSetInt64_t)0x00655fc0;
    FieldListSetString_t setStr = (FieldListSetString_t)0x00656100;

    uint64_t curId = getI64(fl, 0x01caaee8, 0);
    const char *curName = getStr(fl, 0x8cb84fe9, 0);
    if (curId == 0 || !curName || curName[0] == '\0') {
        uint32_t lo = (uint32_t)(g_playerId & 0xFFFFFFFFULL);
        uint32_t hi = (uint32_t)(g_playerId >> 32);
        uint32_t r1 = setI64(fl, 0x01caaee8, lo, hi, 0);
        uint32_t r2 = setStr(fl, 0x8cb84fe9, g_playerName, 0);
        uint64_t chkId = getI64(fl, 0x01caaee8, 0);
        const char *chkName = getStr(fl, 0x8cb84fe9, 0);
        Log("[Account] Populated FIELDLIST: setId=0x%08x setName=0x%08x -> id=%llu name='%s'",
            r1, r2, (unsigned long long)chkId, chkName ? chkName : "(null)");
    }
}

// ============================================================================
// LAN Discovery Responder Thread (listens on UDP g_discoveryPort)
// ============================================================================
static DWORD WINAPI LanDiscoveryThread(LPVOID) {
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        Log("[LAN] ERROR: Failed to create discovery socket (err=%d)", WSAGetLastError());
        return 1;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));

    sockaddr_in bindAddr = {};
    bindAddr.sin_family = AF_INET;
    bindAddr.sin_addr.s_addr = INADDR_ANY;
    bindAddr.sin_port = htons(g_discoveryPort);
    if (bind(sock, (sockaddr *)&bindAddr, sizeof(bindAddr)) != 0) {
        Log("[LAN] WARN: Could not bind discovery UDP port %u (err=%d) - another instance may own it",
            (unsigned)g_discoveryPort, WSAGetLastError());
    } else {
        Log("[LAN] Discovery listener bound on UDP port %u", (unsigned)g_discoveryPort);
    }

    DWORD lastBroadcastTick = 0;
    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        timeval tv = { 0, 200000 }; // 200ms
        int sel = select(0, &rfds, nullptr, nullptr, &tv);
        if (sel > 0 && FD_ISSET(sock, &rfds)) {
            uint8_t rxBuf[1500] = {};
            sockaddr_in from = {};
            int fromLen = sizeof(from);
            int n = recvfrom(sock, (char *)rxBuf, sizeof(rxBuf), 0, (sockaddr *)&from, &fromLen);
            if (n == (int)sizeof(LanStatsPacket) && memcmp(rxBuf, "2K14STS2", 8) == 0) {
                LanStatsPacket sp = {};
                memcpy(&sp, rxBuf, sizeof(sp));
                if (sp.type == 6 && g_hostingActive && sp.sessionId == g_hostBeacon.sessionId) {
                    // CLIENT_STATS_EXCHANGE: save P2's Away character stats and reply with P1's Home character stats!
                    LanStatsPacket reply = {};
                    memcpy(reply.magic, "2K14STS2", 8);
                    reply.type = 7; // HOST_STATS_ACK
                    reply.sessionId = sp.sessionId;
                    reply.senderPlayerId = g_playerId;
                    EnterCriticalSection(&g_lanCs);
                    int nSlots = (int)g_hostBeacon.draftPlayersPerSide;
                    if (nSlots < 1) nSlots = 1;
                    if (nSlots > 5) nSlots = 5;
                    reply.playersPerSide = (uint8_t)nSlots;
                    int savedAway = 0, sentHome = 0;
                    for (int k = 0; k < nSlots; k++) {
                        if (sp.stats[k].valid) {
                            g_syncedAwayStats[k] = sp.stats[k];
                            savedAway++;
                        }
                        reply.stats[k] = g_syncedHomeStats[k];
                        if (reply.stats[k].valid) sentHome++;
                    }
                    LeaveCriticalSection(&g_lanCs);
                    sendto(sock, (const char *)&reply, sizeof(reply), 0, (sockaddr *)&from, fromLen);
                    Log("[StatsSync] Host received P2 Away stats (%d slots) & replied with P1 Home stats (%d slots)!",
                        savedAway, sentHome);
                }
            } else if (n == (int)sizeof(LanBeaconPacket) && memcmp(rxBuf, "2K14LAN4", 8) == 0) {
                LanBeaconPacket pkt = {};
                memcpy(&pkt, rxBuf, sizeof(pkt));
                uint32_t fromIp = ntohl(from.sin_addr.s_addr);
                if (pkt.type == 1 && g_hostingActive) {
                    // Client QUERY -> immediately unicast ANNOUNCE back!
                    EnterCriticalSection(&g_lanCs);
                    LanBeaconPacket reply = g_hostBeacon;
                    LeaveCriticalSection(&g_lanCs);
                    sendto(sock, (const char *)&reply, sizeof(reply), 0, (sockaddr *)&from, fromLen);
                    char fromIpStr[32];
                    FormatIpHostOrder(fromIp, fromIpStr, sizeof(fromIpStr));
                    Log("[LAN] Answered QUERY from %s:%u with ANNOUNCE (sess=0x%llx p2p=%u)",
                        fromIpStr, (unsigned)ntohs(from.sin_port),
                        (unsigned long long)reply.sessionId, (unsigned)reply.hostP2PPort);
                } else if (pkt.type == 2 && pkt.hostPlayerId != g_playerId) {
                    // Passive ANNOUNCE from another host on the LAN
                    EnterCriticalSection(&g_lanCs);
                    g_cachedHost = pkt;
                    g_cachedHostRealIp = fromIp;
                    g_cachedHostTick = GetTickCount();
                    g_hasCachedHost = true;
                    LeaveCriticalSection(&g_lanCs);
                } else if (pkt.type == 5 && pkt.hostPlayerId != g_playerId) {
                    // HOST_BYE: Host stopped searching or match started -> clear stale cache immediately!
                    EnterCriticalSection(&g_lanCs);
                    if (g_hasCachedHost && (g_cachedHost.sessionId == pkt.sessionId || g_cachedHost.hostPlayerId == pkt.hostPlayerId)) {
                        g_hasCachedHost = false;
                    }
                    LeaveCriticalSection(&g_lanCs);
                } else if (pkt.type == 3 && g_hostingActive && pkt.sessionId == g_hostBeacon.sessionId) {
                    // CLIENT_PICK: Client picked their own Away player(s) in native Blacktop UI!
                    LanBeaconPacket ack = {};
                    EnterCriticalSection(&g_lanCs);
                    int nSlots = (int)g_hostBeacon.draftPlayersPerSide;
                    if (nSlots < 1) nSlots = 1;
                    if (nSlots > 5) nSlots = 5;
                    for (int k = 0; k < nSlots; k++) {
                        if (pkt.draftAwayIdx[k] != 0xFFFF) {
                            g_hostBeacon.draftAwayIdx[k] = pkt.draftAwayIdx[k];
                            g_localDraft.awayIdx[k] = pkt.draftAwayIdx[k];
                            g_activeDraft.awayIdx[k] = pkt.draftAwayIdx[k];
                        }
                    }
                    ack = g_hostBeacon;
                    ack.type = 4; // HOST_PICK_ACK
                    LeaveCriticalSection(&g_lanCs);
                    sendto(sock, (const char *)&ack, sizeof(ack), 0, (sockaddr *)&from, fromLen);
                    Log("[LAN] Accepted CLIENT_PICK from '%s' (sess=0x%llx) -> H=[%u,%u,%u,%u,%u] A=[%u,%u,%u,%u,%u]",
                        pkt.hostName, (unsigned long long)pkt.sessionId,
                        (unsigned)ack.draftHomeIdx[0], (unsigned)ack.draftHomeIdx[1], (unsigned)ack.draftHomeIdx[2],
                        (unsigned)ack.draftHomeIdx[3], (unsigned)ack.draftHomeIdx[4],
                        (unsigned)ack.draftAwayIdx[0], (unsigned)ack.draftAwayIdx[1], (unsigned)ack.draftAwayIdx[2],
                        (unsigned)ack.draftAwayIdx[3], (unsigned)ack.draftAwayIdx[4]);
                }
            }
        }

        // Periodically broadcast our host beacon while hosting
        DWORD now = GetTickCount();
        if (g_hostingActive && (now - lastBroadcastTick >= 500)) {
            lastBroadcastTick = now;
            EnterCriticalSection(&g_lanCs);
            LanBeaconPacket bcast = g_hostBeacon;
            LeaveCriticalSection(&g_lanCs);

            sockaddr_in dst = {};
            dst.sin_family = AF_INET;
            dst.sin_port = htons(g_discoveryPort);
            dst.sin_addr.s_addr = INADDR_BROADCAST;
            sendto(sock, (const char *)&bcast, sizeof(bcast), 0, (sockaddr *)&dst, sizeof(dst));
        }
    }
    return 0;
}

static void BroadcastHostBye(uint64_t sessionId) {
    if (sessionId == 0) return;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return;
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));

    LanBeaconPacket bye = {};
    memcpy(bye.magic, "2K14LAN4", 8);
    bye.type = 5; // HOST_BYE
    bye.sessionId = sessionId;
    bye.hostPlayerId = g_playerId;

    sockaddr_in dst = {};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(g_discoveryPort);
    dst.sin_addr.s_addr = INADDR_BROADCAST;
    sendto(s, (const char *)&bye, sizeof(bye), 0, (sockaddr *)&dst, sizeof(dst));
    dst.sin_addr.s_addr = htonl(0x7F000001);
    sendto(s, (const char *)&bye, sizeof(bye), 0, (sockaddr *)&dst, sizeof(dst));
    dst.sin_addr.s_addr = htonl(g_localIpHostOrder);
    sendto(s, (const char *)&bye, sizeof(bye), 0, (sockaddr *)&dst, sizeof(dst));
    closesocket(s);
}

static bool SendClientBlacktopPick(
    uint32_t hostIp, uint64_t sessionId,
    const uint16_t p2AwayIdx[5], uint8_t playersPerSide,
    LanBeaconPacket *outAck);

static void CapturePlayerStats(const uint8_t *p, PlayerStatBlock *out) {
    memset(out, 0, sizeof(*out));
    if (!p || IsBadReadPtr(p, kPlayerStructStride)) return;
    memcpy(out->phys, p + 0x00c, sizeof(out->phys));
    memcpy(out->extra0, p + 0x01e, sizeof(out->extra0));
    memcpy(out->extra1, p + 0x034, sizeof(out->extra1));
    memcpy(out->extra1b, p + 0x040, sizeof(out->extra1b));
    memcpy(out->flags78, p + 0x078, sizeof(out->flags78));
    memcpy(out->anim1, p + 0x094, sizeof(out->anim1));
    memcpy(out->extra2, p + 0x140, sizeof(out->extra2));
    memcpy(out->body, p + 0x158, sizeof(out->body));
    memcpy(out->ratings, p + 0x180, sizeof(out->ratings));
    out->valid = 1;
}

static void WritePlayerStats(uint8_t *p, const PlayerStatBlock &src) {
    if (!p || !src.valid || IsBadWritePtr(p, kPlayerStructStride)) return;
    memcpy(p + 0x00c, src.phys, sizeof(src.phys));
    memcpy(p + 0x01e, src.extra0, sizeof(src.extra0));
    memcpy(p + 0x034, src.extra1, sizeof(src.extra1));
    memcpy(p + 0x040, src.extra1b, sizeof(src.extra1b));
    // Preserve transient street team jersey bits (0xC00) at +0x078 while syncing all other bits!
    uint32_t old78 = *(uint32_t *)(p + 0x078);
    uint32_t new78 = 0;
    memcpy(&new78, src.flags78, 4);
    *(uint32_t *)(p + 0x078) = (new78 & 0xFFFFF3FFu) | (old78 & 0x00000C00u);
    memcpy(p + 0x07c, src.flags78 + 4, 4);
    memcpy(p + 0x094, src.anim1, sizeof(src.anim1));
    memcpy(p + 0x140, src.extra2, sizeof(src.extra2));
    memcpy(p + 0x158, src.body, sizeof(src.body));
    memcpy(p + 0x180, src.ratings, sizeof(src.ratings));
}

static uint32_t HashPlayerNonPtrBytes(const uint8_t *p) {
    if (!p || IsBadReadPtr(p, kPlayerStructStride)) return 0;
    uint32_t h = 2166136261u;
    for (size_t off = 0; off < kPlayerStructStride; off += 4) {
        // Skip the 8 pointer fields inside 0x1E4 Player struct
        if (off == 0x000 || off == 0x004 || off == 0x014 || off == 0x024 ||
            off == 0x028 || off == 0x02c || off == 0x0f8 || off == 0x12c) continue;
        uint32_t w = *(const uint32_t *)(p + off);
        if (off == 0x078) w &= 0xFFFFF3FFu; // mask transient street team bits
        h = Fnv1aU32(h, w);
    }
    return h;
}

static void BackupAndApplyPlayerStats(uint8_t *p, const PlayerStatBlock &src, const char *label) {
    if (!p || !src.valid || IsBadWritePtr(p, kPlayerStructStride)) return;
    bool alreadyBackedUp = false;
    for (int i = 0; i < g_statBackupCount; i++) {
        if (g_statBackups[i].playerPtr == p) { alreadyBackedUp = true; break; }
    }
    if (!alreadyBackedUp && g_statBackupCount < 10) {
        g_statBackups[g_statBackupCount].playerPtr = p;
        CapturePlayerStats(p, &g_statBackups[g_statBackupCount].orig);
        g_statBackupCount++;
    }
    WritePlayerStats(p, src);
    // Log sample decoded ratings (b/3 + 25): 3PT (+0x182), Dunk (+0x187), Speed (+0x198) + full struct parity hash!
    int r3pt = (int)src.ratings[0x02] / 3 + 25;
    int rDnk = (int)src.ratings[0x07] / 3 + 25;
    int rSpd = (int)src.ratings[0x18] / 3 + 25;
    uint32_t sh = HashPlayerNonPtrBytes(p);
    Log("[StatsSync] Applied %s synced RAM stats -> ptr=0x%08x (3PT=%d DNK=%d SPD=%d fullHash=0x%08x)",
        label, (unsigned)(uintptr_t)p, r3pt, rDnk, rSpd, (unsigned)sh);
}

static void RestoreSyncedPlayerStats() {
    if (g_statBackupCount <= 0) return;
    int restored = 0;
    for (int i = g_statBackupCount - 1; i >= 0; i--) {
        uint8_t *p = g_statBackups[i].playerPtr;
        if (p && g_statBackups[i].orig.valid && !IsBadWritePtr(p, kPlayerStructStride)) {
            WritePlayerStats(p, g_statBackups[i].orig);
            restored++;
        }
    }
    g_statBackupCount = 0;
    Log("[StatsSync] Restored original local RAM stats for %d player(s)!", restored);
}

static bool ExchangeBlacktopStats(
    uint32_t hostIp, uint64_t sessionId,
    const PlayerStatBlock p2AwayStats[5], uint8_t playersPerSide,
    PlayerStatBlock outHostHomeStats[5])
{
    if (g_cfgSyncPlayerStats == 0 || sessionId == 0) return false;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));

    LanStatsPacket pkt = {};
    memcpy(pkt.magic, "2K14STS2", 8);
    pkt.type = 6; // CLIENT_STATS_EXCHANGE
    pkt.playersPerSide = playersPerSide;
    pkt.sessionId = sessionId;
    pkt.senderPlayerId = g_playerId;
    for (int i = 0; i < 5; i++) pkt.stats[i] = p2AwayStats[i];

    DWORD startTick = GetTickCount();
    DWORD lastSend = 0;
    bool gotAck = false;
    while (GetTickCount() - startTick < 900) {
        DWORD now = GetTickCount();
        if (now - lastSend >= 220) {
            lastSend = now;
            sockaddr_in dst = {};
            dst.sin_family = AF_INET;
            dst.sin_port = htons(g_discoveryPort);
            dst.sin_addr.s_addr = INADDR_BROADCAST;
            sendto(s, (const char *)&pkt, sizeof(pkt), 0, (sockaddr *)&dst, sizeof(dst));
            if (hostIp != 0) {
                dst.sin_addr.s_addr = htonl(hostIp);
                sendto(s, (const char *)&pkt, sizeof(pkt), 0, (sockaddr *)&dst, sizeof(dst));
            }
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        timeval tv = { 0, 50000 };
        if (select(0, &rfds, nullptr, nullptr, &tv) > 0 && FD_ISSET(s, &rfds)) {
            LanStatsPacket resp = {};
            sockaddr_in from = {};
            int fromLen = sizeof(from);
            int n = recvfrom(s, (char *)&resp, sizeof(resp), 0, (sockaddr *)&from, &fromLen);
            if (n == (int)sizeof(LanStatsPacket) &&
                memcmp(resp.magic, "2K14STS2", 8) == 0 &&
                resp.type == 7 && resp.sessionId == sessionId) {
                for (int i = 0; i < 5; i++) outHostHomeStats[i] = resp.stats[i];
                gotAck = true;
                break;
            }
        }
    }
    closesocket(s);
    return gotAck;
}

static bool SearchForLanHost(LanBeaconPacket *outHost, uint32_t *outResolvedIp, DWORD timeoutMs) {
    // Check passive cache first (within last 1.2 seconds; Host broadcasts every 500ms + sends HOST_BYE on cancel)
    EnterCriticalSection(&g_lanCs);
    if (g_hasCachedHost && (GetTickCount() - g_cachedHostTick < 1200)) {
        *outHost = g_cachedHost;
        uint32_t ip = g_cachedHost.hostIpHostOrder;
        if (g_cachedHostRealIp != 0 && (g_cachedHostRealIp >> 24) != 127) {
            ip = g_cachedHostRealIp;
        }
        *outResolvedIp = ip;
        LeaveCriticalSection(&g_lanCs);
        return true;
    }
    LeaveCriticalSection(&g_lanCs);

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) return false;
    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));

    LanBeaconPacket query = {};
    memcpy(query.magic, "2K14LAN4", 8);
    query.type = 1; // QUERY
    query.hostPlayerId = g_playerId;

    uint32_t directHostIp = 0;
    bool hasDirectHost = ParseIpHostOrder(g_hostIpStr, &directHostIp);

    DWORD startTick = GetTickCount();
    DWORD lastSendTick = 0;

    while (GetTickCount() - startTick < timeoutMs) {
        DWORD now = GetTickCount();
        if (now - lastSendTick >= 250) {
            lastSendTick = now;
            // Send broadcast QUERY
            sockaddr_in dst = {};
            dst.sin_family = AF_INET;
            dst.sin_port = htons(g_discoveryPort);
            dst.sin_addr.s_addr = INADDR_BROADCAST;
            sendto(sock, (const char *)&query, sizeof(query), 0, (sockaddr *)&dst, sizeof(dst));

            // Also send to localhost & our own LAN IP so 2 windows on the same PC discover instantly
            dst.sin_addr.s_addr = htonl(0x7F000001);
            sendto(sock, (const char *)&query, sizeof(query), 0, (sockaddr *)&dst, sizeof(dst));
            dst.sin_addr.s_addr = htonl(g_localIpHostOrder);
            sendto(sock, (const char *)&query, sizeof(query), 0, (sockaddr *)&dst, sizeof(dst));

            // Also send direct QUERY if host_ip is configured
            if (hasDirectHost) {
                dst.sin_addr.s_addr = htonl(directHostIp);
                sendto(sock, (const char *)&query, sizeof(query), 0, (sockaddr *)&dst, sizeof(dst));
            }
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        timeval tv = { 0, 100000 }; // 100ms
        int sel = select(0, &rfds, nullptr, nullptr, &tv);
        if (sel > 0 && FD_ISSET(sock, &rfds)) {
            LanBeaconPacket pkt = {};
            sockaddr_in from = {};
            int fromLen = sizeof(from);
            int n = recvfrom(sock, (char *)&pkt, sizeof(pkt), 0, (sockaddr *)&from, &fromLen);
            if (n == (int)sizeof(LanBeaconPacket) &&
                memcmp(pkt.magic, "2K14LAN4", 8) == 0 &&
                pkt.type == 2 &&
                pkt.hostPlayerId != g_playerId &&
                pkt.sessionId != 0)
            {
                uint32_t fromIp = ntohl(from.sin_addr.s_addr);
                uint32_t bestIp = pkt.hostIpHostOrder;
                // Prefer actual UDP source IP if non-loopback (or if host advertised loopback/zero)
                if (fromIp != 0 && ((fromIp >> 24) != 127 || bestIp == 0 || (bestIp >> 24) == 127)) {
                    bestIp = fromIp;
                }
                *outHost = pkt;
                *outResolvedIp = bestIp;
                closesocket(sock);
                return true;
            }
        }
    }

    closesocket(sock);
    return false;
}

// ============================================================================
// Game Hooks
// ============================================================================

// 1. CheckOnlineAccess (0x005b1f80) -> ret 8
static void __attribute__((fastcall)) Hook_CheckOnlineAccess(
    void *thisPtr, void * /*unusedEdx*/, int mode, void *callback)
{
    *(int *)0x010d76f4 = 0; // underage = 0
    *(int *)0x010d770c = 0; // busy = 0

    Log("[CheckOnlineAccess] this=0x%08x mode=%d cb=0x%08x",
        (unsigned)(uintptr_t)thisPtr, mode, (unsigned)(uintptr_t)callback);

    if (mode == 2) {
        return; // boot check: return cleanly without blocking title screen
    }

    EnsureLocalAccountPopulated();

    if (callback != nullptr) {
        *(int *)0x010d76f0 = 0;
        Thiscall0_t cb = (Thiscall0_t)callback;
        cb(thisPtr);
    }
}

// Rename "Quick Match Team-Up" -> "NBA Blacktop" in the in-memory english.iff UTF-16LE string table!
// Modifies only RAM (zero original game files touched on disk).
static void PatchOnlineMenuLabels() {
    if (g_patchedOnlineMenuLabel) return;
    static const wchar_t kOldTitle[20] = L"Quick Match Team-Up"; // 19 chars + NUL = 40 bytes
    static const wchar_t kOldUpper[20] = L"QUICK MATCH TEAM-UP";
    static const wchar_t kNewTitle[20] = L"NBA Blacktop";        // 12 chars + NUL padding
    static const wchar_t kNewUpper[20] = L"NBA BLACKTOP";
    const size_t needleBytes = sizeof(kOldTitle);

    int hits = 0;
    unsigned regionsScanned = 0;
    uint64_t bytesScanned = 0;
    MEMORY_BASIC_INFORMATION mbi = {};
    uintptr_t addr = 0x00100000u;
    uintptr_t selfAddr1 = (uintptr_t)&kOldTitle[0];
    uintptr_t selfAddr2 = (uintptr_t)&kOldUpper[0];

    while (addr < 0x7FFF0000u && VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) == sizeof(mbi)) {
        uintptr_t nextAddr = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (nextAddr <= addr) break;
        DWORD prot = mbi.Protect & 0xFFu;
        bool readable = (mbi.State == MEM_COMMIT) &&
                        ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0) &&
                        (prot == PAGE_READWRITE || prot == PAGE_READONLY ||
                         prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_READ ||
                         prot == PAGE_WRITECOPY);
        if (readable && mbi.RegionSize >= needleBytes && mbi.RegionSize <= 768u * 1024u * 1024u) {
            uint8_t *base = (uint8_t *)mbi.BaseAddress;
            bool isSelf = (selfAddr1 >= (uintptr_t)base && selfAddr1 < nextAddr) ||
                          (selfAddr2 >= (uintptr_t)base && selfAddr2 < nextAddr);
            if (!isSelf) {
                regionsScanned++;
                bytesScanned += (uint64_t)mbi.RegionSize;
                size_t limit = mbi.RegionSize - needleBytes;
                for (size_t off = 0; off <= limit; off += 2) {
                    if (base[off] == 'Q' && base[off + 1] == 0) {
                        if (base[off + 2] == 'u' && base[off + 3] == 0 &&
                            memcmp(base + off, kOldTitle, needleBytes) == 0)
                        {
                            // Locate english.iff base (Quick Match Team-Up is at exact offset 0x2a55a0!)
                            // Verify using exact neighboring strings (header bytes +0x00..+0x0f may be overwritten at runtime).
                            if (!g_englishBase && off >= 0x2a55a0u) {
                                uint8_t *cand = (base + off) - 0x2a55a0u;
                                if (memcmp(cand + 0x2ba780u, L"Your Team", 20) == 0 &&
                                    memcmp(cand + 0x2f4fb4u, L"Team 1", 14) == 0 &&
                                    memcmp(cand + 0x2f5182u, L"Team 2", 14) == 0) {
                                    g_englishBase = cand;
                                    Log("[UI] Found english.iff table base @ 0x%08x (verified 'Your Team' + 'Team 1' + 'Team 2'!)",
                                        (unsigned)(uintptr_t)g_englishBase);
                                }
                            }
                            WriteMem((uintptr_t)(base + off), kNewTitle, sizeof(kNewTitle));
                            hits++;
                            Log("[UI] Renamed 'Quick Match Team-Up' -> 'NBA Blacktop' @ 0x%08x (region=%uMB prot=0x%x)",
                                (unsigned)((uintptr_t)base + off),
                                (unsigned)(mbi.RegionSize / (1024u * 1024u)), (unsigned)mbi.Protect);
                        } else if (base[off + 2] == 'U' && base[off + 3] == 0 &&
                                   memcmp(base + off, kOldUpper, needleBytes) == 0)
                        {
                            WriteMem((uintptr_t)(base + off), kNewUpper, sizeof(kNewUpper));
                            hits++;
                            Log("[UI] Renamed 'QUICK MATCH TEAM-UP' -> 'NBA BLACKTOP' @ 0x%08x (region=%uMB prot=0x%x)",
                                (unsigned)((uintptr_t)base + off),
                                (unsigned)(mbi.RegionSize / (1024u * 1024u)), (unsigned)mbi.Protect);
                        }
                    }
                }
            }
        }
        addr = nextAddr;
    }
    Log("[UI] PatchOnlineMenuLabels scanned %u regions (%u MB) -> %d hit(s)",
        regionsScanned, (unsigned)(bytesScanned / (1024u * 1024u)), hits);
    if (hits > 0) {
        g_patchedOnlineMenuLabel = true;
    }
}

// Toggle Blacktop draft labels via english.iff hash-table offsets (zero adjacent string corruption!):
//   onlineMode=true  -> "Team 1" points to "Your Team" (0x133b40), "Team 2" points to "Opponent" (0x122154)
//   onlineMode=false -> restores original "Team 1" (0x150f5a) and "Team 2" (0x151041) for Singleplayer!
static void SetBlacktopTeamLabels(bool onlineMode) {
    if (!g_englishBase) return;
    static const size_t kTeam1Entries[4] = { 0x7610u, 0x2aeb0u, 0x36038u, 0x52dd8u };
    static const size_t kTeam2Entries[4] = { 0x24f8u, 0x0bff0u, 0x459b0u, 0x51fe0u };
    const uint32_t t1Val = onlineMode ? 0x133b40u : 0x150f5au;
    const uint32_t t2Val = onlineMode ? 0x122154u : 0x151041u;
    int patched = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t cur1 = *(uint32_t *)(g_englishBase + kTeam1Entries[i] + 4);
        if (cur1 == 0x150f5au || cur1 == 0x133b40u) {
            WriteMem((uintptr_t)(g_englishBase + kTeam1Entries[i] + 4), &t1Val, 4);
            patched++;
        }
        uint32_t cur2 = *(uint32_t *)(g_englishBase + kTeam2Entries[i] + 4);
        if (cur2 == 0x151041u || cur2 == 0x122154u || cur2 == 0x133b49u) {
            WriteMem((uintptr_t)(g_englishBase + kTeam2Entries[i] + 4), &t2Val, 4);
            patched++;
        }
    }
    Log("[UI] Blacktop labels -> %s (%d table entries updated)",
        onlineMode ? "'Your Team' / 'Opponent'" : "'Team 1' / 'Team 2'", patched);
}

// 2. OnlinePreEnterCheck (0x0059dc40) -> ret
static int __attribute__((fastcall)) Hook_OnlinePreEnterCheck(void *thisPtr) {
    EnsureLocalAccountPopulated();
    PatchOnlineMenuLabels();
    Log("[OnlinePreEnterCheck] this=0x%08x -> 1", (unsigned)(uintptr_t)thisPtr);
    return 1;
}

// 3. FillLocalHostAddr (0x0066b8b0) -> ret
static void __attribute__((fastcall)) Hook_FillLocalHostAddr(uint8_t *out10) {
    memset(out10, 0, 10);
    *(uint32_t *)(out10 + 0) = g_localIpHostOrder;
    *(uint32_t *)(out10 + 4) = g_localIpHostOrder;
    *(uint16_t *)(out10 + 8) = g_p2pPort;
}

// 4. GetExternalSocketAddr (0x00670280) -> ret
static uint32_t * __attribute__((fastcall)) Hook_GetExternalSocketAddr(void *gameSession, uint32_t *out8) {
    if (gameSession) {
        // Ensure GAME_SESSION's P2P UDP bind port (+0x7f6) is set to g_p2pPort!
        *(uint16_t *)((uint8_t *)gameSession + 0x7f6) = g_p2pPort;
    }
    out8[0] = g_localIpHostOrder;
    out8[1] = (uint32_t)g_p2pPort;
    char ipStr[32];
    FormatIpHostOrder(g_localIpHostOrder, ipStr, sizeof(ipStr));
    Log("[GetExternalSocketAddr] gs=0x%08x -> %s:%u",
        (unsigned)(uintptr_t)gameSession, ipStr, (unsigned)g_p2pPort);
    return out8;
}

// 5. VCSessionCreate (0x0066b8f0) -> ret 0x18
static uint32_t __attribute__((fastcall)) Hook_VCSessionCreate(
    uint32_t flags, uint32_t unusedEdx,
    uint32_t publicSlots, uint32_t privateSlots,
    void *pNonce, VCSessionInfo *pSessionInfo,
    void *pOverlapped, void **pOutHandle)
{
    EnsureLocalAccountPopulated();

    bool isCreatingHost = (pSessionInfo != nullptr && pSessionInfo->sessionId == 0);
    if (isCreatingHost) {
        // Generate local LAN session ID & populate host address
        uint64_t sid = (0x4C414E00ULL << 32) | ((uint64_t)GetTickCount() ^ (g_playerId & 0xFFFFFFFFULL));
        if (sid == 0) sid = 0x4C414E0000000001ULL;

        memset(pSessionInfo, 0, sizeof(VCSessionInfo));
        pSessionInfo->sessionId = sid;
        pSessionInfo->hostExternalIp = g_localIpHostOrder;
        pSessionInfo->hostLocalIp = g_localIpHostOrder;
        pSessionInfo->hostPort = g_p2pPort;

        // Start advertising LAN host beacon (with Host's mode, FPS, & native Blacktop draft!)
        g_activeOnlineFps = g_cfgOnlineFps;
        g_activeMode = g_cfgMode;
        g_activeBtScore = g_localDraft.active ? g_localDraft.scoreToWin : g_cfgBtScore;
        g_activeBtCourtPreset = g_cfgBtCourtPreset;
        g_activeBtCustomStadium = g_cfgBtCustomStadium;
        g_activeBtPlayerLock = g_cfgBtPlayerLock;
        g_activeBtHomeSlot = g_cfgBtHomeSlot;
        g_activeBtAwaySlot = g_cfgBtAwaySlot;
        g_activeDraft = g_localDraft;

        uint16_t rosPlayers = 0, rosTeams = 0;
        uint32_t rosHash = ComputeActiveRosterHash(&rosPlayers, &rosTeams);
        uint32_t modHash = g_gameplayModHash;

        EnterCriticalSection(&g_lanCs);
        memset(&g_hostBeacon, 0, sizeof(g_hostBeacon));
        memcpy(g_hostBeacon.magic, "2K14LAN4", 8);
        g_hostBeacon.type = 2; // ANNOUNCE
        g_hostBeacon.gameMode = g_localDraft.active ? MODE_BLACKTOP_1V1 : g_cfgMode;
        g_hostBeacon.btScore = g_localDraft.active ? g_localDraft.scoreToWin : g_cfgBtScore;
        g_hostBeacon.btFlags = (uint8_t)((g_cfgBtPlayerLock & 1) | ((g_cfgBtCourtPreset & 7) << 1));
        g_hostBeacon.sessionId = sid;
        g_hostBeacon.hostPlayerId = g_playerId;
        g_hostBeacon.hostIpHostOrder = g_localIpHostOrder;
        g_hostBeacon.hostP2PPort = g_p2pPort;
        g_hostBeacon.btCustomStadium = g_cfgBtCustomStadium;
        g_hostBeacon.openPublicSlots = (uint16_t)(publicSlots > 1 ? publicSlots - 1 : 1);
        g_hostBeacon.onlineFps = (uint8_t)g_cfgOnlineFps;
        g_hostBeacon.btSlotsPacked = (uint8_t)((g_cfgBtHomeSlot & 0x0F) | ((g_cfgBtAwaySlot & 0x0F) << 4));
        g_hostBeacon.rosterHash = rosHash;
        g_hostBeacon.gameplayModHash = modHash;
        g_hostBeacon.rosterPlayerCount = rosPlayers;
        g_hostBeacon.rosterTeamCount = rosTeams;
        g_hostBeacon.draftActive = g_localDraft.active;
        g_hostBeacon.draftPlayersPerSide = g_localDraft.playersPerSide;
        g_hostBeacon.draftFlags = (uint8_t)((g_localDraft.makeItTakeIt & 1) | ((g_localDraft.isFullCourt & 1) << 1));
        for (int k = 0; k < 5; k++) {
            g_hostBeacon.draftHomeIdx[k] = g_localDraft.homeIdx[k];
            g_hostBeacon.draftAwayIdx[k] = g_localDraft.awayIdx[k];
        }
        strncpy(g_hostBeacon.hostName, g_playerName, sizeof(g_hostBeacon.hostName) - 1);
        g_hostingActive = true;
        LeaveCriticalSection(&g_lanCs);

        char ipStr[32];
        FormatIpHostOrder(g_localIpHostOrder, ipStr, sizeof(ipStr));
        Log("[VCSessionCreate] HOSTING LAN session 0x%llx at %s:%u (mode=%s draft=%u[%uv%u,score=%u] fps=%d pub=%u priv=%u flags=0x%x) [SyncCheck: roster=0x%08x(%uT/%uP) gmods=0x%08x]",
            (unsigned long long)sid, ipStr, (unsigned)g_p2pPort,
            GameModeName(g_hostBeacon.gameMode),
            (unsigned)g_localDraft.active, (unsigned)g_localDraft.playersPerSide, (unsigned)g_localDraft.playersPerSide,
            (unsigned)g_hostBeacon.btScore,
            g_cfgOnlineFps, publicSlots, privateSlots, flags,
            (unsigned)rosHash, (unsigned)rosTeams, (unsigned)rosPlayers, (unsigned)modHash);
    } else if (pSessionInfo != nullptr) {
        char ipStr[32];
        FormatIpHostOrder(pSessionInfo->hostLocalIp, ipStr, sizeof(ipStr));
        Log("[VCSessionCreate] JOINING LAN session 0x%llx at %s:%u (flags=0x%x)",
            (unsigned long long)pSessionInfo->sessionId, ipStr, (unsigned)pSessionInfo->hostPort, flags);
    }

    // Call original VCSessionCreate: since sessionId != 0, it takes the built-in zero-server path!
    uint32_t ret = g_origVCSessionCreate(flags, unusedEdx, publicSlots, privateSlots, pNonce, pSessionInfo, pOverlapped, pOutHandle);
    Log("[VCSessionCreate] orig returned %u (handle=0x%08x)", ret, pOutHandle ? (unsigned)(uintptr_t)*pOutHandle : 0);
    return ret;
}

// 6. VCSessionSearch (0x0066bcc0) -> ret 0x34 (13 stack args)
static uint32_t __attribute__((fastcall)) Hook_VCSessionSearch(
    uint32_t ecxArg, uint32_t /*unusedEdx*/,
    uint32_t s1, uint32_t s2, uint32_t s3, uint32_t s4, uint32_t s5,
    uint32_t s6, uint32_t s7, uint32_t s8, uint32_t s9, uint32_t s10,
    uint32_t *pcbResultsBuffer, void *pResultsBuffer, void * /*pOverlapped*/)
{
    if (pResultsBuffer == nullptr) {
        if (pcbResultsBuffer) *pcbResultsBuffer = 0xb98;
        return 0x7a; // ERROR_INSUFFICIENT_BUFFER
    }

    EnsureLocalAccountPopulated();
    uint32_t bufSize = pcbResultsBuffer ? *pcbResultsBuffer : 0xb98;
    memset(pResultsBuffer, 0, bufSize);

    uint32_t *hdr = (uint32_t *)pResultsBuffer;
    hdr[0] = 0; // count = 0
    hdr[1] = (uint32_t)(uintptr_t)(hdr + 2);

    if (_stricmp(g_role, "host") == 0) {
        g_forceHostOnce = false;
        Log("[VCSessionSearch] role=host -> returning 0 results to become LAN Host immediately");
        return 0;
    }

    LanBeaconPacket found = {};
    uint32_t hostIp = 0;
    bool foundHost = false;

    if (g_forceHostOnce) {
        g_forceHostOnce = false;
        // Brief staggered check (prevents dual-host deadlock if both players hit Start simultaneously!)
        DWORD raceWaitMs = 250u + (DWORD)(g_playerId % 250u) + (DWORD)(g_localSlotIndex * 250u);
        if (SearchForLanHost(&found, &hostIp, raceWaitMs)) {
            if (found.draftActive != 0 && g_localDraft.active != 0) {
                uint8_t hostN = found.draftPlayersPerSide;
                if (hostN < 1) hostN = 1;
                if (hostN > 5) hostN = 5;
                uint16_t p2Away[5] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
                for (int i = 0; i < (int)hostN; i++) {
                    p2Away[i] = (g_localDraft.homeIdx[i] != 0xFFFF) ? g_localDraft.homeIdx[i] : found.draftAwayIdx[i];
                }
                LanBeaconPacket ack = {};
                if (SendClientBlacktopPick(hostIp, found.sessionId, p2Away, hostN, &ack)) {
                    found = ack;
                    Log("[VCSessionSearch] Simultaneous draft detected -> sent CLIENT_PICK to '%s' and joining as P2!", found.hostName);
                    if (g_cfgSyncPlayerStats != 0) {
                        PlayerStatBlock myAwayStats[5] = {};
                        PlayerStatBlock hostHomeStats[5] = {};
                        EnterCriticalSection(&g_lanCs);
                        for (int k = 0; k < 5; k++) myAwayStats[k] = g_syncedHomeStats[k];
                        LeaveCriticalSection(&g_lanCs);
                        if (ExchangeBlacktopStats(hostIp, found.sessionId, myAwayStats, hostN, hostHomeStats)) {
                            EnterCriticalSection(&g_lanCs);
                            for (int k = 0; k < 5; k++) {
                                g_syncedHomeStats[k] = hostHomeStats[k];
                                g_syncedAwayStats[k] = myAwayStats[k];
                            }
                            LeaveCriticalSection(&g_lanCs);
                            Log("[StatsSync] Simultaneous draft stats exchanged cleanly with '%s'!", found.hostName);
                        }
                    }
                }
            }
            foundHost = true;
        } else {
            Log("[VCSessionSearch] Drafted Blacktop match ready -> becoming LAN Host immediately!");
            return 0;
        }
    } else {
        // Stagger auto wait slightly per PC/slot so 2 clients clicking Quick Match simultaneously never both time out together
        DWORD waitMs = (_stricmp(g_role, "client") == 0)
            ? 4000u
            : (1300u + (DWORD)(g_playerId % 650u) + (DWORD)(g_localSlotIndex * 500u));
        Log("[VCSessionSearch] Searching LAN (role=%s, wait=%lums, host_ip='%s')...",
            g_role, (unsigned long)waitMs, g_hostIpStr);
        foundHost = SearchForLanHost(&found, &hostIp, waitMs);
    }

    if (foundHost) {
        // Verify Roster & Gameplay Mod compatibility (ignores visual-only .iff/.cdf mods!)
        if (g_cfgCheckModSync != 0) {
            uint16_t myPlayers = 0, myTeams = 0;
            uint32_t myRosterHash = ComputeActiveRosterHash(&myPlayers, &myTeams);
            uint32_t myModHash = g_gameplayModHash;

            bool rosterMismatch = (found.rosterHash != 0 && myRosterHash != 0 && found.rosterHash != myRosterHash);
            bool modMismatch = (found.gameplayModHash != 0 && myModHash != 0 && found.gameplayModHash != myModHash);

            // When sync_player_stats=1 in drafted Online Blacktop, allow separate .ROS saves with custom stats!
            if (rosterMismatch && !modMismatch && g_cfgSyncPlayerStats != 0 && found.draftActive != 0) {
                Log("[SyncCheck] Separate .ROS saves detected (host=0x%08x vs local=0x%08x) -> allowed (sync_player_stats=1 will sync drafted stats in RAM!)",
                    (unsigned)found.rosterHash, (unsigned)myRosterHash);
                rosterMismatch = false;
            }

            if (rosterMismatch || modMismatch) {
                char msg[768] = {};
                snprintf(msg, sizeof(msg),
                    "Cannot safely sync with LAN Host '%s'!\n\n"
                    "%s%s"
                    "Host Roster:  0x%08X (%u teams, %u players)\n"
                    "Your Roster:  0x%08X (%u teams, %u players)\n"
                    "Host Gameplay Files: 0x%08X\n"
                    "Your Gameplay Files: 0x%08X\n\n"
                    "(Visual mods like faces, jerseys & courts are ignored.)\n"
                    "%s",
                    found.hostName,
                    rosterMismatch ? "- ROSTER MISMATCH: Load the exact same .ROS roster in Options -> Load/Save!\n" : "",
                    modMismatch    ? "- GAMEPLAY MOD MISMATCH: Ensure both PCs have the same nba_animations.iff, siganims_generic.iff, and AI .bin files!\n" : "",
                    (unsigned)found.rosterHash, (unsigned)found.rosterTeamCount, (unsigned)found.rosterPlayerCount,
                    (unsigned)myRosterHash, (unsigned)myTeams, (unsigned)myPlayers,
                    (unsigned)found.gameplayModHash, (unsigned)myModHash,
                    g_cfgStrictModSync ? "Blocked join (strict_mod_sync=1 in nba2k14_lan.ini)." : "Proceeding anyway (strict_mod_sync=0) - may desync!");

                Log("[SyncCheck] MISMATCH with host '%s'! roster(host=0x%08x[%uT/%uP] vs local=0x%08x[%uT/%uP]) gmods(host=0x%08x vs local=0x%08x) strict=%u",
                    found.hostName,
                    (unsigned)found.rosterHash, (unsigned)found.rosterTeamCount, (unsigned)found.rosterPlayerCount,
                    (unsigned)myRosterHash, (unsigned)myTeams, (unsigned)myPlayers,
                    (unsigned)found.gameplayModHash, (unsigned)myModHash, (unsigned)g_cfgStrictModSync);

                ShowMismatchPopupAsync(msg);
                if (g_cfgStrictModSync != 0) {
                    // Clear passive cache so we re-check fresh on next attempt after loading the roster
                    EnterCriticalSection(&g_lanCs);
                    g_hasCachedHost = false;
                    LeaveCriticalSection(&g_lanCs);
                    return 0;
                }
            } else {
                Log("[SyncCheck] MATCH with host '%s'! roster=0x%08x(%uT/%uP) gmods=0x%08x",
                    found.hostName, (unsigned)myRosterHash, (unsigned)myTeams, (unsigned)myPlayers, (unsigned)myModHash);
            }
        }

        VCSearchResult *res = (VCSearchResult *)(hdr + 2);
        memset(res, 0, sizeof(VCSearchResult));
        res->info.sessionId = found.sessionId;
        res->info.hostExternalIp = hostIp;
        res->info.hostLocalIp = hostIp;
        res->info.hostPort = found.hostP2PPort;
        res->openPublicSlots = found.openPublicSlots > 0 ? found.openPublicSlots : 1;
        res->openPrivateSlots = 0;
        res->filledPublic = 1;
        res->filledPrivate = 0;
        res->propertyCount = 0;
        res->pProperties = (uint32_t)(uintptr_t)(res + 1);

        hdr[0] = 1; // 1 LAN host found!
        hdr[1] = (uint32_t)(uintptr_t)res;

        // Sync gameplay settings from Host so both machines stay 100% deterministic!
        if (found.onlineFps >= 30 && found.onlineFps <= 120) {
            g_activeOnlineFps = found.onlineFps;
        }
        g_activeMode = found.gameMode;
        g_activeBtScore = (found.btScore >= 5 && found.btScore <= 99) ? found.btScore : 21;
        g_activeBtPlayerLock = found.btFlags & 1;
        g_activeBtCourtPreset = (found.btFlags >> 1) & 7;
        g_activeBtCustomStadium = found.btCustomStadium;
        g_activeBtHomeSlot = found.btSlotsPacked & 0x0F;
        g_activeBtAwaySlot = (found.btSlotsPacked >> 4) & 0x0F;

        memset(&g_activeDraft, 0, sizeof(g_activeDraft));
        if (found.draftActive != 0 && found.draftPlayersPerSide >= 1 && found.draftPlayersPerSide <= 5) {
            g_activeDraft.active = 1;
            g_activeDraft.playersPerSide = found.draftPlayersPerSide;
            g_activeDraft.scoreToWin = (found.btScore >= 5 && found.btScore <= 99) ? found.btScore : 21;
            g_activeDraft.makeItTakeIt = found.draftFlags & 1;
            g_activeDraft.isFullCourt = (found.draftFlags >> 1) & 1;
            for (int k = 0; k < 5; k++) {
                g_activeDraft.homeIdx[k] = found.draftHomeIdx[k];
                g_activeDraft.awayIdx[k] = found.draftAwayIdx[k];
            }
        }

        char ipStr[32];
        FormatIpHostOrder(hostIp, ipStr, sizeof(ipStr));
        Log("[VCSessionSearch] FOUND LAN HOST '%s' (sess=0x%llx) at %s:%u! Synced mode=%s draft=%u[%uv%u] fps=%d bt_score=%u court=%u(%u) plock=%u slots=%u/%u",
            found.hostName, (unsigned long long)found.sessionId, ipStr, (unsigned)found.hostP2PPort,
            GameModeName(g_activeMode), (unsigned)g_activeDraft.active,
            (unsigned)g_activeDraft.playersPerSide, (unsigned)g_activeDraft.playersPerSide,
            (int)g_activeOnlineFps, (unsigned)g_activeBtScore,
            (unsigned)g_activeBtCourtPreset, (unsigned)g_activeBtCustomStadium,
            (unsigned)g_activeBtPlayerLock, (unsigned)g_activeBtHomeSlot, (unsigned)g_activeBtAwaySlot);
        return 0;
    }

    Log("[VCSessionSearch] No LAN host found -> returning 0 results (will host in auto mode)");
    return 0;
}

// 7. VCSessionDelete (0x0066a5c0) -> ret
static uint32_t __attribute__((fastcall)) Hook_VCSessionDelete(void *sessionHandle) {
    bool wasInMatch = g_inOnlineBlacktopMatch;
    g_inOnlineBlacktopMatch = false;
    // Unload / restore any temporary UDP-synced character stats back to original local RAM values!
    RestoreSyncedPlayerStats();
    if (g_hostingActive) {
        uint64_t oldSid = 0;
        EnterCriticalSection(&g_lanCs);
        oldSid = g_hostBeacon.sessionId;
        g_hostingActive = false;
        LeaveCriticalSection(&g_lanCs);
        BroadcastHostBye(oldSid);
        Log("[VCSessionDelete] Stopped LAN host beacon (handle=0x%08x, sent HOST_BYE)", (unsigned)(uintptr_t)sessionHandle);
    }
    // If the user cancelled Searching BEFORE the match started, the Searching screen pops back
    // to the NBA Blacktop menu underneath — keep Multiplayer Blacktop interception armed!
    if (!wasInMatch && g_blacktopOpenedFromOnline) {
        g_lanBlacktopDraftPending = true;
        g_lanBlacktopClientPickMode = false;
        g_forceHostOnce = false;
        Log("[OnlineBlacktop] Cancelled search -> re-armed Online Blacktop mode on return to Blacktop menu!");
    }
    return g_origVCSessionDelete(sessionHandle);
}

// 8b. GetCurrentGameplayCameraId (0x0091d530) -> cdecl 0 args, returns int camId (0..25)
//     Allows forcing Player Lock 3rd-person camera (cam 20), 2K (5), Turbo (7), Broadcast (2),
//     any ID 1..25 (or live F7/F8 cycling), or saved Singleplayer Blacktop camera (default/-1)!
static int __cdecl Hook_GetGameplayCameraId() {
    if (g_inOnlineBlacktopMatch) {
        int desired = g_liveBtCameraId;
        if (desired < 0) {
            int spBtCam = *(int *)0x01e1ffec;
            if (spBtCam >= 1 && spBtCam <= 25) {
                desired = spBtCam;
            }
        }
        if (desired >= 1 && desired <= 25) {
            if (desired == 20 && g_activeBtPlayerLock == 0) {
                desired = 5; // Player Lock camera requires Player Lock enabled; fall back to 2K
            }
            *(int *)0x01e20018 = desired;
            *(int *)0x01e2001c = desired;
            return desired;
        }
    }
    typedef int (__cdecl *IsAllCpu_t)();
    auto IsAllCpu = (IsAllCpu_t)0x009f41a0;
    return IsAllCpu() ? *(int *)0x01e2001c : *(int *)0x01e20018;
}

static bool IsValidGameplayCameraId(int id) {
    if (id < 1 || id > 25) return false;
    uint8_t *entry = (uint8_t *)0x0102a48c + (size_t)id * 0x30;
    if (*(void **)(entry + 4) == nullptr) return false;
    if (*(void **)(entry + 0x24) == nullptr) return false;
    uint16_t camType = *(uint16_t *)entry;
    if (camType >= 16) return false;
    void *initFn = *(void **)((uint8_t *)0x0102a970 + (size_t)camType * 0x10);
    return initFn != nullptr;
}

static bool IsThisProcessForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

static int  g_lastLoggedCamId = -999;
static void *g_lastLoggedLockPtr = (void *)(uintptr_t)1;
static bool g_loggedCameraTables = false;
static bool g_prevF7Down = false;
static bool g_prevF8Down = false;

// 8c. UpdateLockedPlayer (0x0091c610, 11 stolen bytes: 56 c7 05 20 00 e2 01 00 00 00 00) -> ret
//     1) Fixes vanilla bug where 2 human controllers online wipes [0x01e20028] (GetLockedPlayer) to NULL!
//        Sets [0x01e20028] to THIS PC's own local controlled player (P1 on P1's PC, P2 on P2's PC).
//     2) Handles live in-match F7 / F8 camera cycling safely on the main game thread!
static void __cdecl Hook_UpdateLockedPlayer_91c610() {
    if (g_origUpdateLockedPlayer) {
        g_origUpdateLockedPlayer();
    }

    // In 2-player Online Blacktop with Player Lock enabled, vanilla skips setting [0x01e20028]
    // because human controller count == 2. Populate it with our local controlled court player!
    if (g_inOnlineBlacktopMatch && g_activeBtPlayerLock != 0 && *(void **)0x01e20028 == nullptr) {
        typedef uint8_t * (__attribute__((fastcall)) *GetFirstCourtPlayer_t)(int teamFilter);
        typedef int (__attribute__((fastcall)) *IsLocalCtrl_t)(int slot);
        typedef uint8_t * (__attribute__((fastcall)) *NextPlayer_t)(uint8_t *p);
        auto GetFirstCourtPlayer = (GetFirstCourtPlayer_t)0x006b49a0;
        auto IsLocalCtrl = (IsLocalCtrl_t)0x00587500;

        uint8_t *p = GetFirstCourtPlayer(0);
        uint8_t *localPlayer = nullptr;
        int guard = 0;
        while (p != nullptr && guard++ < 24) {
            int *ctrl = *(int **)(p + 0x14);
            if (ctrl != nullptr) {
                int slot = *ctrl;
                if (slot >= 0 && slot < 10 && IsLocalCtrl(slot) != 0) {
                    localPlayer = p;
                }
            }
            void **vtable = *(void ***)p;
            if (!vtable || !vtable[3]) break;
            auto NextPlayer = (NextPlayer_t)vtable[3];
            p = NextPlayer(p);
        }
        if (localPlayer != nullptr) {
            *(void **)0x01e20028 = localPlayer;
        }
    }

    if (!g_loggedCameraTables) {
        g_loggedCameraTables = true;
        int *hc = (int *)0x00f41f90;
        int *ol = (int *)0x00f41fc4;
        Log("[Camera] Tables: HalfCourt=[%d,%d,%d,%d] OnlinePLock=[%d,%d,%d,%d] savedSP_BT=%d savedAll=[%d,%d,%d,%d,%d,%d]",
            hc[0], hc[1], hc[2], hc[3], ol[0], ol[1], ol[2], ol[3],
            *(int *)0x01e1ffec,
            *(int *)0x01e1ffe0, *(int *)0x01e1ffe4, *(int *)0x01e1ffe8,
            *(int *)0x01e1ffec, *(int *)0x01e1fff0, *(int *)0x01e1fff4);
    }

    int curCam = *(int *)0x01e20018;
    void *curLock = *(void **)0x01e20028;
    if (curCam != g_lastLoggedCamId || curLock != g_lastLoggedLockPtr) {
        g_lastLoggedCamId = curCam;
        g_lastLoggedLockPtr = curLock;
        typedef int (__cdecl *GetCamCtx_t)();
        auto GetCamCtx = (GetCamCtx_t)0x0091cc70;
        Log("[Camera] Active: cam=%d (savedSP_BT=%d, onlineBT=%d, ctx=%d, lockedPlayer=0x%08x, ctrlCnt=%d)",
            curCam, *(int *)0x01e1ffec, g_inOnlineBlacktopMatch ? 1 : 0,
            GetCamCtx(), (unsigned)(uintptr_t)curLock, *(int *)0x01e20020);
    }

    // Live F7 (prev) / F8 (next) camera cycling on the focused game window!
    // Cycles ONLY through safe gameplay cameras (never cutscene/free-throw IDs like 10 or 23!).
    if (IsThisProcessForeground()) {
        bool f7 = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
        bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
        int dir = 0;
        if (f8 && !g_prevF8Down) dir = +1;
        else if (f7 && !g_prevF7Down) dir = -1;
        g_prevF7Down = f7;
        g_prevF8Down = f8;

        if (dir != 0) {
            // Safe verified gameplay cameras:
            //    6 = HalfCourt[2] (default behind-player Blacktop camera!)
            //    5 = 2K, 7 = Turbo, 20 = OnlinePLock[0] (Player Lock), 18 = HalfCourt[1],
            //    2 = Broadcast, 1/3/4 = alt gameplay angles
            static const int kSafeCams[] = { 6, 5, 7, 20, 18, 2, 1, 3, 4 };
            static const int kNumSafeCams = (int)(sizeof(kSafeCams) / sizeof(kSafeCams[0]));

            int cur = *(int *)0x01e20018;
            int idx = -1;
            for (int i = 0; i < kNumSafeCams; i++) {
                if (kSafeCams[i] == cur) { idx = i; break; }
            }
            if (idx < 0) idx = (dir > 0) ? -1 : 0;

            int next = 6;
            for (int step = 0; step < kNumSafeCams; step++) {
                idx = (idx + dir + kNumSafeCams) % kNumSafeCams;
                int cand = kSafeCams[idx];
                if (cand == 20 && g_inOnlineBlacktopMatch && g_activeBtPlayerLock == 0) continue;
                if (IsValidGameplayCameraId(cand)) { next = cand; break; }
            }
            if (g_inOnlineBlacktopMatch) {
                g_liveBtCameraId = next;
            }
            *(int *)0x01e20018 = next;
            *(int *)0x01e2001c = next;
            typedef void (__cdecl *RefreshCam_t)();
            auto RefreshCam = (RefreshCam_t)0x0042c4a0;
            RefreshCam();
            Log("[Camera] Hotkey %s -> switched to camera ID=%d (put blacktop_camera=%d in nba2k14_lan.ini to keep!)",
                (dir > 0) ? "F8" : "F7", next, next);
        }
    }
}

// 8. GetOnlineTargetFps (0x005ba2a0) -> cdecl 0 args, returns int in EAX
//    Vanilla returns 15 when players have not run the PC benchmark (peerFps == 0).
static int __cdecl Hook_GetOnlineTargetFps() {
    int fps = g_activeOnlineFps;
    if (fps < 30) fps = 60;
    Log("[OnlineFPS] Returning target online FPS = %d (bypassing vanilla 15 FPS lock)", fps);
    return fps;
}

// 9. RANKED_VS_v5 (0x0058a730) -> creates GameMode* right after Team Select!
//    Supports BOTH:
//     (A) Native Blacktop Draft (g_activeDraft.active == 1): spawns the EXACT
//         players drafted in NBA 2K14's Blacktop selection screen (1v1..5v5)!
//     (B) INI Blacktop mode (mode=blacktop_1v1/2v2/3v3) from Team Select.
static void * __attribute__((fastcall)) Hook_RankedVsCreateMode(void *thisPtr) {
    bool useDraft = (g_activeDraft.active != 0 &&
                     g_activeDraft.playersPerSide >= 1 &&
                     g_activeDraft.playersPerSide <= 5);
    uint8_t mode = g_activeMode;
    if (!useDraft && mode == MODE_QUICKMATCH) {
        g_inOnlineBlacktopMatch = false;
        return g_origRankedVsCreateMode(thisPtr);
    }

    int playersPerSide = useDraft
        ? (int)g_activeDraft.playersPerSide
        : ((mode == MODE_BLACKTOP_1V1) ? 1 : (mode == MODE_BLACKTOP_2V2 ? 2 : 3));
    int targetScore = useDraft ? (int)g_activeDraft.scoreToWin : (int)g_activeBtScore;
    int makeItTakeIt = useDraft ? (int)g_activeDraft.makeItTakeIt : 1;
    int isFullCourt = useDraft ? (int)g_activeDraft.isFullCourt : 0;
    uint8_t courtPreset = g_activeBtCourtPreset;
    uint16_t customStadiumId = g_activeBtCustomStadium;
    uint8_t playerLock = g_activeBtPlayerLock;
    int homeSlot = g_activeBtHomeSlot;
    int awaySlot = g_activeBtAwaySlot;

    typedef uint8_t * (__attribute__((fastcall)) *GetMatchSetup_t)(int idx);
    typedef uint8_t * (__attribute__((fastcall)) *FindTeamById_t)(int teamId);
    typedef uint8_t * (__attribute__((fastcall)) *FindArenaById_t)(int arenaId);
    typedef uint8_t * (__attribute__((fastcall)) *CreateStreetTeam_t)(int teamType, int idx);
    typedef void (__attribute__((fastcall)) *SetTeam_t)(uint8_t *team);
    typedef void (__attribute__((fastcall)) *SetStadium_t)(void *stadium);
    typedef void (__attribute__((fastcall)) *AddPlayer_t)(uint8_t *team, uint8_t *player);
    typedef void (__attribute__((fastcall)) *SetUniform_t)(int teamIdx, int jerseyIdx);
    typedef void (__attribute__((fastcall)) *SetPlayerLock_t)(int controllerSlot, int lockedPos);
    typedef void (__attribute__((fastcall)) *SetInt1_t)(int val);
    typedef void * (__attribute__((fastcall)) *BuildOnlineStreetRules_t)(void *out16, int isFullCourt);
    typedef void * (__cdecl *AllocGameMode_t)(uint32_t sz);
    typedef void * (__attribute__((fastcall)) *StreetGameModeCtor_t)(
        void *obj, uint32_t unusedEdx, void *rules16, int scoreToWin, int makeItTakeIt);

    auto GetMatchSetup = (GetMatchSetup_t)0x00a09fd0;
    auto FindTeamById = (FindTeamById_t)0x005fe2a0;
    auto FindArenaById = (FindArenaById_t)0x005fe810; // searches Roster+0x60/+0x64 (0x266 = s614.iff!)
    auto CreateStreetTeam = (CreateStreetTeam_t)0x005fdd00;
    auto SetHomeTeam = (SetTeam_t)0x004b8fa0;
    auto SetAwayTeam = (SetTeam_t)0x004b8fd0;
    auto SetMatchStadium = (SetStadium_t)0x004a8360;
    auto AddPlayerToTeam = (AddPlayer_t)0x00cb9a20;
    auto SetUniform = (SetUniform_t)0x004b5300;
    auto SetPlayerLock = (SetPlayerLock_t)0x004a8570;
    auto SetGameType = (SetInt1_t)0x004b3470;
    auto SetGameplaySliders = (SetInt1_t)0x009a2f10;
    auto SetBlacktopRule = (SetInt1_t)0x004addf0;
    auto SetModeId = (SetInt1_t)0x004adbb0;
    auto BuildOnlineStreetRules = (BuildOnlineStreetRules_t)0x008f4960;
    auto AllocGameMode = (AllocGameMode_t)0x00412190;
    auto StreetGameModeCtor = (StreetGameModeCtor_t)0x008fa7f0;
    auto FullCourtStreetGameModeCtor = (StreetGameModeCtor_t)0x008f59c0;

    uint8_t *setup = GetMatchSetup(0);
    uint8_t *origHome = setup ? *(uint8_t **)(setup + 0x0c) : nullptr;
    uint8_t *origAway = setup ? *(uint8_t **)(setup + 0x10) : nullptr;
    int origHomeCount = origHome ? (int)origHome[0x7d] : 0;
    int origAwayCount = origAway ? (int)origAway[0x7d] : 0;

    Log("[Blacktop] Launching %s %dv%d (draft=%d score=%d miti=%d fullCourt=%d court=%u(%u) plock=%u)",
        useDraft ? "NATIVE-DRAFT" : GameModeName(mode),
        playersPerSide, playersPerSide, (int)useDraft, targetScore, makeItTakeIt, isFullCourt,
        (unsigned)courtPreset, (unsigned)customStadiumId, (unsigned)playerLock);

    if (!useDraft && (!origHome || !origAway || origHomeCount < 1 || origAwayCount < 1)) {
        Log("[Blacktop] WARN: Selected teams not ready -> falling back to standard Quick Match");
        return g_origRankedVsCreateMode(thisPtr);
    }

    uint8_t *streetHome = FindTeamById(0x25a);
    if (!streetHome) streetHome = CreateStreetTeam(7, 0);
    uint8_t *streetAway = FindTeamById(0x25b);
    if (!streetAway) streetAway = CreateStreetTeam(8, 0);

    if (!streetHome || !streetAway) {
        Log("[Blacktop] WARN: Street teams 0x25a/0x25b unavailable -> falling back to standard Quick Match");
        return g_origRankedVsCreateMode(thisPtr);
    }

    SetGameType(8); // Blacktop/Street game type
    SetHomeTeam(streetHome);
    SetAwayTeam(streetAway);
    streetHome[0x7d] = 0;
    streetAway[0x7d] = 0;

    // Select the Blacktop outdoor streetball court via SetMatchStadium (0x004a8360)!
    void *targetStadium = nullptr;
    if (courtPreset == COURT_STREET) {
        // 0x266 = 614 = s614.iff (exact outdoor Blacktop court used by offline NBA Blacktop!)
        targetStadium = FindArenaById(0x266);
        if (!targetStadium) targetStadium = *(void **)(streetHome + 0x70);
    } else if (courtPreset == COURT_STREET_ALT) {
        targetStadium = *(void **)(streetAway + 0x70);
        if (!targetStadium) targetStadium = *(void **)(streetHome + 0x70);
    } else if (courtPreset == COURT_CUSTOM_ID && customStadiumId > 0) {
        targetStadium = FindArenaById((int)customStadiumId);
        if (!targetStadium) targetStadium = *(void **)(streetHome + 0x70);
    }
    if (targetStadium != nullptr) {
        SetMatchStadium(targetStadium);
        Log("[Blacktop] SetMatchStadium -> 0x%08x (preset=%u customId=%u)",
            (unsigned)(uintptr_t)targetStadium, (unsigned)courtPreset, (unsigned)customStadiumId);
    } else if (courtPreset == COURT_NBA_ARENA) {
        Log("[Blacktop] Keeping selected NBA Home team arena");
    }

    if (useDraft) {
        // Restore any previous match's temporary RAM stat overrides first
        RestoreSyncedPlayerStats();
        auto GetActiveRoster = (GetActiveRoster_t)0x00a09d00;
        uint8_t *roster = GetActiveRoster();
        if (!roster) {
            Log("[Blacktop] ERROR: Active roster unavailable during draft launch -> falling back");
            return g_origRankedVsCreateMode(thisPtr);
        }
        for (int i = 0; i < playersPerSide; i++) {
            uint16_t hCode = g_activeDraft.homeIdx[i];
            uint16_t aCode = g_activeDraft.awayIdx[i];
            uint8_t *pHome = DecodeRosterPlayer(roster, hCode);
            uint8_t *pAway = DecodeRosterPlayer(roster, aCode);
            if (!pHome) {
                int fbIdx = -1;
                pHome = PickBlacktopPlayer(origHome, origHomeCount, i, &fbIdx);
                Log("[Blacktop] WARN: Drafted Home #%d code=0x%04x invalid -> fallback idx=%d", i, (unsigned)hCode, fbIdx);
            }
            if (!pAway) {
                int fbIdx = -1;
                pAway = PickBlacktopPlayer(origAway, origAwayCount, i, &fbIdx);
                Log("[Blacktop] WARN: Drafted Away #%d code=0x%04x invalid -> fallback idx=%d", i, (unsigned)aCode, fbIdx);
            }
            // Apply temporary UDP-synced RAM character stats (backed up & restored on match exit!)
            if (g_cfgSyncPlayerStats != 0) {
                PlayerStatBlock hs = {}, as = {};
                EnterCriticalSection(&g_lanCs);
                hs = g_syncedHomeStats[i];
                as = g_syncedAwayStats[i];
                LeaveCriticalSection(&g_lanCs);
                if (pHome && pAway && pHome == pAway) {
                    // Mirror match (same exact Player* pointer): apply Host's stats so both PCs stay deterministic!
                    if (hs.valid) BackupAndApplyPlayerStats(pHome, hs, "Mirror(Host)");
                } else {
                    if (pHome && hs.valid) BackupAndApplyPlayerStats(pHome, hs, "Home(P1)");
                    if (pAway && as.valid) BackupAndApplyPlayerStats(pAway, as, "Away(P2)");
                }
            }
            if (pHome) {
                Log("[Blacktop] Drafted Home #%d -> pool=%u idx=%u (code=0x%04x ptr=0x%08x)",
                    i, (unsigned)(hCode >> 13), (unsigned)(hCode & 0x1FFF), (unsigned)hCode, (unsigned)(uintptr_t)pHome);
                AddPlayerToTeam(streetHome, pHome);
                *(uint32_t *)(pHome + 0x78) &= 0xFFFFF3FFU;
                if (*(void **)(pHome + 0x14) == nullptr) *(void **)(pHome + 0x14) = streetHome;
            }
            if (pAway) {
                Log("[Blacktop] Drafted Away #%d -> pool=%u idx=%u (code=0x%04x ptr=0x%08x)",
                    i, (unsigned)(aCode >> 13), (unsigned)(aCode & 0x1FFF), (unsigned)aCode, (unsigned)(uintptr_t)pAway);
                AddPlayerToTeam(streetAway, pAway);
                *(uint32_t *)(pAway + 0x78) = (*(uint32_t *)(pAway + 0x78) & 0xFFFFF7FFU) | 0x400U;
                if (*(void **)(pAway + 0x14) == nullptr) *(void **)(pAway + 0x14) = streetAway;
            }
        }
    } else {
        for (int i = 0; i < playersPerSide; i++) {
            int hIdx = -1, aIdx = -1;
            uint8_t *pHome = (playersPerSide == 1)
                ? PickBlacktopPlayer(origHome, origHomeCount, homeSlot, &hIdx)
                : PickBlacktopPlayer(origHome, origHomeCount, i, &hIdx);
            uint8_t *pAway = (playersPerSide == 1)
                ? PickBlacktopPlayer(origAway, origAwayCount, awaySlot, &aIdx)
                : PickBlacktopPlayer(origAway, origAwayCount, i, &aIdx);
            if (pHome) {
                uint32_t pid = (*(uint32_t *)(pHome + 0x7c) >> 8) & 0x1fffu;
                Log("[Blacktop] Home player #%d: slotSpec=%d -> rosterIdx=%d (playerId=%u)", i, homeSlot, hIdx, (unsigned)pid);
                AddPlayerToTeam(streetHome, pHome);
                *(uint32_t *)(pHome + 0x78) &= 0xFFFFF3FFU;
                if (*(void **)(pHome + 0x14) == nullptr) *(void **)(pHome + 0x14) = streetHome;
            }
            if (pAway) {
                uint32_t pid = (*(uint32_t *)(pAway + 0x7c) >> 8) & 0x1fffu;
                Log("[Blacktop] Away player #%d: slotSpec=%d -> rosterIdx=%d (playerId=%u)", i, awaySlot, aIdx, (unsigned)pid);
                AddPlayerToTeam(streetAway, pAway);
                *(uint32_t *)(pAway + 0x78) = (*(uint32_t *)(pAway + 0x78) & 0xFFFFF7FFU) | 0x400U;
                if (*(void **)(pAway + 0x14) == nullptr) *(void **)(pAway + 0x14) = streetAway;
            }
        }
    }

    // Enable or disable Player Lock across ALL Blacktop modes (1v1, 2v2, 3v3, 4v4, 5v5)
    // Uses NBA 2K14's exact Player Lock setter 0x004a8570 ([setup + slot*0x5c + 0x4c] = lockPos).
    // (NOTE: Do NOT touch 0x004a8240/0x004a8280 — those store UserProfile* pointers at +0x44!)
    typedef void (__attribute__((fastcall)) *SetRuleBit_t)(void *bitset, int bitIndex, int val);
    auto SetRuleBit = (SetRuleBit_t)0x00411f10;

    if (setup != nullptr) {
        int lockedCount = 0;
        for (int slot = 0; slot < 10; slot++) {
            int teamSide = *(int *)(setup + slot * 0x5c + 0x34);
            if (teamSide == 1 || teamSide == 2) {
                int lockPos = (playerLock != 0) ? 1 : 0;
                SetPlayerLock(slot, lockPos);
                lockedCount++;
            }
        }
        Log("[Blacktop] Player Lock %s (pos=%d) on %d active controller(s) [camera=%d]",
            playerLock ? "ENABLED" : "DISABLED", playerLock ? 1 : 0, lockedCount, g_cfgBtCameraId);
    }

    SetUniform(0, 0);
    SetUniform(1, 0);
    SetGameplaySliders(2); // 2 = Streetball sliders
    SetBlacktopRule(isFullCourt ? 0 : 1);

    uint8_t rules16[16] = {};
    BuildOnlineStreetRules(rules16, isFullCourt);
    // Bit 3 of rules16+4 is NBA 2K14's master Online Player-Lock flag (checked by 0x005d41d0
    // for camera context mode 9 -> cam 20 behind-player camera + per-PC local player tracking!).
    // When blacktop_player_lock=0, clear bits 3 & 4 for full team switching + normal pause menu.
    SetRuleBit(rules16 + 4, 3, playerLock ? 1 : 0);
    if (!playerLock) {
        SetRuleBit(rules16 + 4, 4, 0);
    }
    SetModeId(0x36 + playersPerSide);   // 0x37=1v1, 0x38=2v2, 0x39=3v3, 0x3a=4v4, 0x3b=5v5
    g_liveBtCameraId = g_cfgBtCameraId;
    g_inOnlineBlacktopMatch = true;
    g_lanBlacktopDraftPending = false;
    g_blacktopOpenedFromOnline = false;
    g_lanBlacktopClientPickMode = false;
    if (g_hostingActive) {
        uint64_t oldSid = 0;
        EnterCriticalSection(&g_lanCs);
        oldSid = g_hostBeacon.sessionId;
        g_hostingActive = false;
        LeaveCriticalSection(&g_lanCs);
        BroadcastHostBye(oldSid);
    }

    void *res = nullptr;
    if (isFullCourt) {
        void *obj = AllocGameMode(0x44);
        if (!obj) return g_origRankedVsCreateMode(thisPtr);
        res = FullCourtStreetGameModeCtor(obj, 0, rules16, targetScore, makeItTakeIt);
    } else {
        void *obj = AllocGameMode(0xf0);
        if (!obj) return g_origRankedVsCreateMode(thisPtr);
        res = StreetGameModeCtor(obj, 0, rules16, targetScore, makeItTakeIt);
    }
    Log("[Blacktop] Created %s @ 0x%08x (streetHome=%u players, streetAway=%u players)",
        isFullCourt ? "FullCourtStreetGameMode" : "StreetGameMode",
        (unsigned)(uintptr_t)res, (unsigned)streetHome[0x7d], (unsigned)streetAway[0x7d]);
    return res;
}

// 10. LoadRoster_603680 (0x00603680, 6 stolen bytes: 81 ec 30 01 00 00) -> ret
//     Skips Online's forced reload of default L"roster.iff" (0x0059e371 / 0x0058c8ed)
//     when keep_custom_roster=1 and a roster is already loaded in memory!
static void __attribute__((fastcall)) Hook_LoadRoster_603680(void *thisPtr, const wchar_t *filename) {
    uintptr_t retAddr = (uintptr_t)__builtin_return_address(0);
    auto GetActiveRoster = (GetActiveRoster_t)0x00a09d00;
    uint8_t *active = GetActiveRoster();

    bool isDefaultRoster = (filename != nullptr && _wcsicmp(filename, L"roster.iff") == 0);
    bool isOnlineCaller = (retAddr >= 0x00580000u && retAddr < 0x005A0000u);

    if (g_cfgKeepCustomRoster != 0 && active != nullptr && isDefaultRoster && isOnlineCaller) {
        uint16_t pCnt = 0, tCnt = 0;
        uint32_t h = ComputeActiveRosterHash(&pCnt, &tCnt);
        Log("[Roster] Preserved active roster (skipped Online L\"roster.iff\" reload from ret=0x%08x; hash=0x%08x %uT/%uP)",
            (unsigned)retAddr, (unsigned)h, (unsigned)tCnt, (unsigned)pCnt);
        return;
    }

    Log("[Roster] LoadRoster(ret=0x%08x, file='%ls', active=0x%08x) -> calling original",
        (unsigned)retAddr, filename ? filename : L"(null)", (unsigned)(uintptr_t)active);
    g_origLoadRoster(thisPtr, filename);
}

// 11. OpenMovie (0x005e2ab9, after null check at 0x005e2ab0, 7 stolen bytes: 56 8b 35 3c ec 94 01) -> ret 8
//     Logs all .mov playback and requests immediate native stop ([movie+0x22c4]=1)
//     for boot_movie.mov so UpdateMovie (0x005def94) finishes it cleanly on Frame 1!
static void * __attribute__((fastcall)) Hook_OpenMovieNonNull(
    const wchar_t *filename, uint32_t edxArg, uint32_t a1, uint32_t a2)
{
    uintptr_t retAddr = (uintptr_t)__builtin_return_address(0);
    bool isBootMovie = false;
    if (filename != nullptr) {
        // Case-insensitive substring check for "boot_movie"
        for (const wchar_t *p = filename; *p; p++) {
            if (_wcsnicmp(p, L"boot_movie", 10) == 0) {
                isBootMovie = true;
                break;
            }
        }
    }
    void *movie = g_origOpenMovieNonNull(filename, edxArg, a1, a2);
    if (g_cfgSkipIntro != 0 && isBootMovie && movie != nullptr) {
        // Set NBA 2K14's native stop-requested flag (+0x22c4) instead of returning nullptr
        // so the caller (0x0215aa18) transitions cleanly through StopMovie -> state 5 (finished)!
        *(uint32_t *)((uint8_t *)movie + 0x22c4) = 1;
        Log("[Movie] Instant-stopped startup intro '%ls' (ret=0x%08x, movie=0x%08x, stopFlag=1)",
            filename, (unsigned)retAddr, (unsigned)(uintptr_t)movie);
        return movie;
    }
    Log("[Movie] OpenMovie(ret=0x%08x, file='%ls') -> 0x%08x",
        (unsigned)retAddr, filename ? filename : L"(null)", (unsigned)(uintptr_t)movie);
    return movie;
}

// 12. Native Online Blacktop Draft Flow (v2.6.1):
//     - StartOnlineQuickMatch(uiMgr): runs PC NBA 2K14's exact QUICK MATCH launcher (0x00aa9310)
//       which sets mode=3 (ONLINE_RANKED_VS_MATCH) and opens Searching screen 0xef9820.
//     - Hook_OnlineQuickMatch_aa9310 (0x00aa9310): clears stale draft state so QUICK MATCH stays
//       clean (while still automatically joining a LAN Host who is hosting a drafted Blacktop match!)
//     - Hook_OnlineBlacktopTab_aa92d0 (0x00aa92d0): repurposes PC Online -> QUICK MATCH TEAM-UP
//       (mode=1, ONLINE_PUBLIC_TEAMUP_MATCH) as LAN BLACKTOP!
//       If a LAN Host already drafted a Blacktop match, joins it immediately; otherwise opens
//       NBA 2K14's native Blacktop UI (0x00f522f0) to pick 1v1..5v5, score, rules, and ANY players!
//     - Hook_OfflineBlacktopLaunch_9dd390 (0x009dd390): intercepts "Start Game" from that native
//       Blacktop UI, captures the exact drafted roster indices + rules, and launches LAN hosting!
static void StartOnlineQuickMatch(void *uiMgr) {
    if (!uiMgr) {
        uiMgr = g_lastOnlineUiMgr;
    }
    if (!uiMgr) {
        auto GetUiMgr = (GetUiManager_t)0x004dfc00;
        uiMgr = GetUiMgr();
    }
    if (!uiMgr || !g_origOnlineQuickMatch) {
        Log("[OnlineBlacktop] ERROR: Cannot start Quick Match (uiMgr=0x%08x, orig=0x%08x)",
            (unsigned)(uintptr_t)uiMgr, (unsigned)(uintptr_t)g_origOnlineQuickMatch);
        return;
    }
    Log("[OnlineBlacktop] Launching PC Quick Match via 0x00aa9310 (uiMgr=0x%08x)", (unsigned)(uintptr_t)uiMgr);
    g_origOnlineQuickMatch(uiMgr);
}

static bool SendClientBlacktopPick(
    uint32_t hostIp, uint64_t sessionId,
    const uint16_t awayPicks[5], uint8_t count,
    LanBeaconPacket *outAck)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));

    LanBeaconPacket pkt = {};
    memcpy(pkt.magic, "2K14LAN4", 8);
    pkt.type = 3; // CLIENT_PICK
    pkt.sessionId = sessionId;
    pkt.hostPlayerId = g_playerId;
    pkt.draftActive = 1;
    pkt.draftPlayersPerSide = count;
    for (int k = 0; k < 5; k++) {
        pkt.draftHomeIdx[k] = 0xFFFF;
        pkt.draftAwayIdx[k] = awayPicks[k];
    }
    strncpy(pkt.hostName, g_playerName, sizeof(pkt.hostName) - 1);

    sockaddr_in bcastDst = {};
    bcastDst.sin_family = AF_INET;
    bcastDst.sin_addr.s_addr = INADDR_BROADCAST;
    bcastDst.sin_port = htons(g_discoveryPort);

    sockaddr_in uniDst = {};
    uniDst.sin_family = AF_INET;
    uniDst.sin_addr.s_addr = htonl(hostIp);
    uniDst.sin_port = htons(g_discoveryPort);

    DWORD start = GetTickCount();
    DWORD lastSend = 0;
    bool gotAck = false;
    while (GetTickCount() - start < 1600) {
        DWORD now = GetTickCount();
        if (lastSend == 0 || (now - lastSend >= 200)) {
            lastSend = now;
            // Send to BOTH broadcast (works for same-PC 2-window Wine) AND unicast (works across subnets)
            sendto(s, (const char *)&pkt, sizeof(pkt), 0, (sockaddr *)&bcastDst, sizeof(bcastDst));
            if (hostIp != 0) {
                sendto(s, (const char *)&pkt, sizeof(pkt), 0, (sockaddr *)&uniDst, sizeof(uniDst));
            }
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        timeval tv = { 0, 50000 }; // 50ms
        if (select(0, &rfds, nullptr, nullptr, &tv) > 0 && FD_ISSET(s, &rfds)) {
            LanBeaconPacket resp = {};
            sockaddr_in from = {};
            int fromLen = sizeof(from);
            int n = recvfrom(s, (char *)&resp, sizeof(resp), 0, (sockaddr *)&from, &fromLen);
            if (n == (int)sizeof(LanBeaconPacket) &&
                memcmp(resp.magic, "2K14LAN4", 8) == 0 &&
                resp.type == 4 && resp.sessionId == sessionId) {
                if (outAck) *outAck = resp;
                gotAck = true;
                break;
            }
        }
    }
    closesocket(s);
    return gotAck;
}

// Safe Opponent placeholder Player structs for auto-skipped Team 2 slots (up to 5v5):
// - When Host (P1) is drafting: shows "Waiting for P2" under OPPONENT.
// - When Client (P2) is drafting: clones Host's ACTUAL picked player (so P2 sees who they face,
//   while using a distinct pointer address so P2 can still pick the same player for a mirror match!).
static uint8_t g_blankTeam2Players[5][0x1E4] = {};
static const wchar_t kWaitFirstWstr[] = L"Waiting for";
static const wchar_t kWaitLastWstr[]  = L"P2";

static void *MakeOpponentPlaceholder(int team2Slot, void *srcPlayer) {
    if (team2Slot < 0 || team2Slot >= 5) team2Slot = 0;
    uint8_t *dst = g_blankTeam2Players[team2Slot];

    // If P2 is joining an active drafted Host, preview the Host's REAL player under OPPONENT!
    if (g_lanBlacktopClientPickMode && team2Slot < (int)g_pendingHostBeacon.draftPlayersPerSide) {
        auto GetActiveRoster = (GetActiveRoster_t)0x00a09d00;
        uint8_t *roster = GetActiveRoster();
        uint16_t hostCode = g_pendingHostBeacon.draftHomeIdx[team2Slot];
        uint8_t *hostPlayer = DecodeRosterPlayer(roster, hostCode);
        if (hostPlayer && !IsBadReadPtr(hostPlayer, kPlayerStructStride)) {
            memcpy(dst, hostPlayer, kPlayerStructStride);
            return dst; // keeps Host's real FirstName* & LastName*!
        }
    }

    if (srcPlayer && !IsBadReadPtr(srcPlayer, kPlayerStructStride)) {
        memcpy(dst, srcPlayer, kPlayerStructStride);
    } else {
        memset(dst, 0, kPlayerStructStride);
    }
    *(const wchar_t **)(dst + 0x00) = kWaitFirstWstr; // "Waiting for"
    *(const wchar_t **)(dst + 0x04) = kWaitLastWstr;  // "P2"
    return dst;
}

static void __attribute__((fastcall)) OnBlacktopPlayerPicked_ad4103(void *pickedPlayer) {
    int &total = *(int *)0x0134d4e8;
    void **arr = (void **)0x0134d4ec;
    int maxPlayers = *(int *)0x0134d490;

    if (g_lanBlacktopDraftPending) {
        // Online Blacktop: auto-skip Team 2! Fill Your Team (even slot) + Opponent preview (odd slot).
        if ((total & 1) == 0) {
            int slotIdx = total / 2;
            void *oppP = MakeOpponentPlaceholder(slotIdx, pickedPlayer);
            if (total >= 0 && total < 10) arr[total] = pickedPlayer;
            if (total + 1 >= 0 && total + 1 < 10) arr[total + 1] = oppP;
            total += 2;
            if (maxPlayers > 0 && total > maxPlayers) total = maxPlayers;
        } else {
            // Recovery if user pressed Back/Undo once (landed on odd slot)
            int slotIdx = (total - 1) / 2;
            void *oppP = MakeOpponentPlaceholder(slotIdx, pickedPlayer);
            if (total - 1 >= 0 && total - 1 < 10) arr[total - 1] = pickedPlayer;
            if (total >= 0 && total < 10) arr[total] = oppP;
            total += 1;
        }
        Log("[OnlineBlacktop] Picked Your Team player (auto-skipped Opponent slot!) -> totalDrafted=%d/%d (ptr=0x%08x)",
            total, maxPlayers, (unsigned)(uintptr_t)pickedPlayer);
        return;
    }

    // Offline Singleplayer Blacktop: exact vanilla behavior!
    if (total >= 0 && total < 10) {
        arr[total] = pickedPlayer;
    }
    total++;
}

static void __attribute__((fastcall)) Hook_EnterNbaBlacktopHub_ad3200(void *uiMgr) {
    if (!g_enteringBlacktopFromOnline) {
        // User opened offline Singleplayer NBA Blacktop from Main Menu -> clear any stale Online draft flags & restore labels!
        g_lanBlacktopDraftPending = false;
        g_blacktopOpenedFromOnline = false;
        g_lanBlacktopClientPickMode = false;
        g_forceHostOnce = false;
        SetBlacktopTeamLabels(false);
    }
    if (g_origEnterNbaBlacktopHub) {
        g_origEnterNbaBlacktopHub(uiMgr);
    }
}

static void OpenBlacktopHubFromOnline(void *uiMgr) {
    g_blacktopOpenedFromOnline = true;
    g_enteringBlacktopFromOnline = true;
    SetBlacktopTeamLabels(true);
    if (g_origEnterNbaBlacktopHub) {
        g_origEnterNbaBlacktopHub(uiMgr);
    } else {
        auto EnterNbaBlacktopHub = (OnlineMenuAction_t)0x00ad3200;
        EnterNbaBlacktopHub(uiMgr);
    }
    g_enteringBlacktopFromOnline = false;
}

static void __attribute__((fastcall)) Hook_OnlineQuickMatch_aa9310(void *uiMgr) {
    g_lastOnlineUiMgr = uiMgr;
    g_lanBlacktopDraftPending = false;
    g_blacktopOpenedFromOnline = false;
    g_lanBlacktopClientPickMode = false;
    g_forceHostOnce = false;
    memset(&g_localDraft, 0, sizeof(g_localDraft));
    memset(&g_activeDraft, 0, sizeof(g_activeDraft));
    Log("[OnlineMenu] QUICK MATCH (0x00aa9310) clicked -> standard LAN Quick Match (or join active LAN Blacktop Host)");
    g_origOnlineQuickMatch(uiMgr);
}

static void __attribute__((fastcall)) Hook_OnlineBlacktopTab_aa92d0(void *uiMgr) {
    g_lastOnlineUiMgr = uiMgr;
    EnsureLocalAccountPopulated();
    PatchOnlineMenuLabels();

    // Quick 350ms check: is a LAN Host already hosting a drafted Blacktop match?
    LanBeaconPacket found = {};
    uint32_t hostIp = 0;
    if (_stricmp(g_role, "host") != 0 && SearchForLanHost(&found, &hostIp, 350) && found.draftActive != 0) {
        // Early roster/mod sync check before Client picks their player!
        if (g_cfgCheckModSync != 0) {
            uint16_t myPlayers = 0, myTeams = 0;
            uint32_t myRosterHash = ComputeActiveRosterHash(&myPlayers, &myTeams);
            bool rosterMismatch = (found.rosterHash != 0 && myRosterHash != 0 && found.rosterHash != myRosterHash);
            bool modMismatch = (found.gameplayModHash != 0 && g_gameplayModHash != 0 && found.gameplayModHash != g_gameplayModHash);
            if (rosterMismatch && !modMismatch && g_cfgSyncPlayerStats != 0) {
                Log("[OnlineBlacktop] Separate .ROS saves detected -> allowed (sync_player_stats=1 will sync drafted stats in RAM!)");
                rosterMismatch = false;
            }
            if ((rosterMismatch || modMismatch) && g_cfgStrictModSync != 0) {
                char msg[768] = {};
                snprintf(msg, sizeof(msg),
                    "Cannot join LAN Blacktop Host '%s' - Roster / Mod mismatch!\n\n"
                    "%s%s"
                    "Host Roster: 0x%08X (%uT/%uP) | Your Roster: 0x%08X (%uT/%uP)\n"
                    "Load the exact same .ROS roster in Options -> Load/Save first!",
                    found.hostName,
                    rosterMismatch ? "- ROSTER MISMATCH\n" : "",
                    modMismatch ? "- GAMEPLAY MOD MISMATCH\n" : "",
                    (unsigned)found.rosterHash, (unsigned)found.rosterTeamCount, (unsigned)found.rosterPlayerCount,
                    (unsigned)myRosterHash, (unsigned)myTeams, (unsigned)myPlayers);
                Log("[OnlineBlacktop] Early SyncCheck MISMATCH with host '%s' -> aborting client pick", found.hostName);
                ShowMismatchPopupAsync(msg);
                return;
            }
        }

        // Open native NBA Blacktop UI for Player 2 so P2 chooses their OWN character(s)!
        g_pendingHostBeacon = found;
        g_pendingHostIp = hostIp;
        g_lanBlacktopDraftPending = true;
        g_lanBlacktopClientPickMode = true;
        g_forceHostOnce = false;
        memset(&g_localDraft, 0, sizeof(g_localDraft));
        Log("[OnlineBlacktop] Found active LAN Blacktop Host '%s' (%uv%u, score=%u) -> opening Blacktop UI for P2 to pick their own player(s)!",
            found.hostName, (unsigned)found.draftPlayersPerSide, (unsigned)found.draftPlayersPerSide, (unsigned)found.btScore);
        OpenBlacktopHubFromOnline(uiMgr);
        return;
    }

    // No drafted LAN Host active -> open NBA 2K14's REAL native NBA BLACKTOP hub (0x00ad3200) for Host!
    g_lanBlacktopDraftPending = true;
    g_lanBlacktopClientPickMode = false;
    g_forceHostOnce = false;
    memset(&g_localDraft, 0, sizeof(g_localDraft));
    Log("[OnlineBlacktop] NBA BLACKTOP (0x00aa92d0) clicked -> entering real NBA Blacktop hub as HOST (0x00ad3200, uiMgr=0x%08x)!",
        (unsigned)(uintptr_t)uiMgr);
    OpenBlacktopHubFromOnline(uiMgr);
}

static DWORD g_teamSelectEnterTick = 0;
static DWORD g_teamSelectLastTick = 0;
static bool  g_teamSelectAutoSent = false;

static void __attribute__((fastcall)) Hook_TeamSelectUpdate_554930(void *uiMgr) {
    if (g_activeDraft.active != 0 && *(int *)0x0161c4dc != 0) {
        DWORD now = GetTickCount();
        if (g_teamSelectLastTick == 0 || (now - g_teamSelectLastTick) > 2000) {
            g_teamSelectEnterTick = now;
            g_teamSelectAutoSent = false;
            Log("[OnlineBlacktop] Entered Online Team Select (c4dc=%d, elapsed=%.2f) -> will auto-ready!",
                *(int *)0x0161c4dc, *(float *)0x0161c7ac);
        }
        g_teamSelectLastTick = now;

        // Wait 400ms after entering Team Select so P2P controller slots settle, then auto-ready BOTH sides!
        if (!g_teamSelectAutoSent && (now - g_teamSelectEnterTick) >= 400) {
            g_teamSelectAutoSent = true;
            *(float *)0x0161c7ac = 999.0f;
            *(int *)0x0161c4d0 = 1; // Away ready
            *(int *)0x0161c4d4 = 1; // Home ready
            Log("[OnlineBlacktop] Auto-readied Online Team Select (%lums) -> launching drafted match!",
                (unsigned long)(now - g_teamSelectEnterTick));
        }
    }
    if (g_origTeamSelectUpdate) {
        g_origTeamSelectUpdate(uiMgr);
    }
}

static int __attribute__((fastcall)) Hook_RealBlacktopLaunch_ad51a0(int btMode, int ctrlSlot) {
    if (!g_lanBlacktopDraftPending) {
        return g_origOfflineBlacktopLaunch(btMode, ctrlSlot);
    }

    if (btMode < 1 || btMode > 5) {
        Log("[OnlineBlacktop] Non-street btMode=%d selected (Dunk/3PT) -> running normally offline", btMode);
        g_lanBlacktopDraftPending = false;
        g_lanBlacktopClientPickMode = false;
        return g_origOfflineBlacktopLaunch(btMode, ctrlSlot);
    }

    int playersPerSide = btMode; // 1=1v1, 2=2v2, 3=3v3, 4=4v4, 5=5v5
    int totalDrafted = *(int *)0x0134d4e8;
    uint8_t **draftArr = (uint8_t **)0x0134d4ec;
    int scoreToWin = *(int *)0x013329b4 + 5; // matches 0x00a33ad0()
    if (scoreToWin < 5) scoreToWin = 21;
    if (scoreToWin > 99) scoreToWin = 99;
    int makeItTakeIt = (*(int *)0x01332994 != 0) ? 1 : 0; // matches 0x00a33a20()

    auto GetActiveRoster = (GetActiveRoster_t)0x00a09d00;
    uint8_t *roster = GetActiveRoster();
    if (!roster || totalDrafted < 2) {
        Log("[OnlineBlacktop] ERROR: Invalid draft state (roster=0x%08x, totalDrafted=%d)",
            (unsigned)(uintptr_t)roster, totalDrafted);
        g_lanBlacktopDraftPending = false;
        g_lanBlacktopClientPickMode = false;
        return 0;
    }

    // Encode P1/Home slots (even indices 0,2,4,6,8) and P2/Away slots (odd indices 1,3,5,7,9)
    uint16_t pickedHome[5] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
    uint16_t pickedAway[5] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
    int capturedHome = 0, capturedAway = 0;
    for (int i = 0; i < playersPerSide; i++) {
        int hPos = i * 2;
        int aPos = i * 2 + 1;
        if (hPos < totalDrafted && draftArr[hPos] != nullptr) {
            uint16_t code = EncodeRosterPlayer(roster, draftArr[hPos]);
            if (code != 0xFFFF) {
                pickedHome[i] = code;
                capturedHome++;
            } else {
                Log("[OnlineBlacktop] WARN: Could not encode draftArr[%d]=0x%08x", hPos, (unsigned)(uintptr_t)draftArr[hPos]);
            }
        }
        if (aPos < totalDrafted && draftArr[aPos] != nullptr) {
            uint16_t code = EncodeRosterPlayer(roster, draftArr[aPos]);
            if (code != 0xFFFF) {
                pickedAway[i] = code;
                capturedAway++;
            } else if (pickedHome[i] != 0xFFFF) {
                // Team 2 slot held our blank placeholder -> default Away to Home pick until P2 sends CLIENT_PICK!
                pickedAway[i] = pickedHome[i];
                capturedAway++;
            }
        }
    }

    // Even if we entered Blacktop first (before another player started hosting), check LAN RIGHT NOW
    // before becoming Host so two players picking simultaneously never both become Host!
    bool isClientPick = g_lanBlacktopClientPickMode;
    if (!isClientPick && _stricmp(g_role, "host") != 0) {
        LanBeaconPacket lateHost = {};
        uint32_t lateHostIp = 0;
        if (SearchForLanHost(&lateHost, &lateHostIp, 350) && lateHost.draftActive != 0) {
            g_pendingHostBeacon = lateHost;
            g_pendingHostIp = lateHostIp;
            isClientPick = true;
            Log("[OnlineBlacktop] Late LAN Host '%s' (%uv%u) appeared while picking -> switching to P2 join!",
                lateHost.hostName, (unsigned)lateHost.draftPlayersPerSide, (unsigned)lateHost.draftPlayersPerSide);
        }
    }

    if (isClientPick) {
        // PLAYER 2 (Client) picked their own character(s)!
        // Use P2's own team picks (pickedHome[0..N-1], i.e. slot 1, 3, 5... that P2 chose for themselves)
        // as the Away team, and send CLIENT_PICK to Host before joining!
        uint8_t hostN = g_pendingHostBeacon.draftPlayersPerSide;
        if (hostN < 1) hostN = 1;
        if (hostN > 5) hostN = 5;

        uint16_t p2Away[5] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
        for (int i = 0; i < (int)hostN; i++) {
            p2Away[i] = (pickedHome[i] != 0xFFFF) ? pickedHome[i] : g_pendingHostBeacon.draftAwayIdx[i];
        }

        LanBeaconPacket ack = {};
        bool acked = SendClientBlacktopPick(g_pendingHostIp, g_pendingHostBeacon.sessionId, p2Away, hostN, &ack);
        Log("[OnlineBlacktop] P2 CLIENT_PICK sent to '%s' (acked=%d, %uv%u): P2_Away=[0x%04x,0x%04x,0x%04x,0x%04x,0x%04x]",
            g_pendingHostBeacon.hostName, acked ? 1 : 0, (unsigned)hostN, (unsigned)hostN,
            (unsigned)p2Away[0], (unsigned)p2Away[1], (unsigned)p2Away[2], (unsigned)p2Away[3], (unsigned)p2Away[4]);

        if (acked) {
            // Update local cache so VCSessionSearch sees the exact synced picks immediately
            EnterCriticalSection(&g_lanCs);
            g_cachedHost = ack;
            g_cachedHostRealIp = g_pendingHostIp;
            g_cachedHostTick = GetTickCount();
            g_hasCachedHost = true;
            LeaveCriticalSection(&g_lanCs);

            // Exchange full 484-byte RAM character stats over UDP (P2 sends Away stats, receives P1 Home stats!)
            if (g_cfgSyncPlayerStats != 0) {
                PlayerStatBlock p2Stats[5] = {};
                PlayerStatBlock p1Stats[5] = {};
                for (int i = 0; i < (int)hostN; i++) {
                    uint8_t *p = DecodeRosterPlayer(roster, p2Away[i]);
                    if (p) CapturePlayerStats(p, &p2Stats[i]);
                }
                bool statsOk = ExchangeBlacktopStats(g_pendingHostIp, g_pendingHostBeacon.sessionId, p2Stats, hostN, p1Stats);
                EnterCriticalSection(&g_lanCs);
                for (int i = 0; i < 5; i++) {
                    g_syncedAwayStats[i] = p2Stats[i];
                    g_syncedHomeStats[i] = statsOk ? p1Stats[i] : PlayerStatBlock{};
                }
                LeaveCriticalSection(&g_lanCs);
                Log("[StatsSync] P2 exchanged character stats with '%s' (ok=%d, slots=%u)",
                    g_pendingHostBeacon.hostName, statsOk ? 1 : 0, (unsigned)hostN);
            }
        }

        g_lanBlacktopDraftPending = false;
        g_lanBlacktopClientPickMode = false;
        g_forceHostOnce = false;

        auto GetUiMgr = (GetUiManager_t)0x004dfc00;
        StartOnlineQuickMatch(GetUiMgr());
        return 0;
    }

    // PLAYER 1 (Host) drafted the match -> save and begin LAN hosting!
    memset(&g_localDraft, 0, sizeof(g_localDraft));
    g_localDraft.active = 1;
    g_localDraft.playersPerSide = (uint8_t)playersPerSide;
    g_localDraft.scoreToWin = (uint8_t)scoreToWin;
    g_localDraft.makeItTakeIt = (uint8_t)makeItTakeIt;
    g_localDraft.isFullCourt = (uint8_t)(playersPerSide >= 4 ? 1 : 0);
    for (int k = 0; k < 5; k++) {
        g_localDraft.homeIdx[k] = pickedHome[k];
        g_localDraft.awayIdx[k] = pickedAway[k];
    }
    g_activeDraft = g_localDraft;

    // Capture Host (P1)'s own character stats for UDP stats sync (sent to P2 when P2 joins!)
    EnterCriticalSection(&g_lanCs);
    memset(g_syncedHomeStats, 0, sizeof(g_syncedHomeStats));
    memset(g_syncedAwayStats, 0, sizeof(g_syncedAwayStats));
    if (g_cfgSyncPlayerStats != 0) {
        for (int k = 0; k < playersPerSide; k++) {
            uint8_t *pH = DecodeRosterPlayer(roster, pickedHome[k]);
            if (pH) CapturePlayerStats(pH, &g_syncedHomeStats[k]);
            uint8_t *pA = DecodeRosterPlayer(roster, pickedAway[k]);
            if (pA) CapturePlayerStats(pA, &g_syncedAwayStats[k]);
        }
    }
    LeaveCriticalSection(&g_lanCs);

    Log("[OnlineBlacktop] CAPTURED HOST DRAFT! %dv%d score=%d miti=%d fullCourt=%d (home=%d away=%d) H=[0x%04x,0x%04x,0x%04x,0x%04x,0x%04x] A=[0x%04x,0x%04x,0x%04x,0x%04x,0x%04x]",
        playersPerSide, playersPerSide, scoreToWin, makeItTakeIt, (int)g_localDraft.isFullCourt,
        capturedHome, capturedAway,
        (unsigned)g_localDraft.homeIdx[0], (unsigned)g_localDraft.homeIdx[1], (unsigned)g_localDraft.homeIdx[2],
        (unsigned)g_localDraft.homeIdx[3], (unsigned)g_localDraft.homeIdx[4],
        (unsigned)g_localDraft.awayIdx[0], (unsigned)g_localDraft.awayIdx[1], (unsigned)g_localDraft.awayIdx[2],
        (unsigned)g_localDraft.awayIdx[3], (unsigned)g_localDraft.awayIdx[4]);

    g_lanBlacktopDraftPending = false;
    g_lanBlacktopClientPickMode = false;
    g_forceHostOnce = true;

    // Launch Online Quick Match hosting immediately (returning 0 prevents offline loading screen 0xf6b348!)
    auto GetUiMgr = (GetUiManager_t)0x004dfc00;
    StartOnlineQuickMatch(GetUiMgr());
    return 0;
}

// ============================================================================
// Patch Installer
// ============================================================================
static bool ApplyPatches() {
    // Verify .text is fully decrypted by checking 0x005b1f80, 0x0066b8f0, AND 0x00b57c00 (prevents unpack race!)
    const uint8_t expectedEntry[6] = { 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF9 };
    const uint8_t expectedCreate[7] = { 0x83, 0xEC, 0x28, 0x8B, 0x44, 0x24, 0x40 };
    const uint8_t expectedDobGate[3] = { 0x56, 0x8B, 0xF1 };
    if (memcmp((const void *)0x005b1f80, expectedEntry, sizeof(expectedEntry)) != 0 ||
        memcmp((const void *)0x0066b8f0, expectedCreate, sizeof(expectedCreate)) != 0 ||
        memcmp((const void *)0x00b57c00, expectedDobGate, sizeof(expectedDobGate)) != 0) {
        return false;
    }

    // 1. Online gate & DOB patches
    const uint8_t expectedUnderageSet[10] = { 0xC7, 0x05, 0xF4, 0x76, 0x0D, 0x01, 0x01, 0x00, 0x00, 0x00 };
    if (memcmp((const void *)0x005b182b, expectedUnderageSet, sizeof(expectedUnderageSet)) == 0) {
        uint8_t retByte = 0xC3;
        WriteMem(0x005b1820, &retByte, 1);
    }
    if (*(uint16_t *)0x00b55915 == 0x1B74) {
        uint8_t jmp = 0xEB;
        WriteMem(0x00b55915, &jmp, 1);
    }
    WriteJmpHook(0x005b1f80, (void *)&Hook_CheckOnlineAccess);
    WriteJmpHook(0x0059dc40, (void *)&Hook_OnlinePreEnterCheck);

    // 2. Disable 2K relay server (0x006722b0 -> mov eax, 0x63d3f183; ret 0x14) -> force direct P2P UDP!
    const uint8_t patchNoRelay[8] = { 0xB8, 0x83, 0xF1, 0xD3, 0x63, 0xC2, 0x14, 0x00 };
    WriteMem(0x006722b0, patchNoRelay, sizeof(patchNoRelay));

    // 3. Skip 2K session registration (0x00672050 -> mov eax, 0x504521a8; ret 0x8)
    const uint8_t patchRegOk[8] = { 0xB8, 0xA8, 0x21, 0x45, 0x50, 0xC2, 0x08, 0x00 };
    WriteMem(0x00672050, patchRegOk, sizeof(patchRegOk));

    // 4. Local IP & P2P port hooks
    WriteJmpHook(0x0066b8b0, (void *)&Hook_FillLocalHostAddr);
    WriteJmpHook(0x00670280, (void *)&Hook_GetExternalSocketAddr);

    // 5. VCSessionCreate (0x0066b8f0, 7 stolen bytes: 83 ec 28 8b 44 24 40)
    g_origVCSessionCreate = (VCSessionCreate_t)CreateTrampolineHook(0x0066b8f0, 7, (void *)&Hook_VCSessionCreate);
    Log("Hooked 0x0066b8f0 (VCSessionCreate) tramp=0x%08x", (unsigned)(uintptr_t)g_origVCSessionCreate);

    // 6. VCSessionSearch (0x0066bcc0)
    const uint8_t expectedSearch[4] = { 0x83, 0xEC, 0x1C, 0x57 };
    if (memcmp((const void *)0x0066bcc0, expectedSearch, sizeof(expectedSearch)) == 0) {
        WriteJmpHook(0x0066bcc0, (void *)&Hook_VCSessionSearch);
        Log("Hooked 0x0066bcc0 (VCSessionSearch)");
    } else {
        Log("ERROR: 0x0066bcc0 bytes mismatch!");
    }

    // 7. VCSessionDelete (0x0066a5c0, 6 stolen bytes: 83 ec 1c 57 8b f9)
    const uint8_t expectedDelete[6] = { 0x83, 0xEC, 0x1C, 0x57, 0x8B, 0xF9 };
    if (memcmp((const void *)0x0066a5c0, expectedDelete, sizeof(expectedDelete)) == 0) {
        g_origVCSessionDelete = (VCSessionDelete_t)CreateTrampolineHook(0x0066a5c0, 6, (void *)&Hook_VCSessionDelete);
        Log("Hooked 0x0066a5c0 (VCSessionDelete) tramp=0x%08x", (unsigned)(uintptr_t)g_origVCSessionDelete);
    } else {
        Log("ERROR: 0x0066a5c0 bytes mismatch!");
    }

    // 8. Allow same-IP peer join in xsess_66e230 (0x0066e2a6: 0f 85 a4 00 00 00 -> e9 a5 00 00 00 90)
    //    Lets 2 instances on the SAME PC (different UDP ports) join each other!
    const uint8_t expectedSelfIp[6] = { 0x0F, 0x85, 0xA4, 0x00, 0x00, 0x00 };
    if (memcmp((const void *)0x0066e2a6, expectedSelfIp, sizeof(expectedSelfIp)) == 0) {
        const uint8_t patchAllowSelfIp[6] = { 0xE9, 0xA5, 0x00, 0x00, 0x00, 0x90 };
        WriteMem(0x0066e2a6, patchAllowSelfIp, sizeof(patchAllowSelfIp));
        Log("Patched 0x0066e2a6 (allow same-IP multi-instance join)");
    } else {
        Log("WARN: 0x0066e2a6 bytes mismatch");
    }

    // 9. Patch lan_670dc0 (0x00670f84: movzx esi, word ptr [edi+0x7f6]) to read peer port from [eax+8]
    //    if non-zero (with fallback to [edi+0x7f6]), preserving EFLAGS for je 0x00670fc2!
    const uint8_t expectedSendPort[7] = { 0x0F, 0xB7, 0xB7, 0xF6, 0x07, 0x00, 0x00 };
    if (memcmp((const void *)0x00670f84, expectedSendPort, sizeof(expectedSendPort)) == 0) {
        uint8_t *stub = (uint8_t *)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (stub) {
            const uint8_t stubCode[] = {
                0x9C,                               // pushfd
                0x0F, 0xB7, 0x70, 0x08,             // movzx esi, word ptr [eax+8]
                0x66, 0x85, 0xF6,                   // test si, si
                0x75, 0x07,                         // jne +7
                0x0F, 0xB7, 0xB7, 0xF6, 0x07, 0x00, 0x00, // movzx esi, word ptr [edi+0x7f6]
                0x9D,                               // popfd
                0xC3                                // ret
            };
            memcpy(stub, stubCode, sizeof(stubCode));
            FlushInstructionCache(GetCurrentProcess(), stub, sizeof(stubCode));
            uint8_t callPatch[7];
            callPatch[0] = 0xE8;
            int32_t rel = (int32_t)((uintptr_t)stub - (0x00670f84 + 5));
            memcpy(&callPatch[1], &rel, 4);
            callPatch[5] = 0x90;
            callPatch[6] = 0x90;
            WriteMem(0x00670f84, callPatch, sizeof(callPatch));
            Log("Patched 0x00670f84 (use peer port from NetAddr+8) stub=0x%08x", (unsigned)(uintptr_t)stub);
        }
    } else {
        Log("WARN: 0x00670f84 bytes mismatch");
    }

    // 10. Hook GetOnlineTargetFps (0x005ba2a0) to fix vanilla 15 FPS lock -> 60 FPS!
    const uint8_t expectedOnlineFps[6] = { 0x8B, 0x0D, 0xC4, 0x9F, 0x87, 0x01 };
    if (memcmp((const void *)0x005ba2a0, expectedOnlineFps, sizeof(expectedOnlineFps)) == 0) {
        WriteJmpHook(0x005ba2a0, (void *)&Hook_GetOnlineTargetFps);
        Log("Hooked 0x005ba2a0 (GetOnlineTargetFps -> %d FPS)", g_cfgOnlineFps);
    } else {
        Log("WARN: 0x005ba2a0 bytes mismatch");
    }

    // 11. Hook RANKED_VS_v5 (0x0058a730, 7 stolen bytes: 83 ec 10 56 57 6a 38) for Blacktop 1v1/2v2/3v3!
    const uint8_t expectedCreateMode[7] = { 0x83, 0xEC, 0x10, 0x56, 0x57, 0x6A, 0x38 };
    if (memcmp((const void *)0x0058a730, expectedCreateMode, sizeof(expectedCreateMode)) == 0) {
        g_origRankedVsCreateMode = (RankedVsCreateMode_t)CreateTrampolineHook(
            0x0058a730, 7, (void *)&Hook_RankedVsCreateMode);
        Log("Hooked 0x0058a730 (RANKED_VS_v5 Blacktop switcher) tramp=0x%08x",
            (unsigned)(uintptr_t)g_origRankedVsCreateMode);
    } else {
        Log("WARN: 0x0058a730 bytes mismatch");
    }

    // 12. Skip ALL Age / DOB check screens (0x0054ad80 + all 6 pushers of 0x00f96f00!)
    if (g_cfgSkipAgeCheck != 0) {
        if (*(uint16_t *)0x0054ad80 == 0x1475) {
            uint8_t jmp = 0xEB;
            WriteMem(0x0054ad80, &jmp, 1);
            Log("Patched 0x0054ad80 (skip boot Age/DOB branch)");
        }
        // All 6 functions in the binary that push the DOB screen (0x00f96f00) start with 56 8B F1 and take 0 stack args
        const uintptr_t dobPushers[6] = {
            0x00b57c00, 0x00b57c30, 0x00b57c60, 0x00b57c90, 0x00b57cc0, 0x00b57cf0
        };
        const uint8_t expectedDob[3] = { 0x56, 0x8B, 0xF1 };
        int patchedDob = 0;
        for (int i = 0; i < 6; i++) {
            if (memcmp((const void *)dobPushers[i], expectedDob, 3) == 0) {
                uint8_t retByte = 0xC3;
                WriteMem(dobPushers[i], &retByte, 1);
                patchedDob++;
            }
        }
        Log("Patched %d/6 DOB screen pushers (0x00b57c00..0x00b57cf0 -> RET)", patchedDob);
    }

    // 13. Skip startup logos (bootup.iff), copyright splash (0xf05b00), & boot_movie.mov
    if (g_cfgSkipIntro != 0) {
        const uint8_t expectedIntroGate[5] = { 0xE9, 0xFB, 0xEA, 0x04, 0x00 };
        if (memcmp((const void *)0x0054ac40, expectedIntroGate, sizeof(expectedIntroGate)) == 0) {
            const uint8_t patchSkipIntro[5] = { 0x33, 0xC0, 0xC3, 0x90, 0x90 };
            WriteMem(0x0054ac40, patchSkipIntro, sizeof(patchSkipIntro));
            Log("Patched 0x0054ac40 (skip startup splash & boot_movie.mov gate)");
        } else {
            Log("WARN: 0x0054ac40 bytes mismatch");
        }

        // Skip waiting for bootup.iff 2K/NBA logos animation in boot state 0x11 (0x0054b494)
        const uint8_t expectedBootupWait[6] = { 0x0F, 0x85, 0xBB, 0x00, 0x00, 0x00 };
        if (memcmp((const void *)0x0054b494, expectedBootupWait, sizeof(expectedBootupWait)) == 0) {
            const uint8_t nops[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
            WriteMem(0x0054b494, nops, sizeof(nops));
            Log("Patched 0x0054b494 (skip bootup.iff splash logos wait)");
        } else {
            Log("WARN: 0x0054b494 bytes mismatch");
        }

        // Hook OpenMovie (0x005e2ab9, 7 stolen bytes: 56 8b 35 3c ec 94 01) to block boot_movie.mov from ANY caller
        const uint8_t expectedOpenMovie[7] = { 0x56, 0x8B, 0x35, 0x3C, 0xEC, 0x94, 0x01 };
        if (memcmp((const void *)0x005e2ab9, expectedOpenMovie, sizeof(expectedOpenMovie)) == 0) {
            g_origOpenMovieNonNull = (OpenMovie_t)CreateTrampolineHook(
                0x005e2ab9, 7, (void *)&Hook_OpenMovieNonNull);
            Log("Hooked 0x005e2ab9 (OpenMovie intro blocker) tramp=0x%08x",
                (unsigned)(uintptr_t)g_origOpenMovieNonNull);
        } else {
            Log("WARN: 0x005e2ab9 bytes mismatch");
        }
    }

    // 14. Hook LoadRoster_603680 (0x00603680, 6 stolen bytes: 81 ec 30 01 00 00) for Custom .ROS Rosters in Online!
    if (g_cfgKeepCustomRoster != 0) {
        const uint8_t expectedLoadRoster[6] = { 0x81, 0xEC, 0x30, 0x01, 0x00, 0x00 };
        if (memcmp((const void *)0x00603680, expectedLoadRoster, sizeof(expectedLoadRoster)) == 0) {
            g_origLoadRoster = (LoadRoster_t)CreateTrampolineHook(
                0x00603680, 6, (void *)&Hook_LoadRoster_603680);
            Log("Hooked 0x00603680 (LoadRoster custom .ROS preserver) tramp=0x%08x",
                (unsigned)(uintptr_t)g_origLoadRoster);
        } else {
            Log("WARN: 0x00603680 bytes mismatch");
        }
    }

    // 15. Native Online Blacktop Draft hooks (v2.6.1):
    //     - 0x00aa9310 (PC Online -> QUICK MATCH, mode=3 ONLINE_RANKED_VS_MATCH, 6 stolen bytes)
    //     - 0x00aa92d0 (PC Online -> QUICK MATCH TEAM-UP, mode=1 ONLINE_PUBLIC_TEAMUP_MATCH -> LAN BLACKTOP!)
    //     - 0x009dd390 (Offline NBA Blacktop launcher, 6 stolen bytes: 81 ec 9c 00 00 00)
    const uint8_t expectedPcQm[10] = { 0x83, 0xEC, 0x10, 0x56, 0x8B, 0xF1, 0x66, 0x0F, 0xEF, 0xC0 };
    if (memcmp((const void *)0x00aa9310, expectedPcQm, sizeof(expectedPcQm)) == 0) {
        g_origOnlineQuickMatch = (OnlineMenuAction_t)CreateTrampolineHook(
            0x00aa9310, 6, (void *)&Hook_OnlineQuickMatch_aa9310);
        Log("Hooked 0x00aa9310 (PC Online QUICK MATCH) tramp=0x%08x",
            (unsigned)(uintptr_t)g_origOnlineQuickMatch);
    } else {
        Log("WARN: 0x00aa9310 bytes mismatch");
    }

    const uint8_t expectedPcTeamUp[10] = { 0x83, 0xEC, 0x10, 0x56, 0x8B, 0xF1, 0xB8, 0x01, 0x00, 0x00 };
    if (memcmp((const void *)0x00aa92d0, expectedPcTeamUp, sizeof(expectedPcTeamUp)) == 0) {
        WriteJmpHook(0x00aa92d0, (void *)&Hook_OnlineBlacktopTab_aa92d0);
        Log("Hooked 0x00aa92d0 (PC Online QUICK MATCH TEAM-UP -> LAN BLACKTOP native draft!)");
    } else {
        Log("WARN: 0x00aa92d0 bytes mismatch");
    }

    const uint8_t expectedBtLaunch[6] = { 0x83, 0xEC, 0x2C, 0x53, 0x55, 0x56 };
    if (memcmp((const void *)0x00ad51a0, expectedBtLaunch, sizeof(expectedBtLaunch)) == 0) {
        g_origOfflineBlacktopLaunch = (OfflineBlacktopLaunch_t)CreateTrampolineHook(
            0x00ad51a0, 6, (void *)&Hook_RealBlacktopLaunch_ad51a0);
        Log("Hooked 0x00ad51a0 (Real NBA Blacktop native draft interceptor) tramp=0x%08x",
            (unsigned)(uintptr_t)g_origOfflineBlacktopLaunch);
    } else {
        Log("WARN: 0x00ad51a0 bytes mismatch");
    }

    // 15b. Hook EnterNbaBlacktopHub (0x00ad3200, 5 stolen bytes: 68 48 01 00 00)
    //      Clears Online Blacktop flags when user opens offline Singleplayer Blacktop from Main Menu!
    const uint8_t expectedBtHub[5] = { 0x68, 0x48, 0x01, 0x00, 0x00 };
    if (memcmp((const void *)0x00ad3200, expectedBtHub, sizeof(expectedBtHub)) == 0) {
        g_origEnterNbaBlacktopHub = (OnlineMenuAction_t)CreateTrampolineHook(
            0x00ad3200, 5, (void *)&Hook_EnterNbaBlacktopHub_ad3200);
        Log("Hooked 0x00ad3200 (EnterNbaBlacktopHub online/offline separator) tramp=0x%08x",
            (unsigned)(uintptr_t)g_origEnterNbaBlacktopHub);
    } else {
        Log("WARN: 0x00ad3200 bytes mismatch");
    }

    // 15c. Hook Blacktop draft pick commit (0x00ad4103, 19 bytes: mov edx,[134d4e8]; mov [edx*4+134d4ec],esi; inc [134d4e8])
    //      In Online Blacktop, auto-skips Team 2 selection by filling both Your Team + dummy Team 2 placeholder!
    const uint8_t expectedDraftPick[19] = {
        0x8B, 0x15, 0xE8, 0xD4, 0x34, 0x01,
        0x89, 0x34, 0x95, 0xEC, 0xD4, 0x34, 0x01,
        0xFF, 0x05, 0xE8, 0xD4, 0x34, 0x01
    };
    if (memcmp((const void *)0x00ad4103, expectedDraftPick, sizeof(expectedDraftPick)) == 0) {
        uint8_t *stub = (uint8_t *)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (stub) {
            uint8_t sc[] = {
                0x60,                         // pushad
                0x89, 0xF1,                   // mov ecx, esi
                0xB8, 0x00, 0x00, 0x00, 0x00, // mov eax, &OnBlacktopPlayerPicked_ad4103
                0xFF, 0xD0,                   // call eax
                0x61,                         // popad
                0xC3                          // ret
            };
            uint32_t fnAddr = (uint32_t)(uintptr_t)&OnBlacktopPlayerPicked_ad4103;
            memcpy(&sc[4], &fnAddr, 4);
            memcpy(stub, sc, sizeof(sc));
            FlushInstructionCache(GetCurrentProcess(), stub, sizeof(sc));

            uint8_t patch[19];
            memset(patch, 0x90, sizeof(patch));
            patch[0] = 0xE8;
            int32_t rel = (int32_t)((uintptr_t)stub - (0x00ad4103 + 5));
            memcpy(&patch[1], &rel, 4);
            WriteMem(0x00ad4103, patch, sizeof(patch));
            Log("Patched 0x00ad4103 (Online Blacktop auto-skip Team 2 pick) stub=0x%08x", (unsigned)(uintptr_t)stub);
        }
    } else {
        Log("WARN: 0x00ad4103 bytes mismatch");
    }

    // 16. Auto-skip redundant Online Team Select screen when Native Blacktop Draft is active (v2.7.2)
    //     Patches event-table pointer at 0x00f07074 (Event 6 Update -> 0x00554930) cleanly with zero stolen bytes!
    if (*(uint32_t *)0x00f07074 == 0x00554930u) {
        g_origTeamSelectUpdate = (OnlineMenuAction_t)0x00554930;
        uint32_t hookPtr = (uint32_t)(uintptr_t)&Hook_TeamSelectUpdate_554930;
        WriteMem(0x00f07074, &hookPtr, sizeof(hookPtr));
        Log("Hooked 0x00f07074 (Online Team Select auto-ready for Blacktop Draft)");
    } else {
        Log("WARN: 0x00f07074 pointer mismatch (got 0x%08x)", (unsigned)*(uint32_t *)0x00f07074);
    }

    // 17. Hook GetCurrentGameplayCameraId (0x0091d530) for blacktop_camera (player_lock / 2k / turbo / broadcast / default)
    const uint8_t expectedGetCam[7] = { 0xE8, 0x6B, 0x6C, 0x0D, 0x00, 0x85, 0xC0 };
    if (memcmp((const void *)0x0091d530, expectedGetCam, sizeof(expectedGetCam)) == 0) {
        WriteJmpHook(0x0091d530, (void *)&Hook_GetGameplayCameraId);
        Log("Hooked 0x0091d530 (GetCurrentGameplayCameraId -> bt_cam=%d)", g_cfgBtCameraId);
    } else {
        Log("WARN: 0x0091d530 bytes mismatch");
    }

    // 18. Hook UpdateLockedPlayer (0x0091c610, 11 stolen bytes: 56 c7 05 20 00 e2 01 00 00 00 00)
    //     Populates [0x01e20028] with THIS PC's local locked player in 2P Online Blacktop + F7/F8 live camera cycling!
    const uint8_t expectedUpdLock[11] = { 0x56, 0xC7, 0x05, 0x20, 0x00, 0xE2, 0x01, 0x00, 0x00, 0x00, 0x00 };
    if (memcmp((const void *)0x0091c610, expectedUpdLock, sizeof(expectedUpdLock)) == 0) {
        g_origUpdateLockedPlayer = (UpdateLockedPlayer_t)CreateTrampolineHook(
            0x0091c610, 11, (void *)&Hook_UpdateLockedPlayer_91c610);
        Log("Hooked 0x0091c610 (UpdateLockedPlayer per-PC lock target + F7/F8 live camera) tramp=0x%08x",
            (unsigned)(uintptr_t)g_origUpdateLockedPlayer);
    } else {
        Log("WARN: 0x0091c610 bytes mismatch");
    }

    *(int *)0x010d76f4 = 0;
    return true;
}

static DWORD WINAPI ModThread(LPVOID) {
    Log("NBA 2K14 LAN Mod v3.0.3 thread started (PID=%lu)", GetCurrentProcessId());
    LoadConfig();

    bool patched = false;
    for (int i = 0; i < 1200; i++) {
        if (!IsBadReadPtr((const void *)0x005b1f80, 6)) {
            if (ApplyPatches()) {
                patched = true;
                break;
            }
        }
        Sleep(25);
    }

    if (!patched) {
        Log("ERROR: Timed out waiting for nba2k14.exe .text unpack");
        return 1;
    }

    // Compute gameplay-affecting files hash AFTER patches are applied (never delays boot patches!)
    if (g_cfgCheckModSync != 0) {
        g_gameplayModHash = ComputeGameplayModHash();
    }

    HANDLE hDisc = CreateThread(nullptr, 0, LanDiscoveryThread, nullptr, 0, nullptr);
    if (hDisc) CloseHandle(hDisc);

    Log("NBA 2K14 LAN Mod v3.0.3 active and ready!");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        InitializeCriticalSection(&g_logCs);
        InitializeCriticalSection(&g_lanCs);
        Log("=== dinput8.dll proxy v3.0.3 attached ===");
        LoadRealDInput8();
        HANDLE h = CreateThread(nullptr, 0, ModThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        RestoreSyncedPlayerStats();
        g_hostingActive = false;
        Log("=== dinput8.dll proxy v3.0.3 detached ===");
        if (g_log) {
            fclose(g_log);
            g_log = nullptr;
        }
        DeleteCriticalSection(&g_lanCs);
        DeleteCriticalSection(&g_logCs);
    }
    return TRUE;
}
