/*
	Dear ImGui front-end (Win32 + Direct3D 11).

	Compiled with the default struct alignment: the rest of the client uses /Zp1
	which would corrupt DXGI/D3D11 structs. Only plain functions and primitives
	cross the boundary with window.cpp.
*/

#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <stdio.h>
#include <ctype.h>
#include <mutex>
#include <deque>
#include <vector>
#include <string>
#include <atomic>

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "resource.h"
#include "window.h"

// The backend deliberately keeps this declaration behind '#if 0' so the header
// does not drag in <windows.h>; we already have it, so declare it here.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ---------------------------------------------------------------------------
// Log / status hand-off from the worker threads
// ---------------------------------------------------------------------------
static std::mutex              g_mu;
struct LogLine { std::string text; char time[9]; };
static std::deque<LogLine>     g_pending;
static std::string             g_status;

static std::vector<LogLine> g_lines; // UI thread only

void UiLogPush(const char *utf8Line) {
	LogLine line;
	line.text = utf8Line ? utf8Line : "";
	SYSTEMTIME now; GetLocalTime(&now);
	sprintf_s(line.time, sizeof(line.time), "%02d:%02d:%02d", now.wHour, now.wMinute, now.wSecond);
	std::lock_guard<std::mutex> lock(g_mu);
	g_pending.push_back(std::move(line));
	// ponytail: cap the backlog so a wedged UI thread cannot grow forever.
	while(g_pending.size() > 5000) g_pending.pop_front();
}

void UiSetStatus(const char *utf8Text) {
	std::lock_guard<std::mutex> lock(g_mu);
	g_status = utf8Text ? utf8Text : "";
}


static float g_dpiScale = 1.0f;
static float S(float v) { return v * g_dpiScale; } // layout units are 96 DPI pixels
static const char *L(const char *tr, const char *en) { return UiTurkish() ? tr : en; }

#define WM_APP_TRAY (WM_APP + 1)
#define TIMER_MODAL_REDRAW 1
static NOTIFYICONDATAA g_nid = {};
static bool g_tray = false;
static void TrayAdd(HWND hWnd) {
	if(g_tray) return;
	ZeroMemory(&g_nid, sizeof(g_nid));
	g_nid.cbSize = sizeof(g_nid);
	g_nid.hWnd = hWnd;
	g_nid.uID = 1;
	g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
	g_nid.uCallbackMessage = WM_APP_TRAY;
	g_nid.hIcon = LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_MAIN));
	if(!g_nid.hIcon) g_nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
	strncpy_s(g_nid.szTip, UiWindowTitle(), _TRUNCATE);
	Shell_NotifyIconA(NIM_ADD, &g_nid);
	g_tray = true;
}
static void TrayRemove(HWND hWnd) {
	if(!g_tray) return;
	Shell_NotifyIconA(NIM_DELETE, &g_nid);
	g_tray = false;
	(void)hWnd;
}

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------
static const ImU32 C_TITLE  = IM_COL32(21, 24, 30, 255);
static const ImU32 C_CARD   = IM_COL32(20, 25, 32, 255);
static const ImU32 C_BORDER = IM_COL32(42, 48, 57, 255);
static const ImU32 C_TEXT   = IM_COL32(220, 225, 232, 255);
static const ImU32 C_MUTED  = IM_COL32(139, 147, 161, 255);
static const ImU32 C_ACCENT = IM_COL32(88, 166, 255, 255);
static const ImU32 C_GREEN  = IM_COL32(63, 185, 80, 255);
static const ImU32 C_RED    = IM_COL32(255, 123, 114, 255);

static ImU32 ToImU32(unsigned c) {
	return IM_COL32(c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF, 255);
}

// ---------------------------------------------------------------------------
// D3D11
// ---------------------------------------------------------------------------
static ID3D11Device           *g_pd3dDevice = nullptr;
static ID3D11DeviceContext    *g_pd3dDeviceContext = nullptr;
static IDXGISwapChain         *g_pSwapChain = nullptr;
static ID3D11RenderTargetView *g_mainRenderTargetView = nullptr;

static void CreateRenderTarget() {
	ID3D11Texture2D *backBuffer = nullptr;
	if(SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))) && backBuffer) {
		g_pd3dDevice->CreateRenderTargetView(backBuffer, nullptr, &g_mainRenderTargetView);
		backBuffer->Release();
	}
}

static void CleanupRenderTarget() {
	if(g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

static bool CreateDeviceD3D(HWND hWnd) {
	DXGI_SWAP_CHAIN_DESC sd;
	ZeroMemory(&sd, sizeof(sd));
	sd.BufferCount = 2;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferDesc.RefreshRate.Numerator = 60;
	sd.BufferDesc.RefreshRate.Denominator = 1;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = hWnd;
	sd.SampleDesc.Count = 1;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

	UINT flags = 0;
	D3D_FEATURE_LEVEL level;
	const D3D_FEATURE_LEVEL levels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };

	HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
		levels, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &level, &g_pd3dDeviceContext);
	if(FAILED(hr)) // no usable GPU driver (remote session, VM): software renderer
		hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
			levels, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &level, &g_pd3dDeviceContext);
	if(FAILED(hr)) return false;

	CreateRenderTarget();
	return true;
}

static void CleanupDeviceD3D() {
	CleanupRenderTarget();
	if(g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
	if(g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
	if(g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

// ---------------------------------------------------------------------------
// Window state
// ---------------------------------------------------------------------------
static void RenderFrame();
static UINT  g_resizeW = 0, g_resizeH = 0; // pending swap chain size
static bool  g_captionFree = true;         // no ImGui window covers the title bar
static const float kTitleH = 38.0f, kTitleBtnW = 34.0f;
static bool  g_running = false;
static bool  g_maxed = false;
static RECT  g_restoreRect = {};
static ImFont *g_font = nullptr;
static ImFont *g_fontBold = nullptr;

static std::string UiIniPath() {
	char buf[MAX_PATH]; GetModuleFileNameA(NULL, buf, MAX_PATH);
	std::string p = buf; size_t s = p.find_last_of("\\/");
	return (s == std::string::npos ? std::string(".") : p.substr(0, s)) + "\\RakSAMPClient.ui.ini";
}
static RECT WorkArea(HWND hWnd) {
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfoA(MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST), &mi);
	return mi.rcWork;
}
// Returns false on the first run or when the saved position is no longer on a monitor.
static bool LoadUiGeometry(RECT &r, bool &maxed) {
	FILE *f = fopen(UiIniPath().c_str(), "r"); if(!f) return false;
	int x, y, w, h, m = 0;
	const bool ok = fscanf(f, "%d %d %d %d %d", &x, &y, &w, &h, &m) == 5;
	fclose(f);
	if(!ok || w < 640 || h < 420) return false;
	const RECT saved = { x, y, x + w, y + h };
	HMONITOR monitor = MonitorFromRect(&saved, MONITOR_DEFAULTTONULL);
	if(!monitor) return false;
	MONITORINFO mi = { sizeof(mi) }; GetMonitorInfoA(monitor, &mi);
	const RECT &wa = mi.rcWork;
	if(w > wa.right - wa.left) w = wa.right - wa.left;
	if(h > wa.bottom - wa.top) h = wa.bottom - wa.top;
	r.left = x; r.top = y; r.right = x + w; r.bottom = y + h; maxed = m != 0;
	return true;
}
static void SaveUiGeometry(HWND hWnd) {
	if(!hWnd) return;
	RECT r;
	if(g_maxed) r = g_restoreRect;
	else {
		WINDOWPLACEMENT wp = { sizeof(wp) };
		if(!GetWindowPlacement(hWnd, &wp)) return;
		r = wp.rcNormalPosition;
	}
	if((r.right - r.left) < 640 || (r.bottom - r.top) < 420) return;
	FILE *f = fopen(UiIniPath().c_str(), "w"); if(!f) return;
	fprintf(f, "%ld %ld %ld %ld %d\n", r.left, r.top, r.right - r.left, r.bottom - r.top, g_maxed ? 1 : 0);
	fclose(f);
}

// The window is borderless, so "maximized" is a normal window covering the work area.
static void ToggleMaximize(HWND hWnd) {
	RECT r;
	if(g_maxed) r = g_restoreRect;
	else { GetWindowRect(hWnd, &g_restoreRect); r = WorkArea(hWnd); }
	g_maxed = !g_maxed;
	SetWindowPos(hWnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
	SaveUiGeometry(hWnd);
}

static LRESULT CALLBACK UiWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	if(ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		return true;

	switch(msg) {
	// WS_THICKFRAME gives native resizing and snapping; the client area still covers the whole window.
	case WM_NCCALCSIZE:
		return 0;
	case WM_NCACTIVATE:
		return DefWindowProc(hWnd, msg, wParam, -1); // -1: do not paint the classic frame
	case WM_NCHITTEST: {
		const int x = (short)LOWORD(lParam);
		const int y = (short)HIWORD(lParam);
		RECT r; GetWindowRect(hWnd, &r);
		if(!g_maxed) {
			const int b = (int)S(6);
			const bool left = x >= r.left && x < r.left + b;
			const bool right = x < r.right && x >= r.right - b;
			const bool top = y >= r.top && y < r.top + b;
			const bool bottom = y < r.bottom && y >= r.bottom - b;
			if(top && left) return HTTOPLEFT;
			if(top && right) return HTTOPRIGHT;
			if(bottom && left) return HTBOTTOMLEFT;
			if(bottom && right) return HTBOTTOMRIGHT;
			if(left) return HTLEFT;
			if(right) return HTRIGHT;
			if(top) return HTTOP;
			if(bottom) return HTBOTTOM;
		}
		// Windows moves the window itself when the title bar reports HTCAPTION.
		if(g_captionFree && y < r.top + (int)S(kTitleH) && x < r.right - (int)S(3 * kTitleBtnW + 12)) return HTCAPTION;
		return HTCLIENT;
	}
	case WM_NCLBUTTONDOWN:
		if(wParam == HTCAPTION && g_maxed) return 0; // a maximized window does not move
		break;
	case WM_NCLBUTTONDBLCLK:
		if(wParam == HTCAPTION) { ToggleMaximize(hWnd); return 0; }
		break;
	case WM_SYSCOMMAND:
		if((wParam & 0xFFF0) == SC_KEYMENU) return 0; // Alt must not open a menu we do not have
		break;
	// Moving/resizing runs a modal loop inside DefWindowProc; keep drawing from a timer.
	case WM_ENTERSIZEMOVE:
		SetTimer(hWnd, TIMER_MODAL_REDRAW, 15, nullptr);
		return 0;
	case WM_TIMER:
		if(wParam == TIMER_MODAL_REDRAW) { RenderFrame(); return 0; }
		break;
	case WM_GETMINMAXINFO: {
		LPMINMAXINFO mi = (LPMINMAXINFO)lParam;
		if(mi) { mi->ptMinTrackSize.x = (LONG)S(760); mi->ptMinTrackSize.y = (LONG)S(480); }
		return 0;
	}
	case WM_ERASEBKGND:
		return 1;
	case WM_CLOSE:
		DestroyWindow(hWnd);
		return 0;
	case WM_EXITSIZEMOVE:
		KillTimer(hWnd, TIMER_MODAL_REDRAW);
		SaveUiGeometry(hWnd);
		return 0;
	case WM_SIZE:
		if(wParam == SIZE_MINIMIZED) { TrayAdd(hWnd); ShowWindow(hWnd, SW_HIDE); return 0; }
		g_resizeW = LOWORD(lParam); g_resizeH = HIWORD(lParam); // applied before the next frame
		return 0;
	case WM_APP_TRAY:
		if(lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
			ShowWindow(hWnd, SW_SHOW);
			ShowWindow(hWnd, SW_RESTORE);
			SetForegroundWindow(hWnd);
			TrayRemove(hWnd);
		}
		return 0;
	case WM_DESTROY:
		TrayRemove(hWnd);
		SaveUiGeometry(hWnd);
		UiShutdownClient();
		g_running = false;
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProc(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------
static void TextAt(ImDrawList *dl, float x, float y, ImU32 col, const char *s,
                   ImFont *font = nullptr, float size = 0.0f) {
	if(!font) { font = ImGui::GetFont(); size = ImGui::GetFontSize(); }
	dl->AddText(font, size, ImVec2(x, y), col, s);
}

static void DrawTitleBar(ImDrawList *dl, float W) {
	const float H = S(kTitleH);
	dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), C_TITLE);
	dl->AddLine(ImVec2(0, H), ImVec2(W, H), C_BORDER);

	dl->AddRectFilled(ImVec2(S(14), S(10)), ImVec2(S(32), S(28)), C_ACCENT, S(4));
	TextAt(dl, S(19.5f), S(10.5f), IM_COL32(255, 255, 255, 255), "R", g_fontBold, S(13));

	char title[256] = {};
	GetWindowTextA(hwnd, title, sizeof(title));
	TextAt(dl, S(40), S(10), C_TEXT, title, g_fontBold, ImGui::GetFontSize());

	const float bw = S(kTitleBtnW), bh = S(28), by = S(5);
	const float bx = W - 3 * bw - S(6);
	const ImU32 hover = IM_COL32(38, 44, 55, 255);
	const float t = S(1.3f);
	auto button = [&](const char *id, float x, ImU32 col) {
		ImGui::SetCursorPos(ImVec2(x, by));
		const bool clicked = ImGui::InvisibleButton(id, ImVec2(bw, bh));
		if(ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(x, by), ImVec2(x + bw, by + bh), col, S(4));
		return clicked;
	};

	if(button("##min", bx, hover)) ShowWindow(hwnd, SW_MINIMIZE);
	dl->AddLine(ImVec2(bx + S(12), by + S(15)), ImVec2(bx + S(22), by + S(15)), C_MUTED, t);

	const float mx = bx + bw;
	if(button("##max", mx, hover)) ToggleMaximize(hwnd);
	if(g_maxed) {
		dl->AddRect(ImVec2(mx + S(12), by + S(10)), ImVec2(mx + S(21), by + S(18)), C_MUTED, 0.0f, 0, t);
		dl->AddRect(ImVec2(mx + S(14), by + S(8)), ImVec2(mx + S(23), by + S(16)), C_MUTED, 0.0f, 0, t);
	} else {
		dl->AddRect(ImVec2(mx + S(12), by + S(9)), ImVec2(mx + S(22), by + S(18)), C_MUTED, 0.0f, 0, t);
	}

	const float cx = mx + bw;
	if(button("##close", cx, IM_COL32(196, 60, 60, 255))) PostMessage(hwnd, WM_CLOSE, 0, 0);
	dl->AddLine(ImVec2(cx + S(12), by + S(10)), ImVec2(cx + S(22), by + S(20)), C_MUTED, t);
	dl->AddLine(ImVec2(cx + S(22), by + S(10)), ImVec2(cx + S(12), by + S(20)), C_MUTED, t);
}

static ImU32 BackendLineColor(const std::string &line) {
	if(line.find("unavailable") != std::string::npos || line.find("offline") != std::string::npos) return C_RED;
	if(line.find("online") != std::string::npos) return C_GREEN;
	return C_MUTED;
}

static void DrawStatusCard(ImDrawList *dl, float W, const std::string &status) {
	dl->AddRectFilled(ImVec2(S(14), S(78)), ImVec2(W - S(14), S(138)), C_CARD, S(8));
	dl->AddRect(ImVec2(S(14), S(78)), ImVec2(W - S(14), S(138)), C_BORDER, S(8));

	dl->PushClipRect(ImVec2(S(22), S(80)), ImVec2(W - S(22), S(136)), true);
	if(status.empty()) TextAt(dl, S(28), S(83), C_MUTED, L("Bağlantı bekleniyor...", "Waiting for a connection..."));
	size_t start = 0;
	for(int i = 0; i < 3 && start < status.size(); i++) {
		size_t nl = status.find('\n', start);
		if(nl == std::string::npos) nl = status.size();
		const std::string line = status.substr(start, nl - start);
		TextAt(dl, S(28), S(83.0f + i * 18.0f), i == 2 ? BackendLineColor(line) : C_MUTED, line.c_str());
		start = nl + 1;
	}
	dl->PopClipRect();
}

static bool g_showRollback = false;
static bool g_teleportOpen = false;
static bool g_showSettings = false;
static bool g_showZones = false;
static bool g_openZoneMap = false; // select the map tab in the next frame
static bool g_showMembers = false;
static int  g_teleportSel = -1;

static void DrawTeleportWindow();
static void DrawSettingsWindow();
static void DrawZonesWindow();
static void DrawMembersWindow();
static void DrawRollbackModal();

// Value of "key=..." in the snapshot; it runs until the next " key=" or " | ".
static std::string Field(const std::string &info, const char *key) {
	const std::string marker = std::string(key) + "=";
	size_t at = info.find(marker);
	while(at != std::string::npos && at > 0 && info[at - 1] != ' ') at = info.find(marker, at + 1);
	if(at == std::string::npos) return "";
	at += marker.size();
	size_t end = info.size();
	for(size_t i = at; i < info.size(); i++) {
		if(info[i] != ' ') continue;
		size_t j = i + 1;
		while(j < info.size() && (isalpha((unsigned char)info[j]) || info[j] == '-')) j++;
		if((j < info.size() && info[j] == '=' && j > i + 1) || info.compare(i, 3, " | ") == 0) { end = i; break; }
	}
	return info.substr(at, end - at);
}

static void DrawMenuRow(ImDrawList *dl, float W) {
	dl->AddLine(ImVec2(0, S(39)), ImVec2(W, S(39)), IM_COL32(27, 32, 39, 255));
	dl->AddLine(ImVec2(0, S(66)), ImVec2(W, S(66)), C_BORDER);

	char fps[32];
	sprintf_s(fps, sizeof(fps), "%.0f FPS", ImGui::GetIO().Framerate);
	const float fpsX = W - S(14) - ImGui::CalcTextSize(fps).x;
	TextAt(dl, fpsX, S(44), C_MUTED, fps);

	ImGui::SetCursorPos(ImVec2(S(10), S(41)));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(10), S(3)));
	if(ImGui::Button(L("Araçlar", "Tools"))) ImGui::OpenPopup("tools_menu");
	ImGui::SameLine();
	if(ImGui::Button(L("Işınlan", "Teleport"))) g_teleportOpen = !g_teleportOpen;
	ImGui::SameLine();
	if(ImGui::Button(L("Zone'lar", "Zones"))) g_showZones = !g_showZones;
	ImGui::SameLine();
	if(ImGui::Button(L("Üyeler", "Members"))) g_showMembers = !g_showMembers;
	ImGui::SameLine();
	if(ImGui::Button(L("Ayarlar", "Settings"))) g_showSettings = !g_showSettings;
	const float buttonsEnd = ImGui::GetItemRectMax().x + S(30);
	ImGui::PopStyleVar();

	char war[200] = {}; int left = -1;
	if(UiWarInfo(war, sizeof(war), &left)) {
		// The clock stays visible; a long pair of group names is what gets cut off.
		char clock[16] = "--:--";
		if(left >= 0) sprintf_s(clock, sizeof(clock), "%d:%02d", left / 60, left % 60);
		const float clockX = fpsX - S(20) - ImGui::CalcTextSize(clock).x;
		const std::string title = std::string(L("Savaş  ", "War  ")) + war;
		const float wanted = clockX - S(12) - ImGui::CalcTextSize(title.c_str()).x, titleX = wanted > buttonsEnd ? wanted : buttonsEnd;
		dl->AddCircleFilled(ImVec2(titleX - S(8), S(52)), S(4), C_RED);
		dl->PushClipRect(ImVec2(titleX, S(40)), ImVec2(clockX - S(8), S(66)), true);
		TextAt(dl, titleX, S(44), C_TEXT, title.c_str());
		dl->PopClipRect();
		TextAt(dl, clockX, S(44), left >= 0 && left <= 60 ? C_RED : C_ACCENT, clock);
	}

	if(ImGui::BeginPopup("tools_menu")) {
		if(ImGui::MenuItem(L("Yeniden bağlan", "Reconnect"))) UiToolReconnect();
		if(ImGui::MenuItem(L("Bağlantıyı kes", "Disconnect"))) UiToolDisconnect();
		ImGui::Separator();
		if(ImGui::MenuItem(L("Ayarları kaydet", "Save settings"))) UiToolSaveSettings();
		if(ImGui::MenuItem(L("Ayarları dosyadan yükle", "Reload settings"))) UiToolReloadSettings();
		ImGui::Separator();
		if(ImGui::MenuItem(L("Log klasörünü aç", "Open logs folder"))) UiToolOpenLogs();
		if(ImGui::MenuItem(L("Tanılama ZIP'i oluştur", "Create diagnostic ZIP"))) UiToolDiagnosticZip();
		if(ImGui::MenuItem(L("Önceki sürüme dön...", "Roll back update..."))) g_showRollback = true;
		ImGui::EndPopup();
	}
}

static void DrawAutomationStrip(ImDrawList *dl, float W) {
	char buf[512] = {};
	const int st = UiAutomationInfo(buf, sizeof(buf));
	ImU32 dot = IM_COL32(95, 101, 112, 255); // idle
	if(st == 1) dot = C_ACCENT;
	if(st == 2) dot = IM_COL32(255, 200, 90, 255);
	if(st == 3) dot = IM_COL32(255, 120, 120, 255);

	const std::string info = buf;
	std::string op = Field(info, "operation"), wait = Field(info, "waiting"), backend = Field(info, "backend");
	std::string text = std::string(L("İşlem: ", "Operation: ")) + (op.empty() || op == "idle" ? L("boşta", "idle") : op) +
		"   " + L("Kuyruk: ", "Queue: ") + Field(info, "queued");
	if(!wait.empty() && wait != "none") text += std::string("   ") + L("Beklenen: ", "Waiting: ") + wait;
	text += std::string("   Backend: ") + (backend == "online" ? L("çevrimiçi", "online") : backend == "unavailable" ? L("ulaşılamıyor", "unavailable") : backend);
	const std::string outbox = Field(info, "war-outbox");
	if(!outbox.empty() && outbox != "0") text += std::string("   ") + L("Gönderilmeyi bekleyen savaş: ", "Unsent wars: ") + outbox;

	const float y = S(146);
	const char *copy = L("Kopyala", "Copy"), *cancel = L("İptal", "Cancel");
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(10), S(1)));
	const float buttons = ImGui::CalcTextSize(copy).x + ImGui::CalcTextSize(cancel).x + S(4 * 10 + 8);
	const float bx = W - S(14) - buttons;
	dl->AddCircleFilled(ImVec2(S(22), y + S(8)), S(4), dot);
	dl->PushClipRect(ImVec2(S(32), y - S(2)), ImVec2(bx - S(8), y + S(20)), true);
	TextAt(dl, S(32), y, C_MUTED, info.empty() ? L("Bot başlatılıyor...", "Bot is starting...") : text.c_str());
	dl->PopClipRect();
	ImGui::SetCursorPos(ImVec2(bx, y - S(2)));
	ImGui::PushID("strip");
	if(ImGui::Button(copy)) ImGui::SetClipboardText(buf);
	ImGui::SameLine(0, S(8));
	ImGui::BeginDisabled(st == 0);
	ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(70, 38, 38, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(100, 48, 48, 255));
	if(ImGui::Button(cancel)) UiCancelAutomation();
	ImGui::PopStyleColor(2);
	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::PopStyleVar();
}

static bool ContainsI(const std::string &hay, const char *needle) {
	if(!needle || !needle[0]) return true;
	for(size_t i = 0; i < hay.size(); i++) {
		size_t j = 0;
		while(needle[j] && (i + j) < hay.size() &&
			(char)tolower((unsigned char)hay[i + j]) == (char)tolower((unsigned char)needle[j])) j++;
		if(!needle[j]) return true;
	}
	return false;
}
static bool MatchQuick(const std::string &l, bool e, bool w, bool b) {
	if(!e && !w && !b) return true;
	const bool isE = ContainsI(l, "error") || ContainsI(l, "hata") || ContainsI(l, "failed") || ContainsI(l, "unavailable") || ContainsI(l, "timed out");
	const bool isW = ContainsI(l, "flood") || ContainsI(l, "rate limit") || ContainsI(l, "rate_limit") || ContainsI(l, "muted");
	const bool isB = ContainsI(l, "backend") || l.find("[OUTBOX]") != std::string::npos;
	return (e && isE) || (w && isW) || (b && isB);
}

static void DrawLogPanel(float W, float top, float height) {
	static char filter[128] = {};
	static bool follow = true;
	static bool fErr = false, fWarn = false, fBack = false;
	const bool ts = UiGetTimestamps();

	ImGui::SetCursorPos(ImVec2(S(14), top));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(8), S(3)));
	ImGui::SetNextItemWidth(S(200));
	ImGui::InputTextWithHint("##logfilter", L("Log filtrele...", "Filter log..."), filter, sizeof(filter));
	ImGui::SameLine(); ImGui::Checkbox(L("Hata", "Errors"), &fErr);
	ImGui::SameLine(); ImGui::Checkbox(L("Uyarı", "Warnings"), &fWarn);
	ImGui::SameLine(); ImGui::Checkbox("Backend", &fBack);
	ImGui::SameLine();
	bool showTime = ts;
	if(ImGui::Checkbox(L("Saat", "Time"), &showTime)) UiToggleTimestamps();
	ImGui::SameLine();
	if(ImGui::Button(L("Temizle", "Clear"))) { std::lock_guard<std::mutex> lock(g_mu); g_lines.clear(); g_pending.clear(); }

	static std::vector<int> shown;
	shown.clear();
	const bool filtering = filter[0] || fErr || fWarn || fBack;
	if(filtering) for(int i = 0; i < (int)g_lines.size(); i++)
		if(ContainsI(g_lines[i].text, filter) && MatchQuick(g_lines[i].text, fErr, fWarn, fBack)) shown.push_back(i);
	const int count = filtering ? (int)shown.size() : (int)g_lines.size();

	ImGui::SameLine();
	if(ImGui::Button(L("Kopyala", "Copy"))) {
		std::string all; all.reserve(count * 72);
		for(int i = 0; i < count; i++) {
			const LogLine &line = g_lines[filtering ? shown[i] : i];
			if(ts) { all += "["; all += line.time; all += "] "; }
			all += line.text; all += "\n";
		}
		ImGui::SetClipboardText(all.c_str());
	}
	const float toolH = ImGui::GetFrameHeight() + S(8);
	ImGui::PopStyleVar();

	const float logY = top + toolH;
	const float logH = height - toolH;
	if(logH < S(30)) return;

	ImGui::SetCursorPos(ImVec2(S(14), logY));
	ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, S(8));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(10), S(8)));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(26, 30, 37, 255));
	ImGui::PushStyleColor(ImGuiCol_Border, C_BORDER);
	ImGui::BeginChild("##log", ImVec2(W - S(28), logH), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar);

	// Only the user's own scrolling turns following off or back on.
	const ImGuiIO &io = ImGui::GetIO();
	if(ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && (io.MouseWheel != 0.0f || ImGui::IsMouseDragging(0)))
		follow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;

	ImGuiListClipper clipper;
	clipper.Begin(count);
	while(clipper.Step()) {
		for(int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
			const int i = filtering ? shown[row] : row;
			const LogLine &line = g_lines[i];
			unsigned fg = 0, bg = 0; bool hasBg = false;
			UiLogStyle(line.text.c_str(), &fg, &bg, &hasBg);
			if(hasBg) {
				const ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y + ImGui::GetTextLineHeight() + S(2)), ToImU32(bg), S(3));
			}
			ImGui::PushID(i);
			ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(45, 55, 70, 90));
			ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(55, 70, 90, 120));
			ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowOverlap);
			if(ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::SetClipboardText(line.text.c_str());
			ImGui::PopStyleColor(2);
			ImGui::SameLine(0, 0);
			if(ts) { ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(95, 103, 117, 255)); ImGui::TextUnformatted(line.time); ImGui::PopStyleColor(); ImGui::SameLine(0, S(8)); }
			ImGui::PushStyleColor(ImGuiCol_Text, ToImU32(fg));
			ImGui::TextUnformatted(line.text.c_str());
			ImGui::PopStyleColor();
			ImGui::PopID();
		}
	}
	clipper.End();
	// The cursor now sits below the last line, so this also covers lines added this frame.
	if(follow) ImGui::SetScrollHereY(1.0f);

	ImGui::EndChild();
	ImGui::PopStyleColor(2);
	ImGui::PopStyleVar(2);

	if(!follow) {
		const char *label = L("En alta in", "Jump to latest");
		const ImVec2 size(ImGui::CalcTextSize(label).x + S(24), S(26));
		ImGui::SetCursorPos(ImVec2(W - S(14) - S(24) - size.x, logY + logH - size.y - S(10)));
		// A child of its own: the log child would otherwise be on top of the button.
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::BeginChild("##jump", size);
		if(ImGui::Button(label, size)) follow = true;
		ImGui::EndChild();
		ImGui::PopStyleVar();
	}
}

// Group commands that RunCommand handles locally; Tab completes them.
static const char *kCmds[] = {
	"?help", "?durum", "?iptal", "?zlist", "?zscan", "?zgo", "?za", "?zsnip", "?zf", "?zgrp", "?tag", "?gname",
	"?gzt", "?gz", "?gz2", "?gst", "?gstats", "?astats", "?alog", "?az", "?pl", "?w", "?post", "?grole", "?grank",
	"?greet", "?welcomemsg", "?discordchat", "?guildid", "?unlink", "?yes", "?no", "?tr", "?en", nullptr };
struct InputCbData { std::vector<std::string> *history; int *pos; };
static int InputCallback(ImGuiInputTextCallbackData *data) {
	InputCbData *d = (InputCbData *)data->UserData;
	if(data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
		const int count = (int)d->history->size();
		if(!count) return 0;
		int pos = *d->pos;
		if(data->EventKey == ImGuiKey_UpArrow) pos = pos == -1 ? count - 1 : pos > 0 ? pos - 1 : 0;
		else if(data->EventKey == ImGuiKey_DownArrow) pos = pos != -1 && pos + 1 < count ? pos + 1 : -1;
		*d->pos = pos;
		data->DeleteChars(0, data->BufTextLen);
		data->InsertChars(0, pos >= 0 ? (*d->history)[pos].c_str() : "");
	} else if(data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
		const std::string token(data->Buf, data->Buf + data->CursorPos);
		if(token.empty()) return 0;
		std::string common; int matches = 0;
		for(int i = 0; kCmds[i]; i++) {
			if(strncmp(kCmds[i], token.c_str(), token.size()) != 0) continue;
			if(!matches++) { common = kCmds[i]; continue; }
			size_t j = 0; while(j < common.size() && kCmds[i][j] == common[j]) j++;
			common.resize(j);
		}
		if(!matches) return 0;
		if(matches == 1) common += " ";
		data->DeleteChars(0, data->CursorPos);
		data->InsertChars(0, common.c_str());
	}
	return 0;
}

static void DrawInputRow(float W, float H) {
	static char input[512] = {};
	static bool focusInput = true;
	static std::vector<std::string> history;
	static int historyPos = -1;

	const float fh = ImGui::GetFrameHeight();
	const float btnW = S(120);
	ImGui::SetCursorPos(ImVec2(S(14), H - S(14) - fh));
	ImGui::SetNextItemWidth(W - S(28) - btnW - S(10));

	if(focusInput) { ImGui::SetKeyboardFocusHere(); focusInput = false; }
	InputCbData cbd = { &history, &historyPos };
	const bool submitted = ImGui::InputTextWithHint("##cmd", L("Mesaj, /komut veya ?bot komutu (Tab tamamlar)", "Message, /command or ?bot command (Tab completes)"),
		input, sizeof(input),
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion,
		InputCallback, &cbd);

	ImGui::SameLine(0, S(10));
	ImGui::PushStyleColor(ImGuiCol_Button, C_ACCENT);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(121, 184, 255, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(74, 144, 217, 255));
	ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(11, 18, 32, 255));
	const bool clicked = ImGui::Button(L("Gönder", "Send"), ImVec2(btnW, fh));
	ImGui::PopStyleColor(4);

	if(submitted || clicked) {
		if(input[0]) {
			// Login and password commands must not be recallable from the history.
			const std::string line = input;
			const bool secret = ContainsI(line, "/login") || ContainsI(line, "/register") || ContainsI(line, "changepass") || ContainsI(line, "/email");
			if(!secret && (history.empty() || history.back() != line)) history.push_back(line);
			if(history.size() > 200) history.erase(history.begin());
			historyPos = -1;
			UiRunCommand(input);
			SecureZeroMemory(input, sizeof(input));
		}
		focusInput = true;
	}
}

static void DrawRoot() {
	ImGuiIO &io = ImGui::GetIO();
	const float W = io.DisplaySize.x, H = io.DisplaySize.y;

	ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
	ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::Begin("##root", nullptr,
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
		ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar(2);
	g_captionFree = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) || !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);

	ImDrawList *dl = ImGui::GetWindowDrawList();
	DrawTitleBar(dl, W);
	DrawMenuRow(dl, W);

	// Pull the latest status/backlog while we are on the render thread.
	std::string status;
	{
		std::lock_guard<std::mutex> lock(g_mu);
		while(!g_pending.empty()) { g_lines.push_back(std::move(g_pending.front())); g_pending.pop_front(); }
		status = g_status;
	}
	if(g_lines.size() > 5000) g_lines.erase(g_lines.begin(), g_lines.begin() + (g_lines.size() - 5000));

	DrawStatusCard(dl, W, status);
	DrawAutomationStrip(dl, W);

	const float logTop = S(172);
	const float logBottom = H - S(14) - ImGui::GetFrameHeight() - S(12);
	DrawLogPanel(W, logTop, logBottom - logTop);
	DrawInputRow(W, H);
	ImGui::End();

	UiWatchLists(g_showZones, g_showMembers);
	DrawTeleportWindow();
	DrawZonesWindow();
	DrawMembersWindow();
	DrawSettingsWindow();
	DrawRollbackModal();
}

static void CenterNext(float w, float h) {
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	if(h > 0) ImGui::SetNextWindowSize(ImVec2(S(w), S(h)), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
}

static void DrawSettingsWindow() {
	static char nick[20] = {}, host[256] = {}, backend[256] = {}; // sizes of the stored settings
	static int port = 7777;
	static bool loaded = false;
	if(!g_showSettings) { loaded = false; return; }
	if(!loaded) { UiGetSettings(nick, sizeof(nick), host, sizeof(host), &port, backend, sizeof(backend)); loaded = true; }
	CenterNext(500, 300);
	if(ImGui::Begin(L("Ayarlar###settings", "Settings###settings"), &g_showSettings, ImGuiWindowFlags_NoCollapse)) {
		ImGui::PushItemWidth(S(320));
		ImGui::InputText("Nick", nick, sizeof(nick));
		ImGui::InputText(L("Sunucu", "Server"), host, sizeof(host));
		ImGui::InputInt("Port", &port, 0);
		ImGui::InputText("Backend URL", backend, sizeof(backend));
		ImGui::PopItemWidth();
		ImGui::PushTextWrapPos(0);
		ImGui::TextDisabled("%s", L("Nick değişince cihaz kimliği (HWID) de değişir; yeni kimliğin onaylanması gerekir.",
			"Changing the nick also changes the device ID (HWID); the new ID must be approved."));
		ImGui::PopTextWrapPos();
		ImGui::Spacing();
		if(ImGui::Button(L("Kaydet", "Save"))) { UiApplySettings(nick, host, port, backend); UiToolSaveSettings(); }
		ImGui::SameLine();
		if(ImGui::Button(L("Uygula", "Apply"))) UiApplySettings(nick, host, port, backend);
		ImGui::SameLine();
		if(ImGui::Button(L("Geri al", "Revert"))) loaded = false;
	}
	ImGui::End();
}

static void DrawTeleportWindow() {
	if(!g_teleportOpen) return;
	CenterNext(420, 380);
	if(ImGui::Begin(L("Işınlanma noktaları###teleports", "Teleports###teleports"), &g_teleportOpen, ImGuiWindowFlags_NoCollapse)) {
		static char tpFilter[64] = {};
		ImGui::SetNextItemWidth(-1);
		ImGui::InputTextWithHint("##tpfilter", L("Filtrele...", "Filter..."), tpFilter, sizeof(tpFilter));

		const int n = UiTeleportCount();
		int go = -1;
		ImGui::BeginChild("##tp", ImVec2(0, -(ImGui::GetFrameHeight() + S(8))), ImGuiChildFlags_Borders);
		for(int i = 0; i < n; i++) {
			char name[64] = {}; int id = -1;
			if(!UiTeleportName(i, name, sizeof(name), &id) || !ContainsI(name, tpFilter)) continue;
			ImGui::PushID(i);
			if(ImGui::Selectable(name, g_teleportSel == i, ImGuiSelectableFlags_AllowDoubleClick)) {
				g_teleportSel = i;
				if(ImGui::IsMouseDoubleClicked(0)) go = id;
			}
			ImGui::PopID();
		}
		ImGui::EndChild();

		ImGui::BeginDisabled(g_teleportSel < 0 || g_teleportSel >= n);
		if(ImGui::Button(L("Işınlan", "Teleport"), ImVec2(S(120), 0))) {
			char name[64] = {}; int id = -1;
			if(UiTeleportName(g_teleportSel, name, sizeof(name), &id)) go = id;
		}
		ImGui::EndDisabled();
		if(go >= 0) { UiUseTeleport(go); g_teleportOpen = false; }
	}
	ImGui::End();
}

static const ImGuiTableFlags kListFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
	ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;

struct ZoneView { int index, id; std::string owner; bool ours, flashing, shown; };

static ImU32 ZoneColor(const ZoneView &zone) {
	if(zone.ours) return C_GREEN;
	if(zone.owner.empty()) return IM_COL32(74, 82, 96, 255);
	static const ImU32 palette[] = { IM_COL32(88, 134, 235, 255), IM_COL32(188, 140, 255, 255), IM_COL32(227, 160, 70, 255), IM_COL32(60, 180, 200, 255),
		IM_COL32(226, 120, 178, 255), IM_COL32(196, 192, 90, 255), IM_COL32(150, 120, 96, 255), IM_COL32(130, 150, 200, 255) };
	unsigned hash = 2166136261u;
	for(unsigned char c : zone.owner) hash = (hash ^ c) * 16777619u;
	return palette[(hash >> 8) % (sizeof(palette) / sizeof(palette[0]))];
}

static void DrawZoneList(const std::vector<ZoneView> &zones, int &selected, float footer) {
	if(!ImGui::BeginTable("##zones", 3, kListFlags, ImVec2(0, -footer))) return;
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn("Zone", ImGuiTableColumnFlags_None, 1);
	ImGui::TableSetupColumn(L("Sahibi", "Owner"), ImGuiTableColumnFlags_None, 4);
	ImGui::TableSetupColumn(L("Durum", "Status"), ImGuiTableColumnFlags_None, 2);
	ImGui::TableHeadersRow();
	for(const ZoneView &zone : zones) {
		if(!zone.shown) continue;
		char number[16]; sprintf_s(number, sizeof(number), "#%d", zone.id);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		if(ImGui::Selectable(number, zone.id == selected, ImGuiSelectableFlags_SpanAllColumns)) selected = zone.id;
		ImGui::TableNextColumn();
		if(!zone.owner.empty()) ImGui::TextUnformatted(zone.owner.c_str()); else ImGui::TextDisabled("%s", L("bilinmiyor", "unknown"));
		ImGui::TableNextColumn();
		if(zone.ours) { ImGui::PushStyleColor(ImGuiCol_Text, C_GREEN); ImGui::TextUnformatted(L("bizim", "ours")); ImGui::PopStyleColor(); if(zone.flashing) ImGui::SameLine(); }
		if(zone.flashing) { ImGui::PushStyleColor(ImGuiCol_Text, C_RED); ImGui::TextUnformatted(L("yanıp sönüyor", "flashing")); ImGui::PopStyleColor(); }
	}
	ImGui::EndTable();
}

// San Andreas spans -3000..3000 on both axes, north is up. Wheel zooms, dragging moves, double click resets.
static void DrawZoneMap(const std::vector<ZoneView> &zones, int &selected, float footer) {
	static float zoom = 1.0f, centerX = 0, centerY = 0;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImVec2 size = ImGui::GetContentRegionAvail(); size.y -= footer;
	if(size.x < S(60) || size.y < S(60)) return;
	ImGui::InvisibleButton("##zonemap", size);
	const bool hovered = ImGui::IsItemHovered();
	const ImGuiIO &io = ImGui::GetIO();
	const float fit = (size.x < size.y ? size.x : size.y) / 6200.0f;
	const ImVec2 middle(origin.x + size.x * 0.5f, origin.y + size.y * 0.5f);

	if(hovered && io.MouseWheel != 0) {
		// Keep the point under the cursor in place.
		const float before = fit * zoom;
		zoom *= io.MouseWheel > 0 ? 1.25f : 0.8f;
		zoom = zoom < 1 ? 1 : zoom > 12 ? 12 : zoom;
		const float after = fit * zoom;
		centerX += (io.MousePos.x - middle.x) * (1 / before - 1 / after);
		centerY -= (io.MousePos.y - middle.y) * (1 / before - 1 / after);
	}
	const float scale = fit * zoom;
	const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, S(4));
	if(dragging) { centerX -= io.MouseDelta.x / scale; centerY += io.MouseDelta.y / scale; }
	if(hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) zoom = 1;
	const float limit = 3000 * (1 - 1 / zoom);
	centerX = centerX < -limit ? -limit : centerX > limit ? limit : centerX;
	centerY = centerY < -limit ? -limit : centerY > limit ? limit : centerY;
	const auto point = [&](float x, float y) { return ImVec2(middle.x + (x - centerX) * fit * zoom, middle.y - (y - centerY) * fit * zoom); };

	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 end(origin.x + size.x, origin.y + size.y);
	dl->AddRectFilled(origin, end, C_CARD, S(6));
	dl->PushClipRect(origin, end, true);
	dl->AddRect(point(-3000, 3000), point(3000, -3000), C_BORDER);
	const ZoneView *under = nullptr; ImVec2 chosenFrom, chosenTo; bool chosen = false;
	const bool blink = (int)(ImGui::GetTime() * 2) % 2 == 0;
	for(const ZoneView &zone : zones) {
		float x1, y1, x2, y2;
		if(!UiZoneArea(zone.index, &x1, &y1, &x2, &y2)) break;
		const ImVec2 from = point(x1 < x2 ? x1 : x2, y1 > y2 ? y1 : y2), to = point(x1 < x2 ? x2 : x1, y1 > y2 ? y2 : y1);
		ImU32 color = zone.flashing && blink ? C_RED : ZoneColor(zone);
		if(!zone.shown) color = (color & 0x00FFFFFF) | 0x24000000; // filtered out: keep it as a faint outline of the map
		dl->AddRectFilled(from, to, color);
		dl->AddRect(from, to, C_CARD);
		if(zone.id == selected) { chosen = true; chosenFrom = from; chosenTo = to; }
		if(hovered && zone.shown && io.MousePos.x >= from.x && io.MousePos.x < to.x && io.MousePos.y >= from.y && io.MousePos.y < to.y) under = &zone;
	}
	static const struct { const char *name; float x, y; } cities[] = { { "San Fierro", -2200, 1650 }, { "Las Venturas", 1900, 3050 }, { "Los Santos", 1900, -600 } };
	for(const auto &city : cities) {
		const ImVec2 at = point(city.x, city.y), text = ImGui::CalcTextSize(city.name), start(at.x - text.x * 0.5f, at.y);
		dl->AddText(ImVec2(start.x + 1, start.y + 1), IM_COL32(0, 0, 0, 200), city.name);
		dl->AddText(start, C_TEXT, city.name);
	}
	if(chosen) dl->AddRect(chosenFrom, chosenTo, IM_COL32(255, 255, 255, 255), 0, 0, S(2));
	float botX, botY;
	if(UiBotPosition(&botX, &botY)) { const ImVec2 at = point(botX, botY); dl->AddCircleFilled(at, S(5), IM_COL32(255, 255, 255, 255)); dl->AddCircle(at, S(5), IM_COL32(0, 0, 0, 255), 0, S(1.5f)); }
	dl->PopClipRect();
	dl->AddRect(origin, end, C_BORDER, S(6));

	if(under && !dragging) {
		ImGui::SetTooltip("#%d  %s%s", under->id, under->owner.empty() ? L("sahibi bilinmiyor", "unknown owner") : under->owner.c_str(),
			under->flashing ? L("  (yanıp sönüyor)", "  (flashing)") : "");
		if(ImGui::IsMouseReleased(ImGuiMouseButton_Left) && io.MouseDragMaxDistanceSqr[0] < S(4) * S(4)) selected = under->id;
	}
}

static void DrawZonesWindow() {
	if(!g_showZones) return;
	CenterNext(560, 520);
	if(ImGui::Begin(L("Zone'lar###zones", "Zones###zones"), &g_showZones, ImGuiWindowFlags_NoCollapse)) {
		static char filter[64] = {};
		static int show = 0, selected = -1; // selected is a zone number, not a row
		ImGui::SetNextItemWidth(S(220));
		ImGui::InputTextWithHint("##zonefilter", L("Numara veya grup...", "Number or group..."), filter, sizeof(filter));
		ImGui::SameLine(); ImGui::RadioButton(L("Tümü", "All"), &show, 0);
		ImGui::SameLine(); ImGui::RadioButton(L("Bizim", "Ours"), &show, 1);
		ImGui::SameLine(); ImGui::RadioButton(L("Yanıp sönen", "Flashing"), &show, 2);

		static std::vector<ZoneView> zones;
		zones.clear();
		int ours = 0, flashing = 0, unknown = 0;
		std::string selectedOwner; bool selectedExists = false;
		for(int i = 0, n = UiZoneCount(); i < n; i++) {
			ZoneView zone = { i, -1, "", false, false, true };
			char owner[128] = {}, number[16];
			if(!UiZone(i, &zone.id, owner, sizeof(owner), &zone.ours, &zone.flashing)) break;
			zone.owner = owner;
			sprintf_s(number, sizeof(number), "#%d", zone.id);
			ours += zone.ours; flashing += zone.flashing; unknown += !owner[0];
			if(zone.id == selected) { selectedExists = true; selectedOwner = owner[0] ? owner : L("sahibi bilinmiyor", "unknown owner"); }
			zone.shown = (show == 0 || (show == 1 && zone.ours) || (show == 2 && zone.flashing)) && (ContainsI(number, filter) || ContainsI(zone.owner, filter));
			zones.push_back(zone);
		}

		const float footer = ImGui::GetFrameHeight() + ImGui::GetTextLineHeightWithSpacing() + S(10);
		if(ImGui::BeginTabBar("##zoneview")) {
			if(ImGui::BeginTabItem(L("Liste", "List"))) { DrawZoneList(zones, selected, footer); ImGui::EndTabItem(); }
			if(ImGui::BeginTabItem(L("Harita", "Map"), nullptr, g_openZoneMap ? ImGuiTabItemFlags_SetSelected : 0)) { DrawZoneMap(zones, selected, footer); ImGui::EndTabItem(); }
			g_openZoneMap = false;
			ImGui::EndTabBar();
		}
		if(selectedExists) ImGui::Text(L("Seçili: #%d  %s", "Selected: #%d  %s"), selected, selectedOwner.c_str());
		else if(!zones.empty()) ImGui::TextDisabled(L("%d zone, %d bizim, %d yanıp sönüyor, %d sahibi bilinmiyor", "%d zones, %d ours, %d flashing, %d unknown owner"), (int)zones.size(), ours, flashing, unknown);
		else ImGui::TextDisabled("%s", L("Sunucu henüz zone göndermedi.", "The server has not sent any zones yet."));

		char command[32];
		const auto run = [&](const char *name) { sprintf_s(command, sizeof(command), "%s %d", name, selected); UiRunCommand(command); };
		ImGui::BeginDisabled(!selectedExists);
		if(ImGui::Button(L("Git (?zgo)", "Go (?zgo)"))) run("?zgo");
		ImGui::SameLine();
		if(ImGui::Button("Sniper (?zsnip)")) run("?zsnip");
		ImGui::SameLine();
		if(ImGui::Button(L("Saldır (?za)", "Attack (?za)"))) run("?za");
		ImGui::EndDisabled();
		ImGui::SameLine();
		if(ImGui::Button(L("Tara (?zscan sn)", "Scan (?zscan sn)"))) UiRunCommand("?zscan sn");
	}
	ImGui::End();
}

static void DrawMembersWindow() {
	if(!g_showMembers) return;
	CenterNext(640, 440);
	if(ImGui::Begin(L("Üyeler###members", "Members###members"), &g_showMembers, ImGuiWindowFlags_NoCollapse)) {
		static char filter[64] = {};
		static bool onlineOnly = false;
		static std::string selected;
		ImGui::SetNextItemWidth(S(220));
		ImGui::InputTextWithHint("##memberfilter", L("İsim veya rütbe...", "Name or rank..."), filter, sizeof(filter));
		ImGui::SameLine(); ImGui::Checkbox(L("Yalnız çevrimiçi", "Online only"), &onlineOnly);

		bool collecting = false, selectedExists = false;
		const int n = UiMemberCount(&collecting);
		int online = 0;
		if(ImGui::BeginTable("##members", 5, kListFlags, ImVec2(0, -(ImGui::GetFrameHeight() + ImGui::GetTextLineHeightWithSpacing() + S(10))))) {
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn(L("İsim", "Name"), ImGuiTableColumnFlags_None, 3);
			ImGui::TableSetupColumn(L("Rütbe", "Rank"), ImGuiTableColumnFlags_None, 2);
			ImGui::TableSetupColumn("VIP", ImGuiTableColumnFlags_None, 1.2f);
			ImGui::TableSetupColumn(L("Hesap", "Account"), ImGuiTableColumnFlags_None, 1.4f);
			ImGui::TableSetupColumn(L("Son aktif", "Last active"), ImGuiTableColumnFlags_None, 2);
			ImGui::TableHeadersRow();
			for(int i = 0; i < n; i++) {
				char cell[5][64] = {}; bool isOnline = false, valid = true;
				for(int c = 0; c < 5; c++) valid = valid && UiMember(i, c, cell[c], sizeof(cell[c]), &isOnline);
				if(!valid) break;
				online += isOnline;
				selectedExists = selectedExists || selected == cell[0];
				if((onlineOnly && !isOnline) || (!ContainsI(cell[0], filter) && !ContainsI(cell[1], filter))) continue;
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + S(4), p.y + ImGui::GetTextLineHeight() * 0.5f), S(4), isOnline ? C_GREEN : IM_COL32(70, 76, 88, 255));
				ImGui::Indent(S(14));
				if(ImGui::Selectable(cell[0], selected == cell[0], ImGuiSelectableFlags_SpanAllColumns)) selected = cell[0];
				ImGui::Unindent(S(14));
				for(int c = 1; c < 5; c++) { ImGui::TableNextColumn(); ImGui::TextUnformatted(cell[c]); }
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if(collecting) ImGui::TextDisabled(L("Liste toplanıyor... %d üye", "Collecting the list... %d members"), n);
		else if(n) ImGui::TextDisabled(L("%d üye, %d çevrimiçi", "%d members, %d online"), n, online);
		else ImGui::TextDisabled("%s", L("Tam liste için \"Listeyi topla\" düğmesine bas.", "Press \"Collect list\" for the full list."));

		ImGui::BeginDisabled(collecting);
		if(ImGui::Button(L("Listeyi topla", "Collect list"))) UiCollectMembers();
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!selectedExists);
		if(ImGui::Button(L("Hesap bilgisi (?astats)", "Account info (?astats)"))) UiRunCommand(("?astats " + selected).c_str());
		ImGui::SameLine();
		if(ImGui::Button(L("İsmi kopyala", "Copy name"))) ImGui::SetClipboardText(selected.c_str());
		ImGui::EndDisabled();
	}
	ImGui::End();
}

static void DrawRollbackModal() {
	if(g_showRollback) { ImGui::OpenPopup("###rollback"); g_showRollback = false; }
	CenterNext(0, 0);
	if(ImGui::BeginPopupModal(L("Önceki sürüme dön###rollback", "Roll back update###rollback"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted(L("client/bin/backups içindeki en yeni yedeğe dönülsün mü?", "Restore the newest backup from client/bin/backups?"));
		ImGui::TextDisabled("%s", L("İstemci kapanır, açılan pencerede onay istenir. Mevcut sürüm de yedeklenir.",
			"The client closes and the script asks for confirmation. The current version is backed up too."));
		ImGui::Spacing();
		if(ImGui::Button(L("Kapat ve geri dön", "Close and roll back"))) {
			if(UiToolRollbackNow()) PostMessage(hwnd, WM_CLOSE, 0, 0);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if(ImGui::Button(L("Vazgeç", "Cancel"))) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

static void UpdateWindowTitle() {
	static DWORD last = 0; DWORD now = GetTickCount();
	if(last && now - last < 1000) return; last = now;
	char buf[512] = {}; UiAutomationInfo(buf, sizeof(buf));
	const std::string info = buf, nick = Field(info, "nick"), op = Field(info, "operation");
	const std::string title = (nick.empty() ? std::string() : nick + " - ") + UiWindowTitle() + "  |  " +
		(Field(info, "connected") == "1" ? "online" : "offline") + "  |  " + (op.empty() ? "idle" : op);
	SetWindowTextA(hwnd, title.c_str());
}

static void ApplyPendingResize() {
	if(!g_resizeW || !g_resizeH) return;
	CleanupRenderTarget();
	g_pSwapChain->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
	g_resizeW = g_resizeH = 0;
	CreateRenderTarget();
}

static void RenderFrame() {
	static bool drawing = false; // the modal move/resize timer must not re-enter a frame
	if(drawing || !ImGui::GetCurrentContext()) return;
	if(!g_pSwapChain) {
		// The device was lost (driver update, GPU reset). The bot keeps running; retry every second.
		static DWORD lastTry = 0;
		if(GetTickCount() - lastTry < 1000) { Sleep(50); return; }
		lastTry = GetTickCount();
		if(!CreateDeviceD3D(hwnd)) { CleanupDeviceD3D(); return; }
		ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);
	}
	drawing = true;
	ApplyPendingResize();

	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

	// Push only after NewFrame/backend init has built the font atlas.
	ImGui::PushFont(g_font);
	DrawRoot();
	ImGui::PopFont();

	ImGui::Render();

	const float clear[4] = { 15.0f / 255.0f, 17.0f / 255.0f, 21.0f / 255.0f, 1.0f };
	g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
	g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear);
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	const HRESULT hr = g_pSwapChain->Present(1, 0);
	if(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
		ImGui_ImplDX11_Shutdown();
		CleanupDeviceD3D();
	}
	UpdateWindowTitle();
	drawing = false;
}

// ---------------------------------------------------------------------------
// Init / message loop
// ---------------------------------------------------------------------------
static void ApplyStyle() {
	ImGui::StyleColorsDark();
	ImGuiStyle &s = ImGui::GetStyle();
	s.WindowRounding = 0.0f;
	s.ChildRounding = 8.0f;
	s.FrameRounding = 7.0f;
	s.PopupRounding = 6.0f;
	s.ScrollbarRounding = 6.0f;
	s.GrabRounding = 6.0f;
	s.WindowBorderSize = 1.0f; // the root window overrides this
	s.ChildBorderSize = 1.0f;
	s.FrameBorderSize = 1.0f;
	s.FramePadding = ImVec2(10, 8);
	s.ItemSpacing = ImVec2(8, 6);
	s.ScrollbarSize = 12.0f;
	s.ScaleAllSizes(g_dpiScale);

	ImGuiStyle &c = ImGui::GetStyle();
	auto V4 = [](int r, int g, int b, int a = 255) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); };
	c.Colors[ImGuiCol_WindowBg]         = V4(15, 17, 21);
	c.Colors[ImGuiCol_ChildBg]          = V4(26, 30, 37);
	c.Colors[ImGuiCol_PopupBg]          = V4(21, 24, 30);
	c.Colors[ImGuiCol_Border]           = V4(42, 48, 57);
	c.Colors[ImGuiCol_Text]             = V4(220, 225, 232);
	c.Colors[ImGuiCol_TextDisabled]     = V4(139, 147, 161);
	c.Colors[ImGuiCol_FrameBg]          = V4(25, 29, 36);
	c.Colors[ImGuiCol_FrameBgHovered]   = V4(30, 36, 45);
	c.Colors[ImGuiCol_FrameBgActive]    = V4(36, 44, 55);
	c.Colors[ImGuiCol_Button]           = V4(29, 37, 48);
	c.Colors[ImGuiCol_ButtonHovered]    = V4(38, 60, 92);
	c.Colors[ImGuiCol_ButtonActive]     = V4(47, 78, 119);
	c.Colors[ImGuiCol_Header]           = V4(29, 37, 48);
	c.Colors[ImGuiCol_HeaderHovered]    = V4(38, 60, 92);
	c.Colors[ImGuiCol_HeaderActive]     = V4(47, 78, 119);
	c.Colors[ImGuiCol_Separator]        = V4(35, 42, 51);
	c.Colors[ImGuiCol_ScrollbarBg]      = V4(18, 21, 26);
	c.Colors[ImGuiCol_ScrollbarGrab]    = V4(58, 66, 80);
	c.Colors[ImGuiCol_ScrollbarGrabHovered] = V4(74, 84, 100);
	c.Colors[ImGuiCol_ScrollbarGrabActive]  = V4(88, 100, 120);
	c.Colors[ImGuiCol_TitleBg]          = V4(21, 24, 30);
	c.Colors[ImGuiCol_TitleBgActive]    = V4(21, 24, 30);
	c.Colors[ImGuiCol_CheckMark]        = V4(88, 166, 255);
	c.Colors[ImGuiCol_SliderGrab]       = V4(88, 166, 255);
	c.Colors[ImGuiCol_NavCursor]        = V4(88, 166, 255);
}

static void LoadFonts() {
	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->AddFontDefault();
	static const ImWchar ranges[] = {
		0x0020, 0x00FF, // Basic Latin + Latin Supplement
		0x0100, 0x017F, // Latin Extended-A (Turkish s/g/i)
		0x2000, 0x206F, // General punctuation
		0
	};
	const float sz = S(15);
	g_font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", sz, nullptr, ranges);
	g_fontBold = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", sz, nullptr, ranges);
	if(!g_font) g_font = io.Fonts->AddFontDefault();
	if(!g_fontBold) g_fontBold = g_font;
}

static DWORD WINAPI UiWindowThread(PVOID) {
	ImGui_ImplWin32_EnableDpiAwareness();
	HMODULE user32 = GetModuleHandleA("user32.dll");
	if(user32) {
		typedef UINT (WINAPI *GetDpiForSystem_t)();
		GetDpiForSystem_t fn = (GetDpiForSystem_t)GetProcAddress(user32, "GetDpiForSystem");
		if(fn) g_dpiScale = fn() / 96.0f;
	}
	if(g_dpiScale < 1.0f) g_dpiScale = 1.0f;

	RECT geometry = {}; bool maxed = false;
	if(!LoadUiGeometry(geometry, maxed)) {
		RECT wa; SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
		const LONG w = min((LONG)S(980), wa.right - wa.left), h = min((LONG)S(620), wa.bottom - wa.top);
		geometry.left = wa.left + (wa.right - wa.left - w) / 2;
		geometry.top = wa.top + (wa.bottom - wa.top - h) / 2;
		geometry.right = geometry.left + w; geometry.bottom = geometry.top + h;
	}

	WNDCLASSEXA wc;
	ZeroMemory(&wc, sizeof(wc));
	wc.cbSize = sizeof(wc);
	wc.hInstance = g_hInst;
	wc.lpszClassName = "RakSAMPUiWindow";
	wc.lpfnWndProc = UiWndProc;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hIcon = LoadIcon(g_hInst, MAKEINTRESOURCE(IDI_MAIN));
	if(!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
	wc.hbrBackground = nullptr;
	if(!RegisterClassExA(&wc)) return 0;

	hwnd = CreateWindowExA(0, wc.lpszClassName, UiWindowTitle(),
		WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_SYSMENU,
		geometry.left, geometry.top, geometry.right - geometry.left, geometry.bottom - geometry.top,
		nullptr, nullptr, g_hInst, nullptr);
	if(!hwnd) return 0;

	BOOL dark = TRUE;
	DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark)); // DWMWA_USE_IMMERSIVE_DARK_MODE
	DWORD corner = 2; // DWMWCP_ROUND
	DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner)); // DWMWA_WINDOW_CORNER_PREFERENCE

	if(!CreateDeviceD3D(hwnd)) {
		CleanupDeviceD3D();
		MessageBoxA(hwnd, "Direct3D 11 could not be started, so the window cannot be drawn.\n\nSet console=\"1\" in RakSAMPClient.xml to run the client without the window.",
			UiWindowTitle(), MB_OK | MB_ICONERROR);
		DestroyWindow(hwnd);
		ExitProcess(1);
	}

	ShowWindow(hwnd, SW_SHOW);
	if(maxed) ToggleMaximize(hwnd);
	UpdateWindow(hwnd);
	SetForegroundWindow(hwnd);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

	LoadFonts();
	ApplyStyle();

	g_running = true;
	while(g_running) {
		MSG msg;
		while(PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
			if(msg.message == WM_QUIT) g_running = false;
		}
		if(!g_running) break;
		if(IsIconic(hwnd) || !IsWindowVisible(hwnd)) { Sleep(50); continue; }
		RenderFrame();
		// The bot runs around the clock; do not redraw at 60 FPS behind other windows.
		if(GetForegroundWindow() != hwnd) Sleep(50);
	}

	if(g_pSwapChain) ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	CleanupDeviceD3D();

	ExitProcess(0);
	return 0;
}

void UiStart(HINSTANCE hInstance) {
	g_hInst = hInstance;
	CreateThread(NULL, 0, UiWindowThread, NULL, 0, NULL);
}
