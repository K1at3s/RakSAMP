/*
	Updated to 0.3.7 by P3ti
*/

// Child Window/Control IDs (kept for the native SA-MP dialog code in netrpc.cpp)
#define IDC_LBLINFO             100
#define IDC_LSTCUSTOM           101
#define IDC_INPUTBOX			102

#define IDM_DIAG_ZIP            201
#define IDM_OPEN_LOGS           202
#define IDM_ROLLBACK_UPDATE     203
#define IDM_SAVE_SETTINGS       204

extern HWND hwnd, texthwnd, loghwnd, inputhwnd;
extern HINSTANCE g_hInst;

void SetUpWindow(HINSTANCE hInstance);

// ImGui front-end (ui_imgui.cpp, compiled with default struct alignment)
void UiStart(HINSTANCE hInstance);
void UiLogPush(const char *utf8Line);
void UiSetStatus(const char *utf8Text);
void UiRequestTeleport();
const char *UiWindowTitle();

// Implemented in window.cpp (compiled with the app's /Zp1). No structs cross
// this boundary, so the two alignment settings cannot disagree.
bool UiLogStyle(const char *line, unsigned *fgRGB, unsigned *bgRGB, bool *hasBg);
int  UiTeleportCount();
bool UiTeleportName(int index, char *out, int cap, int *settingsId);
int  UiAutomationInfo(char *out, int cap); // 0=idle,1=active,2=waiting,3=error
void UiCancelAutomation();
bool UiGetTimestamps();
void UiToggleTimestamps();
void UiToolDiagnosticZip();
void UiToolOpenLogs();
void UiToolSaveSettings();
void UiToolReloadSettings();
void UiToolReconnect();
void UiToolDisconnect();
void UiToolRollbackNow();
void UiGetSettings(char *nick, int nickCap, char *host, int hostCap, int *port, char *backend, int backendCap);
void UiApplySettings(const char *nick, const char *host, int port, const char *backend);
