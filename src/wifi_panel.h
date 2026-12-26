#pragma once
// Wi-Fi setup: scan -> pick a network -> password -> join. All slow work runs on
// a background thread; the screen always has a Back button.
#include "app_state.h"
#include "display.h"
#include "keyboard.h"
#include "wpa.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

class WifiPanel {
public:
    enum class Stage { Closed, Scanning, List, Password, Joining, Message };
    enum class Redraw { None, Field, All };

    explicit WifiPanel(AppState &state) : state_(state) {}

    bool active() const { return stage_ != Stage::Closed; }
    Stage stage() const { return stage_; }
    void open();
    Redraw tap(int x, int y);
    Redraw tick();
    void draw(Display &d) const;

    Keyboard keyboard;

private:
    struct Job {
        std::mutex m;
        bool done = false, joined = false;
        std::string error;
        std::vector<wpa::Net> nets;
    };
    void startScan();
    void startJoin(const std::string &ssid, const std::string &password);

    AppState &state_;
    Stage stage_ = Stage::Closed;
    std::shared_ptr<Job> job_;
    bool joinJob_ = false;
    std::vector<wpa::Net> nets_;
    size_t page_ = 0;
    std::string ssid_, message_;
};
