#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>
namespace pro_ui {
inline ImVec4 V4(const float c[4], float a = 1.f) { return ImVec4(c[0], c[1], c[2], c[3] * a); }
inline ImU32 U32(const float c[4], float a = 1.f) { return ImGui::ColorConvertFloat4ToU32(V4(c, a)); }
inline bool Toggle(const char* label, bool* v, const float ac[4], const float fr[4], const float tx[4]) {
    ImGuiWindow* w = ImGui::GetCurrentWindow(); if (w->SkipItems) return false;
    ImGuiID id = w->GetID(label); float h = 23.f, tw = 42.f, r = h * 0.5f;
    ImVec2 p = w->DC.CursorPos, ls = ImGui::CalcTextSize(label, nullptr, true);
    ImRect bb(p, ImVec2(p.x + tw + 10.f + ls.x, p.y + h));
    ImGui::ItemSize(bb); if (!ImGui::ItemAdd(bb, id)) return false;
    bool hov = false, held = false, pr = ImGui::ButtonBehavior(bb, id, &hov, &held);
    if (pr) *v = !(*v);
    static std::unordered_map<ImGuiID, float> anim;
    float& t = anim[id]; t += ((*v ? 1.f : 0.f) - t) * std::clamp(ImGui::GetIO().DeltaTime * 14.f, 0.f, 1.f);
    ImVec4 bg(fr[0]+(ac[0]-fr[0])*t, fr[1]+(ac[1]-fr[1])*t, fr[2]+(ac[2]-fr[2])*t, 1.f);
    ImDrawList* dl = w->DrawList;
    dl->AddRectFilled(p, ImVec2(p.x+tw, p.y+h), ImGui::ColorConvertFloat4ToU32(bg), r);
    dl->AddCircleFilled(ImVec2(p.x + r + t*(tw-h), p.y + r), r - 3.f, U32(tx));
    dl->AddText(ImVec2(p.x + tw + 10.f, p.y + (h - ls.y)*0.5f), U32(tx), label);
    return pr;
}
inline void BeginCard(const char* id, ImVec2 sz, const float sf[4], const float bd[4]) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = sz.x > 0 ? sz.x : ImGui::GetContentRegionAvail().x;
    float h = sz.y > 0 ? sz.y : ImGui::GetContentRegionAvail().y;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y+4), ImVec2(p.x+w, p.y+h+4), IM_COL32(0,0,0,50), 16.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, V4(sf));
    ImGui::PushStyleColor(ImGuiCol_Border, V4(bd));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 16.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 16));
    ImGui::BeginChild(id, sz, ImGuiChildFlags_Borders);
}
inline void EndCard() { ImGui::EndChild(); ImGui::PopStyleVar(2); ImGui::PopStyleColor(2); }
inline std::vector<std::pair<std::string,float>>& toasts() { static std::vector<std::pair<std::string,float>> q; return q; }
inline void PushToast(const std::string& m) { toasts().push_back({m, 2.5f}); }
inline void DrawToasts(const float bg[4], const float ac2[4], const float tx[4]) {
    auto& q = toasts(); ImVec2 ds = ImGui::GetIO().DisplaySize; float y = ds.y - 26.f;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    for (int i = (int)q.size() - 1; i >= 0; --i) {
        q[i].second -= ImGui::GetIO().DeltaTime;
        float a = std::clamp(q[i].second * 2.5f, 0.f, 1.f);
        ImVec2 ts = ImGui::CalcTextSize(q[i].first.c_str());
        ImVec2 p2(ds.x - 24.f, y), p1(p2.x - ts.x - 30.f, p2.y - ts.y - 16.f);
        dl->AddRectFilled(p1, p2, U32(bg, a), 12.f);
        dl->AddRect(p1, p2, U32(ac2, a * 0.7f), 12.f);
        dl->AddText(ImVec2(p1.x + 15.f, p1.y + 8.f), U32(tx, a), q[i].first.c_str());
        y -= (ts.y + 24.f); if (q[i].second <= 0.f) q.erase(q.begin() + i);
    }
}
}