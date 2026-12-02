/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Interface: macOS Tahoe / Liquid Glass. Barra lateral de vidro, cabeçalho com capa grande,
// cartão de faixas translúcido, doca flutuante do player e brilho ambiente da capa.
#include "musica.h"
#include "../comum/vidro.h"

namespace musica {
namespace {

const float M = 12;        // margem externa dos cartões
const float SIDEW = 246;   // largura da barra lateral
const float DOCKH = 68;    // altura da doca do player
const float ROWH = 50;     // linha da lista de faixas (capa de 36 px + respiro)
const float THUMBH = 36;   // miniatura arredondada da capa em cada linha
const float SIDEPAD = 14;

// Cantos concêntricos e mais justos do Golden Gate: janela 14 → cartões 12 → doca 14.
const float R_OUT = 14;
const float R_CARD = 12;
const float R_DOCK = 14;

IDWriteTextFormat *g_side, *g_sideR, *g_sideB, *g_sideBR, *g_sec, *g_head, *g_headR, *g_row, *g_rowR, *g_rowB,
    *g_small, *g_smallR, *g_icon, *g_iconS, *g_iconBig, *g_lcd, *g_lcdR, *g_lcdSub, *g_lcdSubR, *g_title, *g_titleR,
    *g_album, *g_albumR, *g_time, *g_timeR, *g_big, *g_bigR, *g_pill, *g_pillR, *g_pillN, *g_pillNR, *g_field, *g_fieldR,
    *g_lyric, *g_lyricR, *g_lyricB, *g_lyricBR, *g_lyricBig, *g_modal, *g_modalR;

float g_rowTop = 0;
float g_cardTop = 0, g_cardBottom = 0;
bool g_capture = false;
bool g_dark = true;  // tema resolvido do quadro atual

// ---------- estado do tema/entrada/animações ----------
float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float EaseOutCubic(float t) { t = Clamp01(t); float u = 1 - t; return 1 - u * u * u; }
float EaseInOutCubic(float t) { t = Clamp01(t); return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2; }
float EaseOutBack(float t) { t = Clamp01(t); float u = t - 1; return 1 + 2.70158f * u * u * u + 1.70158f * u * u; }

D2D1_COLOR_F Mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                        a.a + (b.a - a.a) * t);
}
float ColorDist(D2D1_COLOR_F a, D2D1_COLOR_F b) {
    float dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
    return std::sqrt(dr * dr + dg * dg + db * db);
}
// preenchimento neutro que acompanha o tema (branco no escuro, preto no claro)
D2D1_COLOR_F W(float a) { return g_dark ? Rgb(255, 255, 255, a) : Rgb(0, 0, 0, a * 0.82f); }

// brilho ambiente com crossfade de 650 ms entre as capas (três cores dominantes)
D2D1_COLOR_F g_ambShown[3] = {
    { 0.92f, 0.15f, 0.30f, 1 }, { 0.55f, 0.20f, 0.85f, 1 }, { 0.20f, 0.55f, 0.90f, 1 } };
D2D1_COLOR_F g_ambFrom[3] = {
    { 0.92f, 0.15f, 0.30f, 1 }, { 0.55f, 0.20f, 0.85f, 1 }, { 0.20f, 0.55f, 0.90f, 1 } };
D2D1_COLOR_F g_ambTo[3] = {
    { 0.92f, 0.15f, 0.30f, 1 }, { 0.55f, 0.20f, 0.85f, 1 }, { 0.20f, 0.55f, 0.90f, 1 } };
double g_ambT0 = -100;
bool g_ambInit = false;
bool AmbAnimating() { return g_ambInit && (g_tick - g_ambT0) < 0.65; }

// mola criticamente amortecida (passo fixo de 1/60 s): usada na pílula e no "pop" dos botões.
float SpringTo(float& cur, float& vel, float target, float smoothTime = 0.09f) {
    const float dt = 1.f / 60.f;
    float omega = 2.f / std::max(0.01f, smoothTime);
    float x = omega * dt;
    float ex = 1.f / (1.f + x + 0.48f * x * x + 0.235f * x * x * x);
    float change = cur - target;
    float temp = (vel + omega * change) * dt;
    vel = (vel - omega * temp) * ex;
    return target + (change + temp) * ex;
}

D2D1_RECT_F ScaleRect(D2D1_RECT_F r, float s) {
    float cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    float hw = (r.right - r.left) * 0.5f * s, hh = (r.bottom - r.top) * 0.5f * s;
    return D2D1::RectF(cx - hw, cy - hh, cx + hw, cy + hh);
}

// pílula deslizante das abas (mola de ~180 ms) e "pop" tátil dos botões
float g_tabL = 0, g_tabR = 0, g_tabVL = 0, g_tabVR = 0;
bool g_tabInit = false;
const int POPN = 24;
float g_popS[POPN], g_popV[POPN];
bool g_popInit = false;
bool g_mouseDown = false;
int g_pressKind = -1, g_pressArg = -1;

float PopScale(int slot, D2D1_RECT_F r, int kind, int arg) {
    if (!g_popInit) {
        for (int i = 0; i < POPN; i++) { g_popS[i] = 1.f; g_popV[i] = 0.f; }
        g_popInit = true;
    }
    if (slot < 0 || slot >= POPN) return 1.f;
    bool hov = In(r, g_hoverX, g_hoverY);
    bool down = hov && g_mouseDown && g_pressKind == kind && (arg < 0 || g_pressArg == arg);
    float target = down ? 0.95f : hov ? 1.04f : 1.0f;
    g_popS[slot] = SpringTo(g_popS[slot], g_popV[slot], target, 0.07f);
    if (std::fabs(g_popS[slot] - target) > 0.002f || std::fabs(g_popV[slot]) > 0.01f) g_anim = true;
    return g_popS[slot];
}

// transição de vista (200 ms, ease-out + deslize de 12 px)
double g_viewT0 = -100;

// tela cheia: alvo + progresso (abre e fecha com escala/fade de 240 ms)
bool g_ovTarget = false;
double g_ovT0 = -100;
float g_ovFrom = 0;
int g_ovPane = 0;  // tela cheia: 0 = Letras, 1 = A seguir
float g_ovLyricScroll = 0, g_ovLyricVel = 0;
// Rolagem manual da coluna de letras: roda do mouse, arrasto e retomada automática (3 s).
D2D1_RECT_F g_ovLyricRect = D2D1::RectF(0, 0, 0, 0);
double g_ovLyricManualT0 = -100;
bool g_ovLyricDragDown = false, g_ovLyricDragging = false;
float g_ovLyricDragY0 = 0, g_ovLyricScroll0 = 0;
float OvLyricLineH() { return LyricsTimed() ? 64.f : 54.f; }
float OvLyricMaxScroll() {
    float lineH = OvLyricLineH();
    float total = (float)g_lyrics.size() * lineH;
    if (LyricsTimed()) return std::max(0.f, total - lineH);
    return std::max(0.f, total - (g_ovLyricRect.bottom - g_ovLyricRect.top) + lineH * 0.5f);
}
float OverlayProgress() {
    float t = Clamp01((float)((g_tick - g_ovT0) / 0.24));
    return Clamp01(g_ovFrom + ((g_ovTarget ? 1.f : 0.f) - g_ovFrom) * EaseOutCubic(t));
}
bool ViewAnimating() { return (g_tick - g_viewT0) < 0.20; }
float ViewProgress() { return EaseOutCubic((float)((g_tick - g_viewT0) / 0.20)); }

// ---------- micro-interações (2026) ----------
float g_scrubK = 0, g_scrubVel = 0;      // 0 = 4 px, 1 = 8 px na barra de progresso
double g_scrubHotT = -100;
bool g_scrubDrag = false;
D2D1_RECT_F g_scrubHover = D2D1::RectF(0, 0, 0, 0);
float g_shufS = 1, g_shufV = 0, g_repS = 1, g_repV = 0;
double g_shufT0 = -100, g_repT0 = -100;
float g_playPulseS = 1, g_playPulseV = 0;
double g_playPulseT0 = -100;
float g_playMorph = 1;                   // 0 = triângulo (pausado), 1 = duas barras (tocando)
double g_playMorphT0 = -100;
int g_morphTarget = 0;
float g_morphAt0 = 1;

void PlayMorphSet(bool playing) {
    g_morphAt0 = g_playMorph;
    g_morphTarget = playing ? 1 : 0;
    g_playMorphT0 = g_tick;
    g_playPulseT0 = g_tick;
    g_playPulseS = 1;
    g_playPulseV = 0;
    g_anim = true;
}
float PlayMorph() {
    float t = Clamp01((float)((g_tick - g_playMorphT0) / 0.20));
    g_playMorph = g_morphAt0 + (g_morphTarget - g_morphAt0) * EaseInOutCubic(t);
    if (t < 1.f) g_anim = true;
    return g_playMorph;
}
float PlayBounce() {
    double t = g_tick - g_playPulseT0;
    if (t < 0 || t > 0.70) return 1.f;
    g_anim = true;
    // mola sub-amortecida: 0,92 na origem, pico ~1,05 e assentamento em 1,00
    return 1.f - 0.08f * (float)(std::exp(-3.1 * t) * std::cos(19.5 * t));
}

// ---------- arraste das linhas da lista (mola de ~180 ms) ----------
std::vector<float> g_rowOff, g_rowVel;
std::vector<float> g_rowOffV;
void RowOffsetEnsure(int n) {
    if ((int)g_rowOff.size() != n) { g_rowOff.assign(n, 0.f); g_rowVel.assign(n, 0.f); }
}
float RowOffset(int k, int n) {
    RowOffsetEnsure(n);
    float target = 0;
    if (g_dragActive && g_view == 5 && g_dragFrom >= 0 && g_dragTo >= 0) {
        if (g_dragFrom < g_dragTo && k > g_dragFrom && k <= g_dragTo) target = -ROWH;
        else if (g_dragFrom > g_dragTo && k >= g_dragTo && k < g_dragFrom) target = ROWH;
    }
    g_rowOff[k] = SpringTo(g_rowOff[k], g_rowVel[k], target, 0.11f);
    if (std::fabs(g_rowOff[k] - target) > 0.2f || std::fabs(g_rowVel[k]) > 1.f) g_anim = true;
    return g_rowOff[k];
}
void RowOffsetReset() { g_rowOff.clear(); g_rowVel.clear(); }

// campos desenhados por nós (nada de EDIT branco do Windows)
enum { IN_NONE, IN_SEARCH, IN_NEWLIST, IN_EDITNAME, IN_EDITDESC };
struct InputBox {
    int kind = IN_NONE, anchor = 0;
    std::wstring text;
    D2D1_RECT_F rect{};
};
InputBox g_input;
std::wstring g_pendingAdd;  // faixa que será adicionada à lista criada pelo campo "Nova Lista"
double g_caretT = 0;
bool InputOn() { return g_input.kind != IN_NONE; }

D2D1_RECT_F NewListPill() {
    D2D1_SIZE_F sz = Size();
    D2D1_RECT_F s = D2D1::RectF(M, M, M + SIDEW, sz.height - M - DOCKH - M);
    return D2D1::RectF(s.left + SIDEPAD, s.bottom - 98, s.left + SIDEW - SIDEPAD, s.bottom - 60);
}

// Primeira linha de conteúdo: abaixo da barra unificada (WacOSWindow.dll) ou dos nossos semáforos.
float ContentY() { return BAR > 0 ? BAR + 10 : 56; }

enum {
    H_VIEW = 1, H_ROW = 2, H_ALBUM = 3, H_ARTIST = 4, H_TRANSPORT = 5, H_PROGRESS = 6, H_VOLUME = 7, H_BACK = 8,
    H_SEARCH = 20, H_SORT = 21, H_PLAYLIST = 30, H_NEW = 31, H_FAV = 32, H_EXPAND = 33, H_CLOSE = 34,
    H_EQ = 35, H_XFADE = 36, H_OPROGRESS = 37, H_OVOLUME = 38, H_BAND = 39, H_IMPORT = 42, H_EXPORT = 43,
    H_FOLDER = 44, H_HOME = 50, H_NAV_BACK = 51, H_NAV_FWD = 52, H_CHOOSEFOLDER = 53, H_PLAYALL = 54,
    H_SHUFFLEALL = 55, H_DOTS = 56, H_MIN = 57, H_MAX = 58, H_QUEUE = 59, H_FILTER = 60,
    H_WCLOSE = 61, H_WMIN = 62, H_WMAX = 63, H_INPUT = 64,
    H_SETTINGS = 70, H_LYRICS = 71, H_OLYRICS = 72, H_LYRICLINE = 73, H_EDITPLAYLIST = 74,
    H_EDITNAME = 75, H_EDITDESC = 76, H_EDITCOVER = 77, H_EDITSAVE = 78, H_EDITCANCEL = 79,
    H_THEME = 80, H_LANG = 81, H_SETCLOSE = 82, H_MODALBG = 83, H_EDITCLOSE = 84, H_OUPNEXT = 85,
    H_EQCLOSE = 86, H_EQTOGGLE = 87, H_EQPRESET = 88
};

struct C {
    D2D1_COLOR_F text, gray, pink, line, bg, card, glass, glassLine;
    D2D1_COLOR_F sub, sideFill, sideLine, cardFill, cardLine, dockFill, dockLine;
};

C Theme(bool dark) {
    // Vidro fosco de verdade: o fundo desfocado aparece através dos painéis.
    // Escuro #141114 a 72 %; claro #F5F5F7 a 78 % (valores do Golden Gate 2026).
    C c;
    if (dark) {
        c.text = Rgb(255, 255, 255);
        c.gray = Rgb(160, 154, 158);
        c.sub = Rgb(212, 206, 210, 0.88f);
        c.pink = Rgb(250, 45, 72);
        c.line = Rgb(255, 255, 255, 0.07f);
        c.bg = Rgb(12, 10, 12);
        c.card = Rgb(255, 255, 255, 0.05f);
        c.glass = Rgb(20, 17, 20, 0.72f);
        c.glassLine = Rgb(255, 255, 255, 0.16f);
        c.sideFill = Rgb(20, 17, 20, 0.72f);
        c.sideLine = Rgb(255, 255, 255, 0.16f);
        c.cardFill = Rgb(20, 17, 20, 0.72f);
        c.cardLine = Rgb(255, 255, 255, 0.10f);
        c.dockFill = Rgb(20, 17, 20, 0.74f);
        c.dockLine = Rgb(255, 255, 255, 0.20f);
    } else {
        c.text = Rgb(29, 29, 31);         // #1D1D1F
        c.gray = Rgb(110, 110, 115);      // #6E6E73
        c.sub = Rgb(60, 60, 67, 0.86f);
        c.pink = Rgb(250, 45, 72);
        c.line = Rgb(0, 0, 0, 0.08f);
        c.bg = Rgb(242, 242, 245);
        c.card = Rgb(255, 255, 255, 0.42f);
        c.glass = Rgb(245, 245, 247, 0.78f);
        c.glassLine = Rgb(0, 0, 0, 0.09f);
        c.sideFill = Rgb(245, 245, 247, 0.78f);
        c.sideLine = Rgb(0, 0, 0, 0.09f);
        c.cardFill = Rgb(245, 245, 247, 0.78f);
        c.cardLine = Rgb(0, 0, 0, 0.07f);
        c.dockFill = Rgb(245, 245, 247, 0.80f);
        c.dockLine = Rgb(0, 0, 0, 0.10f);
    }
    return c;
}

void FR(D2D1_RECT_F r, D2D1_COLOR_F c, float rad = 0) {
    float m = std::min(r.right - r.left, r.bottom - r.top) / 2;
    Fill(r, c, std::min(rad, std::max(0.f, m)));
}

void Border(D2D1_RECT_F r, float rad, D2D1_COLOR_F c, float w = 1.f) {
    br->SetColor(c);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br, w);
}

void TextA(const std::wstring& s, IDWriteTextFormat* ltr, IDWriteTextFormat* rtl, D2D1_RECT_F r, D2D1_COLOR_F c) {
    Text(s, IsRtl(s) && rtl ? rtl : ltr, r, c);
}

// Cartão de vidro com sombra curta e brilho especular na borda.
void GlassCard(D2D1_RECT_F r, D2D1_COLOR_F fill, float rad, float lineA, bool dark) {
    for (int k = 6; k >= 1; k--) {
        br->SetColor(Rgb(0, 0, 0, dark ? 0.045f : 0.025f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left - k * 0.35f, r.top + k * 0.9f, r.right + k * 0.35f, r.bottom + k * 1.4f),
                                                   rad + k, rad + k), br);
    }
    // cursor-reactive spotlight sutil
    if (In(r, g_hoverX, g_hoverY)) {
        D2D1_GRADIENT_STOP sp[2] = { { 0, Rgb(255, 255, 255, 0.06f) }, { 1, Rgb(255, 255, 255, 0) } };
        ID2D1GradientStopCollection* sc = nullptr;
        ID2D1RadialGradientBrush* rb = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(sp, 2, &sc)) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({ g_hoverX, g_hoverY }, { 0, 0 }, 120.f, 120.f), sc, &rb))) {
            rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr), nullptr);
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), rb);
            rt->PopLayer();
        }
        if (rb) rb->Release();
        if (sc) sc->Release();
    }
    Fill(r, fill, rad);
    vidro::Borda(rt, r, rad, 1, dark, 0.9f, false, 1.f);
    // fio especular nítido de 1 px: claro em cima, some embaixo (refração de vidro curvo)
    {
        float topA = std::min(0.30f, 0.18f + lineA);
        D2D1_GRADIENT_STOP gs[3] = { { 0, Rgb(255, 255, 255, topA) }, { 0.45f, Rgb(255, 255, 255, topA * 0.20f) },
                                     { 1, Rgb(255, 255, 255, 0.05f) } };
        ID2D1GradientStopCollection* sc = nullptr;
        ID2D1LinearGradientBrush* lb = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 3, &sc)) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ r.left, r.top }, { r.left, r.bottom }), sc, &lb))) {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), lb, 1.f);
        }
        if (lb) lb->Release();
        if (sc) sc->Release();
    }
    // reflexo especular do canto superior esquerdo: entra uns px no vidro e cai depressa
    {
        D2D1_POINT_2F c = { r.left + 26, r.top + 12 };
        D2D1_GRADIENT_STOP gs[2] = { { 0, Rgb(255, 255, 255, dark ? 0.10f : 0.34f) }, { 1, Rgb(255, 255, 255, 0) } };
        ID2D1GradientStopCollection* sc = nullptr;
        ID2D1RadialGradientBrush* rb = nullptr;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &sc)) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(c, { 0, 0 }, 140.f, 46.f), sc, &rb))) {
            rt->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
            rt->FillRectangle(D2D1::RectF(r.left, r.top, r.right, r.top + 48), rb);
            rt->PopAxisAlignedClip();
        }
        if (rb) rb->Release();
        if (sc) sc->Release();
    }
}

std::wstring ViewName() {
    switch (g_view) {
    case 0: return TrPick(L"Recentes", L"Recently Added");
    case 1: return g_artistSel.empty() ? Tr(L"Artistas") : g_artistSel;
    case 2: return g_albumSel.empty() ? Tr(L"Álbuns") : g_albumSel;
    case 3: return TrPick(L"Músicas", L"Songs");
    case 4: return TrPick(L"Favoritos", L"Favorites");
    case 5: return g_playlistSel;
    }
    return TrPick(L"Músicas", L"Songs");
}

std::vector<std::wstring> Albums() {
    std::vector<std::wstring> v;
    std::set<std::wstring> seen;
    for (auto& s : g_songs) {
        if (!g_artistSel.empty() && s.artist != g_artistSel) continue;
        if (!g_search.empty() && !Matches(s.album) && !Matches(s.artist)) continue;
        if (seen.insert(Lower(s.album)).second) v.push_back(s.album);
    }
    std::sort(v.begin(), v.end(), [](const std::wstring& a, const std::wstring& b) { return Lower(a) < Lower(b); });
    return v;
}

std::vector<std::wstring> Artists() {
    std::vector<std::wstring> v;
    std::set<std::wstring> seen;
    for (auto& s : g_songs) {
        if (!g_search.empty() && !Matches(s.artist) && !Matches(s.album)) continue;
        if (seen.insert(Lower(s.artist)).second) v.push_back(s.artist);
    }
    std::sort(v.begin(), v.end(), [](const std::wstring& a, const std::wstring& b) { return Lower(a) < Lower(b); });
    return v;
}

const Song* FirstOfAlbum(const std::wstring& album) {
    for (auto& s : g_songs) if (s.album == album) return &s;
    return nullptr;
}
const Song* FirstOfArtist(const std::wstring& artist) {
    for (auto& s : g_songs) if (s.artist == artist) return &s;
    return nullptr;
}
int AlbumCount(const std::wstring& artist) {
    std::set<std::wstring> a;
    for (auto& s : g_songs) if (s.artist == artist) a.insert(Lower(s.album));
    return (int)a.size();
}

void DrawEq(float x, float y, float w, float h, D2D1_COLOR_F c, int n = 3) {
    float bw = std::max(2.f, w / (n * 2 - 1));
    for (int i = 0; i < n; i++) {
        float ph = (float)g_tick * 3.1f + i * 1.9f;
        float v = 0.30f + 0.70f * (0.5f + 0.5f * std::sin(ph));
        float bh = std::max(2.f, h * v);
        FR(D2D1::RectF(x + i * bw * 2, y + h - bh, x + i * bw * 2 + bw, y + h), c, bw / 2);
    }
}

void DrawListThumb(int listIndex, D2D1_RECT_F r, const C& c, bool dark, wchar_t fallback) {
    if (listIndex >= 0 && listIndex < (int)g_playlists.size() && !g_playlists[listIndex].cover.empty()) {
        if (ID2D1Bitmap* b = ArtFile(g_playlists[listIndex].cover)) { DrawArtRounded(b, r, 6); return; }
    }
    int si = listIndex >= 0 && listIndex < (int)g_listArt.size() ? g_listArt[listIndex] : -1;
    if (si >= 0 && si < (int)g_songs.size()) {
        if (ID2D1Bitmap* b = Art(g_songs[si])) { DrawArtRounded(b, r, 6); return; }
    }
    FR(r, dark ? Rgb(255, 255, 255, 0.09f) : Rgb(0, 0, 0, 0.06f), 6);
    wchar_t g[2] = { fallback, 0 };
    Text(g, g_iconS, r, c.gray);
}

std::wstring BaseName(const std::wstring& p) {
    std::wstring b = p;
    while (!b.empty() && (b.back() == L'\\' || b.back() == L'/')) b.pop_back();
    size_t s = b.find_last_of(L"\\/");
    if (s != std::wstring::npos) b = b.substr(s + 1);
    return b;
}

// ---------- fundo: vidro fosco de verdade ----------
// Os três orbes de cor da capa são rasterizados num alvo offscreen e desfocados com
// ID2D1GaussianBlur (StdDev 90–120). Nada de elipses de borda dura: o resultado é uma
// mancha contínua, opaca, que atravessa os painéis translúcidos.
void AmbientPalette(D2D1_COLOR_F out[3]) {
    D2D1_COLOR_F target[3];
    int ci = CurIndex();
    if (ci >= 0) {
        ArtColors(g_songs[ci], target);
    } else {
        target[0] = Rgb(236, 38, 84);
        target[1] = Rgb(120, 60, 220);
        target[2] = Rgb(40, 140, 230);
    }
    if (!g_ambInit) {
        g_ambInit = true;
        for (int k = 0; k < 3; k++) g_ambShown[k] = g_ambFrom[k] = g_ambTo[k] = target[k];
        g_ambT0 = g_tick - 1;
    } else {
        bool changed = false;
        for (int k = 0; k < 3; k++) if (ColorDist(target[k], g_ambTo[k]) > 0.018f) changed = true;
        if (changed) {
            for (int k = 0; k < 3; k++) { g_ambFrom[k] = g_ambShown[k]; g_ambTo[k] = target[k]; }
            g_ambT0 = g_tick;
        }
    }
    float p = Clamp01((float)((g_tick - g_ambT0) / 0.65));
    float e = EaseInOutCubic(p);
    for (int k = 0; k < 3; k++) {
        g_ambShown[k] = Mix(g_ambFrom[k], g_ambTo[k], e);
        out[k] = g_ambShown[k];
    }
}

void PaintAmbient(D2D1_SIZE_F sz, bool dark) {
    D2D1_RECT_F area = D2D1::RectF(0, 0, sz.width, sz.height);
    D2D1_COLOR_F cols[3];
    AmbientPalette(cols);
    // respiração contínua (mais forte tocando) — não só um valor estático por tema
    float live = IsPlaying() ? 1.f : 0.45f;
    float breath = 1.f + 0.030f * live * (float)std::sin(g_tick * 1.35f) +
                   0.014f * (float)std::sin(g_tick * 0.47f + 0.9f);
    ID2D1Bitmap* amb = AmbientGlass(sz, cols, dark, breath);
    if (amb) {
        // Camada extra de fluxo a 60 Hz: o bitmap é desenhado um pouco maior e desliza em
        // duas senoides lentas (±14 px), enquanto os orbes se movem dentro dele (~7,7 Hz).
        // Assim o vidro nunca parece uma foto parada, mesmo com o mouse imóvel.
        float panX = 10.f * (float)std::sin(g_tick * 0.37f) + 4.f * (float)std::sin(g_tick * 0.91f + 1.3f);
        float panY = 8.f * (float)std::cos(g_tick * 0.43f) + 3.f * (float)std::cos(g_tick * 0.79f + 0.6f);
        float m = 26.f;
        D2D1_RECT_F dst = D2D1::RectF(area.left - m + panX, area.top - m + panY,
                                      area.right + m + panX, area.bottom + m + panY);
        rt->DrawBitmap(amb, dst, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    } else {
        FR(area, dark ? Rgb(12, 10, 12) : Rgb(242, 242, 245));
    }
    DrawNoise(area);
    // vinheta para o texto respirar, mais funda nas bordas
    D2D1_GRADIENT_STOP st[3] = {
        { 0, dark ? Rgb(0, 0, 0, 0) : Rgb(0, 0, 0, 0) },
        { 0.56f, Rgb(0, 0, 0, dark ? 0.10f : 0.03f) },
        { 1, Rgb(0, 0, 0, dark ? 0.52f : 0.12f) } };
    ID2D1GradientStopCollection* sc = nullptr;
    ID2D1LinearGradientBrush* lb = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(st, 3, &sc)) &&
        SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ 0, 0 }, { 0, sz.height }), sc, &lb))) {
        rt->FillRectangle(area, lb);
    }
    if (lb) lb->Release();
    if (sc) sc->Release();
    // véu de vidro: brilho frio muito leve no alto
    D2D1_GRADIENT_STOP hs[2] = { { 0, Rgb(255, 255, 255, dark ? 0.055f : 0.30f) }, { 1, Rgb(255, 255, 255, 0) } };
    sc = nullptr; lb = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(hs, 2, &sc)) &&
        SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ 0, 0 }, { 0, sz.height * 0.36f }), sc, &lb))) {
        rt->FillRectangle(D2D1::RectF(0, 0, sz.width, sz.height * 0.36f), lb);
    }
    if (lb) lb->Release();
    if (sc) sc->Release();
}

// ---------- campos de vidro desenhados pela interface (sem EDIT branco do Windows) ----------
void InputGlass(D2D1_RECT_F r, bool focused, float maxRad = 999.f) {
    float rad = std::min((r.bottom - r.top) / 2, maxRad);
    if (focused) {
        for (int k = 3; k >= 1; k--) {
            float g = k * 2.f;
            Border(D2D1::RectF(r.left - g, r.top - g, r.right + g, r.bottom + g), rad + g,
                   Rgb(250, 45, 72, 0.11f / k), 1.8f);
        }
    }
    FR(D2D1::RectF(r.left, r.top + 2.5f, r.right, r.bottom + 4), Rgb(0, 0, 0, 0.36f), rad);
    Fill(r, Rgb(20, 14, 16, 0.80f), rad);
    Border(r, rad, focused ? Rgb(250, 45, 72, 0.58f) : Rgb(255, 255, 255, 0.14f), focused ? 1.2f : 1.f);
    Border(D2D1::RectF(r.left + 1, r.top + 1, r.right - 1, r.bottom - 1), std::max(0.f, rad - 1),
           Rgb(255, 255, 255, 0.055f), 0.6f);
}

void InputContent(D2D1_RECT_F r, bool searchIcon, wchar_t glyph, const std::wstring& placeholder,
                  bool active, const std::wstring& text) {
    float mid = (r.top + r.bottom) / 2;
    if (searchIcon) IconSearch({ r.left + 19, mid }, Rgb(160, 154, 158), 0.82f);
    else {
        wchar_t g[2] = { glyph, 0 };
        Text(g, g_iconS, D2D1::RectF(r.left + 6, r.top, r.left + 28, r.bottom), Rgb(250, 45, 72));
    }
    float left = r.left + (searchIcon ? 36 : 32);
    bool rtl = IsRtl(text);
    IDWriteTextFormat* f = rtl ? g_fieldR : g_field;
    D2D1_RECT_F tr = D2D1::RectF(left, r.top, r.right - 10, r.bottom);
    if (text.empty()) {
        Text(placeholder, g_field, tr, Rgb(160, 154, 158, 0.72f));
        if (active && fmod(g_tick, 1.05) < 0.62) FR(D2D1::RectF(left, r.top + 9, left + 1.5f, r.bottom - 9), Rgb(255, 255, 255, 0.9f), 0.75f);
    } else {
        TextA(text, g_field, g_fieldR, tr, Rgb(255, 255, 255));
        if (active && fmod(g_tick, 1.05) < 0.62) {
            float cx = rtl ? tr.right - TextW(f, text) - 1 : left + TextW(f, text) + 1;
            cx = std::clamp(cx, left, tr.right - 2);
            FR(D2D1::RectF(cx, r.top + 9, cx + 1.5f, r.bottom - 9), Rgb(255, 255, 255, 0.9f), 0.75f);
        }
    }
}

void PaintSearchPill(D2D1_RECT_F f, int anchor) {
    bool active = g_input.kind == IN_SEARCH && g_input.anchor == anchor;
    if (active) InputGlass(f, true);
    else {
        GlassField(f, true);
        if (In(f, g_hoverX, g_hoverY)) Border(f, (f.bottom - f.top) / 2, Rgb(255, 255, 255, 0.22f));
    }
    std::wstring shown = active ? g_input.text : g_search;
    InputContent(f, true, 0, TrPick(L"Buscar", L"Search"), active, shown);
    g_hits.push_back({ H_SEARCH, anchor, f });
}

void PaintNewListPill() {
    if (g_input.kind != IN_NEWLIST) return;
    D2D1_RECT_F r = NewListPill();
    Text(TrPick(L"Nova Lista", L"New Playlist"), g_small, D2D1::RectF(r.left + 4, r.top - 20, r.right, r.top - 3),
         Rgb(160, 154, 158));
    InputGlass(r, true);
    InputContent(r, false, 0xE710, TrPick(L"Nome da lista", L"Playlist name"), true, g_input.text);
    g_hits.push_back({ H_INPUT, 0, r });
}

// ---------- barra lateral ----------
void TrafficLights(float x, float y) {
    D2D1_COLOR_F cols[3] = { Rgb(255, 95, 87), Rgb(254, 188, 46), Rgb(40, 200, 64) };  // #FF5F57 / #FEBC2E / #28C840
    bool hot = In(D2D1::RectF(x - 10, y - 10, x + 2 * 20 + 10, y + 10), g_hoverX, g_hoverY);
    for (int i = 0; i < 3; i++) {
        float cx = x + i * 20;
        int kind = i == 0 ? H_WCLOSE : (i == 1 ? H_WMIN : H_WMAX);
        D2D1_RECT_F hr = D2D1::RectF(cx - 12, y - 12, cx + 12, y + 12);
        float ps = PopScale(16 + i, hr, kind, 0);
        float rad = 6.5f * ps;
        // halo translúcido (vidro Golden Gate)
        for (int g = 3; g >= 1; g--)
            Circle({ cx, y }, rad + g * 1.5f, D2D1::ColorF(cols[i].r, cols[i].g, cols[i].b, 0.055f), true);
        // disco de vidro colorido, levemente translúcido
        Circle({ cx, y }, rad, D2D1::ColorF(cols[i].r, cols[i].g, cols[i].b, 0.86f), true);
        // brilho especular interno (luz vinda de cima/esquerda)
        Circle({ cx - rad * 0.24f, y - rad * 0.30f }, rad * 0.55f, Rgb(255, 255, 255, 0.26f), true);
        Circle({ cx - rad * 0.16f, y - rad * 0.20f }, rad * 0.24f, Rgb(255, 255, 255, 0.46f), true);
        // aros: um claro por dentro, um escuro por fora
        Circle({ cx, y }, rad, Rgb(255, 255, 255, 0.34f), false, 0.8f);
        Circle({ cx, y }, rad + 0.9f, Rgb(0, 0, 0, 0.20f), false, 0.6f);
        if (hot) {
            D2D1_COLOR_F g = Rgb(70, 20, 10, 0.75f);
            if (i == 0) {
                br->SetColor(g);
                rt->DrawLine({ cx - 2.6f, y - 2.6f }, { cx + 2.6f, y + 2.6f }, br, 1.3f);
                rt->DrawLine({ cx - 2.6f, y + 2.6f }, { cx + 2.6f, y - 2.6f }, br, 1.3f);
            } else if (i == 1) {
                br->SetColor(g);
                rt->DrawLine({ cx - 3, y }, { cx + 3, y }, br, 1.3f);
            } else {
                br->SetColor(g);
                rt->DrawLine({ cx - 3, y }, { cx + 3, y }, br, 1.3f);
                rt->DrawLine({ cx, y - 3 }, { cx, y + 3 }, br, 1.3f);
            }
        }
        // área de clique generosa (24 × 24)
        g_hits.push_back({ kind, 0, hr });
    }
}

void SidePill(D2D1_RECT_F r, const std::wstring& label, bool active, bool dark, const C& c, wchar_t icon, bool search) {
    if (active) FR(r, dark ? Rgb(255, 255, 255, 0.14f) : Rgb(0, 0, 0, 0.08f), (r.bottom - r.top) / 2);
    else if (In(r, g_hoverX, g_hoverY)) FR(r, dark ? Rgb(255, 255, 255, 0.07f) : Rgb(0, 0, 0, 0.04f), (r.bottom - r.top) / 2);
    float x = r.left + 14;
    if (search) { IconSearch({ x + 7, (r.top + r.bottom) / 2 }, active ? c.text : c.gray, 0.7f); x += 24; }
    else if (icon) {
        wchar_t g[2] = { icon, 0 };
        Text(g, g_iconS, D2D1::RectF(x, r.top, x + 20, r.bottom), active ? c.pink : c.gray);
        x += 24;
    }
    TextA(label, active ? g_sideB : g_side, active ? g_sideBR : g_sideR, D2D1::RectF(x, r.top, r.right - 8, r.bottom),
          active ? c.text : c.gray);
}

// Única fonte de verdade para as pílulas de filtro: o mesmo array alimenta o desenho, o hover e o
// hit-test (padding 12 px horizontal / 6 px vertical, raio 14). Medido com o DirectWrite.
void FilterTabRects(D2D1_RECT_F out[3], float x, float y, float w) {
    const wchar_t* fl[3] = { TrPick(L"Listas", L"Playlists"), Tr(L"Álbuns"), Tr(L"Artistas") };
    float pw = (w - 12.f) / 3.f;
    for (int i = 0; i < 3; i++) {
        float slotL = x + i * (pw + 6.f), slotR = slotL + pw;
        float tw = TextW(g_pill, std::wstring(fl[i]));  // mede sempre no peso ativo: largura estável
        float pillW = tw + 24.f;
        float pillH = 28.f;   // 14 px de texto + 6 px em cima e embaixo; raio 14 = cápsula exata
        float cx = (slotL + slotR) * 0.5f;
        out[i] = D2D1::RectF(cx - pillW * 0.5f, y,
                             cx + pillW * 0.5f, y + pillH);
    }
}

void PaintSidebar(D2D1_SIZE_F sz, const C& c, bool dark) {
    D2D1_RECT_F s = D2D1::RectF(M, M, M + SIDEW, sz.height - M - DOCKH - M);
    GlassCard(s, c.sideFill, R_CARD, c.sideLine.a, dark);
    rt->PushAxisAlignedClip(s, D2D1_ANTIALIAS_MODE_ALIASED);

    float x = s.left + SIDEPAD, w = SIDEW - SIDEPAD * 2;
    TrafficLights(x + 8, s.top + 22);  // sempre desenhados por nós (o app não usa mais a barra do Windows)
    // engrenagem: Ajustes do app (tema e idioma), no alto à direita da barra lateral
    {
        D2D1_RECT_F gear = D2D1::RectF(s.right - 38, s.top + 14, s.right - 14, s.top + 38);
        float gs = PopScale(18, gear, H_SETTINGS, 0);
        D2D1_RECT_F gd = ScaleRect(gear, gs);
        if (In(gear, g_hoverX, g_hoverY)) FR(gd, W(0.10f), 12);
        wchar_t g[2] = { 0xE713, 0 };
        Text(g, g_icon, gd, In(gear, g_hoverX, g_hoverY) ? c.pink : c.gray);
        g_hits.push_back({ H_SETTINGS, 0, gear });
    }
    float y = ContentY();

    D2D1_RECT_F home = D2D1::RectF(x, y, x + w, y + 34);
    SidePill(home, TrPick(L"Início", L"Home"), g_view == 0 || g_view == 3, dark, c, 0xE80F, false);
    g_hits.push_back({ H_HOME, 0, home });
    y += 40;

    D2D1_RECT_F se = D2D1::RectF(x, y, x + w, y + 32);
    PaintSearchPill(se, 1);
    y += 38;

    // Escolher Pasta: caminho persistido em %APPDATA%\Shell\musica\pasta.txt
    D2D1_RECT_F fo = D2D1::RectF(x, y, x + w, y + 38);
    FR(fo, dark ? Rgb(255, 255, 255, 0.055f) : Rgb(0, 0, 0, 0.045f), 10);
    if (In(fo, g_hoverX, g_hoverY)) FR(fo, dark ? Rgb(255, 255, 255, 0.09f) : Rgb(0, 0, 0, 0.07f), 10);
    {
        wchar_t g[2] = { 0xE8B7, 0 };
        Text(g, g_iconS, D2D1::RectF(fo.left + 10, fo.top, fo.left + 30, fo.bottom), c.pink);
        Text(TrPick(L"Escolher Pasta", L"Choose Folder"), g_sec, D2D1::RectF(fo.left + 34, fo.top + 3, fo.right - 8, fo.top + 18), c.gray);
        TextA(BaseName(g_root), g_small, g_smallR, D2D1::RectF(fo.left + 34, fo.top + 17, fo.right - 8, fo.bottom - 2), c.text);
    }
    g_hits.push_back({ H_CHOOSEFOLDER, 0, fo });
    y += 48;

    // Sua Biblioteca
    Text(TrPick(L"Sua Biblioteca", L"Your Library"), g_sec, D2D1::RectF(x + 4, y, x + w - 40, y + 18), c.gray);
    D2D1_RECT_F add = D2D1::RectF(x + w - 28, y - 3, x + w, y + 23);
    FR(add, In(add, g_hoverX, g_hoverY) ? Rgb(255, 255, 255, 0.14f) : (dark ? Rgb(255, 255, 255, 0.06f) : Rgb(0, 0, 0, 0.05f)), 13);
    IconPlus({ (add.left + add.right) / 2, (add.top + add.bottom) / 2 }, c.pink, 6);
    g_hits.push_back({ H_NEW, 0, add });
    y += 28;

    // pastilhas de filtro: mesmo array medido para desenho, hover e hit-test
    const wchar_t* fl[3] = { TrPick(L"Listas", L"Playlists"), Tr(L"Álbuns"), Tr(L"Artistas") };
    int fv[3] = { 4, 2, 1 };
    D2D1_RECT_F tabs[3];
    FilterTabRects(tabs, x, y, w);
    int activeTab = -1;
    for (int i = 0; i < 3; i++) {
        if ((i == 0 && (g_view == 4 || g_view == 5)) || (i == 1 && g_view == 2) || (i == 2 && g_view == 1)) {
            activeTab = i;
            break;
        }
    }
    // pílula ativa deslizando com mola criticamente amortecida (~180 ms)
    if (activeTab >= 0) {
        D2D1_RECT_F tr = tabs[activeTab];
        if (!g_tabInit) {
            g_tabL = tr.left; g_tabR = tr.right; g_tabVL = g_tabVR = 0; g_tabInit = true;
        }
        g_tabL = SpringTo(g_tabL, g_tabVL, tr.left, 0.09f);
        g_tabR = SpringTo(g_tabR, g_tabVR, tr.right, 0.09f);
        if (std::fabs(g_tabL - tr.left) > 0.1f || std::fabs(g_tabR - tr.right) > 0.1f ||
            std::fabs(g_tabVL) > 0.4f || std::fabs(g_tabVR) > 0.4f) g_anim = true;
        D2D1_RECT_F pill = D2D1::RectF(g_tabL, tr.top, g_tabR, tr.bottom);
        FR(pill, Rgb(250, 45, 72, 0.20f), 14);
        Border(pill, 14, Rgb(255, 255, 255, 0.12f), 0.8f);
    } else {
        g_tabInit = false;
        g_tabVL = g_tabVR = 0;
    }
    for (int i = 0; i < 3; i++) {
        bool on = (i == activeTab);
        if (!on && In(tabs[i], g_hoverX, g_hoverY))
            FR(tabs[i], dark ? Rgb(255, 255, 255, 0.06f) : Rgb(0, 0, 0, 0.04f), 14);
        Text(fl[i], on ? g_pill : g_pillN, tabs[i], on ? c.pink : c.gray);
        g_hits.push_back({ H_FILTER, fv[i], tabs[i] });
    }
    y += 36;

    float end = s.bottom - 58;
    // Favoritos
    {
        D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + 48);
        bool on = g_view == 4;
        if (on) FR(r, dark ? Rgb(255, 255, 255, 0.10f) : Rgb(0, 0, 0, 0.05f), 10);
        else if (In(r, g_hoverX, g_hoverY)) FR(r, dark ? Rgb(255, 255, 255, 0.05f) : Rgb(0, 0, 0, 0.03f), 10);
        DrawListThumb(PlaylistIndex(FavName()), D2D1::RectF(r.left + 8, r.top + 6, r.left + 44, r.top + 42), c, dark, 0xEB52);
        Text(TrPick(L"Favoritos", L"Favorites"), g_sideB, D2D1::RectF(r.left + 54, r.top + 5, r.right - 8, r.top + 24), c.text);
        Text(TrPick(L"Lista • Você", L"Playlist • You"), g_small, D2D1::RectF(r.left + 54, r.top + 24, r.right - 8, r.top + 43), c.gray);
        g_hits.push_back({ H_VIEW, 4, r });
        y += 50;
    }
    for (int i = 0; i < (int)g_playlists.size() && y + 48 < end; i++) {
        if (!_wcsicmp(g_playlists[i].name.c_str(), FavName().c_str())) continue;
        D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + 48);
        bool on = g_view == 5 && !_wcsicmp(g_playlistSel.c_str(), g_playlists[i].name.c_str());
        if (on) FR(r, dark ? Rgb(255, 255, 255, 0.10f) : Rgb(0, 0, 0, 0.05f), 10);
        else if (In(r, g_hoverX, g_hoverY)) FR(r, dark ? Rgb(255, 255, 255, 0.05f) : Rgb(0, 0, 0, 0.03f), 10);
        DrawListThumb(i, D2D1::RectF(r.left + 8, r.top + 6, r.left + 44, r.top + 42), c, dark, 0xE8FD);
        TextA(g_playlists[i].name, g_sideB, g_sideBR, D2D1::RectF(r.left + 54, r.top + 5, r.right - 8, r.top + 24), c.text);
        Text(TrPick(L"Lista • Você", L"Playlist • You"), g_small, D2D1::RectF(r.left + 54, r.top + 24, r.right - 8, r.top + 43), c.gray);
        g_hits.push_back({ H_PLAYLIST, i, r });
        y += 50;
    }

    // rodapé: importar/exportar
    PaintNewListPill();
    float fy = s.bottom - 50;
    {
        D2D1_RECT_F r = D2D1::RectF(x + 4, fy, x + w, fy + 20);
        Text(Tr(L"Importar .m3u…"), g_small, r, c.gray);
        g_hits.push_back({ H_IMPORT, 0, r });
    }
    if (g_view == 5) {
        D2D1_RECT_F r = D2D1::RectF(x + 4, fy + 22, x + w, fy + 42);
        Text(Tr(L"Exportar lista…"), g_small, r, c.gray);
        g_hits.push_back({ H_EXPORT, 0, r });
    }
    rt->PopAxisAlignedClip();
}

// ---------- navegação superior ----------
void PaintTopNav(D2D1_RECT_F area, const C& c, bool dark) {
    float y = ContentY();
    float x = area.left + 2;
    for (int i = 0; i < 2; i++) {
        D2D1_RECT_F b = D2D1::RectF(x + i * 42, y, x + i * 42 + 34, y + 34);
        GlassButton(b, dark, In(b, g_hoverX, g_hoverY));
        wchar_t g[2] = { i == 0 ? (wchar_t)0xE76B : (wchar_t)0xE76C, 0 };
        Text(g, g_icon, b, i == 1 ? Rgb(255, 255, 255, 0.28f) : c.text);
        g_hits.push_back({ i == 0 ? H_NAV_BACK : H_NAV_FWD, 0, b });
    }
    float sx = x + 2 * 42 + 10;
    D2D1_RECT_F f = D2D1::RectF(sx, y, std::min(sx + 300, area.right - 170), y + 34);
    PaintSearchPill(f, 0);

    // Distintivo da vista: apenas informativo (sem hover/clique), texto centrado na pílula.
    std::wstring badge = ViewName();
    float bw = std::min(170.f, TextW(g_pillN, badge) + 28);
    D2D1_RECT_F bd = D2D1::RectF(area.right - 4 - bw, y + 4, area.right - 4, y + 30);
    FR(bd, dark ? Rgb(255, 255, 255, 0.10f) : Rgb(0, 0, 0, 0.06f), 13);
    Border(bd, 13, dark ? Rgb(255, 255, 255, 0.12f) : Rgb(0, 0, 0, 0.05f));
    TextA(badge, g_pillN, g_pillNR, bd, c.text);
}

// ---------- cabeçalho grande ----------
struct Hero {
    std::wstring title, sub, meta;
    std::wstring desc;
    const Song* art = nullptr;
    int count = 0;
    double secs = 0;
};

Hero HeroFor() {
    Hero h;
    const Song* art = nullptr;
    if (g_view == 2 && !g_albumSel.empty()) {
        h.title = g_albumSel;
        art = FirstOfAlbum(g_albumSel);
        h.sub = art ? art->artist : std::wstring();
        h.count = (int)g_rows.size();
    } else if (g_view == 1 && !g_artistSel.empty()) {
        h.title = g_artistSel;
        art = FirstOfArtist(g_artistSel);
        h.sub = TrPick(L"Artista", L"Artist");
        h.count = (int)g_rows.size();
    } else if (g_view == 4) {
        h.title = TrPick(L"Favoritos", L"Favorites");
        h.sub = TrPick(L"Lista • Você", L"Playlist • You");
        h.count = (int)g_rows.size();
        if (Playlist* p = ListsFind(FavName())) h.desc = p->description;
    } else if (g_view == 5) {
        h.title = g_playlistSel;
        h.sub = TrPick(L"Lista • Você", L"Playlist • You");
        h.count = (int)g_rows.size();
        if (Playlist* p = ListsFind(g_playlistSel)) h.desc = p->description;
    } else if (g_view == 2) {
        h.title = Tr(L"Álbuns");
        h.sub = TrPick(L"Sua Biblioteca", L"Your Library");
        auto al = Albums();
        h.count = (int)al.size();
        if (!al.empty()) art = FirstOfAlbum(al[0]);
    } else if (g_view == 1) {
        h.title = Tr(L"Artistas");
        h.sub = TrPick(L"Sua Biblioteca", L"Your Library");
        auto ar = Artists();
        h.count = (int)ar.size();
        if (!ar.empty()) art = FirstOfArtist(ar[0]);
    } else if (g_view == 0) {
        h.title = TrPick(L"Recentes", L"Recently Added");
        h.sub = TrPick(L"Sua Biblioteca", L"Your Library");
        h.count = (int)g_rows.size();
    } else {
        h.title = TrPick(L"Músicas", L"Songs");
        h.sub = TrPick(L"Sua Biblioteca", L"Your Library");
        h.count = (int)g_rows.size();
    }
    if (!art) {
        int ci = CurIndex();
        if (ci >= 0) art = &g_songs[ci];
    }
    if (!art && !g_rows.empty()) art = &g_songs[g_rows[0]];
    if (!art && !g_songs.empty()) art = &g_songs[0];
    h.art = art;
    for (int i : g_rows) if (i >= 0 && i < (int)g_songs.size()) h.secs += g_songs[i].secs;

    std::wstring unit;
    if (g_view == 1) unit = h.count == 1 ? Tr(L"artista") : Tr(L"artistas");
    else if (g_view == 2) unit = h.count == 1 ? Tr(L"álbum") : Tr(L"álbuns");
    else unit = h.count == 1 ? Tr(L"música") : Tr(L"músicas");
    h.meta = std::to_wstring(h.count) + L" " + unit;
    if (h.secs > 0 && g_view != 1 && g_view != 2) h.meta += L"  •  " + Mmss(h.secs);
    return h;
}

void HeroMenu(float x, float y) {
    HMENU mm = CreatePopupMenu();
    AppendMenuW(mm, MF_STRING | (g_eqOn ? MF_CHECKED : 0), 1, Tr(L"Equalizador"));
    AppendMenuW(mm, MF_STRING | (g_xfade ? MF_CHECKED : 0), 2, Tr(L"Crossfade"));
    AppendMenuW(mm, MF_SEPARATOR, 0, nullptr);
    if (g_view == 4 || g_view == 5) {
        AppendMenuW(mm, MF_STRING, 4, Tr(L"Editar Lista…"));
        AppendMenuW(mm, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(mm, MF_STRING, 3, TrPick(L"Escolher Pasta…", L"Choose Folder…"));
    float s = Sc();
    POINT p{ (LONG)(x * s), (LONG)(y * s) };
    ClientToScreen(wnd, &p);
    int cmd = TrackPopupMenu(mm, TPM_RETURNCMD, p.x, p.y, 0, wnd, nullptr);
    DestroyMenu(mm);
    if (cmd == 1) { UiEqOpen(true); }
    else if (cmd == 2) { g_xfade = !g_xfade; UiSaveSettings(); }
    else if (cmd == 3) { UiChooseFolder(); return; }
    else if (cmd == 4) {
        UiEditPlaylist(g_view == 4 ? PlaylistIndex(FavName()) : PlaylistIndex(g_playlistSel));
        return;
    }
    InvalidateRect(wnd, nullptr, FALSE);
}

void PaintHero(D2D1_RECT_F a, const C& c, bool dark) {
    Hero h = HeroFor();
    bool playlist = (g_view == 4 || g_view == 5);
    ID2D1Bitmap* cover = nullptr;
    if (playlist) {
        int li = g_view == 4 ? PlaylistIndex(FavName()) : PlaylistIndex(g_playlistSel);
        if (li >= 0 && !g_playlists[li].cover.empty()) cover = ArtFile(g_playlists[li].cover);
    }
    if (!cover && h.art) cover = Art(*h.art);
    float avail = a.bottom - a.top;
    float artSize = std::min(180.f, std::max(96.f, avail - 4));
    float artTop = a.top + (avail - artSize) / 2;
    D2D1_RECT_F artBase = D2D1::RectF(a.left + 4, artTop, a.left + 4 + artSize, artTop + artSize);
    // respiração suave (1.00 → 1.03) só enquanto toca; o layout do texto fica ancorado no tamanho base
    float breathe = IsPlaying() ? (1.0f + 0.015f + 0.015f * (float)std::sin(g_tick * 1.6f)) : 1.0f;
    D2D1_RECT_F art = ScaleRect(artBase, breathe);
    // sombra suave em várias camadas sob a capa
    for (int k = 8; k >= 1; k--) {
        br->SetColor(Rgb(0, 0, 0, dark ? 0.06f : 0.03f));
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(art.left + 4, art.top + 8 + k, art.right + 4, art.bottom + 8 + k), 16.f + k, 16.f + k), br);
    }
    FR(D2D1::RectF(art.left + 6, art.top + 12, art.right + 6, art.bottom + 12), Rgb(0, 0, 0, dark ? 0.45f : 0.16f), 16);
    DrawArtRounded(cover, art, 14);
    if (In(artBase, g_hoverX, g_hoverY)) {
        Border(artBase, 14, Rgb(250, 45, 72, 0.55f), 1.4f);
        if (playlist) g_hits.push_back({ H_EDITPLAYLIST, 0, artBase });
    }

    float tx = artBase.right + 26;
    float right = a.right - 16;
    bool actions = (right - tx) > 330;
    float titleRight = actions ? right - 96 : right;

    D2D1_RECT_F tr = D2D1::RectF(tx, artBase.top - 4, titleRight, artBase.top + 42);
    TextA(h.title, g_big, g_bigR, tr, c.text);
    if (playlist) {
        if (In(tr, g_hoverX, g_hoverY)) FR(D2D1::RectF(tr.left - 6, tr.bottom - 3, tr.right + 4, tr.bottom), Rgb(250, 45, 72, 0.55f), 1.5f);
        g_hits.push_back({ H_EDITPLAYLIST, 0, tr });
    }
    TextA(h.sub, g_album, g_albumR, D2D1::RectF(tx, artBase.top + 42, titleRight, artBase.top + 64), c.sub);
    std::wstring meta = h.meta;
    if (!h.desc.empty()) meta = h.desc + L"  •  " + meta;
    TextA(meta, g_small, g_smallR, D2D1::RectF(tx, artBase.top + 66, titleRight, artBase.top + 86), c.gray);

    float by = artBase.bottom - 36;
    D2D1_RECT_F play = D2D1::RectF(tx, by, tx + 102, by + 36);
    float pps = PopScale(0, play, H_PLAYALL, 0);
    D2D1_RECT_F playD = ScaleRect(play, pps);
    FR(playD, c.pink, 18);
    {
        wchar_t g[2] = { 0xE768, 0 };
        Text(g, g_iconS, D2D1::RectF(playD.left + 10, playD.top, playD.left + 34, playD.bottom), Rgb(255, 255, 255));
        Text(TrPick(L"Tocar", L"Play"), g_pill, D2D1::RectF(playD.left + 32, playD.top, playD.right - 8, playD.bottom), Rgb(255, 255, 255));
    }
    g_hits.push_back({ H_PLAYALL, 0, play });

    D2D1_RECT_F sh = D2D1::RectF(tx + 112, by, tx + 112 + 120, by + 36);
    float sps = PopScale(1, sh, H_SHUFFLEALL, 0);
    D2D1_RECT_F shD = ScaleRect(sh, sps);
    FR(shD, dark ? Rgb(255, 255, 255, 0.14f) : Rgb(0, 0, 0, 0.07f), 18);
    Border(shD, 18, Rgb(255, 255, 255, dark ? 0.18f : 0.55f));
    {
        wchar_t g[2] = { 0xE8B1, 0 };
        Text(g, g_iconS, D2D1::RectF(shD.left + 12, shD.top, shD.left + 36, shD.bottom), c.text);
        Text(TrPick(L"Aleatório", L"Shuffle"), g_pill, D2D1::RectF(shD.left + 34, shD.top, shD.right - 8, shD.bottom), c.text);
    }
    g_hits.push_back({ H_SHUFFLEALL, 0, sh });

    if (actions) {
        D2D1_RECT_F dots = D2D1::RectF(right - 36, artBase.top + 2, right, artBase.top + 38);
        D2D1_RECT_F heart = D2D1::RectF(right - 36 - 8 - 36, artBase.top + 2, right - 36 - 8, artBase.top + 38);
        GlassButton(heart, dark, In(heart, g_hoverX, g_hoverY));
        {
            bool fav = h.art && IsFav(h.art->path);
            wchar_t g[2] = { fav ? (wchar_t)0xEB52 : (wchar_t)0xEB51, 0 };
            Text(g, g_icon, heart, fav ? c.pink : c.text);
        }
        g_hits.push_back({ H_FAV, 0, heart });
        GlassButton(dots, dark, In(dots, g_hoverX, g_hoverY));
        {
            float cx = (dots.left + dots.right) / 2, cy = (dots.top + dots.bottom) / 2;
            for (int i = -1; i <= 1; i++) Circle({ cx + i * 6.f, cy }, 2.f, c.text, true);
        }
        g_hits.push_back({ H_DOTS, 0, dots });
    }
}

// ---------- cartão da lista de faixas ----------
void PaintTrackCard(D2D1_RECT_F card, const C& c, bool dark) {
    GlassCard(card, c.cardFill, R_CARD, c.cardLine.a, dark);
    rt->PushAxisAlignedClip(card, D2D1_ANTIALIAS_MODE_ALIASED);

    float x0 = card.left + 16;
    float numX = x0;
    float artX = numX + 26;
    float titleX = artX + THUMBH + 10;
    float artistX = card.left + (card.right - card.left) * 0.62f;
    float timeR = card.right - 16;
    float headY = card.top + 9;

    Text(L"#", g_small, D2D1::RectF(numX, headY, artX - 4, headY + 20), c.gray);
    Text(Tr(L"Título"), g_small, D2D1::RectF(titleX, headY, artistX - 10, headY + 20), c.gray);
    Text(Tr(L"Artista"), g_small, D2D1::RectF(artistX, headY, timeR - 86, headY + 20), c.gray);
    Text(TrPick(L"Tempo", L"Time"), g_smallR ? g_smallR : g_small,
         D2D1::RectF(timeR - 72, headY, timeR, headY + 20), c.gray);

    float y0 = card.top + 38 - g_scroll;
    g_rowTop = y0;
    int playing = CurIndex();
    int n = (int)g_rows.size();
    RowOffsetEnsure(n);
    auto drawRow = [&](int k, D2D1_RECT_F r, bool floating) {
        const Song& s = g_songs[g_rows[k]];
        bool hot = !floating && In(r, g_hoverX, g_hoverY);
        int sel = k == g_selRow;
        if (sel && !floating) FR(r, Rgb(250, 45, 72, 0.20f), 8);
        else if (hot) FR(r, W(0.08f), 8);
        D2D1_COLOR_F tc = sel ? Rgb(255, 255, 255) : c.text;
        D2D1_COLOR_F sc = sel ? Rgb(255, 255, 255, 0.86f) : c.gray;
        if (g_rows[k] == playing && IsPlaying()) {
            DrawEq(numX + 2, r.top + (ROWH - 14) / 2, 16, 14, c.pink);
        } else {
            int num = s.track > 0 ? s.track : k + 1;
            Text(std::to_wstring(num), g_time, D2D1::RectF(numX, r.top, artX - 4, r.top + ROWH), sc);
        }
        D2D1_RECT_F ar = D2D1::RectF(artX, r.top + (ROWH - THUMBH) / 2, artX + THUMBH, r.top + (ROWH + THUMBH) / 2);
        DrawArtRounded(Art(s), ar, 6);
        Border(ar, 6, W(0.10f), 0.8f);
        TextA(s.title, g_row, g_rowR, D2D1::RectF(titleX, r.top, artistX - 12, r.top + ROWH), tc);
        TextA(s.artist, g_row, g_rowR, D2D1::RectF(artistX, r.top, timeR - 86, r.top + ROWH), sc);
        if (IsFav(s.path)) {
            wchar_t hh[2] = { 0xEB52, 0 };
            Text(hh, g_iconS, D2D1::RectF(timeR - 82, r.top, timeR - 62, r.top + ROWH), sel ? tc : c.pink);
        }
        if (s.secs > 0) Text(Mmss(s.secs), g_timeR, D2D1::RectF(timeR - 58, r.top, timeR, r.top + ROWH), sc);
    };
    for (int k = 0; k < n; k++) {
        float off = RowOffset(k, n);
        float y = y0 + k * ROWH + off;
        D2D1_RECT_F r = D2D1::RectF(card.left + 8, y, card.right - 8, y + ROWH);
        if (r.bottom > card.top && r.top < card.bottom) {
            if (!(g_dragActive && g_view == 5 && k == g_dragFrom)) drawRow(k, r, false);
            g_hits.push_back({ H_ROW, k, r });
        }
    }
    // linha de inserção durante o arraste
    if (g_dragActive && g_view == 5 && g_dragFrom >= 0 && n > 0) {
        int to = g_dragTo >= 0 ? g_dragTo : g_dragFrom;
        float iy = y0 + to * ROWH;
        FR(D2D1::RectF(card.left + 14, iy - 1.5f, card.right - 14, iy + 1.5f), c.pink, 1.5f);
        Circle({ card.left + 13, iy }, 3.2f, c.pink, true);
    }
    // linha flutuante sob o cursor, com sombra e leve inclinação de escala
    if (g_dragActive && g_view == 5 && g_dragFrom >= 0 && g_dragFrom < n) {
        float fy = g_dragY - ROWH / 2;
        D2D1_RECT_F fr = D2D1::RectF(card.left + 8, fy, card.right - 8, fy + ROWH);
        for (int sh = 5; sh >= 1; sh--)
            FR(D2D1::RectF(fr.left - sh * 0.5f, fr.top + sh * 1.1f, fr.right + sh * 0.5f, fr.bottom + sh * 1.1f),
               Rgb(0, 0, 0, 0.045f), 9);
        FR(fr, dark ? Rgb(45, 39, 44, 0.96f) : Rgb(255, 255, 255, 0.97f), 9);
        Border(fr, 9, Rgb(250, 45, 72, 0.42f), 1.f);
        drawRow(g_dragFrom, fr, true);
    }
    if (g_rows.empty()) {
        std::wstring msg;
        if (g_scanning) msg = std::wstring(Tr(L"Lendo a biblioteca…")) + L"  " + std::to_wstring((int)g_scanCount);
        else if (!g_search.empty()) msg = Tr(L"Nenhum Resultado");
        else if (g_view == 4 || g_view == 5) msg = Tr(L"Esta lista está vazia.");
        else msg = Tr(L"Nenhuma música na pasta Música.");
        Text(msg, g_row, D2D1::RectF(card.left + 24, card.top + 90, card.right - 24, card.top + 120), c.gray);
    }
    g_contentH = 38 + (float)g_rows.size() * ROWH + 22;
    rt->PopAxisAlignedClip();
}

// ---------- grades ----------
void PaintAlbums(D2D1_RECT_F card, const C& c, bool dark) {
    GlassCard(card, c.cardFill, R_CARD, c.cardLine.a, dark);
    rt->PushAxisAlignedClip(card, D2D1_ANTIALIAS_MODE_ALIASED);
    float x0 = card.left + 18, w = card.right - card.left - 36;
    float y = card.top + 18 - g_scroll;
    auto al = Albums();
    float cell = std::clamp((w - 60) / 4, 118.f, 176.f), gap = 20;
    int cols = std::max(1, (int)((w + gap) / (cell + gap)));
    for (int i = 0; i < (int)al.size(); i++) {
        float cx = x0 + (i % cols) * (cell + gap), cy = y + (i / cols) * (cell + 58);
        D2D1_RECT_F r = D2D1::RectF(cx, cy, cx + cell, cy + cell);
        if (r.bottom > card.top - 40 && r.top < card.bottom + 40) {
            bool hot = In(r, g_hoverX, g_hoverY);
            if (hot) FR(D2D1::RectF(r.left - 6, r.top - 6, r.right + 6, r.bottom + 52),
                        dark ? Rgb(255, 255, 255, 0.06f) : Rgb(0, 0, 0, 0.04f), 18);
            FR(D2D1::RectF(r.left + 2, r.top + 5, r.right + 2, r.bottom + 5), Rgb(0, 0, 0, dark ? 0.30f : 0.10f), 14);
            const Song* first = FirstOfAlbum(al[i]);
            DrawArtRounded(first ? Art(*first) : nullptr, r, 14);
            TextA(al[i], g_rowB, g_rowR, D2D1::RectF(cx, cy + cell + 8, cx + cell, cy + cell + 26), c.text);
            if (first) TextA(first->artist, g_small, g_smallR, D2D1::RectF(cx, cy + cell + 26, cx + cell, cy + cell + 44), c.gray);
            g_hits.push_back({ H_ALBUM, i, r });
        }
        g_contentH = (cy + cell + 58 + g_scroll) - card.top + 18;
    }
    if (al.empty()) Text(Tr(L"Nenhum Resultado"), g_row, D2D1::RectF(card.left + 24, card.top + 90, card.right - 24, card.top + 120), c.gray);
    rt->PopAxisAlignedClip();
}

void PaintArtists(D2D1_RECT_F card, const C& c, bool dark) {
    GlassCard(card, c.cardFill, R_CARD, c.cardLine.a, dark);
    rt->PushAxisAlignedClip(card, D2D1_ANTIALIAS_MODE_ALIASED);
    float x0 = card.left + 18, w = card.right - card.left - 36;
    float y = card.top + 18 - g_scroll;
    auto ar = Artists();
    float cell = std::clamp((w - 60) / 4, 118.f, 168.f), gap = 22;
    int cols = std::max(1, (int)((w + gap) / (cell + gap)));
    for (int i = 0; i < (int)ar.size(); i++) {
        float cx = x0 + (i % cols) * (cell + gap), cy = y + (i / cols) * (cell + 52);
        D2D1_RECT_F r = D2D1::RectF(cx + 20, cy, cx + cell - 20, cy + cell - 40);
        if (r.bottom > card.top - 40 && r.top < card.bottom + 40) {
            bool hot = In(D2D1::RectF(cx, cy, cx + cell, cy + cell), g_hoverX, g_hoverY);
            if (hot) FR(D2D1::RectF(cx - 4, cy - 4, cx + cell + 4, cy + cell + 4),
                        dark ? Rgb(255, 255, 255, 0.06f) : Rgb(0, 0, 0, 0.04f), 18);
            FR(D2D1::RectF(r.left + 3, r.top + 5, r.right + 3, r.bottom + 5), Rgb(0, 0, 0, dark ? 0.28f : 0.10f), (r.right - r.left) / 2);
            const Song* first = FirstOfArtist(ar[i]);
            DrawArtCircle(first ? Art(*first) : nullptr, r);
            TextA(ar[i], g_rowB, g_rowR, D2D1::RectF(cx, cy + cell - 38, cx + cell, cy + cell - 18), c.text);
            wchar_t b[48];
            int na = AlbumCount(ar[i]);
            swprintf_s(b, L"%d %ls", na, na == 1 ? Tr(L"álbum") : Tr(L"álbuns"));
            Text(b, g_small, D2D1::RectF(cx, cy + cell - 18, cx + cell, cy + cell), c.gray);
            g_hits.push_back({ H_ARTIST, i, D2D1::RectF(cx, cy, cx + cell, cy + cell) });
        }
        g_contentH = (cy + cell + 52 + g_scroll) - card.top + 18;
    }
    if (ar.empty()) Text(Tr(L"Nenhum Resultado"), g_row, D2D1::RectF(card.left + 24, card.top + 90, card.right - 24, card.top + 120), c.gray);
    rt->PopAxisAlignedClip();
}

void PaintMain(D2D1_SIZE_F sz, const C& c, bool dark) {
    D2D1_RECT_F m = D2D1::RectF(M + SIDEW + M, M, sz.width - M, sz.height - M - DOCKH - M);
    PaintTopNav(m, c, dark);
    float navB = ContentY() + 36;
    float heroH = (m.bottom - m.top) < 500 ? 140.f : 180.f;
    D2D1_RECT_F hero = D2D1::RectF(m.left, navB + 14, m.right, navB + 14 + heroH);
    D2D1_RECT_F card = D2D1::RectF(m.left, hero.bottom + 14, m.right, m.bottom);
    // transição de vista: 200 ms de fade ease-out + deslize de 12 px para cima (áreas de clique fixas)
    float vp = ViewProgress();
    bool fade = vp < 0.999f;
    if (fade) {
        g_anim = true;
        rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                            D2D1::IdentityMatrix(), 0.18f + 0.82f * vp), nullptr);
    }
    float glide = 12.f * (1.f - vp);
    rt->SetTransform(D2D1::Matrix3x2F::Translation(0, glide));
    PaintHero(hero, c, dark);
    g_cardTop = card.top;
    g_cardBottom = card.bottom;
    g_contentH = 0;
    if (g_view == 1 && g_artistSel.empty()) PaintArtists(card, c, dark);
    else if (g_view == 2 && g_albumSel.empty()) PaintAlbums(card, c, dark);
    else PaintTrackCard(card, c, dark);
    if (g_contentH < 1) g_contentH = card.bottom - card.top;
    rt->SetTransform(D2D1::IdentityMatrix());
    if (fade) rt->PopLayer();
}

// ---------- ícones sólidos de transporte (Apple Music) ----------
// Triângulo e barras são geometria preenchida com cantos arredondados: nada de glifos
// vazados. A troca play/pause faz crossfade + escala + rotação curta, com mola.
void SolidTriangle(float cx, float cy, float h, D2D1_COLOR_F col) {
    // Triângulo equilátero apontando para a direita, deslocado +1,5 px para o centro óptico
    // do glifo. O contorno arredondado de 2,5 px suaviza os três vértices de uma só vez —
    // sem círculos extras colados nas pontas.
    static ID2D1StrokeStyle* round = nullptr;
    if (!round && d2d)
        d2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                           D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                               nullptr, 0, &round);
    float x = cx + 1.5f;
    float R = h * 0.57735026f;  // circumraio de um triângulo equilátero de altura h
    ID2D1PathGeometry* geo = nullptr;
    ID2D1GeometrySink* sink = nullptr;
    bool ok = d2d && SUCCEEDED(d2d->CreatePathGeometry(&geo)) && geo && SUCCEEDED(geo->Open(&sink)) && sink;
    if (ok) {
        sink->BeginFigure(D2D1::Point2F(x + R, cy), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(x - R * 0.5f, cy - h * 0.5f));
        sink->AddLine(D2D1::Point2F(x - R * 0.5f, cy + h * 0.5f));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        br->SetColor(col);
        rt->FillGeometry(geo, br);
        if (round) rt->DrawGeometry(geo, br, 2.5f, round);
    }
    if (sink) sink->Release();
    if (geo) geo->Release();
}

void SolidPause(float cx, float cy, float h, D2D1_COLOR_F col) {
    float bh = h * 0.82f, bw = h * 0.23f, gap = h * 0.24f, rad = bw * 0.5f;
    FR(D2D1::RectF(cx - gap * 0.5f - bw, cy - bh * 0.5f, cx - gap * 0.5f, cy + bh * 0.5f), col, rad);
    FR(D2D1::RectF(cx + gap * 0.5f, cy - bh * 0.5f, cx + gap * 0.5f + bw, cy + bh * 0.5f), col, rad);
}

// ---------- doca do player ----------
void TransportButtons(D2D1_RECT_F cap, const C& c, bool dark, bool big) {
    float cy = (cap.top + cap.bottom) / 2;
    bool has = CurIndex() >= 0;
    D2D1_COLOR_F off = dark ? Rgb(255, 255, 255, 0.30f) : Rgb(0, 0, 0, 0.24f);
    float spacing = big ? 44.f : 40.f;
    float start = (cap.left + cap.right) / 2 - 2 * spacing;
    struct B { int id; wchar_t g; float x; bool large; bool on; } btns[] = {
        { 0, 0xE8B1, start + 0 * spacing, false, g_shuffle },
        { 1, 0xE892, start + 1 * spacing, false, false },
        { 2, IsPlaying() ? (wchar_t)0xE769 : (wchar_t)0xE768, start + 2 * spacing, true, false },
        { 3, 0xE893, start + 3 * spacing, false, false },
        { 4, g_repeat == 2 ? (wchar_t)0xE8ED : (wchar_t)0xE8EE, start + 4 * spacing, false, g_repeat != 0 } };
    for (auto& b : btns) {
        float rad = b.large ? (big ? 22.f : 18.f) : (big ? 15.f : 13.f);
        D2D1_RECT_F r = D2D1::RectF(b.x - rad, cy - rad, b.x + rad, cy + rad);
        float ps = PopScale(10 + b.id, r, H_TRANSPORT, b.id);
        // play/pause: mola 0.92 → 1.05 → 1.00 ao trocar de estado
        if (b.large) ps *= PlayBounce();
        float rrad = rad * ps;
        D2D1_RECT_F rd = D2D1::RectF(b.x - rrad, cy - rrad, b.x + rrad, cy + rrad);
        wchar_t g[2] = { b.g, 0 };
        if (b.on) {
            // pílula vermelha com brilho pulsante (shuffle/repeat ativos)
            float pulse = 0.13f + 0.055f * (float)std::sin(g_tick * 2.5 + b.id * 1.7);
            FR(D2D1::RectF(b.x - rrad - 2, cy - rrad - 2, b.x + rrad + 2, cy + rrad + 2), Rgb(250, 45, 72, pulse), rrad + 4);
            Border(D2D1::RectF(b.x - rrad - 1, cy - rrad - 1, b.x + rrad + 1, cy + rrad + 1), rrad + 2,
                   Rgb(250, 45, 72, 0.55f), 1.f);
        }
        if (b.large) {
            D2D1_COLOR_F disc = dark ? Rgb(245, 245, 247) : Rgb(30, 30, 32);
            Circle({ b.x, cy }, rrad, disc, true);
            // metamorfose sólida: triângulo (pausado) ↔ duas barras (tocando)
            float m = PlayMorph();
            D2D1_COLOR_F solid = dark ? Rgb(24, 20, 20) : Rgb(250, 250, 252);
            float ih = rrad * (big ? 0.92f : 0.98f);
            D2D1_MATRIX_3X2_F base; rt->GetTransform(&base);
            if (m < 0.995f) {
                float k = 1.f - m;
                rt->SetTransform(D2D1::Matrix3x2F::Rotation(-14.f * m, { b.x, cy }) *
                                 D2D1::Matrix3x2F::Scale(0.84f + 0.16f * k, 0.84f + 0.16f * k, { b.x, cy }) * base);
                SolidTriangle(b.x + rrad * 0.05f, cy, ih, D2D1::ColorF(solid.r, solid.g, solid.b, solid.a * k));
                rt->SetTransform(base);
            }
            if (m > 0.005f) {
                rt->SetTransform(D2D1::Matrix3x2F::Rotation(12.f * (1.f - m), { b.x, cy }) *
                                 D2D1::Matrix3x2F::Scale(0.86f + 0.14f * m, 0.86f + 0.14f * m, { b.x, cy }) * base);
                SolidPause(b.x, cy, ih, D2D1::ColorF(solid.r, solid.g, solid.b, solid.a * m));
                rt->SetTransform(base);
            }
        } else {
            float ang = 0.f;
            if (b.id == 0 && g_shuffle) {
                double t = g_tick - g_shufT0;
                if (t >= 0 && t < 0.55) { ang = 30.f * (float)(std::sin(t * 17) * std::exp(-7 * t)); g_anim = true; }
            }
            D2D1_MATRIX_3X2_F base; rt->GetTransform(&base);
            if (ang != 0.f) rt->SetTransform(D2D1::Matrix3x2F::Rotation(ang, { b.x, cy }) * base);
            Text(g, big ? g_iconS : g_icon, rd, b.on ? c.pink : (has || b.id == 2 ? c.text : off));
            if (ang != 0.f) rt->SetTransform(base);
        }
        g_hits.push_back({ H_TRANSPORT, b.id, r });
    }
}

void PaintDock(D2D1_SIZE_F sz, const C& c, bool dark) {
    D2D1_RECT_F d = D2D1::RectF(M, sz.height - M - DOCKH, sz.width - M, sz.height - M);
    GlassCard(d, c.dockFill, R_DOCK, c.dockLine.a, dark);
    int ci = CurIndex();
    const Song* s = ci >= 0 ? &g_songs[ci] : nullptr;

    D2D1_RECT_F art = D2D1::RectF(d.left + 12, d.top + 12, d.left + 56, d.top + 56);
    DrawArtRounded(s ? Art(*s) : nullptr, art, 8);
    if (s) g_hits.push_back({ H_EXPAND, 0, art });  // único gatilho da tela cheia: clique na capa 44×44
    if (s && IsPlaying()) {
        FR(D2D1::RectF(art.left, art.bottom - 16, art.right, art.bottom), Rgb(0, 0, 0, 0.42f), 7);
        DrawEq(art.left + 12, art.bottom - 13, 20, 10, Rgb(255, 255, 255));
    }
    float lx = art.right + 12;
    if (s) {
        TextA(s->title, g_lcd, g_lcdR, D2D1::RectF(lx, d.top + 14, lx + 180, d.top + 32), c.text);
        TextA(s->artist, g_lcdSub, g_lcdSubR, D2D1::RectF(lx, d.top + 32, lx + 180, d.top + 50), c.gray);
    } else {
        Text(Tr(L"Nada tocando"), g_lcd, D2D1::RectF(lx, d.top + 16, lx + 180, d.top + 34), c.text);
        Text(Tr(L"Escolha uma música"), g_lcdSub, D2D1::RectF(lx, d.top + 34, lx + 180, d.top + 52), c.gray);
    }

    float cx = (d.left + d.right) / 2;
    TransportButtons(D2D1::RectF(cx - 100, d.top + 2, cx + 100, d.top + 42), c, dark, false);

    double pos = PosSecs(), len = std::max(LenSecs(), s ? s->secs : 0.0);
    float sw = std::min(300.f, (d.right - d.left) - 580.f);
    if (sw < 130) sw = 130;
    float bx0 = cx - sw / 2, bx1 = cx + sw / 2, bcy = d.top + 46;
    D2D1_RECT_F hot = D2D1::RectF(bx0 - 8, bcy - 14, bx1 + 8, bcy + 14);
    g_scrubK += ((In(hot, g_hoverX, g_hoverY) || g_scrubDrag ? 1.f : 0.f) - g_scrubK) * 0.22f;
    if (std::fabs(g_scrubK) > 0.002f && std::fabs(g_scrubK - 1.f) > 0.002f) g_anim = true;
    float bh = 4.f + 4.f * g_scrubK;
    D2D1_RECT_F bar = D2D1::RectF(bx0, bcy - bh / 2, bx1, bcy + bh / 2);
    FR(bar, dark ? Rgb(255, 255, 255, 0.16f) : Rgb(0, 0, 0, 0.12f), bh / 2);
    float frac = len > 0 ? (float)std::clamp(pos / len, 0.0, 1.0) : 0.f;
    if (len > 0) {
        FR(D2D1::RectF(bar.left, bar.top, bar.left + (bar.right - bar.left) * frac, bar.bottom), c.text, bh / 2);
        if (g_scrubK > 0.02f) {
            float tx = bar.left + (bar.right - bar.left) * frac;
            for (int k = 3; k >= 1; k--)
                Circle({ tx, bcy }, 4.f + 3.f * g_scrubK + k * 2.4f * g_scrubK, Rgb(250, 45, 72, 0.09f * g_scrubK), true);
            Circle({ tx, bcy }, 4.f + 3.f * g_scrubK, c.pink, true);
            Circle({ tx, bcy }, 2.4f + 1.6f * g_scrubK, Rgb(255, 255, 255, 0.92f), true);
        }
    }
    g_scrubHover = hot;
    g_hits.push_back({ H_PROGRESS, 0, hot });
    Text(Mmss(pos), g_time, D2D1::RectF(bar.left - 44, d.top + 50, bar.left - 6, d.top + 66), c.gray);
    Text(L"-" + Mmss(std::max(0.0, len - pos)), g_timeR, D2D1::RectF(bar.right + 6, d.top + 50, bar.right + 50, d.top + 66), c.gray);

    // bloco da direita: fila, coração, alto-falante e volume (sem sobreposição)
    float vw = 90.f;
    float vr = d.right - 14, vl = vr - vw;
    D2D1_RECT_F vol = D2D1::RectF(vl, d.top + 29, vr, d.top + 35);
    D2D1_RECT_F spk = D2D1::RectF(vl - 26, d.top + 21, vl - 4, d.top + 43);
    D2D1_RECT_F hb = D2D1::RectF(spk.left - 30, d.top + 21, spk.left - 6, d.top + 43);
    {
        wchar_t g[2] = { 0xE767, 0 };
        Text(g, g_iconS, spk, c.gray);
        FR(vol, dark ? Rgb(255, 255, 255, 0.16f) : Rgb(0, 0, 0, 0.12f), 3);
        FR(D2D1::RectF(vol.left, vol.top, vol.left + (vol.right - vol.left) * g_volume, vol.bottom), c.gray, 3);
        g_hits.push_back({ H_VOLUME, 0, D2D1::RectF(vol.left - 6, vol.top - 10, vol.right + 6, vol.bottom + 10) });
    }
    if (s) {
        wchar_t h[2] = { IsFav(s->path) ? (wchar_t)0xEB52 : (wchar_t)0xEB51, 0 };
        Text(h, g_icon, hb, IsFav(s->path) ? c.pink : c.gray);
        g_hits.push_back({ H_FAV, 0, hb });
    }
    // letras: painel de vidro com a linha ativa sincronizada
    {
        D2D1_RECT_F ly = D2D1::RectF(hb.left - 30, d.top + 21, hb.left - 6, d.top + 43);
        if (In(ly, g_hoverX, g_hoverY)) FR(ly, W(0.08f), 10);
        wchar_t lg[2] = { 0xE8D6, 0 };
        Text(lg, g_iconS, ly, g_lyricsOpen ? c.pink : c.gray);
        g_hits.push_back({ H_LYRICS, 0, ly });
    }
}

// ---------- tela cheia: coluna esquerda (capa/transporte) + direita (letras ou fila) ----------
void OverlayLyricsPane(D2D1_RECT_F area, const C& c, bool dark) {
    rt->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    g_ovLyricRect = area;  // alvo da roda/arrasto da coluna de letras
    static std::wstring lastLyricsFor;
    if (lastLyricsFor != g_lyricsFor) {
        lastLyricsFor = g_lyricsFor;
        g_ovLyricScroll = 0;
        g_ovLyricVel = 0;
        g_ovLyricManualT0 = -100;
    }
    if (g_lyrics.empty()) {
        std::wstring msg = g_lyricsLoading ? TrPick(L"Buscando letras…", L"Looking for lyrics…")
                                           : (g_lyricsStatus.empty() ? Tr(L"Sem letras disponíveis") : g_lyricsStatus);
        Text(msg, g_modal, D2D1::RectF(area.left, area.top + 40, area.right, area.top + 90), c.gray);
        rt->PopAxisAlignedClip();
        return;
    }
    int act = LyricActive();
    bool timed = LyricsTimed();
    float lineH = OvLyricLineH();
    float ctrY = (area.top + area.bottom) / 2;
    // Letra sem marcações: texto corrido, todas as linhas legíveis (alfa 0,85) e rolagem livre.
    // Com marcações: a linha ativa fica centralizada; roda/arrasto suspendem o automático por 3 s.
    float maxScroll = OvLyricMaxScroll();
    if (!timed) {
        g_ovLyricScroll = std::clamp(g_ovLyricScroll, 0.f, maxScroll);
        D2D1_COLOR_F col = dark ? Rgb(236, 233, 237, 0.85f) : Rgb(28, 28, 32, 0.85f);
        for (int i = 0; i < (int)g_lyrics.size(); i++) {
            float y = area.top + 6 + i * lineH - g_ovLyricScroll;
            if (y + lineH < area.top - 8 || y > area.bottom + 8) continue;
            D2D1_RECT_F r = D2D1::RectF(area.left + 10, y, area.right - 10, y + lineH - 6);
            Text(g_lyrics[i].text, g_lyricBig, r, col);
        }
        rt->PopAxisAlignedClip();
        return;
    }
    bool manual = g_ovLyricDragging || (g_tick - g_ovLyricManualT0) < 3.0;
    if (!manual) {
        float target = act >= 0 ? (float)act * lineH : 0.f;
        target = std::clamp(target, 0.f, maxScroll);
        g_ovLyricScroll = SpringTo(g_ovLyricScroll, g_ovLyricVel, target, 0.16f);
        if (std::fabs(g_ovLyricScroll - target) > 0.3f || std::fabs(g_ovLyricVel) > 1.f) g_anim = true;
    } else {
        g_ovLyricScroll = std::clamp(g_ovLyricScroll, 0.f, maxScroll);
    }
    for (int i = 0; i < (int)g_lyrics.size(); i++) {
        float y = ctrY - lineH / 2 + i * lineH - g_ovLyricScroll;
        if (y + lineH < area.top - 8 || y > area.bottom + 8) continue;
        D2D1_RECT_F r = D2D1::RectF(area.left + 10, y, area.right - 10, y + lineH - 6);
        bool on = i == act && g_lyrics[i].t >= 0;
        if (on) {
            D2D1_RECT_F rr = ScaleRect(r, 1.06f);
            for (int k = 3; k >= 1; k--)
                Text(g_lyrics[i].text, g_lyricBig, D2D1::RectF(rr.left - k, rr.top, rr.right + k, rr.bottom),
                     Rgb(250, 45, 72, 0.12f));
            Text(g_lyrics[i].text, g_lyricBig, rr, Rgb(255, 255, 255));
        } else {
            int dist = act >= 0 ? std::abs(i - act) : 6;
            // alfa contínuo pela distância ao centro: 0,35 perto → 0,15 nas bordas
            float dc = std::fabs((y + lineH * 0.5f) - ctrY) / (lineH * 3.2f);
            float a = std::max(0.15f, 0.35f - 0.20f * std::min(1.f, dc));
            D2D1_COLOR_F col = dark ? Rgb(236, 233, 237, a) : Rgb(28, 28, 32, a);
            // linhas vizinhas levemente fora de foco: dupla passada deslocada e mais fraca
            if (dist <= 2) {
                D2D1_COLOR_F soft = dark ? Rgb(236, 233, 237, a * 0.30f) : Rgb(28, 28, 32, a * 0.30f);
                Text(g_lyrics[i].text, g_lyricBig,
                     D2D1::RectF(r.left - 1.5f, r.top - 1.5f, r.right - 1.5f, r.bottom - 1.5f), soft);
                Text(g_lyrics[i].text, g_lyricBig,
                     D2D1::RectF(r.left + 1.5f, r.top + 1.5f, r.right + 1.5f, r.bottom + 1.5f), soft);
            }
            Text(g_lyrics[i].text, g_lyricBig, r, col);
        }
        if (g_lyrics[i].t >= 0) g_hits.push_back({ H_LYRICLINE, i, r });
    }
    rt->PopAxisAlignedClip();
}

void OverlayUpNextPane(D2D1_RECT_F area, const C& c, bool dark) {
    rt->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    Text(Tr(L"A seguir"), g_sec, D2D1::RectF(area.left + 4, area.top, area.right, area.top + 20), c.gray);
    float y = area.top + 30;
    int shown = 0;
    int maxRows = std::max(1, (int)((area.bottom - area.top - 34.f) / 62.f));
    for (int k = g_pos + 1; k < (int)g_queue.size() && shown < maxRows; k++) {
        int si = g_queue[k];
        if (si < 0 || si >= (int)g_songs.size()) continue;
        const Song& n = g_songs[si];
        D2D1_RECT_F r = D2D1::RectF(area.left, y, area.right, y + 58);
        if (In(r, g_hoverX, g_hoverY)) FR(r, W(0.05f), 12);
        D2D1_RECT_F ia = D2D1::RectF(r.left + 4, r.top + 8, r.left + 52, r.top + 56);
        DrawArtRounded(Art(n), ia, 9);
        Border(ia, 9, W(0.12f), 0.8f);
        TextA(n.title, g_rowB, g_sideBR, D2D1::RectF(r.left + 66, r.top + 10, r.right - 12, r.top + 32), c.text);
        TextA(n.artist, g_small, g_smallR, D2D1::RectF(r.left + 66, r.top + 32, r.right - 12, r.top + 52), c.gray);
        y += 62;
        shown++;
    }
    if (shown == 0)
        Text(TrPick(L"Nada na fila", L"Nothing up next"), g_modal,
             D2D1::RectF(area.left + 4, area.top + 40, area.right, area.top + 80), c.gray);
    rt->PopAxisAlignedClip();
}

void PaintOverlay(D2D1_SIZE_F sz, const C& c, bool dark, float opacity) {
    D2D1_RECT_F area = D2D1::RectF(0, 0, sz.width, sz.height);
    rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                        D2D1::IdentityMatrix(), opacity), nullptr);
    // máscara total: nada do conteúdo de trás (nem texto colado na borda) atravessa a tela cheia
    rt->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    // expansão/recolhimento: 0.94 → 1.00 no centro da tela (240 ms, junto com o fade)
    float ovScale = 0.94f + 0.06f * Clamp01(opacity);
    D2D1_POINT_2F ctr = { sz.width * 0.5f, sz.height * 0.5f };
    rt->SetTransform(D2D1::Matrix3x2F::Scale(ovScale, ovScale, ctr));
    // véu translúcido: o fundo ambiente desfocado continua vivo e visível atrás
    FR(area, dark ? Rgb(12, 10, 12, 0.56f) : Rgb(246, 246, 248, 0.52f));
    int ci = CurIndex();
    const Song* s = ci >= 0 ? &g_songs[ci] : nullptr;
    if (s) DrawGlow(*s, area, dark);

    D2D1_RECT_F close = D2D1::RectF(sz.width - 58, 20, sz.width - 22, 56);
    float cps = PopScale(15, close, H_CLOSE, 0);
    D2D1_RECT_F closeD = ScaleRect(close, cps);
    GlassButton(closeD, dark, In(close, g_hoverX, g_hoverY));
    wchar_t cg[2] = { 0xE70D, 0 };
    Text(cg, g_icon, closeD, c.text);
    g_hits.push_back({ H_CLOSE, 0, close });

    if (!s) {
        Text(Tr(L"Nada tocando"), g_big, D2D1::RectF(60, 100, sz.width - 60, 160), c.gray);
        rt->SetTransform(D2D1::IdentityMatrix());
        rt->PopAxisAlignedClip();
        rt->PopLayer();
        return;
    }

    // ---- coluna esquerda: capa grande, faixa, scrubber, transporte e volume ----
    float side = sz.height >= 720.f ? 280.f : std::clamp(sz.height * 0.36f, 200.f, 280.f);
    float pad = 64.f, top = std::clamp(sz.height * 0.10f, 56.f, 88.f);
    D2D1_RECT_F artBase = D2D1::RectF(pad, top, pad + side, top + side);
    float breathe = IsPlaying() ? (1.0f + 0.012f * (float)std::sin(g_tick * 1.6f)) : 1.0f;
    D2D1_RECT_F art = ScaleRect(artBase, breathe);
    FR(D2D1::RectF(art.left + 6, art.top + 12, art.right + 6, art.bottom + 12), Rgb(0, 0, 0, 0.48f), 18);
    DrawArtRounded(Art(*s), art, 16);
    Border(art, 16, Rgb(255, 255, 255, 0.14f), 0.8f);

    float lx = pad, lw = side + 34;
    float ty = artBase.bottom + 22;
    TextA(s->title, g_big, g_bigR, D2D1::RectF(lx, ty, lx + lw, ty + 44), c.text);
    TextA(s->artist, g_title, g_titleR, D2D1::RectF(lx, ty + 46, lx + lw, ty + 74), c.sub);
    TextA(s->album, g_album, g_albumR, D2D1::RectF(lx, ty + 76, lx + lw, ty + 98), c.gray);

    double pos = PosSecs(), len = std::max(LenSecs(), s->secs);
    float barY = ty + 112;
    D2D1_RECT_F hot = D2D1::RectF(lx - 8, barY - 16, lx + side + 8, barY + 16);
    g_scrubK += ((In(hot, g_hoverX, g_hoverY) || g_scrubDrag ? 1.f : 0.f) - g_scrubK) * 0.22f;
    if (std::fabs(g_scrubK) > 0.002f && std::fabs(g_scrubK - 1.f) > 0.002f) g_anim = true;
    float bh = 4.f + 4.f * g_scrubK;
    D2D1_RECT_F bar = D2D1::RectF(lx, barY - bh / 2, lx + side, barY + bh / 2);
    Text(Mmss(pos), g_time, D2D1::RectF(lx, barY + 8, lx + 54, barY + 24), c.gray);
    Text(L"-" + Mmss(std::max(0.0, len - pos)), g_timeR,
         D2D1::RectF(bar.right - 54, barY + 8, bar.right, barY + 24), c.gray);
    FR(bar, Rgb(255, 255, 255, 0.16f), bh / 2);
    float frac = len > 0 ? (float)std::clamp(pos / len, 0.0, 1.0) : 0.f;
    if (len > 0) {
        FR(D2D1::RectF(bar.left, bar.top, bar.left + (bar.right - bar.left) * frac, bar.bottom), c.text, bh / 2);
        if (g_scrubK > 0.02f) {
            float tx = bar.left + (bar.right - bar.left) * frac;
            for (int k = 3; k >= 1; k--)
                Circle({ tx, barY }, 5.f + 3.f * g_scrubK + k * 2.6f * g_scrubK,
                       Rgb(250, 45, 72, 0.09f * g_scrubK), true);
            Circle({ tx, barY }, 5.f + 3.f * g_scrubK, c.pink, true);
            Circle({ tx, barY }, 3.f + 1.6f * g_scrubK, Rgb(255, 255, 255, 0.92f), true);
        }
    }
    g_scrubHover = hot;
    g_hits.push_back({ H_OPROGRESS, 0, hot });

    // transporte centralizado sob a capa (botão sólido grande + laterais)
    TransportButtons(D2D1::RectF(lx, barY + 26, lx + side, barY + 90), c, dark, true);

    D2D1_RECT_F vol = D2D1::RectF(lx + 34, barY + 100, lx + side - 34, barY + 106);
    wchar_t vg[2] = { 0xE767, 0 };
    Text(vg, g_icon, D2D1::RectF(vol.left - 30, vol.top - 10, vol.left - 6, vol.bottom + 10), c.gray);
    FR(vol, Rgb(255, 255, 255, 0.16f), 3);
    FR(D2D1::RectF(vol.left, vol.top, vol.left + (vol.right - vol.left) * g_volume, vol.bottom), c.text, 3);
    g_hits.push_back({ H_OVOLUME, 0, D2D1::RectF(vol.left - 6, vol.top - 10, vol.right + 6, vol.bottom + 10) });

    auto pill = [&](D2D1_RECT_F r, const std::wstring& label, bool on, int kind) {
        if (on) {
            // pílula ativa: halo rosa pulsante (#FA2D48), como nos controles do Apple Music
            float gl = 0.11f + 0.05f * (float)std::sin(g_tick * 2.4);
            FR(D2D1::RectF(r.left - 3, r.top - 3, r.right + 3, r.bottom + 3), Rgb(250, 45, 72, gl), 18);
            Border(D2D1::RectF(r.left - 1, r.top - 1, r.right + 1, r.bottom + 1), 16,
                   Rgb(250, 45, 72, 0.60f), 1.1f);
            g_anim = true;
        }
        FR(r, on ? Rgb(250, 45, 72, 0.18f) : W(0.07f), 15);
        vidro::Borda(rt, r, 15, 0.8f, true, 0.7f, true);
        TextA(label, g_pill, g_pillR, r, on ? c.pink : c.gray);
        g_hits.push_back({ kind, 0, r });
    };
    pill(D2D1::RectF(lx, barY + 126, lx + 108, barY + 154), Tr(L"Equalizador"), g_eqOn, H_EQ);
    pill(D2D1::RectF(lx + 118, barY + 126, lx + 218, barY + 154), Tr(L"Crossfade"), g_xfade, H_XFADE);

    // ---- coluna direita: Letras ou A seguir ----
    float rx = lx + side + 64.f;
    float rw = sz.width - rx - pad;
    if (rw < 300) { rx = lx + side + 28.f; rw = sz.width - rx - pad; }
    if (rw < 200) { rx = lx + side + 12.f; rw = sz.width - rx - 24.f; }
    D2D1_RECT_F pane = D2D1::RectF(rx, top, rx + rw, sz.height - 108.f);
    if (pane.bottom < pane.top + 100) pane.bottom = sz.height - 72.f;
    if (g_ovPane == 0) OverlayLyricsPane(pane, c, dark);
    else OverlayUpNextPane(pane, c, dark);

    // segmento Letras | A seguir no canto inferior direito
    float pw = 100.f, gap = 6.f;
    D2D1_RECT_F sw = D2D1::RectF(rx + rw - 2 * pw - gap - 10, sz.height - 82, rx + rw, sz.height - 40);
    FR(sw, W(0.06f), (sw.bottom - sw.top) / 2);
    Border(sw, (sw.bottom - sw.top) / 2, W(0.10f), 0.8f);
    D2D1_RECT_F ly = D2D1::RectF(sw.left + 5, sw.top + 5, sw.left + 5 + pw, sw.bottom - 5);
    D2D1_RECT_F un = D2D1::RectF(ly.right + gap, sw.top + 5, ly.right + gap + pw, sw.bottom - 5);
    auto seg = [&](D2D1_RECT_F r, const std::wstring& label, bool on, int kind) {
        if (on) {
            float rad = (r.bottom - r.top) / 2;
            FR(r, Rgb(250, 45, 72, 0.20f), rad);
            Border(r, rad, Rgb(250, 45, 72, 0.55f), 0.9f);
        }
        TextA(label, g_pill, g_pillR, r, on ? c.pink : c.gray);
        g_hits.push_back({ kind, 0, r });
    };
    seg(ly, Tr(L"Letras"), g_ovPane == 0, H_OLYRICS);
    seg(un, Tr(L"A seguir"), g_ovPane == 1, H_OUPNEXT);

    rt->SetTransform(D2D1::IdentityMatrix());
    rt->PopAxisAlignedClip();
    rt->PopLayer();
}

void InputCommit() {
    if (!InputOn()) return;
    int kind = g_input.kind;
    std::wstring text = g_input.text;
    g_input.kind = IN_NONE;
    if (kind == IN_SEARCH) {
        g_search = text;
        g_scroll = 0;
        g_selRow = -1;
        BuildRows();
    } else if (kind == IN_NEWLIST) {
        std::wstring name = Trim(text);
        if (!name.empty()) {
            if (!ListsFind(name)) {
                Playlist p;
                p.name = name;
                g_playlists.push_back(p);
                ListsSave(g_playlists.back());
            }
            g_playlistSel = name;
            g_view = 5;
            g_viewT0 = g_tick;
            g_scroll = 0;
            g_selRow = -1;
            if (!g_pendingAdd.empty()) {
                AddToPlaylist(name, g_pendingAdd);
                g_pendingAdd.clear();
            }
            BuildRows();
        }
    }
    g_pendingAdd.clear();
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void InputCancel() {
    if (!InputOn()) return;
    int kind = g_input.kind;
    g_input.kind = IN_NONE;
    g_pendingAdd.clear();
    if (kind == IN_SEARCH) {  // Esc limpa a busca, como antes
        g_search.clear();
        g_scroll = 0;
        g_selRow = -1;
        BuildRows();
    }
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void InputLive() {
    if (g_input.kind == IN_SEARCH) {
        g_search = g_input.text;
        g_scroll = 0;
        g_selRow = -1;
        BuildRows();
    }
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

}  // namespace

bool Matches(const std::wstring& a) {
    if (g_search.empty()) return true;
    return Lower(a).find(Lower(g_search)) != std::wstring::npos;
}

bool IsRtl(const std::wstring& s) {
    for (wchar_t c : s) {
        if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) return true;
        if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= 0x00C0 && c <= 0x024F) ||
            (c >= 0x0370 && c <= 0x058F) || (c >= 0x0400 && c <= 0x04FF) || (c >= 0x0900 && c <= 0x1FFF) ||
            (c >= 0x2D30 && c <= 0x2D7F) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF))
            return false;
    }
    return false;
}

void UiInit() {
    std::wstring disp = HasFont(L"SF Pro Display") ? L"SF Pro Display" : family;
    g_side = Fmt(13);
    g_sideR = FmtR(13);
    g_sideB = Fmt(13, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_sideBR = FmtR(13, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_sec = Fmt(11, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_head = Fmt(16, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, false, disp.c_str());
    g_headR = FmtR(16, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, false, disp.c_str());
    g_row = Fmt(13);
    g_rowR = FmtR(13);
    g_rowB = Fmt(13, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_small = Fmt(11.5f);
    g_smallR = FmtR(11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    g_icon = Fmt(15, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, false, IconFamily());
    g_iconS = Fmt(14, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, false, IconFamily());
    g_iconBig = Fmt(24, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, false, IconFamily());
    g_lcd = Fmt(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_lcdR = FmtR(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_lcdSub = Fmt(11);
    g_lcdSubR = FmtR(11);
    g_title = Fmt(20, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_titleR = FmtR(20, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_album = Fmt(14);
    g_albumR = FmtR(14);
    g_time = Fmt(10.5f);
    g_timeR = Fmt(10.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    g_big = Fmt(30, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, false, disp.c_str());
    g_bigR = FmtR(30, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, false, disp.c_str());
    g_pill = Fmt(11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    g_pillR = FmtR(11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    g_pillN = Fmt(11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    g_pillNR = FmtR(11.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    g_field = Fmt(12.5f);
    g_fieldR = FmtR(12.5f);
    g_lyric = Fmt(15, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, true);
    g_lyricR = FmtR(15, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, true);
    g_lyricB = Fmt(19, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, true);
    g_lyricBR = FmtR(19, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, true);
    g_lyricBig = Fmt(28, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, true, disp.c_str());
    g_modal = Fmt(14, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, true);
    g_modalR = FmtR(14, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, true);
    UiLoadSettings();
}

// ---------- modais (Ajustes e Editar Lista) e letras ----------
double g_settingsT0 = -100, g_editT0 = -100, g_lyricsT0 = -100;
int g_editFocus = 0;  // 0 nenhum, 1 nome, 2 descrição
float g_lyricVel = 0;

// Equalizador: modal de vidro, 10 bandas verticais e predefinições.
double g_eqT0 = -100;
int g_eqDragBand = -1;
D2D1_RECT_F g_eqCard = D2D1::RectF(0, 0, 0, 0);
D2D1_RECT_F g_eqSlider[10] = {};
const wchar_t* g_eqFreqLabel[10] = { L"32", L"64", L"125", L"250", L"500", L"1K", L"2K", L"4K", L"8K", L"16K" };
struct EqPreset { const wchar_t* name; float v[10]; };
const EqPreset kEqPresets[6] = {
    { L"Flat",        {  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f,  0.00f } },
    { L"Bass Boost",  {  0.80f,  0.65f,  0.45f,  0.20f,  0.00f, -0.05f, -0.10f, -0.10f, -0.15f, -0.20f } },
    { L"Vocal",       { -0.30f, -0.20f,  0.00f,  0.30f,  0.60f,  0.70f,  0.45f,  0.15f, -0.05f, -0.15f } },
    { L"Acoustic",    {  0.10f,  0.20f,  0.30f,  0.25f,  0.10f,  0.00f,  0.10f,  0.20f,  0.25f,  0.15f } },
    { L"Electronic",  {  0.70f,  0.55f,  0.35f,  0.00f, -0.15f,  0.05f,  0.25f,  0.45f,  0.60f,  0.70f } },
    { L"Car Stereo",  {  0.55f,  0.45f,  0.25f,  0.00f, -0.10f,  0.00f,  0.10f,  0.25f,  0.35f,  0.25f } },
};

float ModalIn(double t0) {
    float p = Clamp01((float)((g_tick - t0) / 0.28));
    if (p < 1.f) g_anim = true;
    return EaseOutBack(p);
}

void ModalDim(D2D1_SIZE_F sz, bool dark) {
    FR(D2D1::RectF(0, 0, sz.width, sz.height), dark ? Rgb(0, 0, 0, 0.44f) : Rgb(0, 0, 0, 0.18f));
}

void ModalCard(D2D1_RECT_F r, float rad, const C& c, bool dark, float scale, D2D1_POINT_2F ctr) {
    rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, ctr));
    for (int k = 10; k >= 1; k--) {
        float e = (float)k;
        FR(D2D1::RectF(r.left - e, r.top + e * 1.3f, r.right + e, r.bottom + e * 1.3f),
           Rgb(0, 0, 0, dark ? 0.030f : 0.018f), rad + e * 0.6f);
    }
    GlassCard(r, c.glass, rad, c.glassLine.a, dark);
    rt->SetTransform(D2D1::IdentityMatrix());
}

D2D1_RECT_F SettingsCard(D2D1_SIZE_F sz) {
    float w = 660.f, h = 540.f;
    return D2D1::RectF((sz.width - w) / 2, (sz.height - h) / 2, (sz.width + w) / 2, (sz.height + h) / 2);
}

D2D1_RECT_F EditCard(D2D1_SIZE_F sz) {
    float w = 620.f, h = 520.f;
    return D2D1::RectF((sz.width - w) / 2, (sz.height - h) / 2, (sz.width + w) / 2, (sz.height + h) / 2);
}

// retângulos dos campos do editor de lista (módulo único para desenho e clique)
void EditFields(D2D1_SIZE_F sz, D2D1_RECT_F& card, D2D1_RECT_F& cover, D2D1_RECT_F& name,
                D2D1_RECT_F& desc, D2D1_RECT_F& coverBtn, D2D1_RECT_F& save, D2D1_RECT_F& cancel) {
    card = EditCard(sz);
    float pad = 30.f;
    cover = D2D1::RectF(card.left + pad, card.top + 96, card.left + pad + 168, card.top + 96 + 168);
    coverBtn = D2D1::RectF(cover.left, cover.bottom + 12, cover.right, cover.bottom + 42);
    float fx = cover.right + 26, fr = card.right - pad;
    name = D2D1::RectF(fx, card.top + 122, fr, card.top + 164);
    desc = D2D1::RectF(fx, card.top + 196, fr, card.top + 340);
    cancel = D2D1::RectF(card.right - pad - 92, card.bottom - 60, card.right - pad - 12, card.bottom - 22);
    save = D2D1::RectF(cancel.left - 112, cancel.top, cancel.left - 12, cancel.bottom);
}

void OptionPill(D2D1_RECT_F r, const std::wstring& label, bool on, int kind, int arg, const C& c, bool dark) {
    if (on) {
        float gl = 0.10f + 0.045f * (float)std::sin(g_tick * 2.4);
        FR(D2D1::RectF(r.left - 2, r.top - 2, r.right + 2, r.bottom + 2), Rgb(250, 45, 72, gl), 14);
    }
    FR(r, on ? Rgb(250, 45, 72, 0.16f) : W(0.05f), 12);
    Border(r, 12, on ? Rgb(250, 45, 72, 0.55f) : W(0.09f), on ? 1.2f : 0.8f);
    TextA(label, g_pill, g_pillR, r, on ? c.pink : (dark ? c.text : c.text));
    g_hits.push_back({ kind, arg, r });
}

void PaintSettings(D2D1_SIZE_F sz, const C& c, bool dark) {
    ModalDim(sz, dark);
    D2D1_RECT_F card = SettingsCard(sz);
    D2D1_POINT_2F ctr = { (card.left + card.right) / 2, (card.top + card.bottom) / 2 };
    float s = 0.94f + 0.06f * ModalIn(g_settingsT0);
    ModalCard(card, R_CARD + 4, c, dark, s, ctr);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s, ctr));

    float pad = 32.f, lx = card.left + pad, rx = card.right - pad;
    Text(Tr(L"Ajustes"), g_head, D2D1::RectF(lx, card.top + 26, rx - 40, card.top + 60), c.text);
    D2D1_RECT_F close = D2D1::RectF(card.right - 54, card.top + 20, card.right - 22, card.top + 52);
    GlassButton(close, dark, In(close, g_hoverX, g_hoverY));
    wchar_t cg[2] = { 0xE70D, 0 };
    Text(cg, g_icon, close, c.text);
    g_hits.push_back({ H_SETCLOSE, 0, close });

    Text(Tr(L"Tema"), g_sec, D2D1::RectF(lx, card.top + 82, rx, card.top + 102), c.gray);
    float ty = card.top + 108, th = 44, gap = 10;
    float tw = (rx - lx - 2 * gap) / 3;
    const wchar_t* theme[3] = { L"Sistema Automático", L"Escuro", L"Claro" };
    for (int i = 0; i < 3; i++) {
        D2D1_RECT_F r = D2D1::RectF(lx + i * (tw + gap), ty, lx + i * (tw + gap) + tw, ty + th);
        OptionPill(r, Tr(theme[i]), g_theme == i, H_THEME, i, c, dark);
    }

    Text(Tr(L"Idioma"), g_sec, D2D1::RectF(lx, card.top + 178, rx, card.top + 198), c.gray);
    float oy = card.top + 204, oh = 38, og = 8;
    const int cols = 4;
    float ow = (rx - lx - (cols - 1) * og) / cols;
    // 16 posições: Sistema Automático + os 15 idiomas, cada um no próprio nome nativo
    for (int i = 0; i <= idioma::COUNT; i++) {
        int lang = i == 0 ? -1 : idioma::kMenuOrder[i - 1];
        int col = i % cols, row = i / cols;
        D2D1_RECT_F r = D2D1::RectF(lx + col * (ow + og), oy + row * (oh + og),
                                    lx + col * (ow + og) + ow, oy + row * (oh + og) + oh);
        std::wstring label = i == 0 ? Tr(L"Sistema Automático") : idioma::kInfo[lang].native;
        OptionPill(r, label, g_lang == lang, H_LANG, i, c, dark);
    }

    Text(TrPick(L"As alterações são salvas automaticamente.",
                L"Changes are saved automatically."),
         g_small, D2D1::RectF(lx, card.bottom - 52, rx - 140, card.bottom - 26), c.gray);
    rt->SetTransform(D2D1::IdentityMatrix());
    if (ModalIn(g_settingsT0) < 1.f) g_anim = true;
}

// ---------- equalizador: modal de vidro com 10 bandas e predefinições ----------
void PaintEqualizer(D2D1_SIZE_F sz, const C& c, bool dark) {
    ModalDim(sz, dark);
    float w = std::min(680.f, sz.width - 64.f), h = 470.f;
    D2D1_RECT_F card = D2D1::RectF((sz.width - w) / 2, (sz.height - h) / 2,
                                   (sz.width + w) / 2, (sz.height + h) / 2);
    g_eqCard = card;
    D2D1_POINT_2F ctr = { (card.left + card.right) / 2, (card.top + card.bottom) / 2 };
    float s = 0.94f + 0.06f * ModalIn(g_eqT0);
    ModalCard(card, R_CARD + 4, c, dark, s, ctr);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s, ctr));

    float pad = 30.f, lx = card.left + pad, rx = card.right - pad;
    Text(Tr(L"Equalizador"), g_head, D2D1::RectF(lx, card.top + 22, rx - 180, card.top + 54), c.text);
    Text(L"32 Hz – 16 kHz  ·  ±12 dB", g_small,
         D2D1::RectF(lx, card.top + 54, rx - 180, card.top + 76), c.gray);

    OptionPill(D2D1::RectF(rx - 166, card.top + 20, rx - 62, card.top + 50),
               g_eqOn ? Tr(L"Ativado") : Tr(L"Desativado"), g_eqOn, H_EQTOGGLE, 0, c, dark);

    D2D1_RECT_F close = D2D1::RectF(card.right - 50, card.top + 20, card.right - 20, card.top + 50);
    GlassButton(close, dark, In(close, g_hoverX, g_hoverY));
    wchar_t cg[2] = { 0xE70D, 0 };
    Text(cg, g_icon, close, c.text);
    g_hits.push_back({ H_EQCLOSE, 0, close });

    float sy0 = card.top + 116, sy1 = card.top + 284;
    float mid = (sy0 + sy1) * 0.5f;
    float sx0 = lx + 42, step = (rx - sx0) / 10.f;
    Text(L"+12", g_small, D2D1::RectF(lx, sy0 - 8, lx + 34, sy0 + 8), c.gray);
    Text(L"0", g_small, D2D1::RectF(lx, mid - 8, lx + 34, mid + 8), c.gray);
    Text(L"-12", g_small, D2D1::RectF(lx, sy1 - 8, lx + 34, sy1 + 8), c.gray);
    for (int i = 0; i < 10; i++) {
        float cx = sx0 + step * (i + 0.5f);
        D2D1_RECT_F track = D2D1::RectF(cx - 3, sy0, cx + 3, sy1);
        g_eqSlider[i] = track;
        float v = g_eqBands[i];
        float y = mid - v * (sy1 - sy0) * 0.46f;
        D2D1_RECT_F hit = D2D1::RectF(cx - step * 0.42f, sy0 - 12, cx + step * 0.42f, sy1 + 34);
        if (In(hit, g_hoverX, g_hoverY) || g_eqDragBand == i)
            FR(D2D1::RectF(cx - 15, sy0 - 4, cx + 15, sy1 + 4), Rgb(250, 45, 72, 0.07f), 15);
        FR(track, W(0.12f), 3);
        FR(D2D1::RectF(cx - 6, mid - 0.5f, cx + 6, mid + 0.5f), W(0.22f));
        if (std::fabs(v) > 0.005f) {
            D2D1_RECT_F fill = v >= 0 ? D2D1::RectF(cx - 3, y, cx + 3, mid)
                                      : D2D1::RectF(cx - 3, mid, cx + 3, y);
            FR(fill, Rgb(250, 45, 72, 0.90f), 3);
        }
        for (int k = 2; k >= 1; k--)
            Circle({ cx, y }, 6.f + k * 2.2f, Rgb(250, 45, 72, 0.07f), true);
        Circle({ cx, y }, 6.f, c.pink, true);
        Circle({ cx, y }, 2.3f, Rgb(255, 255, 255, 0.92f), true);
        Text(g_eqFreqLabel[i], g_pill,
             D2D1::RectF(cx - step * 0.45f, sy1 + 8, cx + step * 0.45f, sy1 + 24), c.gray);
        if (i == 0 || i == 9)
            Text(L"Hz", g_small,
                 D2D1::RectF(cx - step * 0.45f, sy1 + 22, cx + step * 0.45f, sy1 + 38), c.gray);
        g_hits.push_back({ H_BAND, i, hit });
    }

    float py = card.bottom - 118;
    Text(Tr(L"Predefinições"), g_sec, D2D1::RectF(lx, py - 26, rx, py - 4), c.gray);
    float pw = (rx - lx - 20) / 3.f, ph = 36.f;
    for (int i = 0; i < 6; i++) {
        int col = i % 3, row = i / 3;
        D2D1_RECT_F r = D2D1::RectF(lx + col * (pw + 10), py + row * (ph + 8),
                                    lx + col * (pw + 10) + pw, py + row * (ph + 8) + ph);
        bool on = true;
        for (int k = 0; k < 10; k++)
            if (std::fabs(g_eqBands[k] - kEqPresets[i].v[k]) > 0.01f) { on = false; break; }
        OptionPill(r, Tr(kEqPresets[i].name), on, H_EQPRESET, i, c, dark);
    }

    Text(TrPick(L"As alterações são aplicadas em tempo real.",
                L"Changes are applied in real time."),
         g_small, D2D1::RectF(lx, card.bottom - 26, rx, card.bottom - 8), c.gray);

    rt->SetTransform(D2D1::IdentityMatrix());
    if (ModalIn(g_eqT0) < 1.f) g_anim = true;
}

bool EqBandSet(int i, float y) {
    if (i < 0 || i > 9) return false;
    D2D1_RECT_F t = g_eqSlider[i];
    float hgt = t.bottom - t.top;
    if (hgt < 2) return false;
    // Mesma escala do desenho: ±1 fica a 46% do meio, com folga para o halo do botão.
    float mid = (t.top + t.bottom) * 0.5f;
    float v = (mid - y) / (hgt * 0.46f);
    g_eqBands[i] = std::clamp(v, -1.f, 1.f);
    EqApplyBands();
    g_anim = true;
    return true;
}

void EqApplyPreset(int p) {
    if (p < 0 || p > 5) return;
    for (int i = 0; i < 10; i++) g_eqBands[i] = kEqPresets[p].v[i];
    EqApplyBands();
    ConfigSave();
    UiSaveSettings();
    g_anim = true;
}

void UiEqOpen(bool open) {
    if (open) {
        InputCommit();
        if (g_settingsOpen) UiSettingsOpen(false);
        if (g_editOpen) UiEditClose(false);
        if (g_lyricsOpen) LyricsSetOpen(false);
    }
    g_eqOpen = open;
    g_eqT0 = g_tick;
    g_eqDragBand = -1;
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void EqClick(float x, float y) {
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        if (!In(it->r, x, y)) continue;
        switch (it->kind) {
        case H_EQCLOSE: UiEqOpen(false); return;
        case H_EQTOGGLE: {
            bool want = !g_eqOn;
            if (!EqSetEnabled(want)) g_eqOn = false;
            else g_eqOn = want;
            ConfigSave();
            UiSaveSettings();
            g_anim = true;
            if (wnd) InvalidateRect(wnd, nullptr, FALSE);
            return;
        }
        case H_EQPRESET: EqApplyPreset(it->arg); return;
        case H_BAND:
            if (EqBandSet(it->arg, y)) {
                g_eqDragBand = it->arg;
                SetCapture(wnd);
                g_capture = true;
            }
            return;
        default: break;
        }
    }
    if (!In(g_eqCard, x, y)) UiEqOpen(false);
}

void PaintEdit(D2D1_SIZE_F sz, const C& c, bool dark) {
    if (g_editList < 0 || g_editList >= (int)g_playlists.size()) { g_editOpen = false; return; }
    Playlist& p = g_playlists[g_editList];
    ModalDim(sz, dark);
    D2D1_RECT_F card, cover, name, desc, coverBtn, save, cancel;
    EditFields(sz, card, cover, name, desc, coverBtn, save, cancel);
    D2D1_POINT_2F ctr = { (card.left + card.right) / 2, (card.top + card.bottom) / 2 };
    float s = 0.94f + 0.06f * ModalIn(g_editT0);
    ModalCard(card, R_CARD + 4, c, dark, s, ctr);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s, ctr));

    float pad = 30.f;
    Text(Tr(L"Editar Lista"), g_head, D2D1::RectF(card.left + pad, card.top + 26, card.right - pad, card.top + 58), c.text);
    D2D1_RECT_F close = D2D1::RectF(card.right - 54, card.top + 20, card.right - 22, card.top + 52);
    GlassButton(close, dark, In(close, g_hoverX, g_hoverY));
    wchar_t cg[2] = { 0xE70D, 0 };
    Text(cg, g_icon, close, c.text);
    g_hits.push_back({ H_EDITCLOSE, 0, close });

    // capa personalizada (ou a primeira capa da lista)
    ID2D1Bitmap* art = nullptr;
    if (!p.cover.empty()) art = ArtFile(p.cover);
    if (!art) {
        int si = g_editList < (int)g_listArt.size() ? g_listArt[g_editList] : -1;
        if (si >= 0 && si < (int)g_songs.size()) art = Art(g_songs[si]);
    }
    DrawArtRounded(art, cover, 14);
    Border(cover, 14, W(0.12f), 1.f);
    DrawNoise(cover);
    D2D1_RECT_F cbD = coverBtn;
    if (In(coverBtn, g_hoverX, g_hoverY)) cbD = D2D1::RectF(coverBtn.left, coverBtn.top - 1, coverBtn.right, coverBtn.bottom - 1);
    FR(cbD, W(0.07f), 11);
    Border(cbD, 11, W(0.12f), 0.9f);
    Text(Tr(L"Alterar Capa"), g_pill, cbD, c.text);
    g_hits.push_back({ H_EDITCOVER, 0, coverBtn });

    Text(Tr(L"Nome"), g_sec, D2D1::RectF(name.left, name.top - 26, name.right, name.top - 4), c.gray);
    bool nf = g_input.kind == IN_EDITNAME;
    InputGlass(name, nf);
    std::wstring nt = nf ? g_input.text : g_editName;
    if (nt.empty() && !nf) nt = p.name;
    InputContent(name, false, 0xE8AC, Tr(L"Nome da lista"), nf, nt);
    g_hits.push_back({ H_EDITNAME, 0, name });

    Text(Tr(L"Descrição"), g_sec, D2D1::RectF(desc.left, desc.top - 26, desc.right, desc.top - 4), c.gray);
    bool df = g_input.kind == IN_EDITDESC;
    InputGlass(desc, df, 14.f);
    std::wstring dt = df ? g_input.text : g_editDesc;
    if (dt.empty() && !df) dt = TrPick(L"Adicione uma descrição…", L"Add a description…");
    TextA(dt, g_modal, g_modalR, D2D1::RectF(desc.left + 14, desc.top + 10, desc.right - 14, desc.bottom - 8),
          (df || !g_editDesc.empty()) ? c.text : c.gray);
    g_hits.push_back({ H_EDITDESC, 0, desc });

    // botões Salvar / Cancelar
    FR(save, Rgb(250, 45, 72), 12);
    Text(Tr(L"Salvar"), g_pill, save, Rgb(255, 255, 255));
    g_hits.push_back({ H_EDITSAVE, 0, save });
    FR(cancel, W(0.06f), 12);
    Border(cancel, 12, W(0.10f), 0.9f);
    Text(Tr(L"Cancelar"), g_pill, cancel, c.text);
    g_hits.push_back({ H_EDITCANCEL, 0, cancel });
    rt->SetTransform(D2D1::IdentityMatrix());
    if (ModalIn(g_editT0) < 1.f) g_anim = true;
}

void PaintLyrics(D2D1_SIZE_F sz, const C& c, bool dark) {
    ModalDim(sz, dark);
    float w = std::min(sz.width - 80.f, 860.f), h = sz.height - 96.f;
    D2D1_RECT_F card = D2D1::RectF((sz.width - w) / 2, 48, (sz.width + w) / 2, 48 + h);
    D2D1_POINT_2F ctr = { (card.left + card.right) / 2, (card.top + card.bottom) / 2 };
    float s = 0.96f + 0.04f * ModalIn(g_lyricsT0);
    ModalCard(card, R_CARD + 4, c, dark, s, ctr);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s, ctr));

    const Song* song = CurIndex() >= 0 ? &g_songs[CurIndex()] : nullptr;
    Text(Tr(L"Letras"), g_head, D2D1::RectF(card.left + 30, card.top + 24, card.right - 70, card.top + 56), c.text);
    if (song) {
        TextA(song->title, g_small, g_smallR, D2D1::RectF(card.left + 30, card.top + 56, card.right - 80, card.top + 76), c.gray);
    }
    D2D1_RECT_F close = D2D1::RectF(card.right - 56, card.top + 20, card.right - 24, card.top + 52);
    GlassButton(close, dark, In(close, g_hoverX, g_hoverY));
    wchar_t cg[2] = { 0xE70D, 0 };
    Text(cg, g_icon, close, c.text);
    g_hits.push_back({ H_OLYRICS, 0, close });

    D2D1_RECT_F list = D2D1::RectF(card.left + 26, card.top + 96, card.right - 26, card.bottom - 26);
    rt->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
    if (g_lyrics.empty()) {
        std::wstring msg = g_lyricsLoading ? TrPick(L"Buscando letras…", L"Looking for lyrics…")
                                           : (g_lyricsStatus.empty() ? Tr(L"Sem letras disponíveis") : g_lyricsStatus);
        Text(msg, g_modal, list, c.gray);
    } else {
        int act = LyricActive();
        g_lyricSel = act;
        float lineH = 46.f;
        float ctrY = (list.top + list.bottom) / 2;
        float target = act >= 0 ? (float)act * lineH : 0.f;  // linha ativa centralizada
        g_lyricScroll = SpringTo(g_lyricScroll, g_lyricVel, target, 0.16f);
        if (std::fabs(g_lyricScroll - target) > 0.3f || std::fabs(g_lyricVel) > 1.f) g_anim = true;
        for (int i = 0; i < (int)g_lyrics.size(); i++) {
            float y = ctrY - lineH / 2 + (i * lineH) - g_lyricScroll;
            if (y + lineH < list.top - 4 || y > list.bottom + 4) continue;
            D2D1_RECT_F r = D2D1::RectF(list.left + 20, y, list.right - 20, y + lineH);
            bool on = i == act;
            if (g_lyrics[i].t < 0) on = false;
            D2D1_RECT_F rr = on ? ScaleRect(r, 1.08f) : r;
            if (on) {
                // brilho branco + halo rosa, texto nítido por cima
                for (int k = 3; k >= 1; k--) {
                    D2D1_RECT_F gr = D2D1::RectF(rr.left - k, rr.top, rr.right + k, rr.bottom);
                    Text(g_lyrics[i].text, g_lyricB, gr, Rgb(250, 45, 72, 0.10f));
                }
                for (int k = 2; k >= 1; k--)
                    Text(g_lyrics[i].text, g_lyricB, D2D1::RectF(rr.left, rr.top - k, rr.right, rr.bottom - k), Rgb(255, 255, 255, 0.22f));
                Text(g_lyrics[i].text, g_lyricB, rr, Rgb(255, 255, 255));
            } else {
                float d = act >= 0 ? std::min(1.f, std::fabs((float)(i - act)) * 0.22f) : 0.f;
                float a = 0.30f + 0.28f * (1.f - d);
                D2D1_COLOR_F col = dark ? Rgb(235, 232, 236, a) : Rgb(30, 30, 34, a);
                // desfoque suave nas linhas próximas: 3 passadas deslocadas em vez de nitidez total
                if (act >= 0 && std::abs(i - act) <= 3) {
                    D2D1_COLOR_F blur = dark ? Rgb(235, 232, 236, a * 0.34f) : Rgb(30, 30, 34, a * 0.34f);
                    Text(g_lyrics[i].text, g_lyric, D2D1::RectF(r.left - 1.f, r.top - 1.f, r.right - 1.f, r.bottom - 1.f), blur);
                    Text(g_lyrics[i].text, g_lyric, D2D1::RectF(r.left + 1.f, r.top + 1.f, r.right + 1.f, r.bottom + 1.f), blur);
                }
                Text(g_lyrics[i].text, g_lyric, r, col);
            }
            if (g_lyrics[i].t >= 0) g_hits.push_back({ H_LYRICLINE, i, r });
        }
    }
    rt->PopAxisAlignedClip();
    rt->SetTransform(D2D1::IdentityMatrix());
    if (ModalIn(g_lyricsT0) < 1.f) g_anim = true;
}

// ---------- cliques nos modais ----------
void EditFieldFocus(int which) {
    if (g_input.kind == IN_EDITNAME) g_editName = g_input.text;
    else if (g_input.kind == IN_EDITDESC) g_editDesc = g_input.text;
    g_editFocus = which;
    if (which == 1) { g_input.kind = IN_EDITNAME; g_input.text = g_editName; }
    else if (which == 2) { g_input.kind = IN_EDITDESC; g_input.text = g_editDesc; }
    else g_input.kind = IN_NONE;
    g_caretT = g_tick;
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void SettingsClick(float x, float y) {
    D2D1_RECT_F card = SettingsCard(Size());
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        if (!In(it->r, x, y)) continue;
        if (it->kind == H_THEME) {
            g_theme = it->arg;
            ConfigSave();
            UiApplyTheme();
            return;
        }
        if (it->kind == H_LANG) {
            int slot = it->arg;
            g_lang = slot <= 0 ? -1 : idioma::kMenuOrder[slot - 1];
            ApplyLanguage();
            ConfigSave();
            AmbientDrop();  // fontes/medidas seguem iguais; só o texto muda
            if (wnd) InvalidateRect(wnd, nullptr, FALSE);
            return;
        }
        if (it->kind == H_SETCLOSE) { UiSettingsOpen(false); return; }
    }
    if (!In(card, x, y)) UiSettingsOpen(false);
}

void EditClick(float x, float y) {
    D2D1_RECT_F card, cover, name, desc, coverBtn, save, cancel;
    EditFields(Size(), card, cover, name, desc, coverBtn, save, cancel);
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        if (!In(it->r, x, y)) continue;
        switch (it->kind) {
        case H_EDITNAME: EditFieldFocus(1); return;
        case H_EDITDESC: EditFieldFocus(2); return;
        case H_EDITCOVER: EditFieldFocus(0); UiPickPlaylistCover(); return;
        case H_EDITSAVE: UiEditClose(true); return;
        case H_EDITCANCEL: case H_EDITCLOSE: UiEditClose(false); return;
        default: break;
        }
    }
    if (!In(card, x, y)) UiEditClose(false);
}

void LyricsClick(float x, float y) {
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        if (!In(it->r, x, y)) continue;
        if (it->kind == H_LYRICLINE) {
            int i = it->arg;
            if (i >= 0 && i < (int)g_lyrics.size() && g_lyrics[i].t >= 0) SeekTo(g_lyrics[i].t + 0.02);
            return;
        }
        if (it->kind == H_OLYRICS) { LyricsSetOpen(false); return; }
    }
}

void PaintAll() {
    // estado de reprodução mudou (play/pause): dispara a mola e a metamorfose do ícone
    {
        static bool lastPlaying = false;
        static bool firstPaint = true;
        bool nowPlaying = IsPlaying();
        if (firstPaint) {
            g_playMorph = nowPlaying ? 1.f : 0.f;
            g_morphTarget = nowPlaying ? 1 : 0;
            g_morphAt0 = g_playMorph;
            firstPaint = false;
        } else if (nowPlaying != lastPlaying) {
            PlayMorphSet(nowPlaying);
        }
        lastPlaying = nowPlaying;
    }
    if (!BeginPaint()) return;
    g_hits.clear();
    g_anim = false;
    bool dark = DarkUi();  // Sistema Automático / Escuro / Claro (config.json)
    g_dark = dark;
    C c = Theme(dark);
    D2D1_SIZE_F sz = Size();
    PaintAmbient(sz, dark);
    float ov = g_overlay ? OverlayProgress() : 0;
    // Tela cheia ativa: a lista de trás deixa de ser desenhada por completo. Isso elimina
    // qualquer vazamento de texto na borda direita e deixa o véu translúcido mostrar só o
    // fundo ambiente (que continua vivo) — nada da interface normal atravessa a máscara.
    bool showMain = !g_overlay;
    std::lock_guard<std::mutex> lk(g_mx);
    if (showMain) {
        PaintSidebar(sz, c, dark);
        PaintMain(sz, c, dark);
        PaintDock(sz, c, dark);
    }
    if (g_overlay) {
        if (ov < 0.999f) g_anim = true;
        PaintOverlay(sz, c, dark, ov);
        if (!g_ovTarget && ov <= 0.002f) g_overlay = false;
    }
    if (g_lyricsOpen) PaintLyrics(sz, c, dark);
    if (g_editOpen) PaintEdit(sz, c, dark);
    if (g_settingsOpen) PaintSettings(sz, c, dark);
    if (g_eqOpen) PaintEqualizer(sz, c, dark);
    if (AmbAnimating() || ViewAnimating() || InputOn()) g_anim = true;
    // Contorno externo de 1 px, anti-aliased, raio concêntrico de 14 px (o DWM recorta os cantos).
    if (!IsZoomed(wnd)) {
        D2D1_ROUNDED_RECT edge = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, sz.width - 0.5f, sz.height - 0.5f), R_OUT, R_OUT);
        br->SetColor(Rgb(255, 255, 255, 0.20f));
        rt->DrawRoundedRectangle(edge, br, 1.f);
    }
    EndPaint();
}

void UiSetView(int v) {
    g_view = v;
    g_artistSel.clear();
    g_albumSel.clear();
    if (v == 4) g_playlistSel = FavName();
    if (v == 5 && g_playlistSel.empty()) g_playlistSel = FavName();
    g_scroll = 0;
    g_selRow = -1;
    g_viewT0 = g_tick;  // transição de 200 ms (fade + deslize de 12 px)
    BuildRows();
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiOverlay(bool open) {
    float cur = g_overlay ? OverlayProgress() : 0.f;
    if (open) {
        InputCommit();
        if (!g_overlay) g_overlay = true;
    } else if (!g_overlay) {
        return;
    }
    g_ovFrom = cur;
    g_ovTarget = open;
    g_ovT0 = g_tick;
    g_anim = true;
    if (open) {
        g_ovLyricManualT0 = -100;
        g_ovLyricScroll = 0;
        g_ovLyricVel = 0;
    } else {
        g_ovLyricDragDown = false;
        g_ovLyricDragging = false;
    }
    if (!open && cur <= 0.002f) g_overlay = false;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void BuildRows() {
    g_rows.clear();
    g_listArt.assign(g_playlists.size(), -1);
    if (!g_playlists.empty()) {
        std::map<std::wstring, int> idx;
        for (int i = 0; i < (int)g_songs.size(); i++) idx.emplace(Lower(g_songs[i].path), i);
        for (int p = 0; p < (int)g_playlists.size(); p++) {
            for (auto& path : g_playlists[p].paths) {
                auto it = idx.find(Lower(path));
                if (it != idx.end()) { g_listArt[p] = it->second; break; }
            }
        }
    }
    if (g_view == 4 || g_view == 5) {
        const std::wstring& name = g_view == 4 ? FavName() : g_playlistSel;
        Playlist* p = ListsFind(name);
        if (p) {
            for (auto& path : p->paths) {
                int i = FindSong(path);
                if (i < 0) continue;
                auto& s = g_songs[i];
                if (!g_search.empty() && !Matches(s.title) && !Matches(s.artist) && !Matches(s.album)) continue;
                g_rows.push_back(i);
            }
        }
        return;
    }
    for (int i = 0; i < (int)g_songs.size(); i++) {
        auto& s = g_songs[i];
        if (g_view == 1 && !g_artistSel.empty() && s.artist != g_artistSel) continue;
        if (g_view == 2 && !g_albumSel.empty() && s.album != g_albumSel) continue;
        if (!Matches(s.title) && !Matches(s.artist) && !Matches(s.album)) continue;
        g_rows.push_back(i);
    }
    if (g_sortBy && (g_view == 3 || g_view == 0)) {
        std::stable_sort(g_rows.begin(), g_rows.end(), [](int a, int b) {
            auto& x = g_songs[a]; auto& y = g_songs[b];
            const std::wstring& p = g_sortBy == 1 ? x.title : g_sortBy == 2 ? x.artist : x.album;
            const std::wstring& q = g_sortBy == 1 ? y.title : g_sortBy == 2 ? y.artist : y.album;
            return _wcsicmp(p.c_str(), q.c_str()) < 0;
        });
    }
    if (g_view == 0) {
        std::sort(g_rows.begin(), g_rows.end(), [](int a, int b) { return CompareFileTime(&g_songs[a].added, &g_songs[b].added) > 0; });
        if (g_rows.size() > 100) g_rows.resize(100);
    }
    if (g_view == 2 && !g_albumSel.empty()) std::sort(g_rows.begin(), g_rows.end(), [](int a, int b) { return g_songs[a].track < g_songs[b].track; });
}

// ---------------- entrada ----------------

namespace {

int RowAtY(float y) {
    if (g_rows.empty()) return -1;
    int i = (int)((y - g_rowTop) / ROWH);
    return std::clamp(i, 0, (int)g_rows.size() - 1);
}

void SortMenu(D2D1_RECT_F r) {
    HMENU mm = CreatePopupMenu();
    const wchar_t* nm[4] = { L"Ordem Padrão", L"Título", L"Artista", L"Álbum" };
    for (int k = 0; k < 4; k++) AppendMenuW(mm, MF_STRING | (g_sortBy == k ? MF_CHECKED : 0), 100 + k, Tr(nm[k]));
    float s = Sc();
    POINT p{ (LONG)(r.left * s), (LONG)(r.bottom * s) };
    ClientToScreen(wnd, &p);
    int c = TrackPopupMenu(mm, TPM_RETURNCMD, p.x, p.y, 0, wnd, nullptr);
    DestroyMenu(mm);
    if (c >= 100) { g_sortBy = c - 100; BuildRows(); InvalidateRect(wnd, nullptr, FALSE); }
}

void RowMenu(float x, float y, int row) {
    if (row < 0 || row >= (int)g_rows.size()) return;
    int si = g_rows[row];
    if (si < 0 || si >= (int)g_songs.size()) return;
    std::wstring path = g_songs[si].path;
    HMENU mm = CreatePopupMenu();
    AppendMenuW(mm, MF_STRING, 1, Tr(L"Tocar"));
    HMENU sub = CreatePopupMenu();
    for (int i = 0; i < (int)g_playlists.size(); i++) {
        if (!_wcsicmp(g_playlists[i].name.c_str(), FavName().c_str())) continue;
        AppendMenuW(sub, MF_STRING, 2000 + i, g_playlists[i].name.c_str());
    }
    AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sub, MF_STRING, 1999, Tr(L"Nova Lista…"));
    AppendMenuW(mm, MF_POPUP, (UINT_PTR)sub, Tr(L"Adicionar à Lista"));
    AppendMenuW(mm, MF_STRING, 2, IsFav(path) ? Tr(L"Desfavoritar") : Tr(L"Favoritar"));
    if (g_view == 5) AppendMenuW(mm, MF_STRING, 3, Tr(L"Remover da Lista"));
    AppendMenuW(mm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mm, MF_STRING, 4, Tr(L"Mostrar no Explorer"));
    float s = Sc();
    POINT p{ (LONG)(x * s), (LONG)(y * s) };
    ClientToScreen(wnd, &p);
    int c = TrackPopupMenu(mm, TPM_RETURNCMD, p.x, p.y, 0, wnd, nullptr);
    DestroyMenu(mm);
    if (c == 1) { std::vector<int> one{ si }; PlayFrom(one, 0); }
    else if (c == 2) { ToggleFav(path); BuildRows(); }
    else if (c == 3) { RemoveFromPlaylist(g_playlistSel, row); BuildRows(); }
    else if (c == 4) UiOpenFolder(path);
    else if (c == 1999) {
        g_pendingAdd = path;
        UiNewPlaylistField(NewListPill());
    } else if (c >= 2000) {
        int i = c - 2000;
        if (i >= 0 && i < (int)g_playlists.size()) { AddToPlaylist(g_playlists[i].name, path); BuildRows(); }
    }
    InvalidateRect(wnd, nullptr, FALSE);
}

void SidebarMenu(float x, float y, int listIndex) {
    if (listIndex < 0 || listIndex >= (int)g_playlists.size()) return;
    std::wstring name = g_playlists[listIndex].name;
    HMENU mm = CreatePopupMenu();
    AppendMenuW(mm, MF_STRING, 1, Tr(L"Exportar .m3u8…"));
    if (_wcsicmp(name.c_str(), FavName().c_str())) AppendMenuW(mm, MF_STRING, 2, Tr(L"Excluir Lista"));
    float s = Sc();
    POINT p{ (LONG)(x * s), (LONG)(y * s) };
    ClientToScreen(wnd, &p);
    int c = TrackPopupMenu(mm, TPM_RETURNCMD, p.x, p.y, 0, wnd, nullptr);
    DestroyMenu(mm);
    if (c == 1) UiExport(name);
    else if (c == 2) {
        wchar_t msg[256];
        swprintf_s(msg, Tr(L"Excluir a lista \"%ls\"?"), name.c_str());
        if (MessageBoxW(wnd, msg, Tr(L"Excluir Lista"), MB_YESNO | MB_ICONQUESTION) == IDYES) {
            ListsDelete(name);
            if (g_view == 5) UiSetView(3);
        }
    }
    InvalidateRect(wnd, nullptr, FALSE);
}

}  // namespace

void UiLButtonDown(float x, float y, bool dbl) {
    g_mouseDown = true;
    g_hoverX = x; g_hoverY = y;
    if (g_settingsOpen) { SettingsClick(x, y); return; }
    if (g_editOpen) { EditClick(x, y); return; }
    if (g_lyricsOpen) { LyricsClick(x, y); return; }
    if (g_eqOpen) { EqClick(x, y); return; }
    if (InputOn()) {
        D2D1_RECT_F ir = g_input.kind == IN_NEWLIST ? NewListPill() : g_input.rect;
        if (In(ir, x, y)) { g_caretT = g_tick; return; }  // clique dentro do campo: só mantém o foco
        InputCommit();                                    // clique fora: confirma e segue com o clique
    }
    // coluna de letras da tela cheia: arrasto rola o texto; clique simples (sem arrasto) salta
    if (g_overlay && g_ovPane == 0 && !g_lyrics.empty() && In(g_ovLyricRect, x, y)) {
        g_ovLyricDragDown = true;
        g_ovLyricDragging = false;
        g_ovLyricDragY0 = y;
        g_ovLyricScroll0 = g_ovLyricScroll;
        SetCapture(wnd);
        g_capture = true;
        return;
    }
    for (auto hit = g_hits.rbegin(); hit != g_hits.rend(); ++hit) {
        auto& h = *hit;
        if (!In(h.r, x, y)) continue;
        g_pressKind = h.kind; g_pressArg = h.arg;
        switch (h.kind) {
        case H_VIEW: UiSetView(h.arg); return;
        case H_HOME: UiSetView(3); return;
        case H_FILTER: UiSetView(h.arg); return;
        case H_NAV_BACK:
            if (g_view == 1 && !g_artistSel.empty()) g_artistSel.clear();
            else if (g_view == 2 && !g_albumSel.empty()) g_albumSel.clear();
            else UiSetView(3);
            g_scroll = 0; g_selRow = -1; g_viewT0 = g_tick; BuildRows();
            break;
        case H_NAV_FWD: return;
        case H_PLAYALL:
            if (!g_rows.empty()) { PlayFrom(g_rows, 0); return; }
            break;
        case H_SHUFFLEALL:
            g_shuffle = true; UiSaveSettings();
            if (!g_rows.empty()) { PlayFrom(g_rows, 0); return; }
            break;
        case H_DOTS: HeroMenu(x, y); return;
        case H_CHOOSEFOLDER: UiChooseFolder(); return;
        case H_WMIN: ShowWindow(wnd, SW_MINIMIZE); return;
        case H_WMAX: ShowWindow(wnd, IsZoomed(wnd) ? SW_RESTORE : SW_MAXIMIZE); return;
        case H_WCLOSE: DestroyWindow(wnd); return;
        case H_ROW:
            g_selRow = h.arg;
            if (dbl) { PlayFrom(g_rows, h.arg); return; }
            if (g_view == 5) {
                g_dragFrom = h.arg; g_dragTo = h.arg; g_dragActive = false; g_dragX0 = x; g_dragY0 = y; g_dragY = y;
                SetCapture(wnd); g_capture = true;
            }
            break;
        case H_ALBUM: {
            auto al = Albums();
            if (h.arg >= 0 && h.arg < (int)al.size()) {
                g_albumSel = al[h.arg]; g_scroll = 0; g_selRow = -1; g_viewT0 = g_tick; BuildRows();
                if (dbl && !g_rows.empty()) PlayFrom(g_rows, 0);
            }
            break;
        }
        case H_ARTIST: {
            auto ar = Artists();
            if (h.arg >= 0 && h.arg < (int)ar.size()) {
                g_artistSel = ar[h.arg]; g_scroll = 0; g_selRow = -1; g_viewT0 = g_tick; BuildRows();
            }
            break;
        }
        case H_TRANSPORT:
            if (h.arg == 0) { g_shuffle = !g_shuffle; g_shufT0 = g_tick; UiSaveSettings(); }
            else if (h.arg == 1) PlayerSkip(-1);
            else if (h.arg == 2) TogglePlay();
            else if (h.arg == 3) NextTrack(1);
            else { g_repeat = (g_repeat + 1) % 3; g_repT0 = g_tick; UiSaveSettings(); }
            break;
        case H_PROGRESS: case H_OPROGRESS: {
            g_scrubDrag = true;
            SetCapture(wnd); g_capture = true;
            double len = LenSecs();
            if (len > 0) SeekTo(len * std::clamp((double)(x - h.r.left) / (double)(h.r.right - h.r.left), 0.0, 1.0));
            break;
        }
        case H_VOLUME: case H_OVOLUME:
            SetVolume(std::clamp((x - h.r.left) / (h.r.right - h.r.left), 0.f, 1.f));
            UiSaveSettings();
            break;
        case H_SEARCH:
            UiSearchField(h.r, h.arg);
            return;
        case H_SORT:
            SortMenu(h.r);
            return;
        case H_PLAYLIST:
            if (h.arg >= 0 && h.arg < (int)g_playlists.size()) { g_playlistSel = g_playlists[h.arg].name; UiSetView(5); }
            return;
        case H_NEW:
            UiNewPlaylistField(NewListPill());
            return;
        case H_FAV: {
            int i = CurIndex();
            if (i >= 0) { ToggleFav(g_songs[i].path); BuildRows(); }
            break;
        }
        case H_SETTINGS: UiSettingsOpen(true); return;
        case H_LYRICS: LyricsSetOpen(!g_lyricsOpen); return;
        case H_OLYRICS:
            if (g_overlay) { g_ovPane = 0; InvalidateRect(wnd, nullptr, FALSE); return; }
            LyricsSetOpen(!g_lyricsOpen); return;
        case H_OUPNEXT:
            g_ovPane = 1;
            InvalidateRect(wnd, nullptr, FALSE);
            return;
        case H_LYRICLINE:
            if (h.arg >= 0 && h.arg < (int)g_lyrics.size() && g_lyrics[h.arg].t >= 0)
                SeekTo(g_lyrics[h.arg].t + 0.02);
            return;
        case H_EDITPLAYLIST:
            UiEditPlaylist(g_view == 4 ? PlaylistIndex(FavName()) : PlaylistIndex(g_playlistSel));
            return;
        case H_EXPAND:
            if (g_lyricsOpen) LyricsSetOpen(false);  // a tela cheia tem a própria coluna de letras
            UiOverlay(true);
            return;
        case H_CLOSE: UiOverlay(false); return;
        case H_EQ: UiEqOpen(true); return;
        case H_XFADE: g_xfade = !g_xfade; UiSaveSettings(); break;
        case H_IMPORT: UiImport(); return;
        case H_EXPORT: UiExport(g_playlistSel); return;
        case H_FOLDER: UiChooseFolder(); return;
        default: continue;
        }
        InvalidateRect(wnd, nullptr, FALSE);
        return;
    }
}

void UiLButtonUp(float x, float y) {
    g_mouseDown = false;
    if (g_ovLyricDragDown) {
        bool dragged = g_ovLyricDragging;
        g_ovLyricDragDown = false;
        g_ovLyricDragging = false;
        if (!dragged) {
            // clique simples na letra: salta para a linha (só quando há marcações de tempo)
            for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
                if (it->kind != H_LYRICLINE || !In(it->r, x, y)) continue;
                int i = it->arg;
                if (i >= 0 && i < (int)g_lyrics.size() && g_lyrics[i].t >= 0) SeekTo(g_lyrics[i].t + 0.02);
                break;
            }
            g_ovLyricManualT0 = -100;
        } else if (LyricsTimed()) {
            g_ovLyricManualT0 = g_tick;  // o automático retoma 3 s após soltar
        }
    }
    if (g_eqDragBand >= 0) {
        g_eqDragBand = -1;
        ConfigSave();
        UiSaveSettings();
    }
    g_pressKind = -1;
    g_pressArg = -1;
    g_scrubDrag = false;
    if (g_capture) { ReleaseCapture(); g_capture = false; }
    if (g_dragActive && g_view == 5 && g_dragFrom >= 0) {
        int to = g_dragTo >= 0 ? g_dragTo : RowAtY(g_dragY);
        if (to >= 0) MoveInPlaylist(g_playlistSel, g_dragFrom, to);
        BuildRows();
    }
    g_dragActive = false; g_dragFrom = -1; g_dragTo = -1;
    (void)x; (void)y;
    InvalidateRect(wnd, nullptr, FALSE);
}

void UiMouseMove(float x, float y) {
    g_hoverX = x; g_hoverY = y;
    if (g_ovLyricDragDown) {
        if (!g_ovLyricDragging && std::fabs(y - g_ovLyricDragY0) > 4) g_ovLyricDragging = true;
        if (g_ovLyricDragging) {
            g_ovLyricScroll = std::clamp(g_ovLyricScroll0 - (y - g_ovLyricDragY0), 0.f, OvLyricMaxScroll());
            g_ovLyricVel = 0;
            if (LyricsTimed()) g_ovLyricManualT0 = g_tick;
        }
    }
    if (g_eqOpen && g_eqDragBand >= 0) EqBandSet(g_eqDragBand, y);
    if (g_capture && g_view == 5 && g_dragFrom >= 0) {
        if (!g_dragActive && (std::fabs(x - g_dragX0) > 4 || std::fabs(y - g_dragY0) > 4)) g_dragActive = true;
        if (g_dragActive) {
            g_dragY = y;
            g_dragTo = RowAtY(y);
        }
    }
    if (g_scrubDrag) {
        float w = g_scrubHover.right - g_scrubHover.left;
        double len = LenSecs();
        if (len > 0 && w > 1) SeekTo(len * std::clamp((double)(x - g_scrubHover.left) / (double)w, 0.0, 1.0));
    }
    bool hand = false;
    for (auto& h : g_hits) {
        if (!In(h.r, x, y)) continue;
        if (h.kind == H_ROW || h.kind == H_ALBUM || h.kind == H_ARTIST || h.kind == H_VIEW || h.kind == H_PLAYLIST ||
            h.kind == H_HOME || h.kind == H_FILTER || h.kind == H_PLAYALL || h.kind == H_SHUFFLEALL ||
            h.kind == H_DOTS || h.kind == H_EXPAND || h.kind == H_CHOOSEFOLDER || h.kind == H_FAV ||
            h.kind == H_SEARCH || h.kind == H_TRANSPORT || h.kind == H_WCLOSE || h.kind == H_WMIN ||
            h.kind == H_WMAX || h.kind == H_NEW || h.kind == H_SETTINGS || h.kind == H_LYRICS || h.kind == H_OLYRICS ||
            h.kind == H_OUPNEXT || h.kind == H_EDITPLAYLIST || h.kind == H_THEME || h.kind == H_LANG || h.kind == H_EDITSAVE ||
            h.kind == H_EDITCANCEL || h.kind == H_EDITCOVER || h.kind == H_LYRICLINE || h.kind == H_SETCLOSE ||
            h.kind == H_EDITCLOSE || h.kind == H_PROGRESS || h.kind == H_OPROGRESS ||
            h.kind == H_EQ || h.kind == H_BAND || h.kind == H_EQCLOSE || h.kind == H_EQTOGGLE ||
            h.kind == H_EQPRESET) { hand = true; break; }
    }
    SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
    // Nada de InvalidateRect aqui: um mouse rápido geraria dezenas de pinturas por segundo e
    // competiria com o quadro de 60 Hz. O laço principal já invalida a cada quadro (~16 ms),
    // então o hover aparece com no máximo um quadro de atraso, sem travar a animação.
}

void UiMouseLeave() {
    g_hoverX = g_hoverY = -1;
    if (!g_capture) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiRButtonUp(float x, float y) {
    for (auto hit = g_hits.rbegin(); hit != g_hits.rend(); ++hit) {
        auto& h = *hit;
        if (!In(h.r, x, y)) continue;
        if (h.kind == H_ROW) { RowMenu(x, y, h.arg); return; }
        if (h.kind == H_PLAYLIST) { SidebarMenu(x, y, h.arg); return; }
        if (h.kind == H_VIEW && h.arg == 4) { SidebarMenu(x, y, PlaylistIndex(FavName())); return; }
        return;
    }
}

void UiWheel(float x, float y, int delta) {
    if (g_settingsOpen || g_editOpen || g_lyricsOpen || g_eqOpen) return;
    if (g_overlay && g_ovPane == 0 && !g_lyrics.empty() && In(g_ovLyricRect, x, y)) {
        float lineH = OvLyricLineH();
        g_ovLyricScroll = std::clamp(g_ovLyricScroll - delta / 120.f * lineH * 1.15f, 0.f, OvLyricMaxScroll());
        g_ovLyricVel = 0;
        if (LyricsTimed()) g_ovLyricManualT0 = g_tick;
        InvalidateRect(wnd, nullptr, FALSE);
        return;
    }
    float viewH = std::max(1.f, g_cardBottom - g_cardTop);
    float maxScroll = std::max(0.f, g_contentH - viewH + 16);
    g_scroll = std::clamp(g_scroll - delta / 120.f * 90, 0.f, maxScroll);
    InvalidateRect(wnd, nullptr, FALSE);
}

void UiKeyDown(WPARAM w) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    if (g_eqOpen) {
        if (w == VK_ESCAPE) UiEqOpen(false);
        return;
    }
    if (g_editOpen) {
        if (w == VK_ESCAPE) { UiEditClose(false); return; }
        if (w == VK_RETURN) { UiEditClose(true); return; }
        if (w == VK_TAB) { EditFieldFocus(g_input.kind == IN_EDITNAME ? 2 : 1); return; }
        if (InputOn() && w == VK_BACK) {
            if (!g_input.text.empty()) { g_input.text.pop_back(); g_anim = true; InvalidateRect(wnd, nullptr, FALSE); }
            return;
        }
        if (ctrl && w == 'A') { g_input.text.clear(); g_anim = true; InvalidateRect(wnd, nullptr, FALSE); return; }
        return;
    }
    if (g_settingsOpen) {
        if (w == VK_ESCAPE) UiSettingsOpen(false);
        return;
    }
    if (g_lyricsOpen && w == VK_ESCAPE) { LyricsSetOpen(false); return; }
    if (InputOn()) {  // o campo de vidro come o teclado enquanto está aberto
        if (w == VK_ESCAPE) InputCancel();
        else if (w == VK_RETURN) InputCommit();
        else if (w == VK_BACK) {
            if (!g_input.text.empty()) { g_input.text.pop_back(); InputLive(); }
        } else if (w == VK_DELETE && ctrl) {
            g_input.text.clear(); InputLive();
        }
        return;
    }
    if (w == VK_ESCAPE && g_overlay) { UiOverlay(false); return; }
    if (w == VK_SPACE) TogglePlay();
    else if (ctrl && w == VK_RIGHT) NextTrack(1);
    else if (ctrl && w == VK_LEFT) NextTrack(-1);
    else if (ctrl && w == VK_UP) { SetVolume(g_volume + 0.1f); UiSaveSettings(); }
    else if (ctrl && w == VK_DOWN) { SetVolume(g_volume - 0.1f); UiSaveSettings(); }
    else if (ctrl && w == 'W') DestroyWindow(wnd);
    else if (w == VK_RETURN && g_selRow >= 0) PlayFrom(g_rows, g_selRow);
    else if ((w == VK_UP || w == VK_DOWN) && !g_rows.empty()) {
        g_selRow = std::clamp(g_selRow + (w == VK_UP ? -1 : 1), 0, (int)g_rows.size() - 1);
    }
    InvalidateRect(wnd, nullptr, FALSE);
}

void UiChar(WPARAM w) {
    if (!InputOn()) return;
    wchar_t ch = (wchar_t)w;
    if (ch < 0x20 || (ch >= 0x7F && ch <= 0x9F)) return;  // controles nunca entram no texto
    g_input.text += ch;
    InputLive();
}

void UiSearchField(D2D1_RECT_F r, int anchor) {
    g_input.kind = IN_SEARCH;
    g_input.anchor = anchor;
    g_input.text = g_search;
    g_input.rect = r;
    g_caretT = g_tick;
    g_anim = true;
    InvalidateRect(wnd, nullptr, FALSE);
}

void UiNewPlaylistField(D2D1_RECT_F r) {
    g_input.kind = IN_NEWLIST;
    g_input.anchor = 0;
    g_input.text.clear();
    g_input.rect = r;
    g_caretT = g_tick;
    g_anim = true;
    InvalidateRect(wnd, nullptr, FALSE);
}

void UiSortMenu(D2D1_RECT_F r) { SortMenu(r); }

void UiRowMenu(float x, float y, int row) { RowMenu(x, y, row); }

void UiSidebarMenu(float x, float y, int listIndex) { SidebarMenu(x, y, listIndex); }

void UiImport() {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    COMDLG_FILTERSPEC f[] = { { L"Listas do Music (*.m3u;*.m3u8)", L"*.m3u;*.m3u8" } };
    d->SetFileTypes(1, f);
    if (SUCCEEDED(d->Show(wnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it)) && it) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                ImportM3u(p);
                CoTaskMemFree(p);
                ListsLoad();
                InvalidateRect(wnd, nullptr, FALSE);
            }
            it->Release();
        }
    }
    d->Release();
}

void UiExport(const std::wstring& name) {
    if (name.empty()) return;
    IFileSaveDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    COMDLG_FILTERSPEC f[] = { { L"Lista do Music (*.m3u8)", L"*.m3u8" } };
    d->SetFileTypes(1, f);
    d->SetDefaultExtension(L"m3u8");
    std::wstring def = name + L".m3u8";
    d->SetFileName(def.c_str());
    if (SUCCEEDED(d->Show(wnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it)) && it) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                ExportM3u(name, p);
                CoTaskMemFree(p);
            }
            it->Release();
        }
    }
    d->Release();
}

void UiOpenFolder(const std::wstring& path) {
    std::wstring cmd = L"/select,\"" + path + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", cmd.c_str(), nullptr, SW_SHOWNORMAL);
}

void UiChooseFolder() {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    DWORD opts = 0;
    if (SUCCEEDED(d->GetOptions(&opts))) d->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    d->SetTitle(TrPick(L"Escolher Pasta", L"Choose Folder"));
    if (!g_root.empty()) {
        IShellItem* start = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(g_root.c_str(), nullptr, IID_PPV_ARGS(&start))) && start) {
            d->SetFolder(start);
            start->Release();
        }
    }
    if (SUCCEEDED(d->Show(wnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it)) && it) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                LibSetRoot(wnd, p);
                CoTaskMemFree(p);
                g_scroll = 0; g_selRow = -1;
                BuildRows();
                InvalidateRect(wnd, nullptr, FALSE);
            }
            it->Release();
        }
    }
    d->Release();
}

void UiLoadSettings() {
    g_xfadeSecs = 4;  // sobreposição equal-power fixa de 4,0 s
    auto v = ReadLines(DataPath(L"musica\\ajustes.txt"));
    for (auto& l : v) {
        if (l.rfind(L"volume=", 0) == 0) g_volume = std::clamp((float)_wtof(l.c_str() + 7), 0.f, 1.f);
        else if (l.rfind(L"shuffle=", 0) == 0) g_shuffle = l.substr(8) == L"1";
        else if (l.rfind(L"repeat=", 0) == 0) g_repeat = std::clamp(_wtoi(l.c_str() + 7), 0, 2);
        else if (l.rfind(L"crossfade=", 0) == 0) g_xfade = l.substr(10) != L"0";
    }
}

void UiSaveSettings() {
    std::vector<std::wstring> v;
    wchar_t b[64];
    swprintf_s(b, L"volume=%.2f", g_volume); v.push_back(b);
    v.push_back(std::wstring(L"shuffle=") + (g_shuffle ? L"1" : L"0"));
    swprintf_s(b, L"repeat=%d", g_repeat); v.push_back(b);
    v.push_back(std::wstring(L"crossfade=") + (g_xfade ? L"1" : L"0"));
    swprintf_s(b, L"crosssecs=%d", g_xfadeSecs); v.push_back(b);
    WriteLines(DataPath(L"musica\\ajustes.txt"), v);
}

void UiSettingsOpen(bool open) {
    if (open) {
        if (g_editOpen) UiEditClose(false);
        if (g_lyricsOpen) LyricsSetOpen(false);
    }
    g_settingsOpen = open;
    g_settingsT0 = g_tick;
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiEditPlaylist(int listIndex) {
    if (listIndex < 0 || listIndex >= (int)g_playlists.size()) return;
    if (g_settingsOpen) UiSettingsOpen(false);
    if (g_lyricsOpen) LyricsSetOpen(false);
    Playlist& p = g_playlists[listIndex];
    g_editList = listIndex;
    g_editName = p.name;
    g_editDesc = p.description;
    g_editOpen = true;
    g_editT0 = g_tick;
    g_editFocus = 1;
    g_input.kind = IN_EDITNAME;
    g_input.text = g_editName;
    g_caretT = g_tick;
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiEditClose(bool save) {
    if (!g_editOpen) return;
    if (save) {
        if (g_input.kind == IN_EDITNAME) g_editName = g_input.text;
        else if (g_input.kind == IN_EDITDESC) g_editDesc = g_input.text;
        std::wstring old = (g_editList >= 0 && g_editList < (int)g_playlists.size()) ? g_playlists[g_editList].name : L"";
        std::wstring name = Trim(g_editName);
        if (name.empty() || !_wcsicmp(name.c_str(), old.c_str())) name = old;
        else if (ListsFind(name)) name = old;            // nome já usado: mantém o atual
        else PlaylistRename(old, name);
        int i = PlaylistIndex(name);
        if (i >= 0) {
            g_playlists[i].description = g_editDesc;
            PlaylistMetaSave(g_playlists[i]);
            if (g_view == 5) g_playlistSel = g_playlists[i].name;
        }
        BuildRows();
    }
    g_editOpen = false;
    g_editFocus = 0;
    g_input.kind = IN_NONE;
    g_anim = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiPickPlaylistCover() {
    std::wstring name = (g_editList >= 0 && g_editList < (int)g_playlists.size()) ? g_playlists[g_editList].name : g_playlistSel;
    if (name.empty()) return;
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))) || !d) return;
    COMDLG_FILTERSPEC f[] = { { L"Imagens (*.png;*.jpg;*.jpeg;*.bmp;*.webp)", L"*.png;*.jpg;*.jpeg;*.bmp;*.webp" } };
    d->SetFileTypes(1, f);
    d->SetTitle(Tr(L"Alterar Capa"));
    if (SUCCEEDED(d->Show(wnd))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(d->GetResult(&it)) && it) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                SetPlaylistCover(name, p);
                CoTaskMemFree(p);
                if (wnd) InvalidateRect(wnd, nullptr, FALSE);
            }
            it->Release();
        }
    }
    d->Release();
}

void UiApplyTheme() {
    AmbientDrop();
    ArtReset();
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void UiResetFonts() {
    // Os formatos de texto não dependem do tema; o idioma só troca as strings.
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

// Usado pelo WM_NCHITTEST (main.cpp): qualquer controle cujo retângulo encoste na faixa
// arrastável do topo precisa responder HTCLIENT, senão o Windows transforma o clique num
// arrasto da janela (era o caso da engrenagem de Ajustes). g_hits é o último quadro pintado.
bool UiTopBarHit(float x, float y) {
    float band = BAR > 0 ? BAR : 52.f;
    // A engrenagem de Ajustes é conhecida por geometria, não só pelo último quadro pintado:
    // funciona já no primeiro clique depois de abrir o app.
    if (!g_overlay) {
        float sx = M + SIDEW;
        D2D1_RECT_F gear = D2D1::RectF(sx - 38, M + 14, sx - 14, M + 38);
        if (In(gear, x, y)) return true;
    }
    for (const auto& h : g_hits) {
        if (h.r.top < band + 4.f && In(h.r, x, y)) return true;
    }
    return false;
}

}  // namespace musica
