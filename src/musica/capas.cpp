/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Capas: PNG em cache (capas\<chave>.png), miniatura do Windows como reserva, brilho ambiente e
// desenho com cantos redondos/círculo.
#include "musica.h"

namespace musica {
namespace {

std::map<std::wstring, ArtBmp> g_art;
std::set<std::wstring> g_asked;
std::mutex g_artMx;

bool DecodeBgra(const std::wstring& file, UINT& w, UINT& h, std::vector<BYTE>& px) {
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) return false;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* cv = nullptr;
    bool ok = false;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(wic->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        if (SUCCEEDED(cv->GetSize(&w, &h)) && w && h && (uint64_t)w * h < 64u * 1024 * 1024) {
            px.resize((size_t)w * h * 4);
            ok = SUCCEEDED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()));
        }
    }
    if (cv) cv->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    wic->Release();
    return ok;
}

bool SaveBgraPng(const std::wstring& file, UINT w, UINT h, const BYTE* px) {
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) return false;
    IWICBitmap* bmp = nullptr;
    IWICStream* st = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* fr = nullptr;
    bool ok = false;
    if (SUCCEEDED(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, w * h * 4, (BYTE*)px, &bmp)) &&
        SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr))) {
        fr->SetSize(w, h);
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppPBGRA;
        fr->SetPixelFormat(&pf);
        if (SUCCEEDED(fr->WriteSource(bmp, nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit())) ok = true;
    }
    if (fr) fr->Release();
    if (enc) enc->Release();
    if (st) st->Release();
    if (bmp) bmp->Release();
    wic->Release();
    return ok;
}

bool ShellThumb(const std::wstring& path, UINT& w, UINT& h, std::vector<BYTE>& px) {
    IShellItemImageFactory* f = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f))) || !f) return false;
    HBITMAP hb = nullptr;
    bool ok = false;
    if (SUCCEEDED(f->GetImage(SIZE{ 512, 512 }, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &hb)) && hb) {
        BITMAP bm{};
        GetObjectW(hb, sizeof(bm), &bm);
        w = bm.bmWidth;
        h = std::abs(bm.bmHeight);
        if (w && h) {
            BITMAPINFO bi{};
            bi.bmiHeader = { sizeof(BITMAPINFOHEADER), (LONG)w, -(LONG)h, 1, 32, BI_RGB };
            px.resize((size_t)w * h * 4);
            HDC dc = GetDC(nullptr);
            if (GetDIBits(dc, hb, 0, h, px.data(), &bi, DIB_RGB_COLORS)) {
                for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
                ok = true;
            }
            ReleaseDC(nullptr, dc);
        }
        DeleteObject(hb);
    }
    f->Release();
    return ok;
}

// Empurra a saturação e normaliza o pico para a cor ficar viva sem estourar no vidro escuro.
D2D1_COLOR_F Vivid(float r, float g, float b) {
    float lum = (r + g + b) / 3.f;
    r = lum + (r - lum) * 1.22f;
    g = lum + (g - lum) * 1.22f;
    b = lum + (b - lum) * 1.22f;
    r = std::clamp(r, 0.f, 255.f);
    g = std::clamp(g, 0.f, 255.f);
    b = std::clamp(b, 0.f, 255.f);
    float mx = std::max(r, std::max(g, b));
    if (mx > 1.f) { float k = 218.f / mx; r *= k; g *= k; b *= k; }
    return Rgb((int)r, (int)g, (int)b);
}

D2D1_COLOR_F RotateColor(D2D1_COLOR_F c, int k) {
    if (k == 0) return c;
    if (k == 1) return D2D1::ColorF(std::min(1.f, c.b * 0.82f + 0.10f), std::min(1.f, c.r * 0.82f + 0.06f),
                                   std::min(1.f, c.g * 0.82f + 0.12f), 1);
    return D2D1::ColorF(std::min(1.f, c.g * 0.82f + 0.10f), std::min(1.f, c.b * 0.82f + 0.06f),
                        std::min(1.f, c.r * 0.82f + 0.12f), 1);
}

void GlowFrom(const std::vector<BYTE>& px, UINT w, UINT h, ArtData& d) {
    const int G = 12;
    d.gw = G; d.gh = G;
    d.glow.assign((size_t)G * G * 4, 0);
    double R = 0, Gc = 0, B = 0;
    float bestScore = -1, br = 0, bg = 0, bb = 0;
    struct Cand { float score, r, g, b; };
    std::vector<Cand> cands;
    cands.reserve((size_t)G * G);
    for (int gy = 0; gy < G; gy++) {
        for (int gx = 0; gx < G; gx++) {
            uint64_t r = 0, g = 0, b = 0, n = 0;
            UINT x0 = (UINT)((uint64_t)gx * w / G), x1 = (UINT)((uint64_t)(gx + 1) * w / G);
            UINT y0 = (UINT)((uint64_t)gy * h / G), y1 = (UINT)((uint64_t)(gy + 1) * h / G);
            for (UINT y = y0; y < y1; y += 2) {
                for (UINT x = x0; x < x1; x += 2) {
                    size_t i = ((size_t)y * w + x) * 4;
                    b += px[i]; g += px[i + 1]; r += px[i + 2]; n++;
                }
            }
            if (!n) n = 1;
            BYTE bl = (BYTE)(b / n), gl = (BYTE)(g / n), rl = (BYTE)(r / n);
            size_t o = ((size_t)gy * G + gx) * 4;
            d.glow[o] = bl; d.glow[o + 1] = gl; d.glow[o + 2] = rl; d.glow[o + 3] = 255;
            R += rl; Gc += gl; B += bl;
            // cor mais viva da capa: saturação alta e luminosidade média (evita preto/branco sem cor)
            float mx = (float)std::max(rl, std::max(gl, bl));
            float mn = (float)std::min(rl, std::min(gl, bl));
            float sat = mx > 1 ? (mx - mn) / mx : 0.f;
            float val = mx / 255.f;
            float score = sat * (0.25f + 0.75f * val);
            if (val < 0.10f || val > 0.97f) score *= 0.25f;
            if (score > bestScore) { bestScore = score; br = rl; bg = gl; bb = bl; }
            if (val >= 0.10f && val <= 0.97f && score > 0.06f)
                cands.push_back({ score, (float)rl, (float)gl, (float)bl });
        }
    }
    double n = G * G;
    d.avg = Rgb((int)(R / n), (int)(Gc / n), (int)(B / n));
    // sem cor dominante (capa cinza): usa a média com um empurrão de saturação
    if (bestScore < 0.12f) { br = d.avg.r * 255; bg = d.avg.g * 255; bb = d.avg.b * 255; }
    float mx = std::max(br, std::max(bg, bb));
    if (mx > 1) {  // normaliza o pico para 0.88, mantendo a matiz
        float k = 224.f / mx;
        br *= k; bg *= k; bb *= k;
    }
    // mistura 20 % da média para o brilho não ficar com uma cor só berrante
    br = br * 0.80f + d.avg.r * 255 * 0.20f;
    bg = bg * 0.80f + d.avg.g * 255 * 0.20f;
    bb = bb * 0.80f + d.avg.b * 255 * 0.20f;
    d.vibe = Rgb((int)br, (int)bg, (int)bb);

    // Três matizes dominantes e distintas (a malha ambiente Golden Gate usa as três).
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
    int npick = 0;
    for (const Cand& c : cands) {
        if (npick >= 3) break;
        float cr = c.r / 255.f, cg = c.g / 255.f, cb = c.b / 255.f;
        bool distinct = true;
        for (int k = 0; k < npick; k++) {
            float dr = cr - d.cols[k].r, dg = cg - d.cols[k].g, db = cb - d.cols[k].b;
            if (std::sqrt(dr * dr + dg * dg + db * db) < 0.30f) { distinct = false; break; }
        }
        if (!distinct) continue;
        d.cols[npick++] = Vivid(c.r, c.g, c.b);
    }
    if (npick == 0) d.cols[0] = d.vibe;
    for (int k = npick; k < 3; k++) d.cols[k] = RotateColor(d.cols[0], k);
}

void Request(const Song& s, const std::wstring& key) {
    {
        std::lock_guard<std::mutex> lk(g_artMx);
        if (g_asked.count(key)) return;
        g_asked.insert(key);
    }
    HWND h = wnd;
    std::wstring path = s.path;
    std::thread([h, key, path] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto* d = new ArtData();
        d->key = key;
        std::wstring file = CoverFile(key);
        bool have = DecodeBgra(file, d->w, d->h, d->px);
        if (!have) {
            have = ShellThumb(path, d->w, d->h, d->px);
            if (have) SaveBgraPng(file, d->w, d->h, d->px.data());
        }
        if (have && d->w && d->h) GlowFrom(d->px, d->w, d->h, *d);
        CoUninitialize();
        if (!have) {
            delete d;
            if (h) PostMessageW(h, WM_ART_FAIL, 0, 0);
            return;
        }
        if (h) {
            if (!PostMessageW(h, WM_ART, 0, (LPARAM)d)) delete d;
        } else delete d;
    }).detach();
}

}  // namespace

ID2D1Bitmap* Art(const Song& s) {
    std::wstring key = s.cover.empty() ? CoverKey(s) : s.cover;
    {
        std::lock_guard<std::mutex> lk(g_artMx);
        auto it = g_art.find(key);
        if (it != g_art.end()) return it->second.bmp;
    }
    Request(s, key);
    return nullptr;
}

ID2D1Bitmap* ArtGlow(const Song& s) {
    std::wstring key = s.cover.empty() ? CoverKey(s) : s.cover;
    std::lock_guard<std::mutex> lk(g_artMx);
    auto it = g_art.find(key);
    return it != g_art.end() ? it->second.glow : nullptr;
}

D2D1_COLOR_F ArtAvg(const Song& s) {
    std::wstring key = s.cover.empty() ? CoverKey(s) : s.cover;
    std::lock_guard<std::mutex> lk(g_artMx);
    auto it = g_art.find(key);
    if (it != g_art.end()) return it->second.avg;
    return Rgb(226, 74, 116);
}

D2D1_COLOR_F ArtVibe(const Song& s) {
    std::wstring key = s.cover.empty() ? CoverKey(s) : s.cover;
    std::lock_guard<std::mutex> lk(g_artMx);
    auto it = g_art.find(key);
    if (it != g_art.end()) return it->second.vibe;
    return Rgb(236, 38, 84);
}

void ArtColors(const Song& s, D2D1_COLOR_F out[3]) {
    std::wstring key = s.cover.empty() ? CoverKey(s) : s.cover;
    std::lock_guard<std::mutex> lk(g_artMx);
    auto it = g_art.find(key);
    if (it != g_art.end()) {
        for (int k = 0; k < 3; k++) out[k] = it->second.cols[k];
        return;
    }
    out[0] = Rgb(236, 38, 84);
    out[1] = Rgb(120, 60, 220);
    out[2] = Rgb(40, 140, 230);
}

void ArtMessage(LPARAM l) {
    ArtData* d = (ArtData*)l;
    if (!d) return;
    if (!rt) {  // ainda sem alvo de desenho: tenta de novo no próximo quadro
        {
            std::lock_guard<std::mutex> lk(g_artMx);
            g_asked.erase(d->key);
        }
        delete d;
        return;
    }
    ArtBmp a;
    a.avg = d->avg;
    a.vibe = d->vibe;
    for (int k = 0; k < 3; k++) a.cols[k] = d->cols[k];
    if (rt && d->w && d->h) {
        D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        rt->CreateBitmap(D2D1::SizeU(d->w, d->h), d->px.data(), d->w * 4, bp, &a.bmp);
        if (d->gw && d->gh) rt->CreateBitmap(D2D1::SizeU(d->gw, d->gh), d->glow.data(), d->gw * 4, bp, &a.glow);
    }
    {
        std::lock_guard<std::mutex> lk(g_artMx);
        auto it = g_art.find(d->key);
        if (it != g_art.end()) {
            if (it->second.bmp) it->second.bmp->Release();
            if (it->second.glow) it->second.glow->Release();
            it->second = a;
        } else g_art[d->key] = a;
    }
    delete d;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void ArtFail(LPARAM) {
    // marca como "sem capa": evita uma thread por quadro
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void ArtReset() {
    std::lock_guard<std::mutex> lk(g_artMx);
    for (auto& [k, a] : g_art) {
        if (a.bmp) a.bmp->Release();
        if (a.glow) a.glow->Release();
    }
    g_art.clear();
    g_asked.clear();
}

void ArtRetry(const std::wstring& key) {
    std::lock_guard<std::mutex> lk(g_artMx);
    g_asked.erase(key);
}

bool SaveArtPng(const std::wstring& file, const BYTE* data, size_t n) {
    if (!data || !n) return false;
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) return false;
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* cv = nullptr;
    bool ok = false;
    if (SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, (DWORD)n)) &&
        SUCCEEDED(wic->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(wic->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0;
        if (SUCCEEDED(cv->GetSize(&w, &h)) && w && h && (uint64_t)w * h < 64u * 1024 * 1024) {
            std::vector<BYTE> px((size_t)w * h * 4);
            if (SUCCEEDED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) {
                CreateDirectoryW(CoverDir().c_str(), nullptr);
                ok = SaveBgraPng(file, w, h, px.data());
            }
        }
    }
    if (cv) cv->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    if (st) st->Release();
    wic->Release();
    return ok;
}

ID2D1Bitmap* ArtFile(const std::wstring& file) {
    if (file.empty() || !rt) return nullptr;
    std::wstring key = std::wstring(L"\x1fFILE:") + Lower(file);
    {
        std::lock_guard<std::mutex> lk(g_artMx);
        auto it = g_art.find(key);
        if (it != g_art.end()) return it->second.bmp;
    }
    UINT w = 0, h = 0;
    std::vector<BYTE> px;
    if (!DecodeBgra(file, w, h, px)) return nullptr;
    ArtBmp a;
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, bp, &a.bmp)) || !a.bmp) return nullptr;
    {
        std::lock_guard<std::mutex> lk(g_artMx);
        g_art[key] = a;
    }
    return a.bmp;
}

void DrawArtRounded(ID2D1Bitmap* b, D2D1_RECT_F r, float rad) {
    if (!b) {
        Fill(r, Rgb(36, 29, 32), rad);
        wchar_t g[2] = { 0xEC4F, 0 };
        Text(g, Fmt(20, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, false, IconFamily()), r, Rgb(120, 111, 116));
        return;
    }
    ID2D1Factory* fac = nullptr;
    rt->GetFactory(&fac);
    if (!fac) { rt->DrawBitmap(b, r); return; }
    ID2D1RoundedRectangleGeometry* geo = nullptr;
    if (SUCCEEDED(fac->CreateRoundedRectangleGeometry(D2D1::RoundedRect(r, rad, rad), &geo)) && geo) {
        rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), geo), nullptr);
        rt->DrawBitmap(b, r, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        rt->PopLayer();
        geo->Release();
    } else rt->DrawBitmap(b, r);
    fac->Release();
}

void DrawArtCircle(ID2D1Bitmap* b, D2D1_RECT_F r) {
    if (!b) {
        Circle({ (r.left + r.right) / 2, (r.top + r.bottom) / 2 }, (r.right - r.left) / 2, Rgb(36, 29, 32), true);
        wchar_t g[2] = { 0xE77B, 0 };
        Text(g, Fmt(26, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, false, IconFamily()), r, Rgb(120, 111, 116));
        return;
    }
    ID2D1Factory* fac = nullptr;
    rt->GetFactory(&fac);
    if (!fac) { rt->DrawBitmap(b, r); return; }
    D2D1_ELLIPSE e{ { (r.left + r.right) / 2, (r.top + r.bottom) / 2 }, (r.right - r.left) / 2, (r.bottom - r.top) / 2 };
    ID2D1EllipseGeometry* geo = nullptr;
    if (SUCCEEDED(fac->CreateEllipseGeometry(e, &geo)) && geo) {
        rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), geo), nullptr);
        rt->DrawBitmap(b, r, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        rt->PopLayer();
        geo->Release();
    } else rt->DrawBitmap(b, r);
    fac->Release();
}

void DrawGlow(const Song& s, D2D1_RECT_F area, bool dark) {
    ID2D1Bitmap* g = ArtGlow(s);
    D2D1_COLOR_F avg = ArtAvg(s);
    if (g) {
        rt->DrawBitmap(g, area, dark ? 0.42f : 0.30f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        D2D1_GRADIENT_STOP st[3] = {
            { 0, D2D1::ColorF(avg.r, avg.g, avg.b, dark ? 0.20f : 0.12f) },
            { 0.55f, D2D1::ColorF(avg.r * 0.6f, avg.g * 0.5f, avg.b * 0.7f, dark ? 0.10f : 0.05f) },
            { 1, D2D1::ColorF(0, 0, 0, 0) } };
        ID2D1GradientStopCollection* sc = nullptr;
        ID2D1RadialGradientBrush* rb = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 3, &sc)) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(
                { (area.left + area.right) / 2, area.top + (area.bottom - area.top) * 0.25f },
                { 0, 0 }, (area.right - area.left) * 0.7f, (area.bottom - area.top) * 0.8f), sc, &rb))) {
            rt->FillRectangle(area, rb);
        }
        if (rb) rb->Release();
        if (sc) sc->Release();
    }
    // fade para o fundo: o texto continua legível
    D2D1_COLOR_F bg = dark ? Rgb(30, 30, 30) : Rgb(255, 255, 255);
    D2D1_GRADIENT_STOP gs[3] = {
        { 0, D2D1::ColorF(bg.r, bg.g, bg.b, dark ? 0.15f : 0.20f) },
        { 0.45f, D2D1::ColorF(bg.r, bg.g, bg.b, 0) },
        { 1, D2D1::ColorF(bg.r, bg.g, bg.b, dark ? 0.82f : 0.86f) } };
    ID2D1GradientStopCollection* sc = nullptr;
    ID2D1LinearGradientBrush* lb = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 3, &sc)) &&
        SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ area.left, area.top }, { area.left, area.bottom }), sc, &lb))) {
        rt->FillRectangle(area, lb);
    }
    if (lb) lb->Release();
    if (sc) sc->Release();
}

}  // namespace musica
