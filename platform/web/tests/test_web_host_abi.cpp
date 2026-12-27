#include "platform/web/CoreEngineWebHost.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int g_live_sessions = 0;
int g_destroyed_sessions = 0;
#ifdef COREENGINE_TEST_FUNCS_MACRO
int g_reset_calls = 0;
#endif
std::string g_last_data_dir;

bool g_fail_init = false;
bool g_throw_std_on_init = false;
bool g_throw_unknown_on_init = false;
bool g_throw_std_on_dispatch = false;
bool g_throw_unknown_on_dispatch = false;
bool g_append_crlf_on_dispatch = false;
bool g_set_should_quit_on_dispatch = false;

void ResetTestFlags() {
    g_fail_init = false;
    g_throw_std_on_init = false;
    g_throw_unknown_on_init = false;
    g_throw_std_on_dispatch = false;
    g_throw_unknown_on_dispatch = false;
    g_append_crlf_on_dispatch = false;
    g_set_should_quit_on_dispatch = false;
}

std::string RunFakeDispatch(const std::string& requestLine) {
    if (g_throw_std_on_dispatch) {
        throw std::runtime_error("bad \"quote\" \\ slash\nline2\t\x01" "end");
    }
    if (g_throw_unknown_on_dispatch) {
        throw 42;
    }
    std::string out = "{\"ok\":true,\"echo\":" + requestLine + "}";
    if (g_append_crlf_on_dispatch) {
        out += "\r\n\n";
    }
    return out;
}

#ifndef COREENGINE_TEST_FUNCS_MACRO

class FakeSession {
public:
    FakeSession() { ++g_live_sessions; }
    ~FakeSession() {
        --g_live_sessions;
        ++g_destroyed_sessions;
    }

    bool Initialize(const std::string& dataDir, std::string* outError) {
        g_last_data_dir = dataDir;
        if (g_throw_std_on_init) {
            throw std::runtime_error("init boom \"quoted\"");
        }
        if (g_throw_unknown_on_init) {
            throw 99;
        }
        if (g_fail_init) {
            if (outError != nullptr) {
                *outError = "missing manifest in " + dataDir;
            }
            return false;
        }
        return true;
    }

    std::string HandleCommandJson(const std::string& requestLine, bool* outShouldQuit) {
        if (outShouldQuit != nullptr) {
            *outShouldQuit = g_set_should_quit_on_dispatch;
        }
        return RunFakeDispatch(requestLine);
    }
};

COREENGINE_REGISTER_JSON_WEB_HOST(FakeSession)

#else

bool g_func_session_active = false;

bool FakeInitFn(const std::string& dataDir, std::string* outError) {
    g_last_data_dir = dataDir;
    if (g_throw_std_on_init) {
        throw std::runtime_error("init boom \"quoted\"");
    }
    if (g_throw_unknown_on_init) {
        throw 99;
    }
    if (g_fail_init) {
        if (outError != nullptr) {
            *outError = "missing manifest in " + dataDir;
        }
        return false;
    }
    g_func_session_active = true;
    ++g_live_sessions;
    return true;
}

std::string FakeDispatchFn(const std::string& requestLine) {
    return RunFakeDispatch(requestLine);
}

void FakeResetFn() {
    ++g_reset_calls;
    if (g_func_session_active) {
        g_func_session_active = false;
        --g_live_sessions;
        ++g_destroyed_sessions;
    }
}

COREENGINE_REGISTER_WEB_HOST_FUNCS(FakeInitFn, FakeDispatchFn, FakeResetFn)

#endif

void CheckHelperEscaping() {
    const std::string raw = std::string("a\"b\\c\bd\fe\nf\rg\th") + std::string(1, '\x01') + std::string(1, '\x1f');
    const std::string escaped = coreengine::web_host::detail::EscapeJsonString(raw);
    assert(escaped == "a\\\"b\\\\c\\bd\\fe\\nf\\rg\\th\\u0001\\u001f");
    const std::string errJson = coreengine::web_host::detail::MakeErrorJson("line1\n\"line2\"");
    assert(errJson == "{\"ok\":false,\"error\":\"line1\\n\\\"line2\\\"\"}");
    assert(errJson.find('\n') == std::string::npos);
    assert(errJson.find('\r') == std::string::npos);
}

void CheckUninitializedDispatch() {
    const char* err0 = coreengine_web_host_last_error();
    assert(err0 != nullptr);
    assert(std::string(err0).empty());

    const char* resp = coreengine_web_host_dispatch("{\"cmd\":\"ping\"}");
    assert(resp != nullptr);
    const std::string respStr(resp);
    assert(respStr.rfind("{\"ok\":false,\"error\":\"", 0) == 0);
    assert(respStr.find('\n') == std::string::npos);
    assert(std::string(coreengine_web_host_last_error()).size() > 0);
}

void CheckInitFailuresAndNull() {
    ResetTestFlags();
    g_fail_init = true;
    assert(coreengine_web_host_init("/bad/dir") == 0);
    assert(g_live_sessions == 0);
    assert(std::string(coreengine_web_host_last_error()) == "missing manifest in /bad/dir");
    const std::string afterFail(coreengine_web_host_dispatch("{\"cmd\":\"ping\"}"));
    assert(afterFail.rfind("{\"ok\":false,\"error\":\"", 0) == 0);

    ResetTestFlags();
    g_throw_std_on_init = true;
    assert(coreengine_web_host_init("/throw/std") == 0);
    assert(g_live_sessions == 0);
    assert(std::string(coreengine_web_host_last_error()) == "init boom \"quoted\"");

    ResetTestFlags();
    g_throw_unknown_on_init = true;
    assert(coreengine_web_host_init("/throw/unknown") == 0);
    assert(g_live_sessions == 0);
    assert(!std::string(coreengine_web_host_last_error()).empty());

    // Null data_dir must not dereference nullptr
    ResetTestFlags();
    assert(coreengine_web_host_init(nullptr) == 1);
    assert(g_last_data_dir.empty());
    assert(g_live_sessions == 1);
    assert(std::string(coreengine_web_host_last_error()).empty());
}

void CheckDispatchAndExceptions() {
    ResetTestFlags();
    assert(coreengine_web_host_init("/data") == 1);
    assert(g_last_data_dir == "/data");
    assert(g_live_sessions == 1);
    assert(std::string(coreengine_web_host_last_error()).empty());

    // Valid dispatch with trailing CRLF stripped
    g_append_crlf_on_dispatch = true;
    g_set_should_quit_on_dispatch = true;
    const char* okResp = coreengine_web_host_dispatch("{\"cmd\":\"status\"}");
    assert(okResp != nullptr);
    const std::string okStr(okResp);
    assert(okStr == "{\"ok\":true,\"echo\":{\"cmd\":\"status\"}}");
    assert(okStr.find('\n') == std::string::npos);
    assert(okStr.find('\r') == std::string::npos);

    // Null request_json returns valid JSON error without crashing
    ResetTestFlags();
    const char* nullResp = coreengine_web_host_dispatch(nullptr);
    assert(nullResp != nullptr);
    const std::string nullStr(nullResp);
    assert(nullStr.rfind("{\"ok\":false,\"error\":\"", 0) == 0);
    assert(!std::string(coreengine_web_host_last_error()).empty());

    // std::exception with quotes/backslashes/newlines/tabs/control chars
    ResetTestFlags();
    g_throw_std_on_dispatch = true;
    const char* stdExResp = coreengine_web_host_dispatch("{\"cmd\":\"boom\"}");
    assert(stdExResp != nullptr);
    const std::string stdExStr(stdExResp);
    assert(stdExStr == "{\"ok\":false,\"error\":\"bad \\\"quote\\\" \\\\ slash\\nline2\\t\\u0001end\"}");
    assert(stdExStr.find('\n') == std::string::npos);
    assert(stdExStr.find('\r') == std::string::npos);

    // Non-std::exception
    ResetTestFlags();
    g_throw_unknown_on_dispatch = true;
    const char* unkExResp = coreengine_web_host_dispatch("{\"cmd\":\"boom2\"}");
    assert(unkExResp != nullptr);
    const std::string unkExStr(unkExResp);
    assert(unkExStr.rfind("{\"ok\":false,\"error\":\"", 0) == 0);
    assert(unkExStr.find('\n') == std::string::npos);
}

void CheckReinitAndReset() {
    ResetTestFlags();
    const int destroyedBefore = g_destroyed_sessions;
    assert(coreengine_web_host_init("/data2") == 1);
    assert(g_live_sessions == 1);
    assert(g_destroyed_sessions == destroyedBefore + 1);
    assert(g_last_data_dir == "/data2");

    // Reset destroys session, clears last_error, rejects subsequent dispatch, and is idempotent
    coreengine_web_host_reset();
    assert(g_live_sessions == 0);
    assert(g_destroyed_sessions == destroyedBefore + 2);
    assert(std::string(coreengine_web_host_last_error()).empty());

    // Repeated reset is safe and idempotent
    coreengine_web_host_reset();
    assert(g_live_sessions == 0);
    assert(std::string(coreengine_web_host_last_error()).empty());

    // Dispatch after reset is rejected
    const std::string afterReset(coreengine_web_host_dispatch("{\"cmd\":\"ping\"}"));
    assert(afterReset.rfind("{\"ok\":false,\"error\":\"", 0) == 0);
    assert(!std::string(coreengine_web_host_last_error()).empty());
}

}  // namespace

int main() {
    CheckHelperEscaping();
    CheckUninitializedDispatch();
    CheckInitFailuresAndNull();
    CheckDispatchAndExceptions();
    CheckReinitAndReset();

#ifdef COREENGINE_TEST_FUNCS_MACRO
    assert(g_reset_calls > 0);
    std::cout << "OK: CoreEngineWebHost COREENGINE_REGISTER_WEB_HOST_FUNCS ABI tests passed\n";
#else
    std::cout << "OK: CoreEngineWebHost COREENGINE_REGISTER_JSON_WEB_HOST ABI tests passed\n";
#endif
    return 0;
}
