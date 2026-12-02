/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Fundo ambiente do Música: três orbes de cor da capa desenhados num alvo Direct2D
// offscreen e desfocados com ID2D1GaussianBlur (StdDev ~110, otimização SPEED). O
// resultado é opaco (o alvo já nasce com a cor-base do tema), então não existe borda
// de círculo visível nem o artefato de alfa pré-multiplicado que os gradientes radiais
// direto na janela deixavam. Há uma reserva em CPU (três caixas ~ gaussiana) para
// máquinas sem D3D11/efeitos D2D — o desenho final é idêntico.
#include "musica.h"
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <d3d11.h>
#include <dxgi.h>
#include <random>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace musica {
namespace {

struct Gpu {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* dc = nullptr;
    ID2D1Factory1* f1 = nullptr;
    ID2D1Device* d2dDev = nullptr;
    ID2D1DeviceContext* ctx = nullptr;
    bool tried = false;
    bool ok = false;
};

Gpu g_gpu;

// GUID local do efeito (evita depender do INITGUID/uuid.lib para o CLSID do SDK).
const GUID kGaussianBlur = { 0x1feb6d69, 0x2fe6, 0x4ac9, { 0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5 } };

bool GpuReady() {
    if (g_gpu.tried) return g_gpu.ok;
    g_gpu.tried = true;
    if (!d2d) return false;
    D3D_FEATURE_LEVEL lvl{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 nullptr, 0, D3D11_SDK_VERSION, &g_gpu.dev, &lvl, &g_gpu.dc)) || !g_gpu.dev)
        return false;
    IDXGIDevice* dxgi = nullptr;
    if (FAILED(g_gpu.dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi)) || !dxgi) return false;
    if (FAILED(d2d->QueryInterface(__uuidof(ID2D1Factory1), (void**)&g_gpu.f1)) || !g_gpu.f1) { dxgi->Release(); return false; }
    HRESULT hr = D2D1CreateDevice(dxgi, nullptr, &g_gpu.d2dDev);
    dxgi->Release();
    if (FAILED(hr) || !g_gpu.d2dDev) return false;
    if (FAILED(g_gpu.d2dDev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &g_gpu.ctx)) || !g_gpu.ctx) return false;
    g_gpu.ok = true;
    return true;
}

D2D1_COLOR_F BaseColor(bool dark) {
    return dark ? Rgb(9, 8, 9) : Rgb(242, 242, 245);
}

// Um orbe de cor sólida com queda radial; o desfoque gaussiano transforma isso num
// borrão sem nenhuma borda visível.
void Orb(ID2D1DeviceContext* ctx, D2D1_POINT_2F c, float rx, float ry, D2D1_COLOR_F col, float a) {
    D2D1_GRADIENT_STOP st[3] = {
        { 0.f, D2D1::ColorF(col.r, col.g, col.b, a) },
        { 0.55f, D2D1::ColorF(col.r * 0.94f, col.g * 0.94f, col.b * 0.94f, a * 0.62f) },
        { 1.f, D2D1::ColorF(col.r * 0.85f, col.g * 0.85f, col.b * 0.85f, 0.f) } };
    ID2D1GradientStopCollection* sc = nullptr;
    ID2D1RadialGradientBrush* rb = nullptr;
    if (SUCCEEDED(ctx->CreateGradientStopCollection(st, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &sc)) &&
        SUCCEEDED(ctx->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties(c, D2D1::Point2F(0, 0), rx, ry), sc, &rb))) {
        ctx->FillEllipse(D2D1::Ellipse(c, rx, ry), rb);
    }
    if (rb) rb->Release();
    if (sc) sc->Release();
}

// Órbitas vivas: cada orbe percorre ±110 px (limitado ao tamanho da textura) somando
// duas senoides de frequências diferentes, para nunca parecer um vaivém mecânico.
void OrbCenters(float W, float H, float t, D2D1_POINT_2F out[3]) {
    float amp = std::min(110.f, std::min(W, H) * 0.16f);
    out[0] = { W * 0.24f + amp * (0.62f * std::sin(t * 0.75f) + 0.38f * std::sin(t * 0.33f + 1.1f)),
               H * 0.20f + amp * (0.58f * std::cos(t * 0.61f) + 0.42f * std::cos(t * 0.27f + 2.0f)) };
    out[1] = { W * 0.76f + amp * (0.60f * std::cos(t * 0.52f + 0.7f) + 0.40f * std::sin(t * 0.29f)),
               H * 0.28f + amp * (0.55f * std::sin(t * 0.67f + 1.4f) + 0.45f * std::cos(t * 0.31f)) };
    out[2] = { W * 0.46f + amp * (0.57f * std::sin(t * 0.63f + 2.2f) + 0.43f * std::cos(t * 0.35f)),
               H * 0.78f + amp * (0.60f * std::cos(t * 0.71f + 0.4f) + 0.40f * std::sin(t * 0.26f + 1.7f)) };
}

bool RenderGpu(UINT w, UINT h, const D2D1_COLOR_F cols[3], bool dark, float breath, std::vector<BYTE>& out, UINT& pitch) {
    if (!GpuReady()) return false;
    ID2D1DeviceContext* ctx = g_gpu.ctx;
    D2D1_BITMAP_PROPERTIES1 tp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
    ID2D1Bitmap1* tgt = nullptr;
    if (FAILED(ctx->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &tp, &tgt)) || !tgt) return false;
    ctx->SetTarget(tgt);
    ctx->BeginDraw();
    ctx->Clear(BaseColor(dark));

    float W = (float)w, H = (float)h;
    float t = (float)g_tick;
    float pulse = breath;
    D2D1_POINT_2F c[3];
    OrbCenters(W, H, t, c);
    for (int k = 0; k < 3; k++) {
        // respiração de cor: o alfa de cada orbe ondula devagar, fora de fase
        float a = (dark ? 0.72f : 0.55f) * (1.f + 0.09f * (float)std::sin(t * 0.85f + k * 2.1f));
        float rx = W * (k == 0 ? 0.62f : k == 1 ? 0.55f : 0.66f) * pulse;
        float ry = H * (k == 0 ? 0.70f : k == 1 ? 0.62f : 0.58f) * pulse;
        Orb(ctx, c[k], rx, ry, cols[k], a);
    }
    if (FAILED(ctx->EndDraw())) { ctx->SetTarget(nullptr); tgt->Release(); return false; }

    ID2D1Effect* blur = nullptr;
    ID2D1Image* src = nullptr;
    ID2D1Image* blurred = nullptr;
    tgt->QueryInterface(__uuidof(ID2D1Image), (void**)&src);
    bool ok = false;
    if (src && SUCCEEDED(ctx->CreateEffect(kGaussianBlur, &blur)) && blur) {
        blur->SetInput(0, src);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, dark ? 112.f : 98.f);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
        blur->GetOutput(&blurred);
    }
    if (blurred) {
        D2D1_BITMAP_PROPERTIES1 fp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
        ID2D1Bitmap1* finalBmp = nullptr;
        if (SUCCEEDED(ctx->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &fp, &finalBmp)) && finalBmp) {
            ctx->SetTarget(finalBmp);
            ctx->BeginDraw();
            ctx->Clear(BaseColor(dark));
            ctx->DrawImage(blurred, D2D1::Point2F(0, 0));
            if (SUCCEEDED(ctx->EndDraw())) {
                ctx->SetTarget(nullptr);
                ctx->Flush();
                D2D1_BITMAP_PROPERTIES1 rp = D2D1::BitmapProperties1(
                    D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
                ID2D1Bitmap1* read = nullptr;
                if (SUCCEEDED(ctx->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &rp, &read)) && read) {
                    if (SUCCEEDED(read->CopyFromBitmap(nullptr, finalBmp, nullptr))) {
                        D2D1_MAPPED_RECT map{};
                        if (SUCCEEDED(read->Map(D2D1_MAP_OPTIONS_READ, &map))) {
                            pitch = map.pitch;
                            out.resize((size_t)map.pitch * h);
                            memcpy(out.data(), map.bits, out.size());
                            read->Unmap();
                            ok = true;
                        }
                    }
                    read->Release();
                }
            } else {
                ctx->SetTarget(nullptr);
            }
            finalBmp->Release();
        }
    }
    if (blurred) blurred->Release();
    if (blur) blur->Release();
    if (src) src->Release();
    ctx->SetTarget(nullptr);
    tgt->Release();
    return ok;
}

// Reserva em CPU: rasteriza os orbes em 1/6 da resolução e passa três caixas
// separáveis (aproximação excelente de gaussiana) antes de enviar ao D2D.
void BoxBlur(std::vector<float>& a, std::vector<float>& tmp, int w, int h, int r) {
    tmp = a;
    for (int y = 0; y < h; y++) {
        const float* row = &a[(size_t)y * w * 3];
        float* dst = &tmp[(size_t)y * w * 3];
        for (int ch = 0; ch < 3; ch++) {
            float sum = 0;
            for (int x = -r; x <= r; x++) sum += row[(size_t)std::clamp(x, 0, w - 1) * 3 + ch];
            float inv = 1.f / (2 * r + 1);
            for (int x = 0; x < w; x++) {
                dst[(size_t)x * 3 + ch] = sum * inv;
                int add = std::clamp(x + r + 1, 0, w - 1), sub = std::clamp(x - r, 0, w - 1);
                sum += row[(size_t)add * 3 + ch] - row[(size_t)sub * 3 + ch];
            }
        }
    }
    a = tmp;
    for (int x = 0; x < w; x++) {
        for (int ch = 0; ch < 3; ch++) {
            float sum = 0;
            for (int y = -r; y <= r; y++) sum += a[((size_t)std::clamp(y, 0, h - 1) * w + x) * 3 + ch];
            float inv = 1.f / (2 * r + 1);
            for (int y = 0; y < h; y++) {
                tmp[((size_t)y * w + x) * 3 + ch] = sum * inv;
                int add = std::clamp(y + r + 1, 0, h - 1), sub = std::clamp(y - r, 0, h - 1);
                sum += a[((size_t)add * w + x) * 3 + ch] - a[((size_t)sub * w + x) * 3 + ch];
            }
        }
    }
    a = tmp;
}

void RenderCpu(UINT w, UINT h, const D2D1_COLOR_F cols[3], bool dark, float breath, std::vector<BYTE>& out,
               UINT& ow, UINT& oh) {
    UINT sw = std::max(64u, w / 6), sh = std::max(40u, h / 6);
    D2D1_COLOR_F base = BaseColor(dark);
    std::vector<float> img((size_t)sw * sh * 3), tmp;
    float W = (float)sw, H = (float)sh, t = (float)g_tick;
    D2D1_POINT_2F cs[3];
    OrbCenters(W, H, t, cs);
    float rx[3] = { W * 0.62f * breath, W * 0.55f * breath, W * 0.66f * breath };
    float ry[3] = { H * 0.70f * breath, H * 0.62f * breath, H * 0.58f * breath };
    float orbA[3] = {
        (dark ? 0.72f : 0.55f) * (1.f + 0.09f * (float)std::sin(t * 0.85f)),
        (dark ? 0.72f : 0.55f) * (1.f + 0.09f * (float)std::sin(t * 0.85f + 2.1f)),
        (dark ? 0.72f : 0.55f) * (1.f + 0.09f * (float)std::sin(t * 0.85f + 4.2f)) };
    for (UINT y = 0; y < sh; y++) {
        for (UINT x = 0; x < sw; x++) {
            float r = base.r, g = base.g, b = base.b;
            for (int k = 0; k < 3; k++) {
                float dx = (x - cs[k].x) / rx[k], dy = (y - cs[k].y) / ry[k];
                float d = std::sqrt(dx * dx + dy * dy);
                float f = std::clamp(1.f - d, 0.f, 1.f);
                f = f * f * (3.f - 2.f * f) * orbA[k];
                r += (cols[k].r - r) * f; g += (cols[k].g - g) * f; b += (cols[k].b - b) * f;
            }
            size_t o = ((size_t)y * sw + x) * 3;
            img[o] = r; img[o + 1] = g; img[o + 2] = b;
        }
    }
    int rad = std::max(3, (int)(sw * 0.18f));
    BoxBlur(img, tmp, (int)sw, (int)sh, rad);
    BoxBlur(img, tmp, (int)sw, (int)sh, rad);
    BoxBlur(img, tmp, (int)sw, (int)sh, rad);
    out.resize((size_t)sw * sh * 4);
    for (size_t i = 0; i < (size_t)sw * sh; i++) {
        out[i * 4 + 0] = (BYTE)std::clamp(img[i * 3 + 2] * 255.f, 0.f, 255.f);
        out[i * 4 + 1] = (BYTE)std::clamp(img[i * 3 + 1] * 255.f, 0.f, 255.f);
        out[i * 4 + 2] = (BYTE)std::clamp(img[i * 3 + 0] * 255.f, 0.f, 255.f);
        out[i * 4 + 3] = 255;
    }
    ow = sw;
    oh = sh;
}

ID2D1Bitmap* g_amb = nullptr;
ID2D1RenderTarget* g_ambRt = nullptr;
UINT g_ambW = 0, g_ambH = 0;
int g_ambCpuW = 0, g_ambCpuH = 0;
D2D1_COLOR_F g_ambCols[3] = {};
bool g_ambDark = true;
DWORD g_ambMs = 0;
float g_ambBreath = -1;

ID2D1Bitmap* g_noise = nullptr;
ID2D1RenderTarget* g_noiseRt = nullptr;
ID2D1BitmapBrush* g_noiseBrush = nullptr;

}  // namespace

void AmbientDrop() {
    if (g_amb) { g_amb->Release(); g_amb = nullptr; }
    g_ambRt = nullptr;
    g_ambW = g_ambH = 0;
    if (g_noise) { g_noise->Release(); g_noise = nullptr; }
    if (g_noiseBrush) { g_noiseBrush->Release(); g_noiseBrush = nullptr; }
    g_noiseRt = nullptr;
}

ID2D1Bitmap* AmbientGlass(D2D1_SIZE_F sz, const D2D1_COLOR_F cols[3], bool dark, float breath) {
    if (!rt) return nullptr;
    DWORD now = GetTickCount();
    float W = std::max(64.f, sz.width), H = std::max(64.f, sz.height);
    float scale = std::min(1.f, std::sqrt(1250000.f / (W * H)));
    UINT bw = (UINT)std::max(48.f, W * scale), bh = (UINT)std::max(48.f, H * scale);

    bool changed = !g_amb || g_ambRt != rt || g_ambW != bw || g_ambH != bh || g_ambDark != dark;
    for (int k = 0; k < 3 && !changed; k++) {
        float dr = cols[k].r - g_ambCols[k].r, dg = cols[k].g - g_ambCols[k].g, db = cols[k].b - g_ambCols[k].b;
        if (dr * dr + dg * dg + db * db > 0.0009f) changed = true;
    }
    if (!changed && g_ambBreath >= 0 && std::fabs(breath - g_ambBreath) > 0.012f) changed = true;
    if (!changed && now - g_ambMs > 130) changed = true;  // órbitas rápidas: ~7,7 quadros/s de fluido
    if (!changed) return g_amb;

    std::vector<BYTE> px;
    UINT pitch = bw * 4;
    bool gpu = RenderGpu(bw, bh, cols, dark, breath, px, pitch);
    UINT fw = bw, fh = bh;
    if (!gpu) {
        RenderCpu(bw, bh, cols, dark, breath, px, fw, fh);
        pitch = fw * 4;
    }
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ID2D1Bitmap* nb = nullptr;
    // quando vem da CPU a textura é menor: ampliamos no D2D (suave, é um borrão)
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(fw, fh), px.data(), pitch, bp, &nb)) || !nb) return g_amb;
    if (g_amb) g_amb->Release();
    g_amb = nb;
    g_ambRt = rt;
    g_ambW = bw; g_ambH = bh;
    g_ambCpuW = gpu ? 0 : (int)fw;
    g_ambCpuH = gpu ? 0 : (int)fh;
    for (int k = 0; k < 3; k++) g_ambCols[k] = cols[k];
    g_ambDark = dark;
    g_ambBreath = breath;
    g_ambMs = now;
    (void)W; (void)H;
    return g_amb;
}

ID2D1Bitmap* NoiseBitmap() {
    if (!rt) return nullptr;
    if (g_noise && g_noiseRt == rt) return g_noise;
    if (g_noise) { g_noise->Release(); g_noise = nullptr; }
    if (g_noiseBrush) { g_noiseBrush->Release(); g_noiseBrush = nullptr; }
    const int N = 128;
    std::vector<BYTE> px((size_t)N * N * 4);
    std::mt19937 rng(0x5EED2026u);
    std::uniform_int_distribution<int> d(104, 152);
    for (int i = 0; i < N * N; i++) {
        BYTE v = (BYTE)d(rng);
        px[i * 4 + 0] = px[i * 4 + 1] = px[i * 4 + 2] = v;
        px[i * 4 + 3] = 255;
    }
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(N, N), px.data(), N * 4, bp, &g_noise)) || !g_noise) return nullptr;
    g_noiseRt = rt;
    return g_noise;
}

void DrawNoise(D2D1_RECT_F area) {
    ID2D1Bitmap* n = NoiseBitmap();
    if (!n) return;
    if (!g_noiseBrush) {
        D2D1_BITMAP_BRUSH_PROPERTIES p = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP,
                                                                   D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        if (FAILED(rt->CreateBitmapBrush(n, p, D2D1::BrushProperties(), &g_noiseBrush)) || !g_noiseBrush) return;
        g_noiseBrush->SetOpacity(0.030f);
    }
    rt->FillRectangle(area, g_noiseBrush);
}

}  // namespace musica
