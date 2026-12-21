#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>
using std::max; using std::min;
#include <objidl.h>
#include <gdiplus.h>

namespace win_core {
inline std::wstring to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}
inline int enc_clsid(const wchar_t* mime, CLSID* out) {
    UINT num = 0, sz = 0; Gdiplus::GetImageEncodersSize(&num, &sz);
    if (!sz) return -1;
    std::vector<uint8_t> b(sz); auto* info = (Gdiplus::ImageCodecInfo*)b.data();
    Gdiplus::GetImageEncoders(num, sz, info);
    for (UINT i = 0; i < num; ++i) if (std::wcscmp(info[i].MimeType, mime) == 0) { *out = info[i].Clsid; return (int)i; }
    return -1;
}
struct ScreenFrame { std::vector<uint8_t> jpeg; int orig_w = 0, orig_h = 0; };
inline ScreenFrame capture_jpeg(int max_w = 1280, ULONG quality = 62) {
    ScreenFrame f; f.orig_w = GetSystemMetrics(SM_CXSCREEN); f.orig_h = GetSystemMetrics(SM_CYSCREEN);
    if (f.orig_w <= 0 || f.orig_h <= 0) return f;
    int dw = (max_w > 0 && f.orig_w > max_w) ? max_w : f.orig_w;
    int dh = (dw == f.orig_w) ? f.orig_h : std::max(1, (int)((double)f.orig_h * dw / f.orig_w));
    HDC hs = GetDC(nullptr), hm = CreateCompatibleDC(hs);
    HBITMAP hb = CreateCompatibleBitmap(hs, dw, dh); HGDIOBJ old = SelectObject(hm, hb);
    SetStretchBltMode(hm, HALFTONE); StretchBlt(hm, 0, 0, dw, dh, hs, 0, 0, f.orig_w, f.orig_h, SRCCOPY);
    { Gdiplus::Bitmap bmp(hb, nullptr); CLSID id{};
      if (enc_clsid(L"image/jpeg", &id) >= 0) {
          IStream* st = nullptr;
          if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &st))) {
              Gdiplus::EncoderParameters p{}; p.Count = 1;
              p.Parameter[0] = {Gdiplus::EncoderQuality, 1, Gdiplus::EncoderParameterValueTypeLong, &quality};
              if (bmp.Save(st, &id, &p) == Gdiplus::Ok) {
                  STATSTG sg{}; st->Stat(&sg, STATFLAG_NONAME); f.jpeg.resize((size_t)sg.cbSize.QuadPart);
                  LARGE_INTEGER z{}; st->Seek(z, STREAM_SEEK_SET, nullptr); ULONG rd = 0;
                  st->Read(f.jpeg.data(), (ULONG)f.jpeg.size(), &rd); f.jpeg.resize(rd);
              }
              st->Release();
          }
      }
    }
    SelectObject(hm, old); DeleteObject(hb); DeleteDC(hm); ReleaseDC(nullptr, hs); return f;
}
inline void mouse_move(int x, int y) { SetCursorPos(x, y); }
inline void mouse_click(int x, int y, bool right = false, bool dbl = false) {
    SetCursorPos(x, y);
    INPUT in[2]{};
    in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    SendInput(2, in, sizeof(INPUT)); if (dbl) { Sleep(55); SendInput(2, in, sizeof(INPUT)); }
}
inline void mouse_scroll(int a) { INPUT i{}; i.type = INPUT_MOUSE; i.mi.dwFlags = MOUSEEVENTF_WHEEL; i.mi.mouseData = (DWORD)a; SendInput(1, &i, sizeof(INPUT)); }
inline void type_unicode(const std::string& utf8) {
    for (wchar_t ch : to_wide(utf8)) {
        INPUT in[2]{};
        in[0].type = INPUT_KEYBOARD; in[0].ki.wScan = ch; in[0].ki.dwFlags = KEYEVENTF_UNICODE;
        in[1].type = INPUT_KEYBOARD; in[1].ki.wScan = ch; in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT)); Sleep(3);
    }
}
inline WORD vk_from(const std::string& r) {
    std::string k = r; for (auto& c : k) c = (char)std::tolower((unsigned char)c);
    if (k=="ctrl"||k=="control") return VK_CONTROL; if (k=="shift") return VK_SHIFT; if (k=="alt") return VK_MENU;
    if (k=="win"||k=="super") return VK_LWIN; if (k=="enter") return VK_RETURN; if (k=="tab") return VK_TAB;
    if (k=="esc"||k=="escape") return VK_ESCAPE; if (k=="space") return VK_SPACE; if (k=="backspace") return VK_BACK;
    if (k=="del"||k=="delete") return VK_DELETE; if (k.size()==1) return (WORD)(VkKeyScanA(k[0]) & 0xFF);
    return 0;
}
inline void send_hotkey(const std::vector<std::string>& keys) {
    std::vector<INPUT> v;
    for (auto& k : keys) { if (WORD vk = vk_from(k)) { INPUT i{}; i.type=INPUT_KEYBOARD; i.ki.wVk=vk; v.push_back(i); } }
    for (int i = (int)v.size() - 1; i >= 0; --i) { INPUT u = v[i]; u.ki.dwFlags = KEYEVENTF_KEYUP; v.push_back(u); }
    if (!v.empty()) SendInput((UINT)v.size(), v.data(), sizeof(INPUT));
}
inline void open_target(const std::string& t) { ShellExecuteW(nullptr, L"open", to_wide(t).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
inline std::vector<std::string> scan_fonts() {
    std::vector<std::string> out; WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA("C:\\Windows\\Fonts\\*.ttf", &fd);
    if (h != INVALID_HANDLE_VALUE) { do { out.push_back(std::string("C:\\Windows\\Fonts\\") + fd.cFileName); } while (FindNextFileA(h, &fd)); FindClose(h); }
    std::sort(out.begin(), out.end()); return out;
}
}