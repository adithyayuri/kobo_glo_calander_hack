// Host-only stubs: lets the native build run --render and --check-config
// without FBInk, ioctls or network access. Not used by the device build.

#include "device.h"
#include "http.h"
#include "input.h"

#include <cstdio>
#include <ctime>
#include <string>

#include <gnu/libc-version.h>
#include <unistd.h>

// --- device ---------------------------------------------------------------

bool setFrontlight(int) { return false; }
bool getFrontlight(int &) { return false; }
bool setWifiPower(int) { return false; }

std::string kernelVersion() { return "host (no /proc/sys/kernel/osrelease)"; }
std::string glibcVersion() { return gnu_get_libc_version(); }

int64_t uptimeSeconds() {
    FILE *f = std::fopen("/proc/uptime", "r");
    if (!f) return 0;
    double up = 0.0;
    if (std::fscanf(f, "%lf", &up) != 1) up = 0.0;
    std::fclose(f);
    return static_cast<int64_t>(up);
}

// --- HTTP -----------------------------------------------------------------

HttpClient::HttpClient() {}
HttpClient::~HttpClient() {}

HttpResponse HttpClient::request(const std::string &, const std::string &,
                                 const std::string &,
                                 const std::vector<HttpHeader> &) {
    HttpResponse resp;
    resp.error = "network disabled in host build";
    return resp;
}

std::string HttpClient::resolveUrl(const std::string &base,
                                   const std::string &href) {
    if (href.empty()) return base;
    if (href.compare(0, 8, "https://") == 0) return href;
    size_t schemeEnd = base.find("://");
    if (schemeEnd == std::string::npos) return href;
    size_t hostStart = schemeEnd + 3;
    size_t pathStart = base.find('/', hostStart);
    std::string origin =
        (pathStart == std::string::npos) ? base : base.substr(0, pathStart);
    if (href[0] == '/') return origin + href;
    return origin + "/" + href;
}

// --- input ----------------------------------------------------------------

Input::~Input() {}
bool Input::open(const FBInkState &) { return false; }
void Input::close() {}
InputEvent Input::poll(int) { return InputEvent(); }
