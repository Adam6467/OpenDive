#pragma once
#include <windows.h>
#include <d3d11.h>
#include <algorithm>
class Dx11ScreenPreview {
public:
    ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr;
    int width = 0, height = 0; ULONGLONG last = 0;
    ~Dx11ScreenPreview() { release(); }
    void release() { if (srv) { srv->Release(); srv = nullptr; } if (tex) { tex->Release(); tex = nullptr; } width = height = 0; }
    void update(ID3D11Device* dev, ID3D11DeviceContext* ctx, int max_w = 560, ULONGLONG every = 250) {
        ULONGLONG now = GetTickCount64(); if (srv && now - last < every) return; last = now;
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN); if (sw <= 0 || sh <= 0) return;
        int dw = sw > max_w ? max_w : sw, dh = std::max(1, (int)((double)sh * dw / sw));
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), dw, -dh, 1, 32, BI_RGB};
        void* bits = nullptr; HDC hs = GetDC(nullptr), hm = CreateCompatibleDC(hs);
        HBITMAP hb = CreateDIBSection(hm, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (hb && bits) {
            HGDIOBJ old = SelectObject(hm, hb); SetStretchBltMode(hm, HALFTONE);
            StretchBlt(hm, 0, 0, dw, dh, hs, 0, 0, sw, sh, SRCCOPY); GdiFlush();
            if (!tex || dw != width || dh != height) {
                release(); width = dw; height = dh;
                D3D11_TEXTURE2D_DESC td{}; td.Width = dw; td.Height = dh; td.MipLevels = 1; td.ArraySize = 1;
                td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                if (SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &tex))) dev->CreateShaderResourceView(tex, nullptr, &srv);
            }
            if (tex) ctx->UpdateSubresource(tex, 0, nullptr, bits, (UINT)(dw * 4), 0);
            SelectObject(hm, old); DeleteObject(hb);
        }
        DeleteDC(hm); ReleaseDC(nullptr, hs);
    }
};