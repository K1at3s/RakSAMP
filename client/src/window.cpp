/*
	Updated to 0.3.7 by P3ti

	Win32 helpers for the ImGui front-end. The actual window/rendering lives in
	ui_imgui.cpp (compiled with default struct alignment because it touches D3D11).
	This file is compiled with the project's /Zp1, so the two translation units
	only exchange plain functions and primitives.
*/

#include "main.h"
#include "BackendApi.h"
#include <shellapi.h>

std::string DescribeAutomation();
void RuntimeCancelAutomation();

HWND hwnd = NULL, texthwnd = NULL, loghwnd = NULL, inputhwnd = NULL;
HINSTANCE g_hInst = NULL;

static const COLORREF kText   = RGB(220, 225, 232);
static const COLORREF kPanel2 = RGB(36, 41, 48);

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

static void RunToolScript(const char *scriptRel, const char *args) {
	std::string root = ExeDir() + "\\.."; // client/
	std::string script = root + "\\" + scriptRel;
	std::string cmd = std::string("-NoProfile -ExecutionPolicy Bypass -File \"") + script + "\" " + (args ? args : "");
	ShellExecuteA(NULL, "open", "powershell.exe", cmd.c_str(), root.c_str(), SW_SHOWNORMAL);
}

const char *UiWindowTitle() {
	return "RakSAMP " RAKSAMP_VERSION;
}

void SetUpWindow(HINSTANCE hInstance) {
	g_hInst = hInstance;
	UiStart(hInstance);
}

bool UiLogStyle(const char *line, unsigned *fgRGB, unsigned *bgRGB, bool *hasBg) {
	COLORREF textColor = kText;
	COLORREF bkColor = kPanel2;
	bool customBk = false;

	if(!strncmp(line, "[CHAT] ", 7))
		textColor = ReadableOnDark(RGB(settings.bChatColorRed, settings.bChatColorGreen, settings.bChatColorBlue));
	if(!strncmp(line, "[CMSG] ", 7))
		textColor = ReadableOnDark(RGB(settings.bCMsgRed, settings.bCMsgGreen, settings.bCMsgBlue));
	if(!strncmp(line, "[CP] ", 5))
		textColor = ReadableOnDark(RGB(settings.bCPAlertRed, settings.bCPAlertGreen, settings.bCPAlertBlue));
	if(strstr(line, "[BACKEND]") || strstr(line, "backend HTTP error") || strstr(line, "backend unavailable"))
		textColor = RGB(255, 120, 120);
	if(strstr(line, "flood") || strstr(line, "Flood") || strstr(line, "rate") || strstr(line, "Rate limit") || strstr(line, "RATE_LIMIT"))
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
	int n = 0;
	for(int i = 0; i < MAX_TELEPORT_ITEMS; i++)
		if(settings.TeleportLocations[i].bCreated) n++;
	return n;
}

bool UiTeleportName(int index, char *out, int cap, int *settingsId) {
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

int UiAutomationInfo(char *out, int cap) {
	if(!out || cap <= 0) return 0;
	std::string a = DescribeAutomation();
	std::string b = DescribeBackend();
	std::string s = a + " | " + b;
	strncpy_s(out, cap, s.c_str(), _TRUNCATE);
	int state = 0;
	if(a.find("operation=idle") == std::string::npos) state = 1;
	if(a.find("waiting=") != std::string::npos && a.find("waiting=none") == std::string::npos) state = 2;
	if(b.find("backend=down") != std::string::npos || b.find("backend=paused") != std::string::npos) state = 3;
	return state;
}
void UiCancelAutomation() { RuntimeCancelAutomation(); Log("[UI] Otomasyon iptal edildi."); }

bool UiGetTimestamps() { return settings.iPrintTimestamps != 0; }
void UiToggleTimestamps() { settings.iPrintTimestamps = settings.iPrintTimestamps ? 0 : 1; }

void UiToolDiagnosticZip() {
	RunToolScript("Create-DiagnosticReport.ps1", "-InstallRoot ..");
	Log("[UI] Diagnostic report olusturuluyor...");
}

void UiToolOpenLogs() {
	std::string logs = ExeDir() + "\\logs";
	ShellExecuteA(NULL, "open", logs.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void UiToolSaveSettings() {
	Log(SaveSettings() ? "[UI] Ayarlar kaydedildi." : "[UI] Ayarlar kaydedilemedi.");
}

void UiToolReloadSettings() { ReloadSettings(); Log("[UI] Ayarlar yeniden yuklendi."); }
void UiToolReconnect() { sampDisconnect(0); resetPools(1, 2000); Log("[UI] Reconnect istendi."); }
void UiToolDisconnect() { sampDisconnect(0); Log("[UI] Disconnect istendi."); }

void UiGetSettings(char *nick, int nickCap, char *host, int hostCap, int *port, char *backend, int backendCap) {
	if(nick && nickCap > 0) strncpy_s(nick, nickCap, settings.server.szNickname, _TRUNCATE);
	if(host && hostCap > 0) strncpy_s(host, hostCap, settings.server.szAddr, _TRUNCATE);
	if(port) *port = settings.server.iPort;
	if(backend && backendCap > 0) strncpy_s(backend, backendCap, ClientOptions().backendUrl.c_str(), _TRUNCATE);
}
void UiApplySettings(const char *nick, const char *host, int port, const char *backend) {
	if(nick) strncpy_s(settings.server.szNickname, sizeof(settings.server.szNickname), nick, _TRUNCATE);
	if(host) strncpy_s(settings.server.szAddr, sizeof(settings.server.szAddr), host, _TRUNCATE);
	if(port > 0) settings.server.iPort = port;
	if(backend && backend[0]) {
		std::string b = backend;
		while(b.size() > 8 && b.back() == '/') b.pop_back();
		ClientOptions().backendUrl = b;
	}
	Log("[UI] Ayarlar guncellendi (kaydetmek icin Save settings).");
}

void UiToolRollbackNow() {
	RunToolScript("Update-RakSAMPClient.ps1", "-Project UIF -InstallRoot .. -RollbackLatest");
}
