/*
	Updated to 0.3.7 by P3ti

	Win32 helpers for the ImGui front-end. The actual window/rendering lives in
	ui_imgui.cpp (compiled with default struct alignment because it touches D3D11).
	This file is compiled with the project's /Zp1, so the two translation units
	only exchange plain functions and primitives.

	Threading: the window has its own thread, the bot runs on the main thread.
	The UI never touches bot state directly. It posts actions that the main loop
	runs (UiGamePump) and reads the snapshot the main loop publishes.
*/

#include "main.h"
#include "BackendApi.h"
#include "Security.h"
#include "UiPanels.h"
#include <shellapi.h>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>

std::string DescribeAutomation();
void RuntimeCancelAutomation();
extern bool g_langTurkish;

HWND hwnd = NULL, texthwnd = NULL, loghwnd = NULL, inputhwnd = NULL;
HINSTANCE g_hInst = NULL;

static const COLORREF kText   = RGB(220, 225, 232);
static const COLORREF kPanel2 = RGB(36, 41, 48);

// ---------------------------------------------------------------------------
// UI thread -> game thread
// ---------------------------------------------------------------------------
static std::mutex s_actionMutex;
static std::deque<std::function<void()>> s_actions;

static bool PostUiAction(const std::function<void()> &action) {
	std::lock_guard<std::mutex> lock(s_actionMutex);
	if(s_actions.size() >= 64) return false;
	s_actions.push_back(action);
	return true;
}

// ---------------------------------------------------------------------------
// Game thread -> UI thread
// ---------------------------------------------------------------------------
static std::mutex s_snapshotMutex;
static std::string s_snapshotInfo;
static int s_snapshotState = 0;
static UiWarState s_war = { false, -1, "" };
static std::vector<UiZoneRow> s_zones;
static std::vector<UiMemberRow> s_members;
static bool s_membersCollecting = false;
static bool s_botSpawned = false;
static float s_botX = 0, s_botY = 0;
static std::atomic<bool> s_zonesOpen(false), s_membersOpen(false);

// The lists are only built while their window is open, once per second.
static void PublishUiLists() {
	static DWORD last = 0;
	const DWORD now = GetTickCount();
	const bool zonesOpen = s_zonesOpen, membersOpen = s_membersOpen;
	if(!zonesOpen && !membersOpen) { last = 0; return; }
	if(last && now - last < 1000) return;
	last = now;
	std::vector<UiZoneRow> zones; std::vector<UiMemberRow> members; bool collecting = false;
	if(zonesOpen) CollectUiZones(zones);
	if(membersOpen) collecting = CollectUiMembers(members);
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(zonesOpen) s_zones.swap(zones);
	if(membersOpen) { s_members.swap(members); s_membersCollecting = collecting; }
}

static void PublishUiSnapshot() {
	static DWORD last = 0;
	const DWORD now = GetTickCount();
	if(last && now - last < 250) return;
	last = now;
	const std::string a = DescribeAutomation();
	const std::string b = DescribeBackend();
	int state = 0;
	if(a.find("operation=idle") == std::string::npos) state = 1;
	if(a.find("waiting=none") == std::string::npos) state = 2;
	if(b.find("backend=unavailable") != std::string::npos) state = 3;
	const UiWarState war = CollectUiWar();
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	s_snapshotInfo = std::string("nick=") + (g_szNickName[0] ? g_szNickName : settings.server.szNickname) + " " + a + " | " + b;
	s_snapshotState = state;
	s_war = war;
	s_botSpawned = iAreWeConnected && iSpawned;
	s_botX = settings.fNormalModePos[0]; s_botY = settings.fNormalModePos[1];
}

void UiGamePump() {
	std::deque<std::function<void()>> ready;
	{ std::lock_guard<std::mutex> lock(s_actionMutex); ready.swap(s_actions); }
	for(const auto &action : ready) {
		try { action(); }
		catch(const std::exception &error) { Log("[UI] Action failed: %s", error.what()); }
		catch(...) { Log("[UI] Action failed."); }
	}
	PublishUiSnapshot();
	PublishUiLists();
}

int UiAutomationInfo(char *out, int cap) {
	if(!out || cap <= 0) return 0;
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	strncpy_s(out, cap, s_snapshotInfo.c_str(), _TRUNCATE);
	return s_snapshotState;
}

bool UiWarInfo(char *title, int cap, int *remaining) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(title && cap > 0) strncpy_s(title, cap, s_war.title.c_str(), _TRUNCATE);
	if(remaining) *remaining = s_war.remaining;
	return s_war.active;
}

void UiWatchLists(bool zones, bool members) { s_zonesOpen = zones; s_membersOpen = members; }

int UiZoneCount() { std::lock_guard<std::mutex> lock(s_snapshotMutex); return (int)s_zones.size(); }
bool UiZone(int index, int *id, char *owner, int cap, bool *ours, bool *flashing) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(index < 0 || index >= (int)s_zones.size()) return false;
	const UiZoneRow &row = s_zones[index];
	*id = row.id; *ours = row.ours; *flashing = row.flashing;
	strncpy_s(owner, cap, row.owner.c_str(), _TRUNCATE);
	return true;
}

bool UiZoneArea(int index, float *minX, float *minY, float *maxX, float *maxY) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(index < 0 || index >= (int)s_zones.size()) return false;
	const UiZoneRow &row = s_zones[index];
	*minX = row.minX; *minY = row.minY; *maxX = row.maxX; *maxY = row.maxY;
	return true;
}
bool UiBotPosition(float *x, float *y) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	*x = s_botX; *y = s_botY;
	return s_botSpawned;
}

int UiMemberCount(bool *collecting) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(collecting) *collecting = s_membersCollecting;
	return (int)s_members.size();
}
bool UiMember(int index, int column, char *out, int cap, bool *online) {
	std::lock_guard<std::mutex> lock(s_snapshotMutex);
	if(index < 0 || index >= (int)s_members.size()) return false;
	const UiMemberRow &row = s_members[index];
	const std::string *columns[] = { &row.name, &row.rank, &row.vip, &row.account, &row.lastActive };
	if(column < 0 || column >= (int)(sizeof(columns) / sizeof(columns[0]))) return false;
	strncpy_s(out, cap, columns[column]->c_str(), _TRUNCATE);
	if(online) *online = row.online;
	return true;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static COLORREF ReadableOnDark(COLORREF c) {
	int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
	// ponytail: simple luminance floor; keeps hue but prevents invisible dark text on dark bg.
	int lum = (r * 30 + g * 59 + b * 11) / 100;
	if(lum >= 90) return c;
	int add = 90 - lum;
	r += add; g += add; b += add;
	if(r > 255) r = 255; if(g > 255) g = 255; if(b > 255) b = 255;
	return RGB(r, g, b);
}

// Pack COLORREF (0x00BBGGRR) into R | G<<8 | B<<16 so ui_imgui can build an
// ImU32 without sharing ImGui types across the alignment boundary.
static unsigned PackRGB(COLORREF c) {
	return (unsigned)GetRValue(c) | ((unsigned)GetGValue(c) << 8) | ((unsigned)GetBValue(c) << 16);
}

static std::string ExeDir() {
	char buf[MAX_PATH]; GetModuleFileNameA(NULL, buf, MAX_PATH);
	std::string p = buf; size_t s = p.find_last_of("\\/"); return s == std::string::npos ? std::string(".") : p.substr(0, s);
}

// Runs <install root>/client/<script>. The console stays open so the result can be read.
static bool RunToolScript(const char *scriptRel, const char *args) {
	const std::string root = ExeDir() + "\\.."; // client/
	const std::string script = root + "\\" + scriptRel;
	if(GetFileAttributesA(script.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
	const std::string cmd = std::string("-NoProfile -NoExit -ExecutionPolicy Bypass -File \"") + script + "\" " + (args ? args : "");
	return (INT_PTR)ShellExecuteA(NULL, "open", "powershell.exe", cmd.c_str(), root.c_str(), SW_SHOWNORMAL) > 32;
}

const char *UiWindowTitle() {
	return "RakSAMP " RAKSAMP_VERSION;
}

bool UiTurkish() { return g_langTurkish; }

void SetUpWindow(HINSTANCE hInstance) {
	g_hInst = hInstance;
	UiStart(hInstance);
}

bool UiLogStyle(const char *line, unsigned *fgRGB, unsigned *bgRGB, bool *hasBg) {
	COLORREF textColor = kText;
	COLORREF bkColor = kPanel2;
	bool customBk = false;
	std::lock_guard<std::recursive_mutex> lock(SettingsMutex());

	if(!strncmp(line, "[CHAT] ", 7))
		textColor = ReadableOnDark(RGB(settings.bChatColorRed, settings.bChatColorGreen, settings.bChatColorBlue));
	if(!strncmp(line, "[CMSG] ", 7))
		textColor = ReadableOnDark(RGB(settings.bCMsgRed, settings.bCMsgGreen, settings.bCMsgBlue));
	if(!strncmp(line, "[CP] ", 5))
		textColor = ReadableOnDark(RGB(settings.bCPAlertRed, settings.bCPAlertGreen, settings.bCPAlertBlue));
	if(strstr(line, "[BACKEND]") || strstr(line, "backend HTTP error") || strstr(line, "backend unavailable"))
		textColor = RGB(255, 120, 120);
	if(strstr(line, "flood") || strstr(line, "Flood") || strstr(line, "rate limit") || strstr(line, "Rate limit") || strstr(line, "RATE_LIMIT"))
		textColor = RGB(255, 200, 90);

	if(settings.iFind) {
		for(int i = 0; i < MAX_FIND_ITEMS; i++) {
			if(!settings.findItems[i].iExists) continue;
			if(strstr(line, settings.findItems[i].szFind)) {
				textColor = ReadableOnDark(RGB(settings.findItems[i].bTextRed, settings.findItems[i].bTextGreen, settings.findItems[i].bTextBlue));
				bkColor = RGB(settings.findItems[i].bBkRed, settings.findItems[i].bBkGreen, settings.findItems[i].bBkBlue);
				customBk = true;
			}
		}
	}

	// Subtle highlight for the client's own UI messages (matches the mockup).
	if(!strncmp(line, "[UI] ", 5)) {
		bkColor = kPanel2;
		customBk = true;
	}

	if(fgRGB) *fgRGB = PackRGB(textColor);
	if(bgRGB) *bgRGB = PackRGB(bkColor);
	if(hasBg) *hasBg = customBk;
	return true;
}

int UiTeleportCount() {
	std::lock_guard<std::recursive_mutex> lock(SettingsMutex());
	int n = 0;
	for(int i = 0; i < MAX_TELEPORT_ITEMS; i++)
		if(settings.TeleportLocations[i].bCreated) n++;
	return n;
}

bool UiTeleportName(int index, char *out, int cap, int *settingsId) {
	std::lock_guard<std::recursive_mutex> lock(SettingsMutex());
	int n = 0;
	for(int i = 0; i < MAX_TELEPORT_ITEMS; i++) {
		if(!settings.TeleportLocations[i].bCreated) continue;
		if(n++ != index) continue;
		strncpy_s(out, cap, settings.TeleportLocations[i].szName, _TRUNCATE);
		if(settingsId) *settingsId = i;
		return true;
	}
	return false;
}

bool UiGetTimestamps() { return settings.iPrintTimestamps != 0; }
void UiToggleTimestamps() { settings.iPrintTimestamps = settings.iPrintTimestamps ? 0 : 1; }

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
void UiRunCommand(const char *command) {
	const std::string text = command ? command : "";
	if(text.empty()) return;
	auto run = [text]() {
		std::vector<char> buffer(text.begin(), text.end());
		buffer.resize(text.size() < 512 ? 512 : text.size() + 1, 0);
		RunCommand(&buffer[0], 0);
	};
	// RCON mode never enters the main loop, and there RunCommand only sends a datagram.
	if(settings.runMode == RUNMODE_RCON) run();
	else if(!PostUiAction(run)) Log("[UI] Komut kuyrugu dolu.");
}

void UiCollectMembers() {
	PostUiAction([]() {
		if(!iSpawned || !g_isEngineActive) { Log("[UI] Uye listesi icin bot oyunda olmali."); return; }
		if(!QueueAutomationAction("gmembers", []() { StartGmembersCollect(); })) Log("[UI] Uye listesi zaten sirada ya da kuyruk dolu.");
	});
}
void UiCancelAutomation() { PostUiAction([]() { RuntimeCancelAutomation(); Log("[UI] Otomasyon iptal edildi."); }); }
void UiUseTeleport(int settingsId) { PostUiAction([settingsId]() { useTeleport(settingsId); }); }

void UiToolDiagnosticZip() {
	// Source checkout first, then a release asset copied next to the updater.
	if(RunToolScript("tests\\Create-DiagnosticReport.ps1", "-Project UIF -ClientRoot ..") ||
	   RunToolScript("Create-DiagnosticReport.ps1", "-Project UIF -ClientRoot .."))
		Log("[UI] Tanilama raporu olusturuluyor...");
	else
		Log("[UI] Create-DiagnosticReport.ps1 bulunamadi (client/tests veya client klasoru).");
}

void UiToolOpenLogs() {
	std::string logs = ExeDir() + "\\logs";
	ShellExecuteA(NULL, "open", logs.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void UiToolSaveSettings() {
	PostUiAction([]() { Log(SaveSettings() ? "[UI] Ayarlar RakSAMPClient.xml dosyasina kaydedildi." : "[UI] Ayarlar kaydedilemedi."); });
}

void UiToolReloadSettings() { PostUiAction([]() { ReloadSettings(); Log("[UI] Ayarlar yeniden yuklendi."); }); }
void UiToolReconnect() { PostUiAction([]() { sampDisconnect(0); resetPools(1, 2000); Log("[UI] Yeniden baglanma istendi."); }); }
void UiToolDisconnect() { PostUiAction([]() { sampDisconnect(0); Log("[UI] Baglanti kesme istendi."); }); }

void UiGetSettings(char *nick, int nickCap, char *host, int hostCap, int *port, char *backend, int backendCap) {
	std::lock_guard<std::recursive_mutex> lock(SettingsMutex());
	if(nick && nickCap > 0) strncpy_s(nick, nickCap, settings.server.szNickname, _TRUNCATE);
	if(host && hostCap > 0) strncpy_s(host, hostCap, settings.server.szAddr, _TRUNCATE);
	if(port) *port = settings.server.iPort;
	if(backend && backendCap > 0) strncpy_s(backend, backendCap, ClientOptions().backendUrl.c_str(), _TRUNCATE);
}

void UiApplySettings(const char *nick, const char *host, int port, const char *backend) {
	const std::string n = nick ? nick : "", h = host ? host : "", b = backend ? backend : "";
	PostUiAction([n, h, port, b]() {
		std::string error;
		if(ApplyClientSettings(n.c_str(), h.c_str(), port, b.c_str(), error))
			Log("[UI] Ayarlar uygulandi; sunucu ve nick yeniden baglaninca gecerli olur.");
		else
			Log("[UI] Ayarlar uygulanmadi, gecersiz alan: %s", error.c_str());
	});
}

bool UiToolRollbackNow() {
	// The script waits for this process to exit before it swaps the executable.
	if(RunToolScript("Update-RakSAMPClient.ps1", "-Project UIF -InstallRoot .. -RollbackLatest -WaitForClientExit")) return true;
	Log("[UI] Update-RakSAMPClient.ps1 bulunamadi (client klasoru).");
	return false;
}

void UiShutdownClient() {
	if(pRakClient == NULL) return;
	auto done = std::make_shared<std::atomic<bool>>(false);
	if(!PostUiAction([done]() { sampDisconnect(0); done->store(true); })) return;
	for(int i = 0; i < 75 && !done->load(); i++) Sleep(20);
}
