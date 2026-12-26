#include "device.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <gnu/libc-version.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef NTX_IO_FRONTLIGHT
#define NTX_IO_FRONTLIGHT 241
#endif
#ifndef NTX_IO_WIFI_POWER
#define NTX_IO_WIFI_POWER 208
#endif

bool setFrontlight(int level) {
    if (level < 0) level = 0;
    if (level > 100) level = 100;
    int fd = open("/dev/ntx_io", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    // The level is passed directly, not as a pointer (spec section 1).
    int rc = ioctl(fd, NTX_IO_FRONTLIGHT, level);
    close(fd);
    return rc == 0;
}

bool getFrontlight(int &level) {
    int fd = open("/dev/ntx_io", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    int value = 0;
    int rc = ioctl(fd, NTX_IO_FRONTLIGHT, &value);
    close(fd);
    if (rc != 0) return false;
    level = value;
    return true;
}

bool setWifiPower(int on) {
    int fd = open("/dev/ntx_io", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    int rc = ioctl(fd, NTX_IO_WIFI_POWER, on ? 1 : 0);
    close(fd);
    return rc == 0;
}

std::string kernelVersion() {
    FILE *f = std::fopen("/proc/sys/kernel/osrelease", "r");
    if (!f) return "unknown";
    char buf[128] = {0};
    if (!std::fgets(buf, sizeof(buf), f)) {
        std::fclose(f);
        return "unknown";
    }
    std::fclose(f);
    size_t n = std::strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
    return buf;
}

std::string glibcVersion() {
    return std::string(::gnu_get_libc_version());
}

int64_t uptimeSeconds() {
    FILE *f = std::fopen("/proc/uptime", "r");
    if (!f) return 0;
    double up = 0.0;
    if (std::fscanf(f, "%lf", &up) != 1) up = 0.0;
    std::fclose(f);
    return static_cast<int64_t>(up);
}
