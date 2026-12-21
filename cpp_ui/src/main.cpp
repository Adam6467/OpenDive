#include "ffi_bridge.hpp"
#include "win_backdrop.hpp"
#include "dx11_preview.hpp"
#include "pro_widgets.hpp"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <d3d11.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <tchar.h>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
using json = nlohmann::json;

static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain* g_sc = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static ImFont *g_fBody = nullptr, *g_fHead = nullptr, *g_fHero = nullptr;
static bool g_reloadFont = false;
static std::mutex g_testMtx;
static std::string g_testMsg;

struct Palette {
    float bg[4]={0.071f,0.051f,0.047f,1}, sb[4]={0.098f,0.071f,0.067f,1},
          sf[4]={0.133f,0.094f,0.090f,1}, sf2[4]={0.173f,0.122f,0.114f,1},
          ac[4]={0.478f,0.145f,0.220f,1}, ac2[4]={0.651f,0.486f,0.392f,1},
          tx[4]={0.953f,0.918f,0.886f,1}, mu[4]={0.702f,0.616f,0.569f,1},
          bd[4]={0.227f,0.165f,0.153f,1};
};
static void hex(float o[4], unsigned h) { o[0]=((h>>16)&255)/255.f; o[1]=((h>>8)&255)/255.f; o[2]=(h&255)/255.f; o[3]=1.f; }
static void rd4(const json& j, float o[4]) { if (j.is_array()&&j.size()>=4) for(int i=0;i<4;++i) o[i]=j[i].get<float>(); }
static json wr4(const float o[4]) { return json::array({o[0],o[1],o[2],o[3]}); }
static Palette preset(int i) {
    Palette p;
    if (i==1){ hex(p.bg,0x110E0B); hex(p.sb,0x1A1511); hex(p.sf,0x241D17); hex(p.sf2,0x30261E); hex(p.ac,0x8C5E42); hex(p.ac2,0xC4A484); hex(p.tx,0xF5EFE6); hex(p.mu,0xB6A594); hex(p.bd,0x3C3026); }
    if (i==2){ hex(p.bg,0x0F0C0D); hex(p.sb,0x171113); hex(p.sf,0x21171A); hex(p.sf2,0x2B1E22); hex(p.ac,0x8B263E); hex(p.ac2,0xB88B90); hex(p.tx,0xF4ECEE); hex(p.mu,0xAE999E); hex(p.bd,0x3B282E); }
    if (i==3){ hex(p.bg,0x131211); hex(p.sb,0x1B1917); hex(p.sf,0x24211E); hex(p.sf2,0x2F2A26); hex(p.ac,0x6E4E3D); hex(p.ac2,0xA8907C); hex(p.tx,0xEFEAE4); hex(p.mu,0xA9A097); hex(p.bd,0x3A342F); }
    return p;
}
static ImVec4 V4(const float c[4]) { return ImVec4(c[0],c[1],c[2],c[3]); }
static void apply_style(const Palette& c) {
    auto& s = ImGui::GetStyle();
    s.ChildRounding=16; s.FrameRounding=10; s.PopupRounding=14; s.GrabRounding=10;
    s.WindowBorderSize=0; s.FrameBorderSize=1; s.WindowPadding={18,16}; s.FramePadding={11,8}; s.ItemSpacing={10,9};
    auto* k = s.Colors;
    k[ImGuiCol_WindowBg]=V4(c.bg); k[ImGuiCol_ChildBg]=V4(c.sf); k[ImGuiCol_PopupBg]=V4(c.sf);
    k[ImGuiCol_Border]=V4(c.bd); k[ImGuiCol_FrameBg]=V4(c.sf2); k[ImGuiCol_Button]=V4(c.sf2);
    k[ImGuiCol_ButtonHovered]=V4(c.ac2); k[ImGuiCol_ButtonActive]=V4(c.ac);
    k[ImGuiCol_SliderGrab]=V4(c.ac2); k[ImGuiCol_SliderGrabActive]=V4(c.ac);
    k[ImGuiCol_Text]=V4(c.tx); k[ImGuiCol_TextDisabled]=V4(c.mu); k[ImGuiCol_Separator]=V4(c.bd);
}
static void load_fonts(const std::string& path, float sz) {
    auto& io = ImGui::GetIO();
    ImGui_ImplDX11_InvalidateDeviceObjects(); io.Fonts->Clear();
    const char* p = std::filesystem::exists(path) ? path.c_str()
                  : std::filesystem::exists("C:\\Windows\\Fonts\\SegUIVar.ttf") ? "C:\\Windows\\Fonts\\SegUIVar.ttf"
                  : std::filesystem::exists("C:\\Windows\\Fonts\\segoeui.ttf") ? "C:\\Windows\\Fonts\\segoeui.ttf"
                  : nullptr;
    if (p) {
        g_fBody = io.Fonts->AddFontFromFileTTF(p, sz);
        g_fHead = io.Fonts->AddFontFromFileTTF(p, sz + 4.f);
        g_fHero = io.Fonts->AddFontFromFileTTF(p, sz + 10.f);
    } else {
        g_fBody = g_fHead = g_fHero = io.Fonts->AddFontDefault();
    }
    io.Fonts->Build(); ImGui_ImplDX11_CreateDeviceObjects();
}
static bool make_d3d(HWND hw) {
    DXGI_SWAP_CHAIN_DESC sd{}; sd.BufferCount=2; sd.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow=hw; sd.SampleDesc.Count=1; sd.Windowed=TRUE;
    D3D_FEATURE_LEVEL fl, fls[2]={D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    if (D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,fls,2,D3D11_SDK_VERSION,&sd,&g_sc,&g_dev,&fl,&g_ctx)!=S_OK) return false;
    ID3D11Texture2D* bb=nullptr; g_sc->GetBuffer(0,IID_PPV_ARGS(&bb)); g_dev->CreateRenderTargetView(bb,nullptr,&g_rtv); bb->Release(); return true;
}
static LRESULT WINAPI wp(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui_ImplWin32_WndProcHandler(h,m,w,l)) return true;
    if (m==WM_SIZE && g_dev && w!=SIZE_MINIMIZED) {
        if(g_rtv){g_rtv->Release();g_rtv=nullptr;}
        g_sc->ResizeBuffers(0,LOWORD(l),HIWORD(l),DXGI_FORMAT_UNKNOWN,0);
        ID3D11Texture2D* bb=nullptr; g_sc->GetBuffer(0,IID_PPV_ARGS(&bb)); g_dev->CreateRenderTargetView(bb,nullptr,&g_rtv); bb->Release(); return 0;
    }
    if (m==WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProc(h,m,w,l);
}
static void cp(char* d, size_t n, const std::string& s) { size_t k=std::min(n-1,s.size()); memcpy(d,s.data(),k); d[k]=0; }

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR, int) {
    ULONG_PTR gt=0; Gdiplus::GdiplusStartupInput gi; Gdiplus::GdiplusStartup(&gt,&gi,nullptr);
    ffi::init();
    json cfg = ffi::take(vd_get_config_json());
    Palette pal; std::string fontPath = "C:\\Windows\\Fonts\\SegUIVar.ttf"; float fontSize = 15.5f;
    if (cfg.contains("theme")) {
        auto& t = cfg["theme"];
        if (t.contains("bg")) rd4(t["bg"],pal.bg); if (t.contains("sidebar")) rd4(t["sidebar"],pal.sb);
        if (t.contains("surface")) rd4(t["surface"],pal.sf); if (t.contains("surface2")) rd4(t["surface2"],pal.sf2);
        if (t.contains("accent")) rd4(t["accent"],pal.ac); if (t.contains("accent2")) rd4(t["accent2"],pal.ac2);
        if (t.contains("text")) rd4(t["text"],pal.tx); if (t.contains("muted")) rd4(t["muted"],pal.mu);
        if (t.contains("border")) rd4(t["border"],pal.bd);
        fontPath = t.value("font_path", fontPath); fontSize = t.value("font_size", 15.5f);
    }

    WNDCLASSEX wc{sizeof(wc),CS_CLASSDC,wp,0,0,hi,nullptr,nullptr,nullptr,nullptr,_T("VelvetDive"),nullptr};
    RegisterClassEx(&wc);
    HWND hw = CreateWindow(wc.lpszClassName,_T("VelvetDive"),WS_OVERLAPPEDWINDOW,90,70,1260,800,nullptr,nullptr,hi,nullptr);
    if (!make_d3d(hw)) return 1;
    win_backdrop::apply(hw, pal.bg, pal.bd, pal.tx);
    ShowWindow(hw, SW_SHOWDEFAULT); UpdateWindow(hw);

    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(hw); ImGui_ImplDX11_Init(g_dev, g_ctx);
    load_fonts(fontPath, fontSize);

    auto fonts = win_core::scan_fonts();
    json qr = ffi::take(vd_get_qr_matrix_json());
    json st = ffi::take(vd_get_state_json());
    Dx11ScreenPreview preview;

    int tab = 0; bool showKey = false; ULONGLONG lastPoll = 0, lastEsc = 0; bool prevEsc = false;
    char promptBuf[2048]="", s1[256]="", s2[256]="", s3[256]="";
    char provBuf[64]="gemini", keyBuf[512]="", urlBuf[512]="", modelBuf[256]="", pubBuf[512]="";
    cp(provBuf,sizeof(provBuf),cfg["api"].value("provider","gemini"));
    cp(keyBuf,sizeof(keyBuf),cfg["api"].value("api_key",""));
    cp(urlBuf,sizeof(urlBuf),cfg["api"].value("base_url","https://generativelanguage.googleapis.com/v1beta"));
    cp(modelBuf,sizeof(modelBuf),cfg["api"].value("model","gemini-2.5-flash"));
    cp(pubBuf,sizeof(pubBuf),cfg["security"].value("public_url",""));
    bool permScr = cfg["security"].value("require_screen_permission",true);
    bool permCmd = cfg["security"].value("require_command_permission",false);
    bool allowTouch = cfg["security"].value("allow_remote_touch",false);
    int fps = cfg["security"].value("stream_fps",3), qual = cfg["security"].value("stream_quality",58);
    int maxSteps = cfg["api"].value("max_steps",15);
    std::string pin = cfg["security"].value("pin","------");

    auto saveTheme = [&]() {
        json patch = {{"theme",{{"bg",wr4(pal.bg)},{"sidebar",wr4(pal.sb)},{"surface",wr4(pal.sf)},
            {"surface2",wr4(pal.sf2)},{"accent",wr4(pal.ac)},{"accent2",wr4(pal.ac2)},
            {"text",wr4(pal.tx)},{"muted",wr4(pal.mu)},{"border",wr4(pal.bd)},
            {"font_path",fontPath},{"font_size",fontSize}}}};
        vd_set_config_json(patch.dump().c_str());
        win_backdrop::apply(hw, pal.bg, pal.bd, pal.tx);
    };

    bool done = false;
    while (!done) {
        MSG m; while (PeekMessage(&m,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&m); DispatchMessage(&m); if (m.message==WM_QUIT) done=true; }
        if (done) break;
        if (g_reloadFont) { g_reloadFont = false; load_fonts(fontPath, fontSize); }
        ULONGLONG now = GetTickCount64();
        if (now - lastPoll > 900) { lastPoll = now; st = ffi::take(vd_get_state_json()); }
        bool curEsc = (GetAsyncKeyState(VK_ESCAPE)&0x8000)!=0;
        if (curEsc && !prevEsc) { if (now - lastEsc < 700) { vd_stop_task(); pro_ui::PushToast("Stopped (Esc x2)"); } lastEsc = now; }
        prevEsc = curEsc;

        apply_style(pal);
        ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0}); ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("Root", nullptr, ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoBringToFrontOnFocus);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, V4(pal.sb));
        ImGui::BeginChild("SB", {238,0}, ImGuiChildFlags_Borders);
        if (g_fHero) ImGui::PushFont(g_fHero);
        ImGui::Text("VelvetDive");
        if (g_fHero) ImGui::PopFont();
        ImGui::TextDisabled("Rust Core · C++20 DX11");
        ImGui::Separator(); ImGui::Spacing();
        const char* nav[] = {"Control","Mobile & Stream","API Helper","Colors & Fonts"};
        for (int i=0;i<4;++i) {
            if (tab==i) ImGui::PushStyleColor(ImGuiCol_Button, V4(pal.ac));
            if (ImGui::Button(nav[i], {-1,42})) tab = i;
            if (tab==i) ImGui::PopStyleColor();
        }
        ImGui::SetCursorPosY(ImGui::GetWindowHeight()-52); ImGui::Separator();
        bool busy = st.value("running", false);
        ImGui::TextColored(busy?V4(pal.ac):V4(pal.ac2), busy?"● Running task...":"● Idle & ready");
        ImGui::EndChild(); ImGui::PopStyleColor(); ImGui::SameLine();

        ImGui::BeginChild("Main", {0,0}, ImGuiChildFlags_None);
        if (tab == 0) {
            if (g_fHead) ImGui::PushFont(g_fHead);
            ImGui::Text("AI Desktop Control"); if (g_fHead) ImGui::PopFont();
            ImGui::TextDisabled("Type a goal or steps 1 · 2 · 3. Double-press Esc anytime to stop."); ImGui::Spacing();

            pro_ui::BeginCard("Cmd", {0,268}, pal.sf, pal.bd);
            ImGui::Columns(2, nullptr, false); ImGui::SetColumnWidth(0, ImGui::GetWindowWidth()*0.60f);
            ImGui::InputTextMultiline("##p", promptBuf, sizeof(promptBuf), {-1,76});
            ImGui::InputTextWithHint("##s1","1. First step (optional)...",s1,sizeof(s1));
            ImGui::InputTextWithHint("##s2","2. Second step (optional)...",s2,sizeof(s2));
            ImGui::InputTextWithHint("##s3","3. Third step (optional)...",s3,sizeof(s3));
            ImGui::PushStyleColor(ImGuiCol_Button, V4(pal.ac));
            if (ImGui::Button("Run Task", {130,36})) {
                std::string p = promptBuf, ex;
                if (s1[0]) ex += "1. " + std::string(s1) + "\n";
                if (s2[0]) ex += "2. " + std::string(s2) + "\n";
                if (s3[0]) ex += "3. " + std::string(s3) + "\n";
                if (!ex.empty()) p = p.empty() ? ex : p + "\n" + ex;
                if (!p.empty()) { vd_run_task(p.c_str(), "pc"); pro_ui::PushToast("Task started"); }
            }
            ImGui::PopStyleColor(); ImGui::SameLine();
            if (ImGui::Button("Stop", {90,36})) { vd_stop_task(); pro_ui::PushToast("Stopping..."); }
            ImGui::NextColumn();
            preview.update(g_dev, g_ctx, 560, 260);
            ImGui::TextDisabled("Live AI View (GPU)");
            float pw = std::max(80.f, ImGui::GetContentRegionAvail().x);
            if (preview.srv) ImGui::Image((ImTextureID)(uintptr_t)preview.srv, {pw, pw * 9.f / 16.f});
            ImGui::Columns(1);
            pro_ui::EndCard();

            ImGui::Spacing();
            pro_ui::BeginCard("Logs", {0,0}, pal.sf, pal.bd);
            ImGui::Text("Activity Log"); ImGui::SameLine(std::max(120.f, ImGui::GetContentRegionAvail().x-60));
            if (ImGui::SmallButton("Clear")) { vd_clear_logs(); lastPoll = 0; }
            ImGui::Separator();
            if (st.contains("logs")) for (int i=(int)st["logs"].size()-1; i>=0; --i) {
                auto& l = st["logs"][i];
                ImGui::TextColored(V4(pal.mu), "[%s %s]", l.value("time","").c_str(), l.value("source","").c_str());
                ImGui::SameLine(); ImGui::TextWrapped("%s", l.value("message","").c_str());
            }
            pro_ui::EndCard();
        }
        else if (tab == 1) {
            if (g_fHead) ImGui::PushFont(g_fHead);
            ImGui::Text("Mobile Remote & Screen Broadcast"); if (g_fHead) ImGui::PopFont();
            ImGui::Spacing();
            pro_ui::BeginCard("Mob", {0,255}, pal.sf, pal.bd);
            ImGui::Columns(2, nullptr, false); ImGui::SetColumnWidth(0, 220);
            ffi::DrawQR(qr, 186.f, pal.sf2, pal.tx);
            ImGui::NextColumn();
            ImGui::Text("Pairing PIN:  %s", pin.c_str());
            if (ImGui::SmallButton("Regenerate PIN")) {
                std::string np = ffi::take_str(vd_regen_pin());
                if (!np.empty()) pin = np;
                pro_ui::PushToast("New PIN generated");
            }
            ImGui::TextDisabled("Active URL: %s", qr.value("url", st.value("local_url","")).c_str());
            ImGui::Spacing();
            ImGui::InputTextWithHint("##pub","Public URL (Tailscale / Cloudflare for outside home)",pubBuf,sizeof(pubBuf));
            if (ImGui::Button("Save URL & Refresh QR",{190,34})) {
                vd_set_config_json(json({{"security",{{"public_url",pubBuf}}}}).dump().c_str());
                qr = ffi::take(vd_get_qr_matrix_json()); pro_ui::PushToast("QR updated");
            }
            ImGui::SameLine();
            if (ImGui::Button("Disconnect All",{140,34})) { vd_revoke_sessions(); pro_ui::PushToast("All phones disconnected"); }
            ImGui::Columns(1);
            pro_ui::EndCard();

            ImGui::Spacing();
            pro_ui::BeginCard("Perms", {0,235}, pal.sf, pal.bd);
            bool ch=false;
            ch |= pro_ui::Toggle("Ask PC permission before streaming screen", &permScr, pal.ac, pal.sf2, pal.tx);
            ch |= pro_ui::Toggle("Ask PC permission before phone commands", &permCmd, pal.ac, pal.sf2, pal.tx);
            ch |= pro_ui::Toggle("Allow touch-to-click on live stream", &allowTouch, pal.ac, pal.sf2, pal.tx);
            ImGui::Spacing();
            ch |= ImGui::SliderInt("Stream FPS", &fps, 1, 8);
            ch |= ImGui::SliderInt("JPEG Quality", &qual, 30, 90);
            if (ch) vd_set_config_json(json({{"security",{{"require_screen_permission",permScr},
                {"require_command_permission",permCmd},{"allow_remote_touch",allowTouch},
                {"stream_fps",fps},{"stream_quality",qual}}}}).dump().c_str());
            pro_ui::EndCard();
        }
        else if (tab == 2) {
            if (g_fHead) ImGui::PushFont(g_fHead);
            ImGui::Text("Universal API Setup"); if (g_fHead) ImGui::PopFont();
            ImGui::Spacing();
            pro_ui::BeginCard("Prov", {0,145}, pal.sf, pal.bd);
            struct P { const char *k,*n,*u,*m; };
            P ps[] = {
                {"gemini","Gemini (Free)","https://generativelanguage.googleapis.com/v1beta","gemini-2.5-flash"},
                {"openai","OpenAI","https://api.openai.com/v1","gpt-4.1-mini"},
                {"openrouter","OpenRouter","https://openrouter.ai/api/v1","google/gemini-2.5-flash"},
                {"anthropic","Claude","https://api.anthropic.com/v1","claude-sonnet-4-20250514"},
                {"groq","Groq (Free)","https://api.groq.com/openai/v1","meta-llama/llama-4-scout-17b-16e-instruct"},
                {"ollama","Ollama (Local)","http://127.0.0.1:11434/v1","qwen2.5vl:7b"},
            };
            for (int i=0;i<6;++i) {
                bool sel = std::string(provBuf)==ps[i].k;
                if (sel) ImGui::PushStyleColor(ImGuiCol_Button, V4(pal.ac));
                if (ImGui::Button(ps[i].n,{160,36})) { cp(provBuf,sizeof(provBuf),ps[i].k); cp(urlBuf,sizeof(urlBuf),ps[i].u); cp(modelBuf,sizeof(modelBuf),ps[i].m); }
                if (sel) ImGui::PopStyleColor();
                if (i%3!=2) ImGui::SameLine();
            }
            pro_ui::EndCard();
            ImGui::Spacing();
            pro_ui::BeginCard("Key", {0,240}, pal.sf, pal.bd);
            ImGui::InputText("API Key", keyBuf, sizeof(keyBuf), showKey?0:ImGuiInputTextFlags_Password);
            ImGui::SameLine(); if (ImGui::SmallButton(showKey?"Hide":"Show")) showKey=!showKey;
            ImGui::InputText("Base URL", urlBuf, sizeof(urlBuf));
            ImGui::InputText("Model", modelBuf, sizeof(modelBuf));
            ImGui::SliderInt("Max Steps", &maxSteps, 3, 40);
            ImGui::PushStyleColor(ImGuiCol_Button, V4(pal.ac));
            if (ImGui::Button("Save API Settings",{160,36})) {
                vd_set_config_json(json({{"api",{{"provider",provBuf},{"api_key",keyBuf},{"base_url",urlBuf},{"model",modelBuf},{"max_steps",maxSteps}}}}).dump().c_str());
                pro_ui::PushToast("API settings saved");
            }
            ImGui::PopStyleColor(); ImGui::SameLine();
            if (ImGui::Button("Test Connection",{145,36})) {
                std::string ov = json({{"provider",provBuf},{"api_key",keyBuf},{"base_url",urlBuf},{"model",modelBuf}}).dump();
                { std::lock_guard<std::mutex> lk(g_testMtx); g_testMsg = "Testing..."; }
                std::thread([ov]() {
                    auto r = ffi::take(vd_test_api(ov.c_str()));
                    std::lock_guard<std::mutex> lk(g_testMtx); g_testMsg = r.value("msg","Done");
                }).detach();
            }
            { std::lock_guard<std::mutex> lk(g_testMtx); ImGui::SameLine(); ImGui::TextWrapped("%s", g_testMsg.c_str()); }
            pro_ui::EndCard();
        }
        else {
            if (g_fHead) ImGui::PushFont(g_fHead);
            ImGui::Text("Colors & Fonts (Zero Neon)"); if (g_fHead) ImGui::PopFont();
            ImGui::Spacing();
            pro_ui::BeginCard("Pre", {0,86}, pal.sf, pal.bd);
            const char* pn[]={"Burgundy & Espresso","Espresso & Cream","Wine & Obsidian","Walnut & Charcoal"};
            for(int i=0;i<4;++i){ if(ImGui::Button(pn[i],{195,36})){ pal=preset(i); saveTheme(); } if(i<3) ImGui::SameLine(); }
            pro_ui::EndCard();
            ImGui::Spacing();
            pro_ui::BeginCard("Fnt", {0,115}, pal.sf, pal.bd);
            if (ImGui::BeginCombo("Font", std::filesystem::path(fontPath).filename().string().c_str())) {
                for (auto& fp : fonts) if (ImGui::Selectable(std::filesystem::path(fp).filename().string().c_str(), fp==fontPath))
                    { fontPath=fp; g_reloadFont=true; saveTheme(); }
                ImGui::EndCombo();
            }
            if (ImGui::SliderFloat("Font Size",&fontSize,13.f,22.f,"%.0f px")) { g_reloadFont=true; saveTheme(); }
            pro_ui::EndCard();
            ImGui::Spacing();
            pro_ui::BeginCard("Col", {0,0}, pal.sf, pal.bd);
            bool cc=false;
            cc|=ImGui::ColorEdit3("Background",pal.bg); cc|=ImGui::ColorEdit3("Sidebar",pal.sb);
            cc|=ImGui::ColorEdit3("Card Surface",pal.sf); cc|=ImGui::ColorEdit3("Secondary Surface",pal.sf2);
            cc|=ImGui::ColorEdit3("Primary Accent (Burgundy)",pal.ac); cc|=ImGui::ColorEdit3("Secondary Accent (Coffee)",pal.ac2);
            cc|=ImGui::ColorEdit3("Primary Text",pal.tx); cc|=ImGui::ColorEdit3("Muted Text",pal.mu);
            cc|=ImGui::ColorEdit3("Borders",pal.bd);
            if (cc) saveTheme();
            pro_ui::EndCard();
        }
        ImGui::EndChild();

        if (st.contains("pending_perms") && st["pending_perms"].is_array() && !st["pending_perms"].empty()) {
            auto p = st["pending_perms"][0];
            ImGui::OpenPopup("Permission Request");
            if (ImGui::BeginPopupModal("Permission Request", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::Text("Device: %s", p.value("device","Phone").c_str());
                ImGui::TextWrapped("%s", p.value("detail","").c_str());
                ImGui::Spacing();
                if (ImGui::Button("Allow",{110,34})) { vd_decide_permission(p.value("id","").c_str(),1); lastPoll=0; ImGui::CloseCurrentPopup(); }
                ImGui::SameLine();
                if (ImGui::Button("Deny",{110,34})) { vd_decide_permission(p.value("id","").c_str(),0); lastPoll=0; ImGui::CloseCurrentPopup(); }
                ImGui::EndPopup();
            }
        }
        ImGui::End();
        pro_ui::DrawToasts(pal.sf2, pal.ac2, pal.tx);
        ImGui::Render();
        const float cc[4]={pal.bg[0],pal.bg[1],pal.bg[2],1};
        g_ctx->OMSetRenderTargets(1,&g_rtv,nullptr); g_ctx->ClearRenderTargetView(g_rtv,cc);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData()); g_sc->Present(1,0);
    }
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    Gdiplus::GdiplusShutdown(gt);
    return 0;
}