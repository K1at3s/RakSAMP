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

extern int  RunCommand(char *szCMD, int iFromAutorun);
extern void sampDisconnect(int iTimeout);
extern void useTeleport(int iTeleportID);

// ---------------------------------------------------------------------------
// Log / status hand-off from the worker threads
// ---------------------------------------------------------------------------
static std::mutex              g_mu;
static std::deque<std::string> g_pending;
static std::string             g_status;

static std::vector<std::string> g_lines; // UI thread only
static bool                     g_linesDirty = false;

void UiLogPush(const char *utf8Line) {
	std::lock_guard<std::mutex> lock(g_mu);
	g_pending.emplace_back(utf8Line ? utf8Line : "");
	// ponytail: cap the backlog so a wedged UI thread cannot grow forever.
	while(g_pending.size() > 5000) g_pending.pop_front();
}

void UiSetStatus(const char *utf8Text) {
	std::lock_guard<std::mutex> lock(g_mu);
	g_status = utf8Text ? utf8Text : "";
}

static std::atomic<bool> g_teleportToggle(false);
void UiRequestTeleport() { g_teleportToggle.store(true); }

#define WM_APP_TRAY (WM_APP + 1)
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
	if(hr == DXGI_ERROR_UNSUPPORTED)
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
static bool  g_running = false;
static bool  g_maxed = false;
static RECT  g_restoreRect = {};
static float g_dpiScale = 1.0f;

static ImFont *g_font = nullptr;
static ImFont *g_fontBold = nullptr;

static std::string UiIniPath() {
	char buf[MAX_PATH]; GetModuleFileNameA(NULL, buf, MAX_PATH);
	std::string p = buf; size_t s = p.find_last_of("\\/");
	return (s == std::string::npos ? std::string(".") : p.substr(0, s)) + "\\RakSAMPClient.ui.ini";
}
static void LoadUiGeometry(int &x, int &y, int &w, int &h, bool &maxed) {
	x = 100; y = 100; w = 980; h = 620; maxed = false;
	FILE *f = fopen(UiIniPath().c_str(), "r"); if(!f) return;
	int m = 0; if(fscanf(f, "%d %d %d %d %d", &x, &y, &w, &h, &m) == 5) maxed = (m != 0);
	fclose(f);
	RECT wa; SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
	if(w < 640) w = 640; if(h < 420) h = 420;
	if(w > (wa.right - wa.left)) w = wa.right - wa.left;
	if(h > (wa.bottom - wa.top)) h = wa.bottom - wa.top;
}
static void SaveUiGeometry(HWND hWnd) {
	if(!hWnd) return;
	WINDOWPLACEMENT wp = { sizeof(wp) };
	if(!GetWindowPlacement(hWnd, &wp)) return;
	bool maxed = (wp.showCmd == SW_SHOWMAXIMIZED) != 0;
	RECT r = wp.rcNormalPosition;
	if(maxed && g_restoreRect.right > g_restoreRect.left) r = g_restoreRect;
	if((r.right - r.left) < 640 || (r.bottom - r.top) < 420) return;
	FILE *f = fopen(UiIniPath().c_str(), "w"); if(!f) return;
	fprintf(f, "%ld %ld %ld %ld %d\n", r.left, r.top, (long)(r.right - r.left), (long)(r.bottom - r.top), maxed ? 1 : 0);
	fclose(f);
}

static void ToggleMaximize(HWND hWnd) {
	if(g_maxed) {
		SetWindowPos(hWnd, nullptr, g_restoreRect.left, g_restoreRect.top,
			g_restoreRect.right - g_restoreRect.left, g_restoreRect.bottom - g_restoreRect.top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		g_maxed = false;
	} else {
		GetWindowRect(hWnd, &g_restoreRect);
		RECT wa; SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
		SetWindowPos(hWnd, nullptr, wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		g_maxed = true;
	}
	SaveUiGeometry(hWnd);
}

static LRESULT CALLBACK UiWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	if(ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		return true;

	switch(msg) {
	case WM_NCHITTEST: {
		if(g_maxed) return HTCLIENT;
		const int x = (short)LOWORD(lParam);
		const int y = (short)HIWORD(lParam);
		RECT r; GetWindowRect(hWnd, &r);
		const int b = 6;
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
		return HTCLIENT;
	}
	case WM_GETMINMAXINFO: {
		LPMINMAXINFO mi = (LPMINMAXINFO)lParam;
		if(mi) { mi->ptMinTrackSize.x = 760; mi->ptMinTrackSize.y = 480; }
		return 0;
	}
	case WM_ERASEBKGND:
		return 1;
	case WM_CLOSE:
		DestroyWindow(hWnd);
		return 0;
	case WM_EXITSIZEMOVE:
		SaveUiGeometry(hWnd);
		return 0;
	case WM_SIZE:
		if(wParam == SIZE_MINIMIZED) { TrayAdd(hWnd); ShowWindow(hWnd, SW_HIDE); return 0; }
		return 0;
	case WM_APP_TRAY:
		if(lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
			ShowWindow(hWnd, SW_SHOW);
			ShowWindow(hWnd, g_maxed ? SW_MAXIMIZE : SW_RESTORE);
			SetForegroundWindow(hWnd);
			TrayRemove(hWnd);
		}
		return 0;
	case WM_DESTROY:
		TrayRemove(hWnd);
		SaveUiGeometry(hWnd);
		sampDisconnect(0);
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
	dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, 38), C_TITLE);
	dl->AddLine(ImVec2(0, 38), ImVec2(W, 38), C_BORDER);

	dl->AddRectFilled(ImVec2(14, 10), ImVec2(32, 28), C_ACCENT, 4.0f);
	TextAt(dl, 19.5f, 10.5f, IM_COL32(255, 255, 255, 255), "R", g_fontBold, 13.0f);

	char title[256] = {};
	GetWindowTextA(hwnd, title, sizeof(title));
	TextAt(dl, 40, 10, C_TEXT, title, g_fontBold, ImGui::GetFontSize());

	const float bw = 34.0f, bh = 28.0f, by = 5.0f;
	const float bx = W - 3 * bw - 6.0f;

	// Drag region (excludes the three buttons).
	ImGui::SetCursorPos(ImVec2(0, 0));
	ImGui::InvisibleButton("##titlebar", ImVec2(bx - 6.0f, 38.0f));
	if(ImGui::IsItemHovered()) {
		if(ImGui::IsMouseDoubleClicked(0)) {
			ToggleMaximize(hwnd);
		} else if(ImGui::IsMouseClicked(0)) {
			if(g_maxed) ToggleMaximize(hwnd);
			ReleaseCapture();
			SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
		}
	}

	// Minimize.
	ImGui::SetCursorPos(ImVec2(bx, by));
	ImGui::InvisibleButton("##min", ImVec2(bw, bh));
	if(ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + bh), IM_COL32(38, 44, 55, 255), 4.0f);
	if(ImGui::IsItemClicked()) ShowWindow(hwnd, SW_MINIMIZE);
	dl->AddLine(ImVec2(bx + 12, by + 15), ImVec2(bx + 22, by + 15), C_MUTED, 1.4f);

	// Maximize / restore.
	const float mx = bx + bw;
	ImGui::SetCursorPos(ImVec2(mx, by));
	ImGui::InvisibleButton("##max", ImVec2(bw, bh));
	if(ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(mx, by), ImVec2(mx + bw, by + bh), IM_COL32(38, 44, 55, 255), 4.0f);
	if(ImGui::IsItemClicked()) ToggleMaximize(hwnd);
	if(g_maxed) {
		dl->AddRect(ImVec2(mx + 12, by + 10), ImVec2(mx + 21, by + 18), C_MUTED, 0.0f, 0, 1.2f);
		dl->AddRect(ImVec2(mx + 14, by + 8), ImVec2(mx + 23, by + 16), C_MUTED, 0.0f, 0, 1.2f);
	} else {
		dl->AddRect(ImVec2(mx + 12, by + 9), ImVec2(mx + 22, by + 18), C_MUTED, 0.0f, 0, 1.2f);
	}

	// Close.
	const float cx = bx + 2 * bw;
	ImGui::SetCursorPos(ImVec2(cx, by));
	ImGui::InvisibleButton("##close", ImVec2(bw, bh));
	if(ImGui::IsItemHovered()) dl->AddRectFilled(ImVec2(cx, by), ImVec2(cx + bw, by + bh), IM_COL32(196, 60, 60, 255), 4.0f);
	if(ImGui::IsItemClicked()) PostMessage(hwnd, WM_CLOSE, 0, 0);
	dl->AddLine(ImVec2(cx + 12, by + 10), ImVec2(cx + 22, by + 20), C_MUTED, 1.4f);
	dl->AddLine(ImVec2(cx + 22, by + 10), ImVec2(cx + 12, by + 20), C_MUTED, 1.4f);
}

static ImU32 BackendLineColor(const std::string &line) {
	if(line.find("unavailable") != std::string::npos || line.find("offline") != std::string::npos) return C_RED;
	if(line.find("online") != std::string::npos) return C_GREEN;
	return C_MUTED;
}

static void DrawStatusCard(ImDrawList *dl, float W, const std::string &status) {
	dl->AddRectFilled(ImVec2(14, 78), ImVec2(W - 14, 138), C_CARD, 8.0f);
	dl->AddRect(ImVec2(14, 78), ImVec2(W - 14, 138), C_BORDER, 8.0f);

	std::vector<std::string> lines;
	size_t start = 0;
	while(start <= status.size()) {
		size_t nl = status.find('\n', start);
		if(nl == std::string::npos) { lines.push_back(status.substr(start)); break; }
		lines.push_back(status.substr(start, nl - start));
		start = nl + 1;
	}

	dl->PushClipRect(ImVec2(22, 80), ImVec2(W - 22, 136), true);
	if(status.empty()) {
		TextAt(dl, 28, 83, C_MUTED, "Baglanti bekleniyor...");
	} else {
		for(int i = 0; i < 3 && i < (int)lines.size(); i++) {
			ImU32 col = (i == 2) ? BackendLineColor(lines[i]) : C_MUTED;
			TextAt(dl, 28, 83.0f + i * 18.0f, col, lines[i].c_str());
		}
	}
	dl->PopClipRect();
}

static bool g_showRollback = false;
static bool g_teleportOpen = false;
static bool g_showSettings = false;
static int  g_teleportSel = -1;

static void DrawTeleportWindow();
static void DrawSettingsWindow();
static void DrawRollbackModal();

static void DrawMenuRow(ImDrawList *dl, float W) {
	dl->AddLine(ImVec2(0, 39), ImVec2(W, 39), IM_COL32(27, 32, 39, 255));
	dl->AddLine(ImVec2(0, 66), ImVec2(W, 66), C_BORDER);

	char fps[32];
	sprintf_s(fps, sizeof(fps), "%.0f FPS", ImGui::GetIO().Framerate);
	float tw = ImGui::CalcTextSize(fps).x;
	TextAt(dl, W - 14 - tw, 44, C_MUTED, fps);

	ImGui::SetCursorPos(ImVec2(10, 42));
	ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(29, 37, 48, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(38, 60, 92, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(47, 78, 119, 255));
	if(ImGui::Button("Tools", ImVec2(60, 22))) ImGui::OpenPopup("tools_menu");
	ImGui::PopStyleColor(3);

	if(ImGui::BeginPopup("tools_menu")) {
		if(ImGui::MenuItem("Diagnostic ZIP")) UiToolDiagnosticZip();
		if(ImGui::MenuItem("Open logs folder")) UiToolOpenLogs();
		ImGui::Separator();
		if(ImGui::MenuItem("Reconnect")) UiToolReconnect();
		if(ImGui::MenuItem("Disconnect")) UiToolDisconnect();
		ImGui::Separator();
		if(ImGui::MenuItem("Save settings")) UiToolSaveSettings();
		if(ImGui::MenuItem("Reload settings")) UiToolReloadSettings();
		if(ImGui::MenuItem("Settings...")) g_showSettings = true;
		ImGui::Separator();
		if(ImGui::MenuItem("Rollback update (UIF, latest backup)")) g_showRollback = true;
		ImGui::EndPopup();
	}
}

static void DrawAutomationStrip(ImDrawList *dl, float W) {
	char buf[320] = {};
	int st = UiAutomationInfo(buf, sizeof(buf));
	ImU32 dot = IM_COL32(95, 101, 112, 255); // idle
	if(st == 1) dot = C_ACCENT;
	if(st == 2) dot = IM_COL32(255, 200, 90, 255);
	if(st == 3) dot = IM_COL32(255, 120, 120, 255);
	const float y = 146.0f;
	dl->AddCircleFilled(ImVec2(22, y + 6), 4.0f, dot);
	dl->PushClipRect(ImVec2(32, y - 2), ImVec2(W - 190, y + 18), true);
	TextAt(dl, 32, y, C_MUTED, buf[0] ? buf : "operation=idle");
	dl->PopClipRect();
	ImGui::SetCursorPos(ImVec2(W - 178, y - 4));
	if(ImGui::SmallButton("Kopyala##st")) ImGui::SetClipboardText(buf);
	ImGui::SameLine();
	bool canCancel = (st != 0);
	ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(45, 34, 34, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(70, 40, 40, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(90, 45, 45, 255));
	if(!canCancel) ImGui::BeginDisabled();
	if(ImGui::SmallButton("Iptal##auto")) UiCancelAutomation();
	if(!canCancel) ImGui::EndDisabled();
	ImGui::PopStyleColor(3);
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
	bool isE = l.find("[BACKEND]") != std::string::npos || l.find("backend HTTP error") != std::string::npos || l.find("backend unavailable") != std::string::npos || l.find("HATA") != std::string::npos || l.find("Error") != std::string::npos;
	bool isW = l.find("flood") != std::string::npos || l.find("Flood") != std::string::npos || l.find("rate") != std::string::npos || l.find("Rate limit") != std::string::npos || l.find("RATE_LIMIT") != std::string::npos;
	bool isB = l.find("[BACKEND]") != std::string::npos || l.find("backend") != std::string::npos;
	return (e && isE) || (w && isW) || (b && isB);
}

static void DrawLogPanel(float W, float top, float height) {
	static char filter[128] = {};
	static bool follow = true;
	static bool wantBottom = false;
	static bool fErr = false, fWarn = false, fBack = false;

	ImGui::SetCursorPos(ImVec2(14, top));
	ImGui::SetNextItemWidth(200);
	ImGui::InputTextWithHint("##logfilter", "Log filtre...", filter, sizeof(filter));
	ImGui::SameLine();
	ImGui::Checkbox("Hata##f", &fErr); ImGui::SameLine();
	ImGui::Checkbox("Uyari##f", &fWarn); ImGui::SameLine();
	ImGui::Checkbox("Backend##f", &fBack); ImGui::SameLine();
	if(ImGui::SmallButton("Temizle")) { std::lock_guard<std::mutex> lock(g_mu); g_lines.clear(); g_pending.clear(); g_linesDirty = true; }
	ImGui::SameLine();
	bool ts = UiGetTimestamps();
	if(ImGui::SmallButton(ts ? "TS:acik" : "TS:kapali")) UiToggleTimestamps();
	ImGui::SameLine();
	if(ImGui::SmallButton("Kopyala##all")) {
		std::string all; all.reserve(g_lines.size() * 64);
		for(size_t i = 0; i < g_lines.size(); i++) { all += g_lines[i]; all += "\n"; }
		ImGui::SetClipboardText(all.c_str());
	}

	const float toolH = ImGui::GetFrameHeight() + 6.0f;
	const float logY = top + toolH;
	const float logH = height - toolH;
	if(logH < 30.0f) return;

	ImGui::SetCursorPos(ImVec2(14, logY));
	ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(26, 30, 37, 255));
	ImGui::PushStyleColor(ImGuiCol_Border, C_BORDER);
	ImGui::BeginChild("##log", ImVec2(W - 28, logH), true, ImGuiWindowFlags_NoMove);

	auto drawLine = [&](int i) {
		unsigned fg = 0, bg = 0; bool hasBg = false;
		UiLogStyle(g_lines[i].c_str(), &fg, &bg, &hasBg);
		if(hasBg) {
			ImVec2 p = ImGui::GetCursorScreenPos();
			float rowH = ImGui::GetTextLineHeightWithSpacing() - 2.0f;
			float avail = ImGui::GetContentRegionAvail().x;
			ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y), ImVec2(p.x + avail, p.y + rowH), ToImU32(bg), 3.0f);
		}
		ImGui::PushID(i);
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(45, 55, 70, 90));
		ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(55, 70, 90, 120));
		ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowOverlap);
		if(ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::SetClipboardText(g_lines[i].c_str());
		ImGui::SameLine();
		ImGui::PushStyleColor(ImGuiCol_Text, ToImU32(fg));
		ImGui::TextUnformatted(g_lines[i].c_str());
		ImGui::PopStyleColor(3);
		ImGui::PopID();
	};

	const bool filtering = filter[0] || fErr || fWarn || fBack;
	if(filtering) {
		for(int i = 0; i < (int)g_lines.size(); i++) {
			if(filter[0] && !ContainsI(g_lines[i], filter)) continue;
			if(!MatchQuick(g_lines[i], fErr, fWarn, fBack)) continue;
			drawLine(i);
		}
	} else {
		ImGuiListClipper clipper;
		clipper.Begin((int)g_lines.size());
		while(clipper.Step()) {
			for(int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) drawLine(i);
		}
	}

	ImGuiIO &io = ImGui::GetIO();
	if(ImGui::IsWindowHovered() && io.MouseWheel != 0.0f)
		follow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
	if((g_linesDirty || wantBottom) && follow) ImGui::SetScrollY(ImGui::GetScrollMaxY());
	wantBottom = false;

	if(!follow) {
		ImVec2 wp = ImGui::GetWindowPos(); ImVec2 ws = ImGui::GetWindowSize();
		ImGui::SetCursorScreenPos(ImVec2(wp.x + ws.x - 110, wp.y + ws.y - 34));
		if(ImGui::SmallButton("Yeni log v")) { follow = true; wantBottom = true; }
	}

	ImGui::EndChild();
	ImGui::PopStyleColor(2);
	ImGui::PopStyleVar(2);
}

// ponytail: console-side !/? commands are disabled by policy; completion list stays empty until a console-safe command set exists.
static const char *kCmds[] = { nullptr };
struct InputCbData { std::vector<std::string> *history; int *pos; };
static int InputCallback(ImGuiInputTextCallbackData *data) {
	InputCbData *d = (InputCbData *)data->UserData;
	if(data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
		if(d->history->empty()) return 0;
		int pos = *d->pos;
		if(data->EventKey == ImGuiKey_UpArrow) {
			if(pos == -1) pos = (int)d->history->size() - 1;
			else if(pos > 0) pos--;
		} else if(data->EventKey == ImGuiKey_DownArrow) {
			if(pos != -1) { if(pos + 1 < (int)d->history->size()) pos++; else pos = -1; }
		}
		*d->pos = pos;
		const char *str = (pos >= 0) ? (*d->history)[pos].c_str() : "";
		data->DeleteChars(0, data->BufTextLen);
		data->InsertChars(0, str);
	} else if(data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
		int start = 0; while(start < data->CursorPos && data->Buf[start] == ' ') start++;
		std::string token(data->Buf + start, data->Buf + data->CursorPos);
		if(token.empty()) return 0;
		const char *match = nullptr; int matchCount = 0;
		for(int i = 0; kCmds[i]; i++) {
			if(strncmp(kCmds[i], token.c_str(), token.size()) == 0) { match = kCmds[i]; matchCount++; if(matchCount == 1) {} }
		}
		if(matchCount == 1) {
			data->DeleteChars(start, (int)token.size());
			data->InsertChars(start, match);
			data->InsertChars(data->CursorPos, " ");
		} else if(matchCount > 1) {
			std::string common = match ? match : "";
			for(int i = 0; kCmds[i]; i++) {
				if(strncmp(kCmds[i], token.c_str(), token.size()) != 0) continue;
				size_t j = token.size();
				while(j < common.size() && kCmds[i][j] && (char)tolower((unsigned char)kCmds[i][j]) == (char)tolower((unsigned char)common[j])) j++;
				common.resize(j);
			}
			if(common.size() > token.size()) { data->DeleteChars(start, (int)token.size()); data->InsertChars(start, common.c_str()); }
		}
	}
	return 0;
}

static void DrawInputRow(float W, float H) {
	static char input[512] = {};
	static bool focusInput = true;
	static std::vector<std::string> history;
	static int historyPos = -1;

	const float fh = ImGui::GetFrameHeight();
	ImGui::SetCursorPos(ImVec2(14, H - 14 - fh));
	ImGui::SetNextItemWidth(W - 28 - 172);

	if(focusInput) { ImGui::SetKeyboardFocusHere(); focusInput = false; }
	InputCbData cbd = { &history, &historyPos };
	bool submitted = ImGui::InputText("##cmd", input, sizeof(input),
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion,
		InputCallback, &cbd);

	ImGui::SameLine(0, 10);
	float btnW = W - 14 - (ImGui::GetCursorPosX());
	ImGui::PushStyleColor(ImGuiCol_Button, C_ACCENT);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(121, 184, 255, 255));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(74, 144, 217, 255));
	ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(11, 18, 32, 255));
	bool clicked = ImGui::Button("Send", ImVec2(btnW, fh));
	ImGui::PopStyleColor(4);

	if(submitted || clicked) {
		if(input[0]) {
			if(history.empty() || history.back() != input) history.push_back(input);
			historyPos = -1;
			RunCommand(input, 0);
			input[0] = '\0';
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

	ImDrawList *dl = ImGui::GetWindowDrawList();
	DrawTitleBar(dl, W);
	DrawMenuRow(dl, W);

	// Pull the latest status/backlog while we are on the render thread.
	std::string status;
	{
		std::lock_guard<std::mutex> lock(g_mu);
		while(!g_pending.empty()) { g_lines.push_back(std::move(g_pending.front())); g_pending.pop_front(); g_linesDirty = true; }
		status = g_status;
	}
	if(g_lines.size() > 5000) { g_lines.erase(g_lines.begin(), g_lines.begin() + (g_lines.size() - 5000)); g_linesDirty = true; }

	DrawStatusCard(dl, W, status);
	DrawAutomationStrip(dl, W);

	const float inputH = ImGui::GetFrameHeight();
	const float inputY = H - 14 - inputH;
	const float logTop = 172.0f;
	const float logH = (inputY - 12.0f) - logTop;
	DrawLogPanel(W, logTop, logH > 40.0f ? logH : 40.0f);
	DrawInputRow(W, H);

	DrawTeleportWindow();
	DrawSettingsWindow();
	DrawRollbackModal();

	ImGui::End();
	ImGui::PopStyleVar(2);

	g_linesDirty = false;
}

static void DrawSettingsWindow() {
	static char nick[64] = {}, host[64] = {}, backend[256] = {};
	static int port = 7777;
	static bool loaded = false;
	if(g_showSettings && !loaded) { UiGetSettings(nick, sizeof(nick), host, sizeof(host), &port, backend, sizeof(backend)); loaded = true; }
	if(!g_showSettings) { loaded = false; return; }
	ImGui::SetNextWindowSize(ImVec2(480, 230), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
	if(ImGui::Begin("Settings", &g_showSettings, ImGuiWindowFlags_NoCollapse)) {
		ImGui::InputText("Nick", nick, sizeof(nick));
		ImGui::InputText("Server", host, sizeof(host));
		ImGui::InputInt("Port", &port);
		ImGui::InputText("Backend URL", backend, sizeof(backend));
		if(ImGui::Button("Yenile")) UiGetSettings(nick, sizeof(nick), host, sizeof(host), &port, backend, sizeof(backend));
		ImGui::SameLine();
		if(ImGui::Button("Uygula")) UiApplySettings(nick, host, port, backend);
		ImGui::SameLine();
		if(ImGui::Button("Kaydet")) { UiApplySettings(nick, host, port, backend); UiToolSaveSettings(); }
		ImGui::SameLine();
		if(ImGui::Button("Kapat")) g_showSettings = false;
	}
	ImGui::End();
}

static void DrawTeleportWindow() {
	if(g_teleportOpen) {
		ImGui::SetNextWindowSize(ImVec2(420, 380), ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f),
			ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
		if(ImGui::Begin("Teleports", &g_teleportOpen, ImGuiWindowFlags_NoCollapse)) {
			static char tpFilter[64] = {};
			ImGui::SetNextItemWidth(-1);
			ImGui::InputTextWithHint("##tpfilter", "Filtre...", tpFilter, sizeof(tpFilter));

			const int n = UiTeleportCount();
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
			ImGui::BeginChild("##tp", ImVec2(0, -38), true);
			for(int i = 0; i < n; i++) {
				char name[64] = {}; int id = -1;
				if(!UiTeleportName(i, name, sizeof(name), &id)) continue;
				if(tpFilter[0] && !ContainsI(std::string(name), tpFilter)) continue;
				if(ImGui::Selectable(name, g_teleportSel == i)) {
					g_teleportSel = i;
					if(ImGui::IsMouseDoubleClicked(0)) { useTeleport(id); g_teleportOpen = false; }
				}
			}
			ImGui::EndChild();
			ImGui::PopStyleVar();

			bool valid = g_teleportSel >= 0 && g_teleportSel < n;
			if(ImGui::Button("Teleport", ImVec2(120, 0)) && valid) {
				char name[64] = {}; int id = -1;
				if(UiTeleportName(g_teleportSel, name, sizeof(name), &id)) useTeleport(id);
				g_teleportOpen = false;
			}
			ImGui::SameLine();
			if(ImGui::Button("Cancel", ImVec2(100, 0))) g_teleportOpen = false;
		}
		ImGui::End();
	}

	if(g_teleportToggle.exchange(false)) g_teleportOpen = !g_teleportOpen;
}

static void DrawRollbackModal() {
	if(g_showRollback) { ImGui::OpenPopup("Rollback update"); g_showRollback = false; }
	if(ImGui::BeginPopupModal("Rollback update", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::Text("Latest backup'a geri donulsun mu?");
		ImGui::TextDisabled("RakSAMPClient kapali olmali. Mevcut surum yedeklenir.");
		ImGui::Spacing();
		ImGui::PushStyleColor(ImGuiCol_Button, C_ACCENT);
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(11, 18, 32, 255));
		if(ImGui::Button("Evet, geri don", ImVec2(150, 0))) { UiToolRollbackNow(); ImGui::CloseCurrentPopup(); }
		ImGui::PopStyleColor(2);
		ImGui::SameLine();
		if(ImGui::Button("Vazgec", ImVec2(100, 0))) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

static void UpdateWindowTitle() {
	static DWORD last = 0; DWORD now = GetTickCount();
	if(now - last < 1000) return; last = now;
	char info[320] = {}; UiAutomationInfo(info, sizeof(info));
	const char *op = strstr(info, "operation=");
	char opv[64] = "idle"; if(op) { op += 10; size_t i = 0; while(op[i] && op[i] != ' ' && i + 1 < sizeof(opv)) { opv[i] = op[i]; i++; } opv[i] = 0; }
	const char *conn = strstr(info, "connected=1") ? "online" : "offline";
	char t[256]; snprintf(t, sizeof(t), "%s  |  %s  |  %s", UiWindowTitle(), conn, opv);
	SetWindowTextA(hwnd, t);
}

static void RenderFrame() {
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

	g_pSwapChain->Present(1, 0);
	UpdateWindowTitle();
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
	s.WindowBorderSize = 0.0f;
	s.ChildBorderSize = 1.0f;
	s.FrameBorderSize = 1.0f;
	s.FramePadding = ImVec2(10, 8);
	s.ItemSpacing = ImVec2(8, 6);
	s.ScrollbarSize = 12.0f;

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
	const float sz = 15.0f * g_dpiScale;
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

	int gx, gy, gw, gh; bool gmax = false;
	LoadUiGeometry(gx, gy, gw, gh, gmax);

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
		WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
		gx, gy, gw, gh,
		nullptr, nullptr, g_hInst, nullptr);
	if(!hwnd) return 0;

	RECT wa; SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0);
	if(gx == 100 && gy == 100) { // first run: center
		gx = wa.left + (wa.right - wa.left - gw) / 2;
		gy = wa.top + (wa.bottom - wa.top - gh) / 2;
	}
	g_restoreRect.left = gx; g_restoreRect.top = gy; g_restoreRect.right = gx + gw; g_restoreRect.bottom = gy + gh;
	SetWindowPos(hwnd, nullptr, gx, gy, gw, gh, SWP_NOZORDER | SWP_NOACTIVATE);

	BOOL dark = TRUE;
	DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark)); // DWMWA_USE_IMMERSIVE_DARK_MODE
	DWORD corner = 2; // DWMWCP_ROUND
	DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner)); // DWMWA_WINDOW_CORNER_PREFERENCE

	if(!CreateDeviceD3D(hwnd)) {
		CleanupDeviceD3D();
		DestroyWindow(hwnd);
		return 0;
	}

	ShowWindow(hwnd, gmax ? SW_MAXIMIZE : SW_SHOW);
	if(gmax) g_maxed = true;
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
		if(IsIconic(hwnd)) { Sleep(10); continue; }

		RenderFrame();
	}

	ImGui_ImplDX11_Shutdown();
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
