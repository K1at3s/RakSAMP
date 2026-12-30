/*
	Updated to 0.3.7 by P3ti
*/

// Child Window/Control IDs (kept for the native SA-MP dialog code in netrpc.cpp)
#define IDC_LBLINFO             100
#define IDC_LSTCUSTOM           101
#define IDC_INPUTBOX			102

extern HWND hwnd, texthwnd, loghwnd, inputhwnd;
extern HINSTANCE g_hInst;

void SetUpWindow(HINSTANCE hInstance);

// ImGui front-end (ui_imgui.cpp, compiled with default struct alignment)
void UiStart(HINSTANCE hInstance);
void UiLogPush(const char *utf8Line);
void UiSetStatus(const char *utf8Text);
const char *UiWindowTitle();

// Implemented in window.cpp (compiled with the app's /Zp1). No structs cross
// this boundary, so the two alignment settings cannot disagree.
// Called by the main loop: runs queued UI actions and publishes the UI snapshot.
void UiGamePump();

// Safe to call from the UI thread; everything that touches bot state is queued.
bool UiLogStyle(const char *line, unsigned *fgRGB, unsigned *bgRGB, bool *hasBg);
bool UiTurkish();
int  UiTeleportCount();
bool UiTeleportName(int index, char *out, int cap, int *settingsId);
void UiUseTeleport(int settingsId);
void UiRunCommand(const char *command);
int  UiAutomationInfo(char *out, int cap); // 0=idle,1=active,2=waiting,3=error
bool UiWarInfo(char *title, int cap, int *remaining); // true while a war runs; seconds left, -1 = unknown
void UiWatchLists(bool zones, bool members);          // lists are collected only while their window is open
int  UiZoneCount();
bool UiZone(int index, int *id, char *owner, int cap, bool *ours, bool *flashing);
bool UiZoneArea(int index, float *minX, float *minY, float *maxX, float *maxY); // world coordinates
bool UiBotPosition(float *x, float *y); // false until the bot has spawned
int  UiMemberCount(bool *collecting);
void UiCollectMembers(); // same as /gmembers on Discord: also updates the sheet
bool UiMember(int index, int column, char *out, int cap, bool *online); // name, rank, VIP, account, last active
void UiCancelAutomation();
bool UiGetTimestamps();
void UiToggleTimestamps();
void UiToolDiagnosticZip();
void UiToolOpenLogs();
void UiToolSaveSettings();
void UiToolReloadSettings();
void UiToolReconnect();
void UiToolDisconnect();
bool UiToolRollbackNow(); // true: the script is waiting for this process to exit
void UiShutdownClient();  // disconnects on the main thread, waits at most 1.5 s
void UiGetSettings(char *nick, int nickCap, char *host, int hostCap, int *port, char *backend, int backendCap);
void UiApplySettings(const char *nick, const char *host, int port, const char *backend);
