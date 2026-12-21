#pragma once
#include "velvet_ffi.h"
#include "win_core.hpp"
#include "imgui.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>
#include <string>
namespace ffi {
using json = nlohmann::json;
inline int cb_cap(int mw, int q, VdBuffer* out) {
    auto f = win_core::capture_jpeg(mw, (ULONG)q); if (f.jpeg.empty()) return 0;
    auto* m = new unsigned char[f.jpeg.size()]; memcpy(m, f.jpeg.data(), f.jpeg.size());
    out->data = m; out->len = f.jpeg.size(); out->orig_w = f.orig_w; out->orig_h = f.orig_h; return 1;
}
inline void cb_free(unsigned char* d, size_t) { delete[] d; }
inline void cb_exec(const char* raw, int w, int h, char* out, size_t cap) {
    std::string msg = "noop";
    try {
        auto c = json::parse(raw); std::string a = c.value("action", "");
        auto xy = [&]() -> std::pair<int,int> {
            return {(int)(std::clamp(c.value("x",500.0),0.0,1000.0)/1000.0*w),
                    (int)(std::clamp(c.value("y",500.0),0.0,1000.0)/1000.0*h)};
        };
        if (a=="click") { auto [x,y]=xy(); win_core::mouse_click(x,y); msg="Click ("+std::to_string(x)+","+std::to_string(y)+")"; }
        else if (a=="double_click") { auto [x,y]=xy(); win_core::mouse_click(x,y,false,true); msg="Double-click"; }
        else if (a=="right_click") { auto [x,y]=xy(); win_core::mouse_click(x,y,true,false); msg="Right-click"; }
        else if (a=="move") { auto [x,y]=xy(); win_core::mouse_move(x,y); msg="Move"; }
        else if (a=="type") { auto t=c.value("text",""); win_core::type_unicode(t); msg="Type: "+t.substr(0,48); }
        else if (a=="scroll") { win_core::mouse_scroll(c.value("amount",-360)); msg="Scroll"; }
        else if (a=="open_app") { win_core::open_target(c.value("text","")); msg="Open app/URL"; }
        else if (a=="hotkey"||a=="press") {
            std::vector<std::string> ks; if (c.contains("keys")&&c["keys"].is_array()) for (auto& k:c["keys"]) ks.push_back(k.get<std::string>());
            win_core::send_hotkey(ks); msg="Hotkey";
        } else msg = a;
    } catch (...) { msg = "Action error"; }
    size_t n = std::min(cap - 1, msg.size()); memcpy(out, msg.data(), n); out[n] = '\0';
}
inline void init() { VdNativeCallbacks cb{cb_cap, cb_free, cb_exec}; vd_init(cb); }
inline std::string take_str(char* p) { if (!p) return ""; std::string s(p); vd_free_string(p); return s; }
inline json take(char* p) {
    std::string s = take_str(p); if (s.empty()) return json::object();
    try { return json::parse(s); } catch (...) { return json::object(); }
}
inline void DrawQR(const json& qr, float px, const float bg[4], const float fg[4]) {
    int n = qr.value("size", 0); std::string bits = qr.value("bits", "");
    if (n <= 0 || (int)bits.size() < n*n) return;
    float pad = 10.f, cell = (px - pad*2.f) / (float)n;
    ImVec2 p = ImGui::GetCursorScreenPos(); ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x+px, p.y+px), ImGui::ColorConvertFloat4ToU32(ImVec4(bg[0],bg[1],bg[2],1)), 14.f);
    ImU32 u = ImGui::ColorConvertFloat4ToU32(ImVec4(fg[0],fg[1],fg[2],1));
    for (int r = 0; r < n; ++r) for (int c = 0; c < n; ++c)
        if (bits[(size_t)r*n+c] == '1') dl->AddRectFilled(ImVec2(p.x+pad+c*cell, p.y+pad+r*cell), ImVec2(p.x+pad+(c+1)*cell+0.4f, p.y+pad+(r+1)*cell+0.4f), u);
    ImGui::Dummy(ImVec2(px, px));
}
}