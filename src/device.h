#ifndef DEVICE_H
#define DEVICE_H

#include <cstdint>
#include <string>

// Hardware bits that need ioctls (spec section 1).

// Frontlight level 0..100. Returns false when /dev/ntx_io is unavailable
// (e.g. on the host).
bool setFrontlight(int level);
bool getFrontlight(int &level);

// Wi-Fi power switch, /dev/ntx_io ioctl 208.
bool setWifiPower(int on);

std::string kernelVersion();
std::string glibcVersion();
int64_t uptimeSeconds();

#endif // DEVICE_H
