#ifndef BACKEND_REQUEST_H
#define BACKEND_REQUEST_H
#include "httplib.h"
#include "RuntimeOptions.h"
#include <atomic>
#include <winhttp.h>
#include <wincrypt.h>
#include <memory>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")

typedef std::shared_ptr<httplib::Response> BackendResponse;

// https:// goes through WinHTTP, so Windows checks the certificate and no TLS library is shipped.
namespace backend_tls {
struct Exchange {
    HANDLE step = CreateEventA(NULL, FALSE, FALSE, NULL), closed = CreateEventA(NULL, TRUE, FALSE, NULL);
    std::string pin;                       // lower-case SHA-256 of the only accepted certificate, or empty
    std::atomic<bool> failed{false}, closing{false};
    std::atomic<const char *> error{nullptr};
    std::atomic<DWORD> received{0};
    std::string body, headers;             // must outlive the request
    char chunk[16384];
    ~Exchange() { CloseHandle(step); CloseHandle(closed); }
};

inline bool CertificateMatches(HINTERNET request, const std::string &pin) {
    PCCERT_CONTEXT certificate = NULL; DWORD size = sizeof(certificate);
    if(!WinHttpQueryOption(request, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &certificate, &size) || !certificate) return false;
    BYTE hash[32]; DWORD length = sizeof(hash);
    const bool hashed = CryptHashCertificate(0, CALG_SHA_256, 0, certificate->pbCertEncoded, certificate->cbCertEncoded, hash, &length) && length == 32;
    CertFreeCertificateContext(certificate);
    if(!hashed) return false;
    static const char hex[] = "0123456789abcdef"; std::string text;
    for(BYTE byte : hash) { text += hex[byte >> 4]; text += hex[byte & 15]; }
    return text == pin;
}

inline void CALLBACK OnStatus(HINTERNET handle, DWORD_PTR context, DWORD status, LPVOID, DWORD length) {
    Exchange *exchange = reinterpret_cast<Exchange *>(context);
    if(!exchange) return;
    switch(status) {
    case WINHTTP_CALLBACK_STATUS_SENDING_REQUEST:
        // The TLS handshake is done and nothing of the request has left yet: the last moment to
        // refuse a wrong certificate before the device key or the session token is sent.
        if(!exchange->pin.empty() && !CertificateMatches(handle, exchange->pin)) {
            exchange->error = "the backend certificate does not match backend_certificate";
            exchange->failed = true;
            if(!exchange->closing.exchange(true)) WinHttpCloseHandle(handle);
            SetEvent(exchange->step);
        }
        break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE: exchange->error = "Windows does not trust the backend certificate"; break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: exchange->received = length; SetEvent(exchange->step); break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: SetEvent(exchange->step); break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: exchange->failed = true; SetEvent(exchange->step); break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(exchange->closed); break;
    }
}

// Kept open: WinHTTP reuses its connections. A connection opened for a pinned certificate was not checked
// by Windows, so requests without a pin must never share it.
inline HINTERNET Session(bool pinned) {
    static const auto open = [] {
        HINTERNET handle = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
        if(!handle) return handle;
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000 /* TLS 1.3 */;
        if(!WinHttpSetOption(handle, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2; // before Windows 11 / Server 2022
            WinHttpSetOption(handle, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        }
        return handle;
    };
    static const HINTERNET checkedByWindows = open(), checkedByPin = open();
    return pinned ? checkedByPin : checkedByWindows;
}

inline std::wstring Wide(const std::string &text) { return std::wstring(text.begin(), text.end()); } // URLs and tokens are ASCII

inline BackendResponse Send(const BackendAddress &address, const std::string &method, const std::string &path, const std::string &body, const std::string &token, std::string *error) {
    const RuntimeOptions &options = ClientOptions();
    const std::string &base = address.url;
    std::string host = base.substr(8); unsigned int port = INTERNET_DEFAULT_HTTPS_PORT;
    if(!host.empty() && host.back() == '/') host.pop_back();
    const size_t colon = host.rfind(':');
    if(colon != std::string::npos && host.find(']', colon) == std::string::npos) {
        if(!RuntimeInteger(host.c_str() + colon + 1, 1, 65535, port)) return nullptr;
        host.resize(colon);
    }
    const HINTERNET session = Session(!address.certificate.empty());
    if(!session) return nullptr;
    const DWORD start = GetTickCount();
    HINTERNET connection = WinHttpConnect(session, Wide(host).c_str(), (INTERNET_PORT)port, 0);
    if(!connection) return nullptr;
    HINTERNET request = WinHttpOpenRequest(connection, Wide(method).c_str(), Wide(path).c_str(), NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY);
    if(!request) { WinHttpCloseHandle(connection); return nullptr; }

    std::unique_ptr<Exchange> exchange(new Exchange);
    exchange->pin = address.certificate; exchange->body = body;
    exchange->headers = method == "GET" ? "" : "Content-Type: application/json\r\n";
    if(!token.empty()) exchange->headers += "Authorization: Bearer " + token + "\r\n";
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(exchange.get());
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD ignored = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
    BackendResponse response;
    const auto wait = [&] { // one deadline for the whole exchange
        const DWORD spent = GetTickCount() - start;
        return spent < options.totalTimeoutMs && WaitForSingleObject(exchange->step, options.totalTimeoutMs - spent) == WAIT_OBJECT_0 && !exchange->failed;
    };
    const std::wstring headers = Wide(exchange->headers);
    bool ok = WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) != FALSE;
    const bool watched = ok && WinHttpSetStatusCallback(request, OnStatus, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
    ok = watched && WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)) &&
        // The certificate is compared with the pin instead, so its issuer, name and dates do not matter.
        (exchange->pin.empty() || WinHttpSetOption(request, WINHTTP_OPTION_SECURITY_FLAGS, &ignored, sizeof(ignored))) &&
        WinHttpSetTimeouts(request, options.connectTimeoutMs, options.connectTimeoutMs, options.writeTimeoutMs, options.readTimeoutMs) &&
        WinHttpSendRequest(request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), (DWORD)-1L,
            exchange->body.empty() ? WINHTTP_NO_REQUEST_DATA : &exchange->body[0], (DWORD)exchange->body.size(), (DWORD)exchange->body.size(), context) && wait() &&
        WinHttpReceiveResponse(request, NULL) && wait();
    if(ok) {
        response = std::make_shared<httplib::Response>();
        DWORD status = 0, size = sizeof(status);
        ok = WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) != FALSE;
        response->status = (int)status;
        while(ok) {
            ok = WinHttpReadData(request, exchange->chunk, sizeof(exchange->chunk), NULL) && wait();
            if(!ok || !exchange->received) break;
            response->body.append(exchange->chunk, exchange->received);
            ok = response->body.size() <= 32 * 1024 * 1024;
        }
        // WinHTTP reports a connection cut in the middle of the body as its end.
        DWORD expected = 0; size = sizeof(expected);
        if(ok && WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &expected, &size, WINHTTP_NO_HEADER_INDEX))
            ok = response->body.size() == expected;
    }
    if(error && !ok && exchange->error) *error = exchange->error.load();
    if(!exchange->closing.exchange(true)) WinHttpCloseHandle(request);
    // WinHTTP may still write into the exchange until it reports the closed handle.
    if(watched && WaitForSingleObject(exchange->closed, 10000) != WAIT_OBJECT_0) exchange.release();
    WinHttpCloseHandle(connection);
    return ok ? response : nullptr;
}
}

// Null when the backend did not answer; blocks for at most the configured total timeout.
// error is only written when the certificate was the reason.
inline BackendResponse SendBackendRequest(const BackendAddress &address, const std::string &method, const std::string &path, const std::string &body, const std::string &token, std::string *error = nullptr) {
    if(!address.url.compare(0, 8, "https://")) return backend_tls::Send(address, method, path, body, token, error);
    const RuntimeOptions &options = ClientOptions();
    httplib::Client client(address.url);
    client.set_connection_timeout(options.connectTimeoutMs / 1000, (options.connectTimeoutMs % 1000) * 1000);
    client.set_read_timeout(options.readTimeoutMs / 1000, (options.readTimeoutMs % 1000) * 1000);
    client.set_write_timeout(options.writeTimeoutMs / 1000, (options.writeTimeoutMs % 1000) * 1000);
    client.set_max_timeout(options.totalTimeoutMs);
    if(!token.empty()) client.set_bearer_token_auth(token);
    auto result = method == "GET" ? client.Get(path.c_str()) : client.Post(path.c_str(), body, "application/json");
    return result ? std::make_shared<httplib::Response>(*result) : nullptr;
}
#endif
