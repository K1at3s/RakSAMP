// Broken-data check, included by runtime_replay_test.cpp: feeds damaged server packets, chat text,
// player commands and backend answers to the client. The sequence depends only on the seed.
#include <random>
#ifdef _DEBUG
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#include <crtdbg.h>
#endif
extern FILE *flTextDrawsLog;
#define HOSTILE_HANDLERS(X) \
    X(ServerJoin, "wibn") X(ServerQuit, "wb") X(InitGame, "zzzzfzfzzziwzibbfzizi iiiibbbbsV") X(WorldPlayerAdd, "wbiffffib") X(WorldPlayerDeath, "w") \
    X(ScrDeathMessage, "bww") X(WorldPlayerRemove, "w") X(WorldVehicleAdd, "wR") X(WorldVehicleRemove, "w") X(ConnectionRejected, "b") X(ClientMessage, "iL") \
    X(Chat, "ws") X(UpdateScoresPingsIPs, "wiiwiiwii") X(SetCheckpoint, "ffff") X(DisableCheckpoint, "") X(Pickup, "iR") X(DestroyPickup, "i") \
    X(RequestClass, "bR") X(SpawnConfirmed, "") X(ScrInitMenu, "bimffffiiiiiiiiiiiiimbmmmmbmm") X(ScrDialogBox, "wbsssH") X(ScrGameText, "iiL") \
    X(ScrPlayAudioStream, "s") X(ScrSetDrunkLevel, "i") X(ScrHaveSomeMoney, "i") X(ScrResetMoney, "") X(ScrSetPlayerPos, "fff") X(ScrSetPlayerFacingAngle, "f") \
    X(ScrSetSpawnInfo, "R") X(ScrSetPlayerHealth, "f") X(ScrSetPlayerArmour, "f") X(ScrSetPlayerSkin, "ii") X(ScrCreateObject, "wifffffff") \
    X(ScrCreate3DTextLabel, "wiffffbwwH") X(ScrShowTextDraw, "wDS") X(ScrHideTextDraw, "w") X(ScrEditTextDraw, "wS") X(ScrTogglePlayerSpectating, "i") \
    X(ScrSetWarGroup, "ss") X(ScrAddGangZone, "wffffi") X(ScrRemoveGangZone, "i") X(ScrFlashGangZone, "wi") X(ScrStopFlashGangZone, "w")
#define HOSTILE_SYNCS(X) X(Packet_AUTH_KEY) X(Packet_PlayerSync) X(Packet_UnoccupiedSync) X(Packet_AimSync) X(Packet_VehicleSync) \
    X(Packet_PassengerSync) X(Packet_TrailerSync) X(Packet_MarkersSync) X(Packet_BulletSync)
#define HOSTILE_TICKS(X) X(ProcessGmembers) X(ProcessZfFlashSummary) X(ProcessFrRetry) X(ProcessDbSync) X(ProcessZoneScan) X(ProcessZoneWarAutoJoin) \
    X(ProcessZtkTick) X(ProcessZgoReturn) X(ProcessAutomationRuntime) X(PumpBackendHttp) X(PollDiscordChat) X(PollCommands) X(RefreshWelcomeState) X(ProcessChatOutQueue)
#define X(name, layout) void name(RPCParameters *);
HOSTILE_HANDLERS(X)
#undef X
#define X(name) void name(Packet *, RakClientInterface *);
HOSTILE_SYNCS(X)
#undef X
#define X(name) void name();
HOSTILE_TICKS(X)
#undef X

namespace hostile {
struct Handler { const char *name; void (*call)(RPCParameters *); const char *layout; };
struct Sync { const char *name; void (*call)(Packet *, RakClientInterface *); };
struct Tick { const char *name; void (*call)(); };
#define X(name, layout) { #name, name, layout },
static const Handler kHandlers[] = { HOSTILE_HANDLERS(X) };
#undef X
#define X(name) { #name, name },
static const Sync kSyncs[] = { HOSTILE_SYNCS(X) };
static const Tick kTicks[] = { HOSTILE_TICKS(X) };
#undef X

// Phrases the parsers react to, so that damaged text gets past the first check.
static const char *kWords[] = { "(GROUP)", "(GROUP) Friend: ", "(GROUP) Stranger: ", "Friend", "Stranger", "ReplayBot", "TestGroup", "EnemyGroup", "[TG]", "{FF0000}", "{FFFFFF}", "{", "}",
    "ZONE WAR: ", " vs ", " wins against ", " loses to ", "takes over zone '#", "keeps zone '#", "Zone: '#", "'# 7'", "'#5'", "Type /gz2 to join", " has killed ", "(Weapon: ", "(Distance: ",
    "ADMIN: ", " banned ", " kicked ", " muted ", "(REASON: ", "GROUP: ", "changed the rank of ", "changed the role of ", " from '", "' to '", " invited ", " has left the group", ">> PM from ",
    "You logged in to your account", "won the zone war", "lost the zone war", "not in a zone war", "can be attacked in", "COMMAND MUTED FOR", "Time left: ", "owned by group ", "does not have members online",
    "Zone Name: #", "Tag: ", "Leader", "Co-Leader", "Member", "Last Active", "Name", "Kills", "Assists", "Deaths", "Dmg", "ID Name", "Next", "account ID ", "Members (", " Stats ->", "Player [",
    "Where would you like to go", "Freeroam", "Zone Info", "UIF - Group Members", "Player statistics", "\t", "\n", "\r\n", "~n~", "~r~~h~", ":", " ", "#", "(", ")", "'", "\"", "%s%n%x", "\\", "|", ",", "-", "/", "0", "1", "7", "08:27",
    "99999999999999999999", "-2147483648", "4294967295", "\xDE\xFD\xF0\xD6", "\xFF", "\x01", "\xE2\x82\xAC" };
static const char *kCommands[] = { "?act", "?alog", "?alogs", "?astats", "?az", "?cancel", "?changepass", "?disc", "?discordchat", "?durum", "?email", "?en", "?ginv", "?gkick", "?gm", "?gmembers",
    "?gname", "?grank", "?greet", "?grole", "?gst", "?gstats", "?guildid", "?gz", "?gz2", "?gzt", "?help", "?info", "?iptal", "?no", "?ping", "?pl", "?post", "?status", "?tag", "?tagscan", "?test",
    "?tr", "?unlink", "?w", "?m", "?welcomemsg", "?yes", "?za", "?zattack", "?zf", "?zgo", "?zgrp", "?zlist", "?zscan", "?zsnip", "?zwho" };

static std::mt19937 rng;
static unsigned Pick(unsigned count) { return count ? rng() % count : 0; }
static std::atomic<unsigned long long> steps(0);
static std::string current, payload; // what is running now, printed when it fails
static std::vector<std::string> failures; // each kind of failure is reported once

static std::string Text(size_t limit) {
    std::string text;
    if(!Pick(40)) text.assign(limit, "A%{9 #"[Pick(6)]);
    for(unsigned n = Pick(12); n && text.size() < limit; n--) {
        switch(Pick(8)) {
        case 0: for(unsigned k = Pick(40); k; k--) text += (char)(1 + Pick(255)); break;
        case 1: text += std::to_string((int)rng()); break;
        case 2: text += std::to_string(Pick(12)); break;
        case 3: text.append(Pick(90), (char)('a' + Pick(26))); break;
        default: text += kWords[Pick(_countof(kWords))];
        }
    }
    if(text.size() > limit) text.resize(limit);
    return text;
}
static std::string Command() {
    std::string text = kCommands[Pick(_countof(kCommands))];
    for(unsigned n = Pick(4); n; n--) { if(Pick(12)) text += ' '; text += Pick(3) ? Text(Pick(2) ? 24 : 200) : std::to_string(Pick(2) ? Pick(400) : rng()); }
    return text;
}
static std::string Json(int depth = 0) {
    static const char *keys[] = { "success", "groups", "name", "tag", "zones", "known", "players", "messages", "commands", "id", "type", "text", "command", "args", "data", "lang", "enabled", "message", "group",
        "author", "content", "status", "error", "rows", "loss", "fps", "ping", "age", "accountId", "welcome", "colors", "settings", "keys", "links" };
    switch(Pick(depth > 3 ? 6 : 9)) {
    case 0: return "null"; case 1: return Pick(2) ? "true" : "false"; case 2: return std::to_string((int)rng()); case 3: return "-1.5e300"; case 4: return std::to_string(Pick(20));
    case 5: return nlohmann::json(Text(Pick(2) ? 20 : 400)).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
    case 6: { std::string out = "["; for(unsigned n = Pick(5); n; n--) out += Json(depth + 1) + (n > 1 ? "," : ""); return out + "]"; }
    default: { std::string out = "{\"success\":true"; for(unsigned n = Pick(7); n; n--) out += std::string(",\"") + keys[Pick(_countof(keys))] + "\":" + Json(depth + 1); return out + "}"; }
    }
}
static float Number() {
    static const float odd[] = { 0, -0.0f, 1e38f, -3.4e38f, 1e-40f, INFINITY, -INFINITY, NAN, 3000, -3000, 65536 };
    return Pick(4) ? (float)((int)Pick(8000) - 4000) * 0.75f : odd[Pick(_countof(odd))];
}
static unsigned short Id() {
    static const unsigned short odd[] = { 0xFFFF, 0x7FFF, 0x8000, MAX_PLAYERS - 1, MAX_PLAYERS, MAX_PLAYERS + 1, MAX_VEHICLES, MAX_VEHICLES - 1, 1023, 1024, 1025, 299, 300 };
    return Pick(3) ? (unsigned short)Pick(12) : Pick(2) ? odd[Pick(_countof(odd))] : (unsigned short)rng();
}
static void Bytes(RakNet::BitStream &data, size_t count) { for(; count; count--) data.Write((BYTE)(Pick(3) ? Pick(4) : rng())); }
template<typename Length> static void Counted(RakNet::BitStream &data, size_t limit) {
    const std::string text = Text(limit);
    data.Write((Length)(Pick(30) ? text.size() : rng()));
    if(!text.empty()) data.Write(text.data(), (int)text.size());
}
static void Build(RakNet::BitStream &data, const char *layout) {
    static const int kInts[] = { 0, 1, 2, 3, 11, 30, -1, INT_MIN, INT_MAX, MAX_PLAYERS };
    for(; *layout; layout++) switch(*layout) {
    case 'z': data.Write(Pick(2) == 0); break;
    case 'b': data.Write((BYTE)(Pick(3) ? Pick(8) : rng())); break;
    case 'w': data.Write(Id()); break;
    case 'i': data.Write(Pick(4) ? kInts[Pick(_countof(kInts))] : (int)rng()); break;
    case 'f': data.Write(Number()); break;
    case 'n': Counted<BYTE>(data, 1 + Pick(20)); break; // player name
    case 's': Counted<BYTE>(data, Pick(3) ? 60 : 255); break;
    case 'S': Counted<unsigned short>(data, Pick(3) ? 200 : 1023); break;
    case 'L': Counted<DWORD>(data, Pick(3) ? 144 : 398); break;
    case 'H': stringCompressor->EncodeString(Text(Pick(3) ? 500 : 2040).c_str(), 2048, &data); break;
    case 'm': { std::string text = Text(MAX_MENU_LINE); text.resize(MAX_MENU_LINE); data.Write(text.data(), MAX_MENU_LINE); break; }
    case 'V': Bytes(data, 212); break;
    case 'R': Bytes(data, 24 + Pick(80)); break;
    case 'D': { // a text draw where the war result and timer readers look
        TEXT_DRAW_TRANSMIT draw = {};
        draw.fX = Pick(2) ? 220.0f + Pick(280) : Number(); draw.fY = Pick(2) ? 90.0f + 10 * Pick(30) : Number(); draw.fLetterHeight = Pick(4) ? 1.0f : Number();
        draw.dwLetterColor = rng(); draw.byteSelectable = (BYTE)Pick(2);
        data.Write((char *)&draw, sizeof(draw)); break; }
    }
}
// The packet ends right before an unreadable page, so reading past its end stops the test.
static unsigned char *Guarded(const std::vector<unsigned char> &bytes) {
    static unsigned char *page = nullptr; static const size_t room = 64 * 1024;
    if(!page) { DWORD old; page = (unsigned char *)VirtualAlloc(NULL, room + 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); assert(page && VirtualProtect(page + room, 4096, PAGE_NOACCESS, &old)); }
    assert(bytes.size() <= room);
    unsigned char *at = page + room - bytes.size();
    if(!bytes.empty()) memcpy(at, &bytes[0], bytes.size());
    return at;
}
static std::vector<unsigned char> Damage(const RakNet::BitStream &data, unsigned &bits) {
    bits = data.GetNumberOfBitsUsed();
    std::vector<unsigned char> bytes(data.GetData(), data.GetData() + (bits + 7) / 8);
    switch(Pick(5)) { // two in five packets stay intact
    case 0: for(unsigned n = 1 + Pick(6); n && !bytes.empty(); n--) bytes[Pick((unsigned)bytes.size())] ^= 1 << Pick(8); break;
    case 1: bits = Pick(bits + 1); bytes.resize((bits + 7) / 8); break;
    case 2: bytes.resize(1 + Pick(300)); for(auto &byte : bytes) byte = (unsigned char)rng(); bits = (unsigned)bytes.size() * 8 - Pick(8); break;
    }
    return bytes;
}
static void Fail(const std::string &why) {
    if(std::find(failures.begin(), failures.end(), current + why) != failures.end()) return;
    failures.push_back(current + why);
    std::cout << "FAILED (" << why << ") at step " << steps << ": " << current << "\n";
    std::cout << payload.substr(0, 1500) << std::endl;
}
// A debug build (/MTd /Z7) also names the lines that led here.
static std::string Callers() {
    std::string out;
#ifdef _DEBUG
    static const BOOL ready = (SymSetOptions(SYMOPT_LOAD_LINES), SymInitialize(GetCurrentProcess(), NULL, TRUE)); if(!ready) return out;
    void *frames[24]; const int count = CaptureStackBackTrace(2, 24, frames, NULL);
    for(int i = 0; i < count; i++) {
        IMAGEHLP_LINE line = { sizeof(line) }; DWORD offset = 0;
        if(SymGetLineFromAddr(GetCurrentProcess(), (DWORD)frames[i] - 1, &offset, &line) && strstr(line.FileName, "client")) out += "\n    " + std::string(strstr(line.FileName, "client")) + ":" + std::to_string(line.LineNumber);
    }
#endif
    return out;
}
static LONG WINAPI OnCrash(EXCEPTION_POINTERS *info) {
    char where[96]; sprintf_s(where, sizeof(where), "exception %08lX at %p", info->ExceptionRecord->ExceptionCode, info->ExceptionRecord->ExceptionAddress);
    Fail(where + Callers()); TerminateProcess(GetCurrentProcess(), 3); return EXCEPTION_EXECUTE_HANDLER;
}
static void __cdecl OnDroppedText(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t) {
    Fail("a text did not fit its buffer" + Callers());
}
static std::string Hex(const std::vector<unsigned char> &bytes) {
    std::string out; char two[4];
    for(unsigned char byte : bytes) { if(byte >= 32 && byte < 127) out += (char)byte; else { sprintf_s(two, sizeof(two), "\\%02x", byte); out += two; } }
    return out;
}
static void RemoveTree(const std::string &dir) { // only ever called for the check's own temporary folder
    WIN32_FIND_DATAA entry; HANDLE find = FindFirstFileA((dir + "\\*").c_str(), &entry);
    if(find != INVALID_HANDLE_VALUE) {
        do {
            const std::string name = entry.cFileName; if(name == "." || name == "..") continue;
            if(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(dir + "\\" + name); else DeleteFileA((dir + "\\" + name).c_str());
        } while(FindNextFileA(find, &entry));
        FindClose(find);
    }
    RemoveDirectoryA(dir.c_str());
}
static void Setup() {
    ClientReplay() = ReplayState(); ClientReplay().enabled = true;
    InvalidateBackendResponses(); ResetAutomationSession(); ResetChatOutQueue();
    iAreWeConnected = iGameInited = iSpawned = 1; g_myPlayerID = 1; g_loginPending = false;
    strcpy_s(g_szNickName, sizeof(g_szNickName), "ReplayBot");
    const char *names[] = { "", "ReplayBot", "Friend", "Stranger" };
    for(int i = 1; i < 4; i++) { playerInfo[i].iIsConnected = 1; strcpy_s(playerInfo[i].szPlayerName, sizeof(playerInfo[i].szPlayerName), names[i]); }
    g_myGroupName = "TestGroup"; g_enemyGroupName.clear(); g_isEngineActive = true; g_sessionToken = "replay-token"; g_myHWID = "replay-hwid";
    settings.uiPickupsLogging = settings.uiObjectsLogging = settings.uiTextLabelsLogging = settings.uiTextDrawsLogging = Pick(2);
    settings.runMode = Pick(3) ? RUNMODE_NORMAL : RUNMODE_FOLLOWPLAYER; strcpy_s(settings.szFollowingPlayerName, sizeof(settings.szFollowingPlayerName), "Friend");
}
static void Step() {
    const unsigned kind = Pick(100);
    if(kind < 60) {
        const Handler &handler = kHandlers[Pick(3) ? Pick(_countof(kHandlers)) : Pick(2) ? 10 : 20]; // chat lines and dialogs carry most of the logic
        RakNet::BitStream data; Build(data, handler.layout);
        RPCParameters packet = {}; const auto bytes = Damage(data, packet.numberOfBitsOfData);
        packet.input = Guarded(bytes); current = handler.name; payload = Hex(bytes);
        handler.call(&packet);
    } else if(kind < 72) {
        const Sync &sync = kSyncs[Pick(_countof(kSyncs))];
        RakNet::BitStream data; data.Write((BYTE)rng()); if(sync.call == Packet_MarkersSync) data.Write((int)Pick(40)); data.Write(Id()); Bytes(data, Pick(120));
        unsigned bits; const auto bytes = Damage(data, bits);
        Packet packet = {}; packet.data = Guarded(bytes); packet.length = (unsigned)bytes.size(); packet.bitSize = packet.length * 8;
        current = sync.name; payload = Hex(bytes);
        sync.call(&packet, pRakClient);
    } else if(kind < 84) {
        const std::string text = Command(); static const int senders[] = { 1, 2, 3, 9, -1, MAX_PLAYERS };
        const int sender = senders[Pick(_countof(senders))];
        current = "HandleGroupCommand"; payload = std::to_string(sender) + ": " + text;
        HandleGroupCommand(text.c_str(), sender);
    } else if(kind < 88 && !ClientReplay().http.empty()) {
        // Answer something the client really asked for, not always with what it expects.
        const std::string &request = ClientReplay().http[Pick((unsigned)ClientReplay().http.size())];
        ClientReplay().responses[request.substr(0, request.find('\n'))] = { Pick(4) ? 200 : 500, Pick(8) ? Json() : Text(300) };
    } else {
        ClientReplay().tick += Pick(4) ? Pick(3000) : Pick(400000);
        const Tick &tick = kTicks[Pick(_countof(kTicks))];
        current = tick.name; payload.clear(); tick.call();
    }
}
}
static int HostileDataCheck(int seconds, unsigned seed) {
    using namespace hostile;
    char temp[MAX_PATH], previous[MAX_PATH]; GetTempPathA(sizeof(temp), temp); GetCurrentDirectoryA(sizeof(previous), previous);
    const std::string dir = std::string(temp) + "raksamp-hostile-" + std::to_string(GetCurrentProcessId());
    assert(CreateDirectoryA(dir.c_str(), NULL) && SetCurrentDirectoryA(dir.c_str())); // whatever the client writes stays here
    pRakClient = RakNetworkFactory::GetRakClientInterface();
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR); // no message box
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif
    SetUnhandledExceptionFilter(OnCrash); _set_invalid_parameter_handler(OnDroppedText);
    rng.seed(seed); std::cout << "Hostile data: seed " << seed << ", " << seconds << " s" << std::endl;
    std::thread([] { // a step that never returns is a failure too
        for(unsigned long long last = ~0ull;; Sleep(10000)) { const unsigned long long now = steps; if(now == last) { Fail("no progress for 10 s"); TerminateProcess(GetCurrentProcess(), 4); } last = now; }
    }).detach();

    const DWORD start = GetTickCount(); std::map<std::string, unsigned long long> seen;
    while(GetTickCount() - start < (DWORD)seconds * 1000) {
        Setup();
        for(int i = 0; i < 2000; i++) {
            ++steps;
            try { Step(); }
            catch(const std::exception &error) { Fail(error.what()); }
            catch(...) { Fail("unknown exception"); }
            ++seen[current];
            ReplayState &replay = ClientReplay();
            replay.logs.clear(); replay.chats.clear(); replay.commands.clear(); replay.warResults.clear();
            if(replay.http.size() > 200) replay.http.clear();
            if(replay.completions.size() > 200) replay.completions.clear();
            for(int id = 0; id < MAX_PLAYERS; id++) if(!memchr(playerInfo[id].szPlayerName, 0, sizeof(playerInfo[id].szPlayerName))) { Fail("player name without an end"); playerInfo[id].szPlayerName[0] = 0; }
        }
    }
    bool failed = !failures.empty();
    for(const Handler &handler : kHandlers) if(!seen.count(handler.name)) { std::cout << "Never reached: " << handler.name << "\n"; if(seconds >= 10) failed = true; }
    SetCurrentDirectoryA(previous);
    if(flTextDrawsLog) { fclose(flTextDrawsLog); flTextDrawsLog = NULL; }
    RemoveTree(dir);
    std::cout << "Hostile data check: " << steps << " steps, " << (failed ? "FAILED" : "OK") << std::endl;
    TerminateProcess(GetCurrentProcess(), failed ? 1 : 0); // the watchdog and the HTTP queue outlive main
    return 0;
}
