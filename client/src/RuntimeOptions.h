#ifndef RUNTIME_OPTIONS_H
#define RUNTIME_OPTIONS_H
#include <string>
#include <cstdlib>
#include <string.h>
struct RuntimeOptions {
    std::string backendUrl = "http://127.0.0.1:3001";
    std::string backendCertificate; // SHA-256 of the only accepted HTTPS certificate; empty = Windows decides
    unsigned int connectTimeoutMs = 2000, readTimeoutMs = 3000, writeTimeoutMs = 3000, totalTimeoutMs = 5000;
    unsigned int pollIntervalMs = 2000, dbSyncIntervalMs = 60000, scanPeriodMs = 900000;
    unsigned int scanSampleMs = 4000, scanTeleportMs = 3500, scanGapMs = 2000;
    unsigned int reconnectMs = 2000, operationTimeoutMs = 1800000, queueTimeoutMs = 120000, resultRetryMs = 5000;
    unsigned int warNotice1 = 10, warNotice2 = 3, warNotice3 = 1;
    size_t operationQueueLimit = 24, resultQueueLimit = 100;
    // Comma-separated player names; empty = nobody. Owners may use ?grole, ?grank and ?unlink without
    // a leader rank. Account admins may change the bot's password and e-mail with a private message.
    std::string ownerNames = "Oreyoo", accountAdmins = "Oreyoo,hakixld,cb650r";
};
inline RuntimeOptions &ClientOptions() { static RuntimeOptions options; return options; }
struct BackendAddress { std::string url, certificate; };
inline BackendAddress CurrentBackend() { return BackendAddress{ClientOptions().backendUrl, ClientOptions().backendCertificate}; }
inline bool RuntimeInteger(const char *text, unsigned int low, unsigned int high, unsigned int &out) {
    if(!text || !*text) return false;
    unsigned long long value = 0;
    for(const char *p = text; *p; ++p) {
        if(*p < '0' || *p > '9') return false;
        value = value * 10 + (*p - '0'); if(value > high) return false;
    }
    if(value < low) return false;
    out = static_cast<unsigned int>(value); return true;
}
inline bool NameListed(const std::string &list, const char *name) {
    if(!name || !*name) return false;
    for(size_t at = 0; at <= list.size();) {
        size_t end = list.find(',', at); if(end == std::string::npos) end = list.size();
        size_t first = at, last = end;
        while(first < last && list[first] == ' ') first++;
        while(last > first && list[last - 1] == ' ') last--;
        if(last > first && !_stricmp(list.substr(first, last - first).c_str(), name)) return true;
        at = end + 1;
    }
    return false;
}
// Accepts the fingerprint as openssl, Node.js and Windows print it: hex digits, with or without colons and spaces.
inline bool CertificateFingerprint(const char *text, std::string &out) {
    std::string value;
    for(const char *p = text; *p; ++p) {
        if(*p == ':' || *p == ' ') continue;
        const char ch = (*p >= 'A' && *p <= 'F') ? static_cast<char>(*p + 32) : *p;
        if(!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
        value += ch;
    }
    if(!value.empty() && value.size() != 64) return false;
    out = value; return true;
}
inline bool ValidBackendUrl(const std::string &url) {
    const size_t host = !url.compare(0, 8, "https://") ? 8 : 7;
    if((host == 7 && url.compare(0, 7, "http://") != 0) || url.size() <= host || url.size() >= 512) return false;
    if(url.find_first_of(" \t\r\n?#@") != std::string::npos || url[host] == '/' || url[host] == ':') return false;
    const size_t slash = url.find('/', host);
    return slash == std::string::npos || slash == url.size() - 1;
}
#endif
