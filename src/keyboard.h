#pragma once
// On-screen keyboard. One key table drives BOTH drawing and hit testing.
#include "display.h"
#include "layout.h"

#include <string>
#include <vector>

struct Key {
    enum Act { Char, Shift, Symbols, Delete, Space, Ok, Cancel };
    Rect cell;
    Act act;
    char ch;
    std::string label;
};

class Keyboard {
public:
    enum class Result { None, Field, All, Submit, Cancel };
    std::string title, text;
    bool shift = false, symbols = false;
    bool secret = false; // mask the text (passwords)
    size_t min_len = 1, max_len = 100;

    static Rect fieldRect() { return {12, 92, 1000, 90}; }

    std::vector<Key> keys() const {
        std::vector<Key> out;
        auto add = [&](int row, int &x, int w, Key::Act a, char c, const std::string &l) {
            out.push_back({{x, 216 + row * 106, w, 106}, a, c, l});
            x += w;
        };
        auto chars = [&](int row, int &x, const char *s) {
            for (; *s; ++s) {
                char c = *s;
                if (shift && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
                add(row, x, 100, Key::Char, c, std::string(1, c));
            }
        };
        int x = 12; chars(0, x, symbols ? "!@#$%^&*()" : "1234567890");
        x = 12;     chars(1, x, symbols ? "-_=+[]{}\\|" : "qwertyuiop");
        x = symbols ? 12 : 62;
        chars(2, x, symbols ? ";:'\",.<>/?" : "asdfghjkl");
        x = 12;
        if (symbols) {
            chars(3, x, "`~");
            x = 862;
        } else {
            add(3, x, 150, Key::Shift, 0, shift ? "SHIFT" : "Shift");
            chars(3, x, "zxcvbnm");
        }
        add(3, x, 150, Key::Delete, 0, "Delete");
        x = 12;
        add(4, x, 200, Key::Cancel, 0, "Cancel");
        add(4, x, 150, Key::Symbols, 0, symbols ? "abc" : "#+=");
        add(4, x, 450, Key::Space, ' ', "space");
        add(4, x, 200, Key::Ok, 0, "OK");
        return out;
    }

    Result tap(int x, int y) {
        for (const Key &k : keys()) {
            if (!k.cell.contains(x, y)) continue;
            switch (k.act) {
            case Key::Char:
            case Key::Space:
                if (text.size() >= max_len) return Result::None;
                text += k.ch;
                if (shift) { shift = false; return Result::All; }
                return Result::Field;
            case Key::Delete:
                if (text.empty()) return Result::None;
                text.pop_back();
                return Result::Field;
            case Key::Shift:   shift = !shift; return Result::All;
            case Key::Symbols: symbols = !symbols; shift = false; return Result::All;
            case Key::Ok:      return text.size() >= min_len ? Result::Submit : Result::None;
            case Key::Cancel:  return Result::Cancel;
            }
        }
        return Result::None;
    }

    static void frame(Display &d, const Rect &r) {
        d.fillRect(r.x, r.y, r.w, 2, Display::BLACK);
        d.fillRect(r.x, r.y + r.h - 2, r.w, 2, Display::BLACK);
        d.fillRect(r.x, r.y, 2, r.h, Display::BLACK);
        d.fillRect(r.x + r.w - 2, r.y, 2, r.h, Display::BLACK);
    }

    void drawField(Display &d) const {
        const Rect f = fieldRect();
        d.fillRect(f.x, f.y, f.w, f.h, Display::WHITE);
        frame(d, f);
        std::string shown = (secret ? std::string(text.size(), '*') : text) + "_";
        while (shown.size() > 1 && d.measure(shown, 34, false) > f.w - 32)
            shown.erase(0, 1); // keep the end visible
        d.text(f.x + 16, f.y + (f.h - 34) / 2, shown, 34, Display::BLACK);
    }

    void draw(Display &d) const {
        d.fillRect(0, 0, layout::W, layout::H, Display::WHITE);
        d.text(20, 24, title, 32, Display::BLACK, true);
        drawField(d);
        for (const Key &k : keys()) {
            const Rect r{k.cell.x + 4, k.cell.y + 4, k.cell.w - 8, k.cell.h - 8};
            const bool dark = k.act == Key::Ok || (k.act == Key::Shift && shift);
            d.fillRect(r.x, r.y, r.w, r.h, dark ? Display::BLACK : Display::WHITE);
            frame(d, r);
            const int px = k.act == Key::Char ? 40 : 28;
            const int tw = d.measure(k.label, px, false);
            d.text(r.x + (r.w - tw) / 2, r.y + (r.h - px) / 2, k.label, px,
                   dark ? Display::WHITE : Display::BLACK);
        }
    }
};
