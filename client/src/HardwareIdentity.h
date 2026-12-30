#ifndef HARDWARE_IDENTITY_H
#define HARDWARE_IDENTITY_H
#include <windows.h>
#include <bcrypt.h>
#include <fstream>
#include <string>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "advapi32.lib")

inline std::string IdentityDigest(const std::string &input) {
    BCRYPT_ALG_HANDLE algorithm = NULL;
    if(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return "";
    unsigned char digest[32];
    const NTSTATUS status = BCryptHash(algorithm, NULL, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())), static_cast<ULONG>(input.size()),
        digest, sizeof(digest));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if(status < 0) return "";
    static const char hex[] = "0123456789ABCDEF";
    std::string result;
    for(unsigned char value : digest) { result += hex[value >> 4]; result += hex[value & 15]; }
    return result;
}

inline std::string BuildHardwareIdentity(const std::string &cpu, const std::string &volume,
    const std::string &machineGuid) {
    if(volume.empty() && machineGuid.empty()) return "";
    const std::string digest = IdentityDigest("RakSAMP-v2|cpu:" + cpu + "|volume:" + volume + "|machine:" + machineGuid);
    return digest.empty() ? "" : "BURHAN2-" + digest.substr(0, 32);
}

inline std::string ScopeHardwareIdentity(const std::string &hardwareId, const char *nick) {
    if(hardwareId.empty() || !nick || !*nick) return "";
    std::string name(nick);
    for(char &ch : name) if(ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    const std::string digest = IdentityDigest(name);
    return digest.empty() ? "" : hardwareId + "-" + digest.substr(0, 16);
}

// "locked" tells a key file that exists but cannot be opened right now from a missing one.
inline std::string ReadDeviceKey(const std::string &path, bool *locked = NULL) {
    std::string key;
    std::ifstream file(path);
    if(locked) *locked = !file.is_open() && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    file >> key;
    return key.size() == 64 && key.find_first_not_of("0123456789abcdef") == std::string::npos ? key : "";
}

inline std::string CreateDeviceKey(const std::string &directory, const std::string &path) {
    unsigned char random[32];
    if(BCryptGenRandom(NULL, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return "";
    static const char hex[] = "0123456789abcdef";
    std::string key;
    for(unsigned char value : random) { key += hex[value >> 4]; key += hex[value & 15]; }
    CreateDirectoryA(directory.c_str(), NULL);
    const std::string temp = path + ".tmp";
    bool written = false;
    { std::ofstream file(temp, std::ios::trunc); file << key << '\n'; written = !file.flush().fail(); }
    if(written && MoveFileExA(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING)) return key;
    DeleteFileA(temp.c_str());
    return "";
}

// The HWID only names the device. This random secret, kept in the Windows user's
// profile and shared by every copy of the client there, proves it to the backend.
inline std::string LoadOrCreateDeviceKey(const std::string &directory) {
    const std::string path = directory + "\\device.key";
    // Clients that start together take turns, so all of them end up with the same key.
    const HANDLE turn = CreateMutexA(NULL, FALSE, "Local\\RakSAMP-device-key");
    if(!turn) return "";
    const DWORD wait = WaitForSingleObject(turn, 10000);
    if(wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) { CloseHandle(turn); return ""; }
    // A virus scanner can hold the file for a moment. Replacing a valid key would make the
    // backend treat this as a new device, so wait for it and give up rather than overwrite.
    bool locked = false;
    std::string key = ReadDeviceKey(path, &locked);
    for(int attempt = 0; locked && attempt < 20; attempt++) { Sleep(50); key = ReadDeviceKey(path, &locked); }
    if(key.empty() && !locked) key = CreateDeviceKey(directory, path);
    ReleaseMutex(turn); CloseHandle(turn);
    return key;
}
#endif
