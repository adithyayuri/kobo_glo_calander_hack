#include "wifi_panel.h"

#include "layout.h"
#include "log.h"

#include <cstdlib>
#include <thread>

namespace {
const size_t kPerPage = 6;
const Rect kBack{20, 670, 320, 70}, kRescan{352, 670, 320, 70}, kMore{684, 670, 320, 70};
Rect netRect(size_t i) { return {20, 90 + static_cast<int>(i) * 94, 984, 86}; }

std::string iface() {
    const char *i = std::getenv("INTERFACE");
    return i && *i ? i : "eth0";
}

void button(Display &d, const Rect &r, const std::string &label) {
    Keyboard::frame(d, r);
    d.text(r.x + (r.w - d.measure(label, 30, false)) / 2, r.y + (r.h - 30) / 2, label, 30,
           Display::BLACK);
}

// wifi.sh exits 20 while another copy (the watchdog) is running
int runWhenFree(AppState &s, const char *action, int timeout) {
    int rc = s.runWifi(action, timeout);
    for (int i = 0; rc == 20 && i < 30; ++i) {
        sleep(3);
        rc = s.runWifi(action, timeout);
    }
    return rc;
}
} // namespace

void WifiPanel::open() {
    // a job left running after "Back" is picked up again
    if (job_) {
        stage_ = joinJob_ ? Stage::Joining : Stage::Scanning;
    } else {
        startScan();
    }
}

void WifiPanel::startScan() {
    stage_ = Stage::Scanning;
    joinJob_ = false;
    auto job = job_ = std::make_shared<Job>();
    AppState *state = &state_;
    std::thread([job, state]() {
        std::string error;
        std::vector<wpa::Net> nets;
        try {
            const int rc = runWhenFree(*state, "prepare", 60);
            if (rc != 0)
                error = "Wi-Fi did not start (code " + std::to_string(rc) + ")";
            else
                nets = wpa::scan(iface());
            if (rc == 0 && nets.empty()) error = "No networks found";
        } catch (const std::exception &e) {
            error = e.what();
        }
        logMsg("wifi scan: %zu networks, %s", nets.size(), error.c_str());
        std::lock_guard<std::mutex> lock(job->m);
        job->nets = nets;
        job->error = error;
        job->done = true;
    }).detach();
}

void WifiPanel::startJoin(const std::string &ssid, const std::string &password) {
    stage_ = Stage::Joining;
    joinJob_ = true;
    auto job = job_ = std::make_shared<Job>();
    AppState *state = &state_;
    std::thread([job, state, ssid, password]() {
        std::string error;
        bool joined = false;
        try {
            if (!wpa::join(iface(), ssid, password)) {
                error = "Could not join. Check the password.";
            } else {
                joined = true;
                // so it reconnects after a reboot (wifi.sh reads config.yaml)
                if (!password.empty()) state->wifiSaveConfig(ssid, password);
                const int rc = runWhenFree(*state, "renew", 90);
                if (rc != 0) error = "Joined, but no IP address (code " + std::to_string(rc) + ")";
            }
        } catch (const std::exception &e) {
            error = e.what();
        }
        logMsg("wifi join: joined=%d %s", joined ? 1 : 0, error.c_str());
        std::lock_guard<std::mutex> lock(job->m);
        job->joined = joined;
        job->error = error;
        job->done = true;
    }).detach();
}

WifiPanel::Redraw WifiPanel::tick() {
    if (!job_) return Redraw::None;
    std::shared_ptr<Job> job = job_;
    std::lock_guard<std::mutex> lock(job->m);
    if (!job->done) return Redraw::None;
    job_.reset();
    const bool shown = active();
    if (joinJob_ && job->error.empty()) state_.requestRefresh();
    if (!shown) return Redraw::None;
    if (!job->error.empty()) {
        message_ = job->error;
        stage_ = Stage::Message;
    } else if (joinJob_) {
        stage_ = Stage::Closed;
    } else {
        nets_ = job->nets;
        page_ = 0;
        stage_ = Stage::List;
    }
    return Redraw::All;
}

void WifiPanel::draw(Display &d) const {
    if (stage_ == Stage::Password) {
        keyboard.draw(d);
        return;
    }
    d.fillRect(0, 0, layout::W, layout::H, Display::WHITE);
    d.text(20, 24, "Wi-Fi setup", 36, Display::BLACK, true);
    if (stage_ == Stage::Scanning) {
        d.text(20, 140, "Looking for networks...", 30, Display::BLACK);
    } else if (stage_ == Stage::Joining) {
        d.text(20, 140, "Joining " + ssid_ + "...", 30, Display::BLACK);
    } else if (stage_ == Stage::Message) {
        d.text(20, 140, message_, 30, Display::BLACK);
    } else if (stage_ == Stage::List) {
        for (size_t i = 0; i < kPerPage && page_ * kPerPage + i < nets_.size(); ++i) {
            const auto &n = nets_[page_ * kPerPage + i];
            const Rect r = netRect(i);
            Keyboard::frame(d, r);
            d.text(r.x + 20, r.y + 28, n.ssid, 30, Display::BLACK);
            d.text(r.x + r.w - 200, r.y + 30, n.secured ? "password" : "open", 24, Display::GRAY);
        }
        if (nets_.size() > kPerPage) button(d, kMore, "More");
    }
    button(d, kBack, "Back");
    if (stage_ == Stage::List || stage_ == Stage::Message) button(d, kRescan, "Scan again");
}

WifiPanel::Redraw WifiPanel::tap(int x, int y) {
    if (stage_ == Stage::Password) {
        switch (keyboard.tap(x, y)) {
        case Keyboard::Result::Field: return Redraw::Field;
        case Keyboard::Result::All: return Redraw::All;
        case Keyboard::Result::Submit: startJoin(ssid_, keyboard.text); return Redraw::All;
        case Keyboard::Result::Cancel: stage_ = Stage::List; return Redraw::All;
        case Keyboard::Result::None: return Redraw::None;
        }
    }
    if (kBack.contains(x, y)) {
        stage_ = Stage::Closed;
        return Redraw::All;
    }
    if ((stage_ == Stage::List || stage_ == Stage::Message) && kRescan.contains(x, y)) {
        startScan();
        return Redraw::All;
    }
    if (stage_ != Stage::List) return Redraw::None;
    if (nets_.size() > kPerPage && kMore.contains(x, y)) {
        page_ = (page_ + 1) % ((nets_.size() + kPerPage - 1) / kPerPage);
        return Redraw::All;
    }
    for (size_t i = 0; i < kPerPage && page_ * kPerPage + i < nets_.size(); ++i) {
        if (!netRect(i).contains(x, y)) continue;
        const auto &n = nets_[page_ * kPerPage + i];
        ssid_ = n.ssid;
        if (!n.secured) {
            startJoin(ssid_, "");
        } else {
            keyboard = Keyboard();
            keyboard.title = "Password for " + ssid_;
            keyboard.secret = true;
            keyboard.min_len = 8;
            keyboard.max_len = 63;
            stage_ = Stage::Password;
        }
        return Redraw::All;
    }
    return Redraw::None;
}
