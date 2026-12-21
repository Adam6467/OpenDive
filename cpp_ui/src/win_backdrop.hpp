#pragma once
#include <windows.h>
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMUTABLE_DARK_MODE
#define DWMWA_USE_IMMUTABLE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif
namespace win_backdrop {
inline COLORREF col(const float c[4]) { return RGB((int)(c[0]*255),(int)(c[1]*255),(int)(c[2]*255)); }
inline void apply(HWND hwnd, const float bg[4], const float brd[4], const float txt[4]) {
    BOOL dark = TRUE; int round = 2;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMUTABLE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &round, sizeof(round));
    COLORREF c1 = col(bg), c2 = col(brd), c3 = col(txt);
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &c1, sizeof(c1));
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &c2, sizeof(c2));
    DwmSetWindowAttribute(hwnd, DWMWA_TEXT_COLOR, &c3, sizeof(c3));
}
}