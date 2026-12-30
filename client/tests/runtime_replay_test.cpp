#include "../src/main.h"
#include "../src/Security.h"
#include "../src/ReplayHooks.h"
#include "../src/BackendApi.h"
#include "../src/Supervision.h"
#include <cmath>
#undef isfinite
#undef snprintf
#undef vsnprintf
#include "../src/json.hpp"
#include <fstream>
#include <iostream>
#include <atomic>
#include <thread>
#undef NDEBUG
#include <cassert>
extern bool g_loginPending;
extern unsigned long g_loginPendingUntil;
// Headless harness: the ImGui front-end is not linked, so the UI entry points
// that main.cpp/window.cpp reference are stubbed out here.
void UiLogPush(const char *) {}
void UiSetStatus(const char *) {}
void UiStart(HINSTANCE) {}
void ClientMessage(RPCParameters *);
void ScrAddGangZone(RPCParameters *);
void ScrDialogBox(RPCParameters *);
void ScrGameText(RPCParameters *);
void ProcessZoneWarAutoJoin();

static void Message(const std::string &text) {
    RakNet::BitStream data; data.Write((DWORD)0xffffffff); data.Write((DWORD)text.size()); data.Write(text.data(), (int)text.size());
    RPCParameters packet = {}; packet.input = data.GetData(); packet.numberOfBitsOfData = data.GetNumberOfBitsUsed(); ClientMessage(&packet);
}
static void Zone(unsigned short id, float base = 0) {
    RakNet::BitStream data; data.Write(id); data.Write(base); data.Write(base); data.Write(base + 50); data.Write(base + 50); data.Write((unsigned int)0xffffffff);
    RPCParameters packet = {}; packet.input = data.GetData(); packet.numberOfBitsOfData = data.GetNumberOfBitsUsed(); ScrAddGangZone(&packet);
}
static void ZoneDialog(const std::string &text) {
    RakNet::BitStream data; data.Write((WORD)7); data.Write((BYTE)0);
    const std::string title = "Zone Info"; data.Write((BYTE)title.size()); data.Write(title.data(), (int)title.size());
    data.Write((BYTE)2); data.Write("OK", 2); data.Write((BYTE)0);
    stringCompressor->EncodeString(text.c_str(), 2048, &data);
    RPCParameters packet = {}; packet.input = data.GetData(); packet.numberOfBitsOfData = data.GetNumberOfBitsUsed(); ScrDialogBox(&packet);
}
static void GameText(const std::string &text) {
    RakNet::BitStream data; data.Write((int)3); data.Write((int)3000); data.Write((int)text.size()); data.Write(text.data(), (int)text.size());
    RPCParameters packet = {}; packet.input = data.GetData(); packet.numberOfBitsOfData = data.GetNumberOfBitsUsed(); ScrGameText(&packet);
}
static bool Contains(const std::vector<std::string> &values, const std::string &wanted, bool prefix = false) {
    for(const auto &value : values) if(prefix ? value.compare(0, wanted.size(), wanted) == 0 : value == wanted) return true;
    return false;
}
void PollCommands();
// Checks the backend JSON views and the get_status/set_settings command-poll
// handlers end to end (QueueBackend is replayed, no socket is opened).
static int BackendApiCheck() {
    ClientReplay() = ReplayState(); ClientReplay().enabled = true;
    pRakClient = RakNetworkFactory::GetRakClientInterface();
    InvalidateBackendResponses(); ResetAutomationSession(); ResetChatOutQueue();
    iAreWeConnected = iGameInited = iSpawned = 1; g_myPlayerID = 1;
    strcpy_s(g_szNickName, sizeof(g_szNickName), "ReplayBot");
    playerInfo[1].iIsConnected = 1; strcpy_s(playerInfo[1].szPlayerName, sizeof(playerInfo[1].szPlayerName), "ReplayBot");
    g_myGroupName = "TestGroup"; g_isEngineActive = true; g_sessionToken = "replay-token"; g_myHWID = "replay-hwid";

    const nlohmann::json status = nlohmann::json::parse(GetAutoStatusJson());
    assert(status.at("hwid") == "replay-hwid");
    assert(status.contains("automation") && status.contains("backend"));
    const nlohmann::json config = nlohmann::json::parse(GetSettingsJson());
    assert(config.contains("port") && config.contains("server") && config.contains("backendUrl"));
    assert(nlohmann::json::parse(GetLogsJson(5)).is_array());
    std::string error;
    assert(ApplyClientSettings("ReplayBot", "127.0.0.1", 7000, ClientOptions().backendUrl.c_str(), error));
    assert(UpdateSettingsFromJson("{\"port\":7777}"));
    assert(!UpdateSettingsFromJson("{not json"));
    assert(!UpdateSettingsFromJson("{\"port\":70000}"));
    assert(!UpdateSettingsFromJson("{\"backendUrl\":\"http://192.0.2.1:3001\"}")); // only editable on the client's own machine
    assert(nlohmann::json::parse(GetSettingsJson()).at("port") == 7777);

    ClientReplay().responses["POST /api/bot/report"] = {200, "{\"success\":true}"};
    ClientReplay().responses["GET /api/command/poll?hwid=replay-hwid"] = {200,
        "{\"commands\":[{\"type\":\"get_status\",\"requesterId\":\"r-status\",\"expiresAt\":0},"
        "{\"type\":\"set_settings\",\"requesterId\":\"r-set\",\"json\":\"{\\\"port\\\":7778}\",\"expiresAt\":0}]}"};
    PollCommands();
    for(int i = 0; i < 3; ++i) { PumpBackendHttp(); ProcessAutomationRuntime(); }
    PumpBackendHttp();

    bool sawStatus = false, sawSet = false;
    for(const std::string &request : ClientReplay().http) {
        if(request.compare(0, 20, "POST /api/bot/report") != 0) continue;
        const nlohmann::json body = nlohmann::json::parse(request.substr(request.find('\n') + 1));
        if(!body.value("ok", false) || !nlohmann::json::parse(body.at("data").get<std::string>()).is_object()) continue;
        if(body.value("requesterId", "") == "r-status") sawStatus = true;
        if(body.value("requesterId", "") == "r-set") sawSet = true;
    }
    if(!sawStatus || !sawSet) {
        for(const auto &request : ClientReplay().http) std::cerr << "http: " << request << std::endl;
        for(const auto &line : ClientReplay().logs) std::cerr << "log: " << line << std::endl;
    }
    assert(sawStatus && sawSet);
    assert(nlohmann::json::parse(GetSettingsJson()).at("port") == 7778);

    RakNetworkFactory::DestroyRakClientInterface(pRakClient); pRakClient = NULL;
    std::cout << "Backend API check: OK\n";
    return 0;
}
// The settings editor must change the shown fields only, and must keep the rest of the XML.
static int SettingsCheck() {
    ClientReplay() = ReplayState(); ClientReplay().enabled = true;
    char temp[MAX_PATH], previous[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, previous); GetTempPathA(MAX_PATH, temp);
    const std::string dir = std::string(temp) + "raksamp-settings-" + std::to_string(GetCurrentProcessId());
    CreateDirectoryA(dir.c_str(), NULL); SetCurrentDirectoryA(dir.c_str());
    std::ofstream("RakSAMPClient.xml") << "<RakSAMPClient console=\"0\" clientversion=\"0.3.7\" followplayer=\"\" print_timestamps=\"0\">\n"
        "  <!-- keep me -->\n  <server nickname=\"OldNick\" password=\"pw\">127.0.0.1:7777</server>\n"
        "  <automation backend_url=\"http://127.0.0.1:3001\" poll_interval_ms=\"2500\"/>\n"
        "  <teleports><teleport name=\"A\">1.0 2.0 3.0</teleport></teleports>\n</RakSAMPClient>\n";
    assert(ReloadSettings());
    std::string error;
    assert(!ApplyClientSettings("ab", "127.0.0.1", 7777, "http://127.0.0.1:3001", error) && !error.empty());
    assert(!ApplyClientSettings("NewNick", "bad host", 7777, "http://127.0.0.1:3001", error));
    assert(!ApplyClientSettings("NewNick", "127.0.0.1", 0, "http://127.0.0.1:3001", error));
    assert(!ApplyClientSettings("NewNick", "127.0.0.1", 7777, "ftp://x", error));
    assert(!strcmp(settings.server.szNickname, "OldNick"));
    assert(ApplyClientSettings("NewNick", "example.test", 7788, "http://127.0.0.1:3005/", error));
    settings.iPrintTimestamps = 1;
    assert(SaveSettings());
    assert(ReloadSettings());
    assert(!strcmp(settings.server.szNickname, "NewNick") && !strcmp(settings.server.szAddr, "example.test") && settings.server.iPort == 7788);
    assert(!strcmp(settings.server.szPassword, "pw") && settings.iPrintTimestamps == 1);
    assert(ClientOptions().backendUrl == "http://127.0.0.1:3005" && ClientOptions().pollIntervalMs == 2500);
    std::ifstream saved("RakSAMPClient.xml"); std::stringstream text; text << saved.rdbuf(); saved.close();
    assert(text.str().find("keep me") != std::string::npos && text.str().find("teleport name=\"A\"") != std::string::npos);
    assert(GetFileAttributesA("RakSAMPClient.xml.tmp") == INVALID_FILE_ATTRIBUTES);

    // Only the names in the settings may touch the bot account.
    iAreWeConnected = iGameInited = iSpawned = 1; g_myPlayerID = 1; g_isEngineActive = true;
    const auto pm = [](const char *from, const char *command) {
        ClientReplay().commands.clear(); Message(std::string(">> PM from ") + from + "(7) (TAG): " + command);
        return Contains(ClientReplay().commands, "/changepass") || Contains(ClientReplay().commands, "/email");
    };
    assert(pm("OREYOO", "?changepass x") && pm("cb650r", "?email x") && !pm("Boss", "?changepass x")); // not in the XML: defaults
    std::ofstream("RakSAMPClient.xml") << "<RakSAMPClient clientversion=\"0.3.7\" followplayer=\"\"><server nickname=\"NewNick\" password=\"pw\">example.test:7788</server>"
        "<automation backend_url=\"http://127.0.0.1:3005\" owner_names=\"\" account_admins=\"Boss , Second\"/></RakSAMPClient>";
    assert(ReloadSettings());
    assert(pm("boss", "?changepass x") && pm("Second", "?email x") && !pm("Oreyoo", "?changepass x") && !pm("Sec", "?email x"));
    assert(SaveSettings() && ReloadSettings() && ClientOptions().accountAdmins == "Boss , Second" && ClientOptions().ownerNames.empty());
    // The certificate fingerprint is read as the usual tools print it; a damaged one must not be ignored.
    const std::string digits(64, 'a'); std::string print = "x";
    assert(CertificateFingerprint("", print) && print.empty() && CertificateFingerprint(digits.c_str(), print) && print == digits);
    assert(CertificateFingerprint(("AA:" + digits.substr(2)).c_str(), print) && print == digits);
    assert(!CertificateFingerprint("aa:bb", print) && !CertificateFingerprint((digits + "0").c_str(), print) && !CertificateFingerprint(std::string(64, 'g').c_str(), print));
    const auto withAutomation = [](const std::string &attributes) {
        std::ofstream("RakSAMPClient.xml") << "<RakSAMPClient clientversion=\"0.3.7\" followplayer=\"\"><server nickname=\"NewNick\" password=\"pw\">example.test:7788</server><automation " << attributes << "/></RakSAMPClient>";
        return ReloadSettings() != 0;
    };
    assert(withAutomation("backend_url=\"https://example.test:3001/\" backend_certificate=\"" + digits + "\""));
    assert(ClientOptions().backendUrl == "https://example.test:3001" && ClientOptions().backendCertificate == digits);
    assert(SaveSettings() && ReloadSettings() && ClientOptions().backendCertificate == digits);
    assert(!withAutomation("backend_url=\"https://example.test:3001\" backend_certificate=\"1234\""));
    assert(!withAutomation("backend_url=\"https://\"") && !withAutomation("backend_url=\"https://:3001\"") && !withAutomation("backend_url=\"https://host/path\""));
    assert(withAutomation("backend_url=\"http://127.0.0.1:3005\" owner_names=\"\"") && ClientOptions().backendCertificate.empty());
    assert(!NameListed("", "") && !NameListed("a,,b", "") && NameListed("a,,b", "B"));

    // UI requests are executed by the main loop, in order.
    UiApplySettings("PumpNick", "example.test", 7788, "http://127.0.0.1:3005");
    assert(!strcmp(settings.server.szNickname, "NewNick"));
    UiGamePump();
    assert(!strcmp(settings.server.szNickname, "PumpNick"));
    char info[512]; UiAutomationInfo(info, sizeof(info));
    assert(strstr(info, "operation=") && strstr(info, "backend="));

    DeleteFileA("RakSAMPClient.xml"); SetCurrentDirectoryA(previous); RemoveDirectoryA(dir.c_str());
    std::cout << "Settings check: OK\n";
    return 0;
}
// The war clock and the zone and member lists the window reads.
static int PanelCheck() {
    ClientReplay() = ReplayState(); ClientReplay().enabled = true;
    pRakClient = RakNetworkFactory::GetRakClientInterface();
    InvalidateBackendResponses(); ResetAutomationSession(); ResetChatOutQueue();
    iAreWeConnected = iGameInited = iSpawned = 1; g_myPlayerID = 1;
    strcpy_s(g_szNickName, sizeof(g_szNickName), "ReplayBot");
    const char *names[] = { "", "ReplayBot", "Friend", "Stranger" };
    for(int i = 1; i < 4; i++) { playerInfo[i].iIsConnected = 1; strcpy_s(playerInfo[i].szPlayerName, sizeof(playerInfo[i].szPlayerName), names[i]); }
    g_myGroupName = "TestGroup"; g_isEngineActive = true; g_sessionToken = "replay-token"; g_myHWID = "replay-hwid";
    char text[128]; int left = 0, id = 0; bool ours = false, flashing = false, online = false, collecting = false;
    const auto refresh = [] { Sleep(1050); UiGamePump(); }; // the lists are published once per second

    Zone(5); Zone(7, 100);
    ClientReplay().responses["GET /api/groups"] = {200, R"({"success":true,"groups":[{"name":"TestGroup","tag":"TG","zones":[5]},{"name":"EnemyGroup","tag":"EN","zones":[7]}]})"};
    ProcessDbSync(); PumpBackendHttp();
    refresh();
    assert(!UiWarInfo(text, sizeof(text), &left));
    assert(UiZoneCount() == 0 && UiMemberCount(&collecting) == 0); // closed windows cost nothing

    UiWatchLists(true, true);
    refresh();
    assert(UiZoneCount() == 2); // #6 was never created by the server
    assert(UiZone(0, &id, text, sizeof(text), &ours, &flashing) && id == 5 && ours && !flashing && !strcmp(text, "TestGroup"));
    assert(UiZone(1, &id, text, sizeof(text), &ours, &flashing) && id == 7 && !ours && !strcmp(text, "EnemyGroup"));
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    assert(UiZoneArea(1, &x1, &y1, &x2, &y2) && x1 == 100 && y1 == 100 && x2 == 150 && y2 == 150 && !UiZoneArea(2, &x1, &y1, &x2, &y2));
    settings.fNormalModePos[0] = 12; settings.fNormalModePos[1] = -34; refresh();
    assert(UiBotPosition(&x1, &y1) && x1 == 12 && y1 == -34);
    assert(!UiZone(2, &id, text, sizeof(text), &ours, &flashing) && !UiMember(0, 9, text, sizeof(text), &online));

    ClientReplay().responses["GET /api/gmembers/known?hwid=replay-hwid&group=TestGroup"] = {200, R"({"success":true,"known":{}})"};
    UiCollectMembers();
    for(int i = 0; i < 3; i++) { UiGamePump(); ProcessAutomationRuntime(); PumpBackendHttp(); }
    assert(Contains(ClientReplay().commands, "/gmembers"));
    sampDialog.bDialogStyle = 5;
    HandleCapturedDialog(7, "UIF - Group Members", "Name\tRank\tRole\tLast Active\nReplayBot\tBoss\tCo-Leader\tNow\nAway\tRookie\tMember\t3 days ago");
    refresh();
    assert(UiMemberCount(&collecting) >= 2 && collecting);
    assert(UiMember(0, 0, text, sizeof(text), &online) && !strcmp(text, "ReplayBot") && online);
    assert(UiMember(0, 1, text, sizeof(text), &online) && !strcmp(text, "Boss"));
    assert(UiMember(1, 0, text, sizeof(text), &online) && !strcmp(text, "Away") && !online);
    for(int i = 0; i < UiMemberCount(NULL); i++) assert(UiMember(i, 0, text, sizeof(text), &online) && strcmp(text, "Stranger"));

    Message("ZONE WAR: TestGroup vs EnemyGroup. Zone: '# 7'. Type /gz2 to join.");
    Sleep(300); UiGamePump();
    assert(UiWarInfo(text, sizeof(text), &left) && left > 590 && left <= 600);
    assert(strstr(text, "#7") && strstr(text, "TestGroup vs EnemyGroup"));
    ClientReplay().tick += 540000;
    Sleep(300); UiGamePump();
    assert(UiWarInfo(text, sizeof(text), &left) && left > 50 && left <= 60);
    std::cout << "Panel check: OK" << std::endl;
    TerminateProcess(GetCurrentProcess(), 0); // the static HTTP queue outlives main
    return 0;
}
// Started by SupervisionCheck as a separate process, because these paths end the client.
static int SupervisedChild(const std::string &mode) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    ClientReplay().enabled = true;
    if(mode == "hang") { WatchMainLoop((LPVOID)10); return 99; }
    PerformSecurityHandshake(mode, "SupervisedBot");
    return 99;
}
// The exit codes client/Watch-RakSAMPClient.ps1 relies on; a message box here would block until the timeout.
static void SupervisionCheck(const std::string &refusing, const std::string &failing) {
    SetEnvironmentVariableA("RAKSAMP_SUPERVISED", "1");
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, sizeof(exe));
    const auto run = [&](const std::string &mode) {
        std::string command = std::string("\"") + exe + "\" --supervised-child " + mode;
        STARTUPINFOA start = { sizeof(start) }; PROCESS_INFORMATION child = {}; DWORD code = 98;
        assert(CreateProcessA(NULL, &command[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &start, &child));
        if(WaitForSingleObject(child.hProcess, 20000) != WAIT_OBJECT_0) TerminateProcess(child.hProcess, 97);
        WaitForSingleObject(child.hProcess, 5000); GetExitCodeProcess(child.hProcess, &code);
        CloseHandle(child.hThread); CloseHandle(child.hProcess); return code;
    };
    httplib::Server unused; const int closed = unused.bind_to_any_port("127.0.0.1"); unused.stop();
    assert(run("http://127.0.0.1:" + std::to_string(closed)) == EXIT_TRY_AGAIN);
    assert(run(failing) == EXIT_TRY_AGAIN);
    assert(run(refusing) == EXIT_NEEDS_USER);
    assert(run("hang") == EXIT_NOT_RESPONDING);
}
// Handshake, bearer token and renewal against a real loopback HTTP server.
static int SessionCheck() {
    ClientReplay() = ReplayState();
    const std::string profile = "client/tests/obj/session-" + std::to_string(GetCurrentProcessId());
    CreateDirectoryA(profile.c_str(), NULL); SetEnvironmentVariableA("LOCALAPPDATA", profile.c_str());
    httplib::Server server;
    std::atomic<int> handshakes(0); std::string firstKey, seenHwid; bool sameDevice = true;
    server.Post("/api/handshake", [&](const httplib::Request &req, httplib::Response &res) {
        const auto body = nlohmann::json::parse(req.body);
        const std::string key = body.at("deviceKey"), hwid = body.at("hwid");
        if(!handshakes) { firstKey = key; seenHwid = hwid; } else sameDevice = sameDevice && key == firstKey && hwid == seenHwid;
        const std::string token = "token-" + std::to_string(++handshakes);
        res.set_content(nlohmann::json({{"success", true}, {"sessionToken", token}, {"config", {{"commandPrefix", "?"}}}}).dump(), "application/json");
    });
    server.Get("/api/probe", [&](const httplib::Request &req, httplib::Response &res) {
        res.status = req.get_header_value("Authorization") == "Bearer token-2" ? 200 : 401; // the first session has expired
        res.set_content("{}", "application/json");
    });
    const int port = server.bind_to_any_port("127.0.0.1"); assert(port > 0);
    std::thread listener([&] { server.listen_after_bind(); });
    const std::string base = "http://127.0.0.1:" + std::to_string(port);
    ClientOptions().backendUrl = base;
    assert(PerformSecurityHandshake(base, "SessionBot"));
    assert(g_sessionToken == "token-1" && firstKey.size() == 64 && seenHwid == g_myHWID);
    int status = 0;
    for(const DWORD end = GetTickCount() + 8000; status != 200 && GetTickCount() < end; Sleep(5)) {
        QueueBackendRequest("GET", "/api/probe", "", [&](const BackendResponse &res) { status = res ? res->status : -1; }, "probe");
        PumpBackendHttp();
    }
    assert(status == 200 && handshakes == 2 && sameDevice && g_sessionToken == "token-2");
    server.stop(); listener.join();

    httplib::Server refusing, failing;
    refusing.Post("/api/handshake", [](const httplib::Request &, httplib::Response &res) { res.status = 403; res.set_content(R"({"errorCode":"DEVICE_KEY_CHANGED"})", "application/json"); });
    failing.Post("/api/handshake", [](const httplib::Request &, httplib::Response &res) { res.status = 500; });
    const int refusingPort = refusing.bind_to_any_port("127.0.0.1"), failingPort = failing.bind_to_any_port("127.0.0.1"); assert(refusingPort > 0 && failingPort > 0);
    std::thread refusingThread([&] { refusing.listen_after_bind(); }), failingThread([&] { failing.listen_after_bind(); });
    SupervisionCheck("http://127.0.0.1:" + std::to_string(refusingPort), "http://127.0.0.1:" + std::to_string(failingPort));
    refusing.stop(); failing.stop(); refusingThread.join(); failingThread.join();
    DeleteFileA((profile + "/RakSAMP/device.key").c_str()); RemoveDirectoryA((profile + "/RakSAMP").c_str()); RemoveDirectoryA(profile.c_str());
    std::cout << "Session check: OK\n";
    std::cout.flush();
    TerminateProcess(GetCurrentProcess(), 0); // the static HTTP queue outlives main
    return 0;
}
// Run by https.test.js, which serves the certificates and counts what arrives.
static int HttpsCheck(const std::string &port, const std::string &otherPort, const std::string &certificate) {
    const std::string base = "https://127.0.0.1:" + port, other = "https://127.0.0.1:" + otherPort, body = "{\"n\":\"" + std::string(200000, 'x') + "\"}";
    std::string error;
    const auto send = [&](const std::string &url, const std::string &pin, const char *method, const char *path) {
        error.clear(); return SendBackendRequest(BackendAddress{url, pin}, method, path, strcmp(method, "GET") ? body : "", "secret-token", &error);
    };
    assert(!send(base, "", "POST", "/refused") && error.find("does not trust") != std::string::npos); // self-signed
    assert(!send(base, std::string(64, '0'), "POST", "/refused") && error.find("does not match") != std::string::npos);
    for(int i = 0; i < 20; i++) {
        BackendResponse res = send(base, certificate, "POST", "/echo?name=%20a");
        assert(res && res->status == 200 && error.empty() && res->body == body); // larger than one read and one TLS record
        res = send(base, certificate, "GET", "/status");
        assert(res && res->status == 418 && res->body == "teapot");
    }
    assert(!send(base, std::string(64, '0'), "POST", "/refused")); // also on a connection that is already open
    assert(!send(base, "", "POST", "/refused"));
    assert(!send(other, certificate, "POST", "/refused") && error.find("does not match") != std::string::npos);
    BackendResponse res = send(base, certificate, "GET", "/redirect"); assert(res && res->status == 302);
    assert(!send(base, certificate, "GET", "/cut") && error.empty());
    assert(!send(base, certificate, "GET", "/cut-chunked") && error.empty());
    ClientOptions().totalTimeoutMs = 700;
    DWORD start = GetTickCount(); assert(!send(base, certificate, "GET", "/slow") && GetTickCount() - start < 3000);
    start = GetTickCount(); assert(!send("https://127.0.0.1:1", certificate, "GET", "/") && error.empty() && GetTickCount() - start < 3000);

    // The same through the queue and the handshake.
    ClientOptions().totalTimeoutMs = 5000; ClientOptions().backendUrl = base; ClientOptions().backendCertificate = certificate;
    const std::string profile = "client/tests/obj/https-" + std::to_string(GetCurrentProcessId());
    CreateDirectoryA(profile.c_str(), NULL); SetEnvironmentVariableA("LOCALAPPDATA", profile.c_str());
    assert(PerformSecurityHandshake(base, "HttpsBot") && g_sessionToken == "https-token");
    int status = 0;
    for(const DWORD end = GetTickCount() + 8000; !status && GetTickCount() < end; Sleep(5)) {
        QueueBackendRequest("GET", "/status", "", [&](const BackendResponse &answer) { status = answer ? answer->status : -1; }, "probe");
        PumpBackendHttp();
    }
    assert(status == 418);
    DeleteFileA((profile + "/RakSAMP/device.key").c_str()); RemoveDirectoryA((profile + "/RakSAMP").c_str()); RemoveDirectoryA(profile.c_str());
    std::cout << "HTTPS check: OK" << std::endl;
    TerminateProcess(GetCurrentProcess(), 0); // the static HTTP queue outlives main
    return 0;
}
#include "HostileDataCheck.inc"
int main(int argc, char **argv) {
    InstallCrtGuard();
    if(argc > 1 && std::string(argv[1]) == "--hostile") return HostileDataCheck(argc > 2 ? atoi(argv[2]) : 20, argc > 3 ? (unsigned)atoi(argv[3]) : 1);
    if(argc > 2 && std::string(argv[1]) == "--supervised-child") return SupervisedChild(argv[2]);
    if(argc > 4 && std::string(argv[1]) == "--https") return HttpsCheck(argv[2], argv[3], argv[4]);
    if(argc > 1 && std::string(argv[1]) == "--session") return SessionCheck();
    if(argc > 1 && std::string(argv[1]) == "--panels") return PanelCheck();
    if(argc > 1 && std::string(argv[1]) == "--settings") return SettingsCheck();
    if(argc > 1 && std::string(argv[1]) == "--backend-api") return BackendApiCheck();
    ClientReplay().enabled = true;
    pRakClient = RakNetworkFactory::GetRakClientInterface();
    std::ifstream file(argc > 1 ? argv[1] : "client/tests/fixtures/runtime_scenarios.json");
    assert(file); nlohmann::json scenarios; file >> scenarios;
    int readCallbacks = 0;
    for(const auto &scenario : scenarios) {
        std::cout << "Replay: " << scenario.at("name").get<std::string>() << std::endl;
        for(const auto &event : scenario.at("events")) {
            const std::string type = event.at("type");
            if(type == "setup") {
                ClientReplay() = ReplayState(); ClientReplay().enabled = true; InvalidateBackendResponses(); ResetAutomationSession(); ResetChatOutQueue(); readCallbacks = 0;
                iAreWeConnected = iGameInited = iSpawned = 1; g_myPlayerID = 1;
                strcpy_s(g_szNickName, sizeof(g_szNickName), "ReplayBot");
                playerInfo[1].iIsConnected = 1; strcpy_s(playerInfo[1].szPlayerName, sizeof(playerInfo[1].szPlayerName), "ReplayBot");
                g_myGroupName = "TestGroup"; g_isEngineActive = true; g_sessionToken = "replay-token"; g_myHWID = "replay-hwid";
            } else if(type == "message") Message(event.at("text"));
            else if(type == "zone") Zone(event.at("id"), event.value("base", 0.0f));
            else if(type == "zone_dialog") ZoneDialog(event.at("text"));
            else if(type == "game_text") GameText(event.at("text"));
            else if(type == "advance") ClientReplay().tick += event.at("ms").get<unsigned long>();
            else if(type == "sniper_tick") ProcessZtkTick();
            else if(type == "war_tick") ProcessZoneWarAutoJoin();
            else if(type == "roster") assert(QueueAutomationAction("gmembers", []() { StartGmembersCollect("replay-request"); }));
            else if(type == "backend_response") ClientReplay().responses[event.at("request")] = {event.value("status", 200), event.contains("raw") ? event.at("raw").get<std::string>() : event.at("body").dump()};
            else if(type == "command") HandleGroupCommand(event.at("text").get<std::string>().c_str(), event.value("sender", (int)g_myPlayerID));
            else if(type == "tick") ProcessAutomationRuntime();
            else if(type == "backend_tick") { ProcessDbSync(); PumpBackendHttp(); }
            else if(type == "backend_async") ClientReplay().asyncReads = true;
            else if(type == "pump") PumpBackendHttp();
            else if(type == "snapshot") { for(int i = 0; i < event.value("count", 1); ++i) GetBackendSnapshot(event.at("path")); }
            else if(type == "group") g_myGroupName = event.at("name").get<std::string>();
            else if(type == "player") {
                const int id = event.at("id").get<int>(); assert(id >= 0 && id < MAX_PLAYERS);
                playerInfo[id].iIsConnected = 1;
                strcpy_s(playerInfo[id].szPlayerName, sizeof(playerInfo[id].szPlayerName), event.at("name").get<std::string>().c_str());
            } else if(type == "read_once") {
                int accepted = 0;
                for(int i = 0; i < event.value("count", 1); ++i) {
                    std::string path = event.at("path"); if(event.value("unique", false)) path += std::to_string(i);
                    if(ReadBackendOnce(path, [&readCallbacks](const BackendResponse &) { ++readCallbacks; })) ++accepted;
                }
                assert(accepted == event.at("accepted").get<int>());
            } else if(type == "expect_http_count") {
                int count = 0; for(const auto &request : ClientReplay().http) if(request.compare(0, event.at("prefix").get<std::string>().size(), event.at("prefix").get<std::string>()) == 0) ++count;
                assert(count == event.at("count").get<int>());
            } else if(type == "expect_no_command") assert(!Contains(ClientReplay().commands, event.at("text")));
            else if(type == "expect_no_chat_contains") { for(const auto &line : ClientReplay().chats) assert(line.find(event.at("text").get<std::string>()) == std::string::npos); }
            else if(type == "disconnect") { resetPools(1, 0); }
            else if(type == "login_tick") { assert(ProcessLoginGate(g_loginPendingUntil)); }
            else if(type == "dialog") {
                sampDialog.bDialogStyle = event.value("style", 2);
                HandleCapturedDialog(7, event.at("title").get<std::string>().c_str(), event.at("text").get<std::string>().c_str());
            } else if(type == "expect_command" || type == "expect_command_prefix") {
                if(!Contains(ClientReplay().commands, event.at("text"), type == "expect_command_prefix")) {
                    std::cerr << "Missing command: " << event.at("text") << std::endl;
                    for(const auto &line : ClientReplay().commands) std::cerr << "command: " << line << std::endl;
                    for(const auto &line : ClientReplay().chats) std::cerr << "chat: " << line << std::endl;
                    for(const auto &line : ClientReplay().logs) std::cerr << "log: " << line << std::endl;
                }
                assert(Contains(ClientReplay().commands, event.at("text"), type == "expect_command_prefix"));
            }
            else if(type == "expect_chat_contains") {
                bool found = false; for(const auto &line : ClientReplay().chats) if(line.find(event.at("text").get<std::string>()) != std::string::npos) found = true;
                if(!found) {
                    std::cerr << "Missing chat: " << event.at("text") << std::endl;
                    for(const auto &line : ClientReplay().chats) std::cerr << "chat: " << line << std::endl;
                    for(const auto &line : ClientReplay().logs) std::cerr << "log: " << line << std::endl;
                    for(const auto &line : ClientReplay().http) std::cerr << "http: " << line << std::endl;
                }
                assert(found);
            } else if(type == "expect") {
                if(event.contains("read_callbacks")) assert(readCallbacks == event.at("read_callbacks").get<int>());
                if(event.contains("login")) assert(g_loginPending == event.at("login").get<bool>());
                if(event.contains("war")) assert(g_inZoneWar == event.at("war").get<bool>());
                if(event.contains("connected")) assert((iAreWeConnected != 0) == event.at("connected").get<bool>());
                if(event.contains("group")) assert(g_myGroupName == event.at("group").get<std::string>());
                if(event.contains("queued")) assert(DescribeAutomation().find("queued=" + std::to_string(event.at("queued").get<int>())) != std::string::npos);
            } else assert(false);
        }
    }
    RakNetworkFactory::DestroyRakClientInterface(pRakClient); pRakClient = NULL;
    std::cout << "Runtime replay: OK (actual client handlers; no game or backend connection)\n";
}
