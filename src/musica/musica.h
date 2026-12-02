/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
#pragma once
// Música (WacOSMusic) — estado e interfaces comuns aos módulos:
//   biblioteca.cpp  índice em disco (indice.bin), leitura de tags (ID3v2/FLAC/MP4/OGG/WAV),
//                   capas embutidas (APIC/PICTURE/covr), varredura em segundo plano e watcher.
//   capas.cpp       decodificação WIC, cache de capas em PNG, brilho ambiente e miniaturas D2D.
//   listas.cpp      listas .m3u8 (Favoritos incluída), importar/exportar.
//   tocador.cpp     MediaPlayer A/B com crossfade, fila, repetição e volume.
//   ui.cpp          desenho Liquid Glass (barra lateral, músicas, álbuns, artistas, player e tela cheia).
//   main.cpp        janela, mensagens e entrada.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../comum/app2d.h"
#include <shobjidl.h>
#include <shellapi.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <map>
#include <mutex>
#include <thread>
#include <random>
#include <atomic>
#include <functional>
#include <set>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Audio.h>
#include <winrt/Windows.Media.Render.h>
#include <winrt/Windows.Media.Effects.h>
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "shlwapi.lib")

using namespace app2d;

namespace musica {

namespace wmp = winrt::Windows::Media::Playback;
namespace wmc = winrt::Windows::Media::Core;
namespace wma = winrt::Windows::Media::Audio;
namespace wmr = winrt::Windows::Media::Render;
namespace wme = winrt::Windows::Media::Effects;

// ---- mensagens da janela
inline const UINT WM_LIB_DONE = WM_APP + 3;
inline const UINT WM_ART = WM_APP + 4;
inline const UINT WM_ENDED = WM_APP + 6;
inline const UINT WM_SKIP = WM_APP + 7;
inline const UINT WM_LIB_CHANGED = WM_APP + 8;
inline const UINT WM_ART_FAIL = WM_APP + 9;
inline const UINT WM_LYRICS = WM_APP + 10;
inline const UINT WM_ART_ONLINE = WM_APP + 11;

// ---- configuração (config.json: tema e idioma do app)
inline int g_theme = 0;   // 0 sistema, 1 escuro, 2 claro
inline int g_lang = -1;   // -1 sistema; senão idioma::Lang (EN, AR, FR, ES, PT, DE, HI, NL, RU, TR, JA, ZH)
bool DarkUi();
void ConfigLoad();
void ConfigSave();
void ApplyLanguage();

// ---- música
struct Song {
    std::wstring path, title, artist, album;
    int track = 0;
    double secs = 0;
    FILETIME added{};
    unsigned long long size = 0;
    FILETIME write{};
    std::wstring cover;  // chave da capa (arquivo em capas\<chave>.png), vazio = sem capa embutida
};

inline std::vector<Song> g_songs;
inline std::mutex g_mx;
inline std::atomic<bool> g_scanning{ false };
inline std::atomic<int> g_scanCount{ 0 };
inline std::atomic<int> g_rootGen{ 0 };  // muda quando a pasta da biblioteca é trocada
inline std::wstring g_root;  // pasta Música (ou --pasta / pasta escolhida)

// ---- biblioteca
void LibInit();
bool LibLoad();
void LibSave();
void LibScan(HWND hwnd, bool force);
void LibWatch(HWND hwnd);
void LibStopWatch();
void LibSetRoot(HWND hwnd, const std::wstring& path);
Song ReadSong(const std::wstring& path);
int FindSong(const std::wstring& path);
std::wstring CoverDir();
std::wstring CoverKey(const Song& s);
std::wstring CoverFile(const std::wstring& key);
std::wstring MusicRoot();

// ---- capas
struct ArtData {
    std::wstring key;
    UINT w = 0, h = 0;
    std::vector<BYTE> px;      // BGRA pré-multiplicado
    UINT gw = 0, gh = 0;
    std::vector<BYTE> glow;    // 12 x 12 BGRA
    D2D1_COLOR_F avg{ 0.35f, 0.35f, 0.4f, 1 };
    D2D1_COLOR_F vibe{ 0.9f, 0.25f, 0.35f, 1 };
    // três cores dominantes e saturadas da capa (malha ambiente Golden Gate)
    D2D1_COLOR_F cols[3]{
        { 0.92f, 0.15f, 0.30f, 1 }, { 0.55f, 0.20f, 0.85f, 1 }, { 0.20f, 0.55f, 0.90f, 1 } };
};

struct ArtBmp {
    ID2D1Bitmap* bmp = nullptr;
    ID2D1Bitmap* glow = nullptr;
    D2D1_COLOR_F avg{ 0.35f, 0.35f, 0.4f, 1 };
    D2D1_COLOR_F vibe{ 0.9f, 0.25f, 0.35f, 1 };
    D2D1_COLOR_F cols[3]{
        { 0.92f, 0.15f, 0.30f, 1 }, { 0.55f, 0.20f, 0.85f, 1 }, { 0.20f, 0.55f, 0.90f, 1 } };
};

ID2D1Bitmap* Art(const Song& s);
ID2D1Bitmap* ArtGlow(const Song& s);
D2D1_COLOR_F ArtAvg(const Song& s);
D2D1_COLOR_F ArtVibe(const Song& s);  // cor viva e saturada tirada da capa (brilho ambiente)
void ArtColors(const Song& s, D2D1_COLOR_F out[3]);  // 3 cores dominantes/saturadas (malha ambiente)
void ArtMessage(LPARAM l);
void ArtFail(LPARAM l);
void ArtReset();
void DrawArtRounded(ID2D1Bitmap* b, D2D1_RECT_F r, float rad);
void DrawArtCircle(ID2D1Bitmap* b, D2D1_RECT_F r);
void DrawGlow(const Song& s, D2D1_RECT_F area, bool dark);
ID2D1Bitmap* ArtFile(const std::wstring& file);       // capa avulsa (PNG/JPG), em cache
bool SaveArtPng(const std::wstring& file, const BYTE* data, size_t n);  // reencoda como PNG no cache
void ArtRetry(const std::wstring& key);

// ---- vidro fosco: fundo ambiente desfocado por ID2D1GaussianBlur
ID2D1Bitmap* AmbientGlass(D2D1_SIZE_F sz, const D2D1_COLOR_F cols[3], bool dark, float breath);
void AmbientDrop();
ID2D1Bitmap* NoiseBitmap();
void DrawNoise(D2D1_RECT_F area);

// ---- listas
struct Playlist {
    std::wstring name;
    std::vector<std::wstring> paths;
    std::wstring description;
    std::wstring cover;  // caminho da capa personalizada (.png/.jpg), vazio = primeira capa
};
inline std::vector<Playlist> g_playlists;
inline std::vector<int> g_listArt;  // capa de cada lista (índice em g_songs, -1 = sem capa)

std::wstring ListasDir();
std::wstring FavName();
void ListsLoad();
void ListsSave(const Playlist& p);
void ListsDelete(const std::wstring& name);
Playlist* ListsFind(const std::wstring& name);
bool IsFav(const std::wstring& path);
void ToggleFav(const std::wstring& path);
void AddToPlaylist(const std::wstring& name, const std::wstring& path);
void RemoveFromPlaylist(const std::wstring& name, int index);
void MoveInPlaylist(const std::wstring& name, int from, int to);
bool ImportM3u(const std::wstring& file);
bool ExportM3u(const std::wstring& name, const std::wstring& file);
int PlaylistIndex(const std::wstring& name);
void PlaylistMetaLoad(Playlist& p);
void PlaylistMetaSave(const Playlist& p);
std::wstring PlaylistCoverFile(const std::wstring& name);
void PlaylistRename(const std::wstring& from, const std::wstring& to);
bool SetPlaylistCover(const std::wstring& name, const std::wstring& image);
void CoversDirEnsure();

// ---- tocador
inline wmp::MediaPlayer g_pa{ nullptr }, g_pb{ nullptr };
inline wmp::MediaPlayer* g_cur = nullptr;
inline std::vector<int> g_queue;
inline std::vector<std::wstring> g_queuePaths;  // caminho de cada item da fila (os índices mudam na varredura)
inline std::wstring g_nowPath;                    // caminho da faixa realmente tocando (não o índice)
inline int g_pos = -1;
inline bool g_shuffle = false;
inline int g_repeat = 0;       // 0 não, 1 tudo, 2 uma
inline float g_volume = 0.8f;
inline bool g_xfade = true;
inline int g_xfadeSecs = 4;  // sobreposição equal-power de 4,0 s (o padrão do Apple Music)
inline bool g_fading = false;
inline double g_fadeT = 0;
inline wmp::MediaPlayer* g_fadeFrom = nullptr;
inline wmp::MediaPlayer* g_fadeTo = nullptr;
inline std::atomic<int> g_smtcGen{ 0 };

void PlayerInit(HWND hwnd);
void PlayerTick();
void PlayFrom(const std::vector<int>& list, int start);
void PlayIndex(int pos);
void TogglePlay();
void NextTrack(int d);
void SeekTo(double secs);
double PosSecs();
double LenSecs();
bool IsPlaying();
void SetVolume(float v);
int CurIndex();
void QueueRepath();  // reencontra a fila pelos caminhos depois que a biblioteca é reordenada
void PlayerClose();
void PlayerEnded(bool fromB, bool fromEq = false);
void PlayerSkip(int d);

// ---- equalizador de 10 bandas (Windows AudioGraph + EqualizerEffectDefinition)
// A reprodução segue pelo MediaPlayer; com o EQ ligado o áudio passa a sair de um
// AudioGraph com o efeito EqualizerEffectDefinition, usando a mesma posição/volume.
bool EqSetEnabled(bool on);   // alterna o motor (comutação suave na posição atual); false = indisponível
void EqApplyBands();          // aplica g_eqBands (32 Hz–16 kHz) ao efeito em tempo real
bool EqReady();               // true quando o AudioGraph está montado
void EqShutdown();

// ---- letras sincronizadas (SYLT/USLT, .lrc ou lrclib.net)
struct LyricLine {
    double t = 0;
    std::wstring text;
};
inline std::vector<LyricLine> g_lyrics;
inline std::wstring g_lyricsFor;   // caminho da música das letras atuais
inline std::atomic<bool> g_lyricsLoading{ false };
inline bool g_lyricsOpen = false;
inline int g_lyricSel = -1;
inline float g_lyricScroll = 0;    // deslocamento suave da lista (px)
inline double g_lyricT0 = -100;    // início do destaque da linha atual
inline std::wstring g_lyricsStatus;
void LyricsLoad(const Song& s);
void LyricsOnSong(const Song& s);
void LyricsTick();
void LyricsMessage(LPARAM l);
void LyricsSetOpen(bool on);
int LyricActive();
bool LyricsTimed();  // true quando a letra tem marcações de tempo (LRC/SYLT); false = texto corrido
void LyricsDrawCacheReset();

// ---- capa online (Deezer + iTunes, correspondência exata)
void ArtFetchOnline(const Song& s);
void ArtOnlineMessage(LPARAM l);

// ---- interface
inline int g_view = 3;  // 0 recentes, 1 artistas, 2 álbuns, 3 músicas, 4 favoritos, 5 lista
inline std::wstring g_artistSel, g_albumSel, g_playlistSel;
inline float g_scroll = 0, g_contentH = 0;
inline int g_selRow = -1;
inline std::vector<int> g_rows;
inline std::wstring g_search;
inline int g_sortBy = 0;
inline bool g_overlay = false;
inline bool g_eqOpen = false;
inline bool g_eqOn = false;
inline float g_eqBands[10] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
inline double g_tick = 0;
inline float g_hoverX = -1, g_hoverY = -1;
inline int g_dragRow = -1, g_dragFrom = -1, g_dragTo = -1;
inline float g_dragY = 0;
inline bool g_dragActive = false;
inline float g_dragX0 = 0, g_dragY0 = 0;
inline bool g_playingArt = false;
inline bool g_anim = false;  // há animação (brilho, transição de vista, tela cheia) pedindo quadros
inline bool g_windowActive = true;
inline bool g_settingsOpen = false;
inline bool g_editOpen = false;
inline int g_editList = -1;          // índice da lista sendo editada
inline std::wstring g_editName, g_editDesc;
inline bool g_editNameFocus = true;
inline bool g_focusLyrics = false;

struct Hit { int kind, arg; D2D1_RECT_F r; };
inline std::vector<Hit> g_hits;

// WM_NCHITTEST: true quando o ponto cai num botão interativo da faixa arrastável do topo.
bool UiTopBarHit(float x, float y);

void UiInit();
void PaintAll();
void BuildRows();
bool Matches(const std::wstring& a);
void UiLButtonDown(float x, float y, bool dbl);
void UiLButtonUp(float x, float y);
void UiMouseMove(float x, float y);
void UiMouseLeave();
void UiRButtonUp(float x, float y);
void UiWheel(float x, float y, int delta);
void UiKeyDown(WPARAM w);
void UiChar(WPARAM w);
void UiSetView(int v);
void UiSearchField(D2D1_RECT_F r, int anchor = 0);
void UiOverlay(bool open);
void UiNewPlaylistField(D2D1_RECT_F r);
void UiSortMenu(D2D1_RECT_F r);
void UiRowMenu(float x, float y, int row);
void UiSidebarMenu(float x, float y, int listIndex);
void UiImport();
void UiExport(const std::wstring& name);
void UiSaveSettings();
void UiLoadSettings();
void UiOpenFolder(const std::wstring& path);
void UiChooseFolder();
void UiSettingsOpen(bool open);
void UiEqOpen(bool open);  // modal do equalizador (vidro fosco, 10 bandas, predefinições)
void UiEditPlaylist(int listIndex);
void UiEditClose(bool save);
void UiPickPlaylistCover();
void UiApplyTheme();
void UiResetFonts();

inline IDWriteTextFormat* FmtR(float size, DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL,
                               DWRITE_TEXT_ALIGNMENT a = DWRITE_TEXT_ALIGNMENT_LEADING, bool wrap = false,
                               const wchar_t* fam = nullptr) {
    IDWriteTextFormat* f = Fmt(size, w, a, wrap, fam);
    if (f) f->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
    return f;
}
bool IsRtl(const std::wstring& s);

// ---- utilidades
inline std::wstring Lower(std::wstring s) { for (auto& c : s) c = towlower(c); return s; }
inline std::wstring Mmss(double s) {
    if (s < 0) s = 0;
    int t = (int)s;
    wchar_t b[24];
    swprintf_s(b, L"%d:%02d", t / 60, t % 60);
    return b;
}
inline bool IsAudioExt(const std::wstring& ext) {
    std::wstring x = Lower(ext);
    return x == L".mp3" || x == L".m4a" || x == L".flac" || x == L".wav" || x == L".aac" ||
           x == L".ogg" || x == L".opus" || x == L".wma" || x == L".aif" || x == L".aiff";
}
std::wstring Trim(std::wstring s);

}  // namespace musica
