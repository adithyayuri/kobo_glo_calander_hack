#pragma once
// Scan and join through the running wpa_supplicant. Worker threads only.
#include <cstdlib>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace wpa {

// No shell, so any character in a password is safe.
inline std::string run(const std::vector<std::string> &args) {
    int fd[2];
    if (pipe(fd) != 0) return "";
    std::vector<char *> argv; // built before fork: no allocation in the child
    for (const auto &a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fd[1], 1);
        close(fd[0]);
        close(fd[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(fd[1]);
    std::string out;
    char buf[512];
    ssize_t n;
    while (pid > 0 && (n = read(fd[0], buf, sizeof buf)) > 0) out.append(buf, size_t(n));
    close(fd[0]);
    if (pid > 0) waitpid(pid, nullptr, 0);
    return out;
}

inline std::string cli(const std::string &ifc, std::vector<std::string> a) {
    a.insert(a.begin(), {"wpa_cli", "-p", "/var/run/wpa_supplicant", "-i", ifc});
    return run(a);
}
inline bool ok(const std::string &s) { return s.compare(0, 2, "OK") == 0; }

struct Net { std::string ssid; int signal; bool secured; };

inline std::vector<Net> scan(const std::string &ifc) {
    std::vector<Net> nets;
    for (int attempt = 0; attempt < 3 && nets.empty(); ++attempt) {
        cli(ifc, {"scan"});
        sleep(4);
        std::istringstream in(cli(ifc, {"scan_results"}));
        std::string line;
        std::getline(in, line); // header
        while (std::getline(in, line)) { // bssid freq signal flags ssid
            std::istringstream f(line);
            std::string bssid, freq, sig, flags, ssid;
            std::getline(f, bssid, '\t');
            std::getline(f, freq, '\t');
            std::getline(f, sig, '\t');
            std::getline(f, flags, '\t');
            std::getline(f, ssid);
            if (ssid.empty()) continue;
            bool dup = false;
            for (auto &n : nets)
                if (n.ssid == ssid) dup = true;
            if (!dup)
                nets.push_back({ssid, std::atoi(sig.c_str()),
                                flags.find("WPA") != std::string::npos});
        }
    }
    return nets;
}

// Empty password = open network. True once associated.
inline bool join(const std::string &ifc, const std::string &ssid, const std::string &pw) {
    std::string id = cli(ifc, {"add_network"});
    while (!id.empty() && id.back() == '\n') id.pop_back();
    if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) return false;
    bool good = ok(cli(ifc, {"set_network", id, "ssid", "\"" + ssid + "\""}));
    good = good && (pw.empty()
                        ? ok(cli(ifc, {"set_network", id, "key_mgmt", "NONE"}))
                        : ok(cli(ifc, {"set_network", id, "psk", "\"" + pw + "\""})));
    good = good && ok(cli(ifc, {"select_network", id}));
    for (int i = 0; good && i < 25; ++i) {
        sleep(1);
        std::string st = "\n" + cli(ifc, {"status"});
        if (st.find("\nwpa_state=COMPLETED") != std::string::npos &&
            st.find("\nid=" + id + "\n") != std::string::npos) {
            cli(ifc, {"enable_network", "all"});
            cli(ifc, {"save_config"});
            return true;
        }
    }
    cli(ifc, {"remove_network", id});
    cli(ifc, {"enable_network", "all"});
    cli(ifc, {"reassociate"});
    return false;
}

} // namespace wpa
