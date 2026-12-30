#ifndef SUPERVISION_H
#define SUPERVISION_H
#include <windows.h>
#include <atomic>
// Exit codes read by client/Watch-RakSAMPClient.ps1. Closing the window ends with 0 and is final.
enum { EXIT_TRY_AGAIN = 2, EXIT_NEEDS_USER = 3, EXIT_NOT_RESPONDING = 4 };

// Set by the watch script: nobody is there to click a message box away.
inline bool Supervised() {
    static const bool supervised = [] { char value[8] = {}; return GetEnvironmentVariableA("RAKSAMP_SUPERVISED", value, sizeof(value)) == 1 && value[0] == '1'; }();
    return supervised;
}
inline void StopClient(const char *message, const char *title, int exitCode) {
    if(!Supervised()) MessageBoxA(NULL, message, title, MB_OK | MB_ICONERROR);
    ExitProcess(exitCode);
}

inline std::atomic<unsigned long> &MainLoopTurns() { static std::atomic<unsigned long> turns(0); return turns; }
// Twelve checks in a row without a finished main loop turn: two minutes, not counting time the computer sleeps.
inline DWORD WINAPI WatchMainLoop(LPVOID checkMs) {
    unsigned long last = MainLoopTurns();
    for(int still = 0; still < 12;) {
        Sleep((DWORD)(UINT_PTR)checkMs);
        const unsigned long now = MainLoopTurns();
        still = now == last ? still + 1 : 0;
        last = now;
    }
    RaiseException(EXIT_NOT_RESPONDING, EXCEPTION_NONCONTINUABLE, 0, NULL); // the crash handler writes the dump
    return 0;
}
#endif
