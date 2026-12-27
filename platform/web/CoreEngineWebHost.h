#pragma once

// CoreEngineWebHost.h
// Header-only pure C++17 STL bridge exposing a 4-function extern "C" JSON ABI
// for Emscripten WebAssembly hosts (and native desktop ABI tests).
//
// Zero core/*, OS, SDL, ImGui, or Godot headers are included here.

#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <utility>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define COREENGINE_WEB_HOST_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define COREENGINE_WEB_HOST_EXPORT
#endif

extern "C" {
COREENGINE_WEB_HOST_EXPORT int coreengine_web_host_init(const char* data_dir);
COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_last_error();
COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_dispatch(const char* request_json);
COREENGINE_WEB_HOST_EXPORT void coreengine_web_host_reset();
}

namespace coreengine {
namespace web_host {
namespace detail {

inline std::string EscapeJsonString(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        const unsigned char uc = static_cast<unsigned char>(ch);
        switch (ch) {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (uc < 0x20U) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(uc));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

inline std::string MakeErrorJson(const std::string& message) {
    return std::string("{\"ok\":false,\"error\":\"") + EscapeJsonString(message) + "\"}";
}

inline void StripTrailingNewlines(std::string& value) {
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) {
        value.pop_back();
    }
}

struct HostBuffers {
    std::string lastError;
    std::string lastResponse;
    bool initialized = false;
};

template <typename InitCallable, typename ResetCallable>
inline int RunInit(HostBuffers& state,
                   const char* dataDir,
                   InitCallable&& initFn,
                   ResetCallable&& resetFn) {
    try {
        resetFn();
    } catch (...) {
    }
    state.initialized = false;
    state.lastError.clear();
    state.lastResponse.clear();

    const std::string dir = (dataDir != nullptr) ? std::string(dataDir) : std::string();
    std::string err;
    try {
        if (!initFn(dir, &err)) {
            try {
                resetFn();
            } catch (...) {
            }
            state.initialized = false;
            state.lastError = err.empty() ? std::string("Host initialization failed") : err;
            return 0;
        }
        state.initialized = true;
        state.lastError.clear();
        return 1;
    } catch (const std::exception& ex) {
        try {
            resetFn();
        } catch (...) {
        }
        state.initialized = false;
        const char* what = ex.what();
        state.lastError = (what != nullptr && what[0] != '\0')
                              ? std::string(what)
                              : std::string("std::exception during host initialization");
        return 0;
    } catch (...) {
        try {
            resetFn();
        } catch (...) {
        }
        state.initialized = false;
        state.lastError = "Unknown exception during host initialization";
        return 0;
    }
}

template <typename DispatchCallable>
inline const char* RunDispatch(HostBuffers& state,
                               const char* requestJson,
                               DispatchCallable&& dispatchFn) {
    if (!state.initialized) {
        state.lastError = "CoreEngine web host is not initialized";
        state.lastResponse = MakeErrorJson(state.lastError);
        return state.lastResponse.c_str();
    }
    if (requestJson == nullptr) {
        state.lastError = "Null request JSON passed to coreengine_web_host_dispatch";
        state.lastResponse = MakeErrorJson(state.lastError);
        return state.lastResponse.c_str();
    }
    try {
        std::string response = dispatchFn(std::string(requestJson));
        StripTrailingNewlines(response);
        state.lastResponse = std::move(response);
        return state.lastResponse.c_str();
    } catch (const std::exception& ex) {
        const char* what = ex.what();
        state.lastError = (what != nullptr && what[0] != '\0')
                              ? std::string(what)
                              : std::string("std::exception during dispatch");
        state.lastResponse = MakeErrorJson(state.lastError);
        return state.lastResponse.c_str();
    } catch (...) {
        state.lastError = "Unknown exception during dispatch";
        state.lastResponse = MakeErrorJson(state.lastError);
        return state.lastResponse.c_str();
    }
}

template <typename ResetCallable>
inline void RunReset(HostBuffers& state, ResetCallable&& resetFn) {
    try {
        resetFn();
    } catch (...) {
    }
    state.initialized = false;
    state.lastError.clear();
    state.lastResponse.clear();
}

}  // namespace detail
}  // namespace web_host
}  // namespace coreengine

// Register a standard Pattern B session class providing:
//   - Default constructor
//   - bool Initialize(const std::string& dataDir, std::string* outError)
//   - std::string HandleCommandJson(const std::string& requestLine, bool* outShouldQuit)
#define COREENGINE_REGISTER_JSON_WEB_HOST(SessionClass)                                         \
    namespace {                                                                                 \
    std::unique_ptr<SessionClass> g_coreengine_web_host_session;                                \
    ::coreengine::web_host::detail::HostBuffers g_coreengine_web_host_buffers;                  \
    }                                                                                           \
                                                                                                \
    extern "C" {                                                                                \
    COREENGINE_WEB_HOST_EXPORT int coreengine_web_host_init(const char* data_dir) {             \
        return ::coreengine::web_host::detail::RunInit(                                         \
            g_coreengine_web_host_buffers,                                                      \
            data_dir,                                                                           \
            [](const std::string& dir, std::string* outErr) -> bool {                           \
                auto candidate = std::make_unique<SessionClass>();                              \
                if (!candidate->Initialize(dir, outErr)) {                                      \
                    return false;                                                               \
                }                                                                               \
                g_coreengine_web_host_session = std::move(candidate);                           \
                return true;                                                                    \
            },                                                                                  \
            []() { g_coreengine_web_host_session.reset(); });                                   \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_last_error() {                   \
        return g_coreengine_web_host_buffers.lastError.c_str();                                 \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_dispatch(                        \
        const char* request_json) {                                                             \
        return ::coreengine::web_host::detail::RunDispatch(                                     \
            g_coreengine_web_host_buffers,                                                      \
            request_json,                                                                       \
            [](const std::string& req) -> std::string {                                         \
                bool shouldQuit = false;                                                        \
                return g_coreengine_web_host_session->HandleCommandJson(req, &shouldQuit);      \
            });                                                                                 \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT void coreengine_web_host_reset() {                               \
        ::coreengine::web_host::detail::RunReset(                                               \
            g_coreengine_web_host_buffers,                                                      \
            []() { g_coreengine_web_host_session.reset(); });                                   \
    }                                                                                           \
    }

// Register custom C++ host functions with signatures:
//   - InitFn(const std::string& dataDir, std::string* outError) -> bool
//   - DispatchFn(const std::string& requestJson) -> std::string
//   - ResetFn() -> void
#define COREENGINE_REGISTER_WEB_HOST_FUNCS(InitFn, DispatchFn, ResetFn)                         \
    namespace {                                                                                 \
    ::coreengine::web_host::detail::HostBuffers g_coreengine_web_host_buffers;                  \
    }                                                                                           \
                                                                                                \
    extern "C" {                                                                                \
    COREENGINE_WEB_HOST_EXPORT int coreengine_web_host_init(const char* data_dir) {             \
        return ::coreengine::web_host::detail::RunInit(                                         \
            g_coreengine_web_host_buffers,                                                      \
            data_dir,                                                                           \
            [](const std::string& dir, std::string* outErr) -> bool {                           \
                return (InitFn)(dir, outErr);                                                   \
            },                                                                                  \
            []() { (ResetFn)(); });                                                             \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_last_error() {                   \
        return g_coreengine_web_host_buffers.lastError.c_str();                                 \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT const char* coreengine_web_host_dispatch(                        \
        const char* request_json) {                                                             \
        return ::coreengine::web_host::detail::RunDispatch(                                     \
            g_coreengine_web_host_buffers,                                                      \
            request_json,                                                                       \
            [](const std::string& req) -> std::string { return (DispatchFn)(req); });           \
    }                                                                                           \
                                                                                                \
    COREENGINE_WEB_HOST_EXPORT void coreengine_web_host_reset() {                               \
        ::coreengine::web_host::detail::RunReset(                                               \
            g_coreengine_web_host_buffers,                                                      \
            []() { (ResetFn)(); });                                                             \
    }                                                                                           \
    }
