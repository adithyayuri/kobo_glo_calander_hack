#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <sys/stat.h>

namespace {

std::string g_path;
std::mutex g_mtx;
const off_t kMaxSize = 512 * 1024;

} // namespace

void logInit(const std::string &path) {
    std::lock_guard<std::mutex> lock(g_mtx);
    g_path = path;
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && st.st_size > kMaxSize) {
        std::string old = path + ".old";
        std::remove(old.c_str());
        std::rename(path.c_str(), old.c_str());
    }
}

void logMsg(const char *fmt, ...) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_path.empty()) return;

    struct stat st;
    if (stat(g_path.c_str(), &st) == 0 && st.st_size > kMaxSize) {
        std::string old = g_path + ".old";
        std::remove(old.c_str());
        std::rename(g_path.c_str(), old.c_str());
    }

    FILE *f = std::fopen(g_path.c_str(), "a");
    if (!f) return;

    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm);
    std::fprintf(f, "%s ", stamp);

    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fclose(f);

    // Also log to stderr so we can see worker thread output even if file has issues
    va_start(ap, fmt);
    std::fprintf(stderr, "%s ", stamp);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
