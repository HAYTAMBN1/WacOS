/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Tocador: MediaPlayer do Windows (Central de Controle/teclas de mídia) com dois players para o crossfade.
#include "musica.h"

namespace musica {
namespace {

int g_fadeNext = -1;
std::wstring g_fadeNextPath;  // caminho do próximo lado do crossfade (o índice pode ficar velho)
DWORD g_lastTick = 0;

// ---------- equalizador real: AudioGraph + EqualizerEffectDefinition ----------
// Com o EQ ligado, o som sai de um grafo de áudio (fonte = arquivo, saída = dispositivo)
// com o efeito nativo da Microsoft. O MediaPlayer continua como sombra muda para a Central
// de Controle/teclas de mídia e para o estado play/pause; o crossfade fica desligado nesse modo.
struct EqState {
    wma::AudioGraph graph{ nullptr };
    wma::AudioDeviceOutputNode out{ nullptr };
    wma::MediaSourceAudioInputNode node{ nullptr };
    wma::EqualizerEffectDefinition fx{ nullptr };
    bool ready = false;
    bool playing = false;
    int gen = 0;      // invalida eventos de conclusão de nós antigos
    int endGen = -1;  // geração que realmente terminou
    std::wstring path;
};
EqState g_eq;
const double kEqFreq[10] = { 32, 64, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

double EqCurveDb(double f) {
    if (f <= kEqFreq[0]) return g_eqBands[0] * 12.0;
    for (int i = 1; i < 10; i++) {
        if (f <= kEqFreq[i]) {
            double t = std::log(f / kEqFreq[i - 1]) / std::log(kEqFreq[i] / kEqFreq[i - 1]);
            return (g_eqBands[i - 1] + (g_eqBands[i] - g_eqBands[i - 1]) * t) * 12.0;
        }
    }
    return g_eqBands[9] * 12.0;
}

void EqApplyBandsImpl() {
    if (!g_eq.ready || !g_eq.fx) return;
    try {
        auto bands = g_eq.fx.Bands();  // IVectorView já preenchido pelo Windows
        for (uint32_t i = 0; i < bands.Size(); i++) {
            auto b = bands.GetAt(i);
            double db = EqCurveDb(b.FrequencyCenter());
            b.Gain(std::clamp(db, -12.0, 12.0));  // o AudioGraph aplica na hora
        }
    } catch (...) {}
}

bool EqBuild() {
    if (g_eq.ready) return true;
    try {
        wma::AudioGraphSettings st(wmr::AudioRenderCategory::Media);
        st.QuantumSizeSelectionMode(wma::QuantumSizeSelectionMode::SystemDefault);
        auto r = wma::AudioGraph::CreateAsync(st).get();
        if (r.Status() != wma::AudioGraphCreationStatus::Success) return false;
        g_eq.graph = r.Graph();
        auto o = g_eq.graph.CreateDeviceOutputNodeAsync().get();
        if (o.Status() != wma::AudioDeviceNodeCreationStatus::Success) {
            g_eq.graph = nullptr;
            return false;
        }
        g_eq.out = o.DeviceOutputNode();
        g_eq.fx = wma::EqualizerEffectDefinition(g_eq.graph);
        g_eq.ready = true;
        EqApplyBandsImpl();
        return true;
    } catch (...) {
        g_eq.ready = false;
        g_eq.graph = nullptr;
        g_eq.out = nullptr;
        g_eq.fx = nullptr;
        return false;
    }
}

bool EqPlaySong(const Song& s, double pos, bool play) {
    if (!EqBuild()) return false;
    try {
        g_eq.gen++;
        int gen = g_eq.gen;
        g_eq.endGen = -1;
        g_eq.graph.Stop();
        if (g_eq.node) { try { g_eq.node.Stop(); } catch (...) {} g_eq.node = nullptr; }
        auto src = wmc::MediaSource::CreateFromUri(winrt::Windows::Foundation::Uri(L"file:///" + s.path));
        auto r = g_eq.graph.CreateMediaSourceAudioInputNodeAsync(src).get();
        if (r.Status() != wma::MediaSourceAudioInputNodeCreationStatus::Success) return false;
        auto node = r.Node();
        // Sem o efeito ligado ao nó e à saída, o grafo ficaria mudo. Se algo falhar,
        // o chamador volta ao MediaPlayer em vez de tocar em silêncio.
        node.EffectDefinitions().Append(g_eq.fx);
        node.AddOutgoingConnection(g_eq.out);
        node.OutgoingGain(g_volume);
        if (pos > 0.05)
            node.Seek(winrt::Windows::Foundation::TimeSpan((long long)(pos * 1e7)));
        node.MediaSourceCompleted([gen](auto&&, auto&&) {
            if (gen != g_eq.gen) return;  // evento atrasado de uma faixa anterior
            g_eq.endGen = gen;
            if (wnd) PostMessageW(wnd, WM_ENDED, 2, 0);
        });
        g_eq.node = node;
        g_eq.path = s.path;
        g_eq.playing = play;
        // O grafo fica sempre rodando enquanto o EQ está ligado; o nó é que pausa.
        g_eq.graph.Start();
        if (!play) node.Stop();
        return true;
    } catch (...) {
        g_eq.node = nullptr;
        g_eq.playing = false;
        try { if (g_eq.graph) g_eq.graph.Stop(); } catch (...) {}
        return false;
    }
}

void EqStopNode() {
    g_eq.gen++;
    g_eq.endGen = -1;
    try { if (g_eq.node) g_eq.node.Stop(); } catch (...) {}
    g_eq.node = nullptr;
    g_eq.playing = false;
    try { if (g_eq.graph) g_eq.graph.Stop(); } catch (...) {}
}

double EqPos() {
    try { return g_eq.node ? g_eq.node.Position().count() / 1e7 : 0.0; } catch (...) { return 0.0; }
}

double EqLen() {
    try { return g_eq.node ? g_eq.node.Duration().count() / 1e7 : 0.0; } catch (...) { return 0.0; }
}


void UpdateTitle() {
    int i = CurIndex();
    if (i < 0) return;
    const Song& s = g_songs[i];
    SetWindowTextW(wnd, (s.title + L" — " + s.artist).c_str());
}

wmp::MediaPlaybackItem Item(const Song& s) {
    wmp::MediaPlaybackItem item(wmc::MediaSource::CreateFromUri(winrt::Windows::Foundation::Uri(L"file:///" + s.path)));
    try {
        auto dp = item.GetDisplayProperties();
        dp.Type(winrt::Windows::Media::MediaPlaybackType::Music);
        auto mp = dp.MusicProperties();
        mp.Title(s.title); mp.Artist(s.artist); mp.AlbumTitle(s.album);
        item.ApplyDisplayProperties(dp);
        int gen = ++g_smtcGen;
        std::wstring path = s.cover.empty() ? s.path : CoverFile(s.cover);
        std::thread([item, path, gen] {
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                auto f = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path).get();
                auto th = f.GetThumbnailAsync(winrt::Windows::Storage::FileProperties::ThumbnailMode::MusicView, 300).get();
                if (th && th.Type() == winrt::Windows::Storage::FileProperties::ThumbnailType::Image && gen == g_smtcGen) {
                    auto dp = item.GetDisplayProperties();
                    dp.Thumbnail(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromStream(th));
                    item.ApplyDisplayProperties(dp);
                }
            } catch (...) {}
        }).detach();
    } catch (...) {}
    return item;
}

void ApplyVolumes(float a, float b) {
    try { if (g_pa) g_pa.Volume(std::clamp(a, 0.f, 1.f)); } catch (...) {}
    try { if (g_pb) g_pb.Volume(std::clamp(b, 0.f, 1.f)); } catch (...) {}
}

void FinishFade() {
    if (!g_fading) return;
    try { if (g_fadeFrom) { g_fadeFrom->Pause(); g_fadeFrom->Source(nullptr); } } catch (...) {}
    g_cur = g_fadeTo;
    g_pos = g_fadeNext;
    // A capa/título/linha só trocam agora, no fim real do crossfade — nunca quando o player B é pré-carregado.
    if (!g_fadeNextPath.empty()) {
        g_nowPath = g_fadeNextPath;
        int k = FindSong(g_fadeNextPath);
        if (k >= 0 && g_pos >= 0 && g_pos < (int)g_queue.size()) g_queue[g_pos] = k;
        if (k >= 0) LyricsOnSong(g_songs[k]);
    }
    g_fadeNext = -1;
    g_fadeNextPath.clear();
    g_fading = false;
    g_fadeFrom = g_fadeTo = nullptr;
    try {
        if (g_pa) g_pa.CommandManager().IsEnabled(g_cur == &g_pa);
        if (g_pb) g_pb.CommandManager().IsEnabled(g_cur == &g_pb);
    } catch (...) {}
    ApplyVolumes(g_cur == &g_pa ? g_volume : 0.f, g_cur == &g_pb ? g_volume : 0.f);
    UpdateTitle();
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

bool EnsureB() {
    if (g_pb) return true;
    try {
        g_pb = wmp::MediaPlayer();
        g_pb.Volume(0);
        g_pb.MediaEnded([](auto&&, auto&&) { if (wnd) PostMessageW(wnd, WM_ENDED, 1, 0); });
        g_pb.CommandManager().IsEnabled(false);
        return true;
    } catch (...) { g_pb = nullptr; return false; }
}

}  // namespace

void PlayerInit(HWND hwnd) {
    try {
        g_pa = wmp::MediaPlayer();
        g_pa.Volume(g_volume);
        g_pa.MediaEnded([hwnd](auto&&, auto&&) { if (hwnd) PostMessageW(hwnd, WM_ENDED, 0, 0); });
        auto cm = g_pa.CommandManager();
        cm.NextBehavior().EnablingRule(wmp::MediaCommandEnablingRule::Always);
        cm.PreviousBehavior().EnablingRule(wmp::MediaCommandEnablingRule::Always);
        cm.NextReceived([hwnd](auto&&, wmp::MediaPlaybackCommandManagerNextReceivedEventArgs const& a) {
            a.Handled(true);
            if (hwnd) PostMessageW(hwnd, WM_SKIP, 1, 0);
        });
        cm.PreviousReceived([hwnd](auto&&, wmp::MediaPlaybackCommandManagerPreviousReceivedEventArgs const& a) {
            a.Handled(true);
            if (hwnd) PostMessageW(hwnd, WM_SKIP, (WPARAM)-1, 0);
        });
        g_cur = &g_pa;
    } catch (...) {}
    g_lastTick = GetTickCount();
}

void PlayIndex(int pos) {
    if (pos < 0 || pos >= (int)g_queue.size()) return;
    if (g_fading) FinishFade();
    int si = g_queue[pos];
    if (si < 0 || si >= (int)g_songs.size()) return;
    const Song& s = g_songs[si];
    if (!g_pa) return;
    bool eq = g_eqOn;
    if (eq && !EqBuild()) { g_eqOn = false; eq = false; }
    try {
        if (g_pb) { g_pb.Pause(); g_pb.Source(nullptr); }
        g_pa.CommandManager().IsEnabled(true);
        g_pa.Source(Item(s));
        g_pa.Volume(eq ? 0.f : g_volume);
        g_pa.Play();
        g_cur = &g_pa;
    } catch (...) {}
    if (eq && !EqPlaySong(s, 0.0, true)) {
        // o grafo não abriu o arquivo: volta ao MediaPlayer sem interromper a música
        g_eqOn = false;
        try { g_pa.Volume(g_volume); } catch (...) {}
    }
    g_pos = pos;
    g_nowPath = s.path;
    LyricsOnSong(s);
    ArtFetchOnline(s);
    if (pos < (int)g_queuePaths.size()) g_queuePaths[pos] = g_nowPath;
    else { g_queuePaths.resize(g_queue.size()); if (pos < (int)g_queuePaths.size()) g_queuePaths[pos] = g_nowPath; }
    UpdateTitle();
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void PlayFrom(const std::vector<int>& list, int start) {
    if (list.empty()) return;
    g_queue = list;
    g_queuePaths.clear();
    g_queuePaths.reserve(list.size());
    for (int si : g_queue)
        g_queuePaths.push_back(si >= 0 && si < (int)g_songs.size() ? g_songs[si].path : std::wstring());
    start = std::clamp(start, 0, (int)g_queue.size() - 1);
    if (g_shuffle) {
        std::vector<std::pair<int, std::wstring>> zipped;
        zipped.reserve(g_queue.size());
        for (size_t i = 0; i < g_queue.size(); i++) zipped.push_back({ g_queue[i], g_queuePaths[i] });
        std::wstring first = g_queuePaths[start];
        std::shuffle(zipped.begin(), zipped.end(), std::mt19937{ std::random_device{}() });
        auto it = std::find_if(zipped.begin(), zipped.end(), [&](const auto& p) { return !_wcsicmp(p.second.c_str(), first.c_str()); });
        if (it != zipped.end()) std::iter_swap(zipped.begin(), it);
        for (size_t i = 0; i < zipped.size(); i++) { g_queue[i] = zipped[i].first; g_queuePaths[i] = zipped[i].second; }
        start = 0;
    }
    PlayIndex(start);
}

void TogglePlay() {
    if (g_pos < 0) { if (!g_rows.empty()) PlayFrom(g_rows, std::max(0, g_selRow)); return; }
    if (g_eqOn && g_eq.ready && g_eq.node) {
        try {
            if (g_eq.playing) {
                g_eq.node.Stop();
                g_eq.playing = false;
                if (g_cur) g_cur->Pause();
            } else {
                g_eq.node.Start();
                g_eq.playing = true;
                if (g_cur) g_cur->Play();
            }
        } catch (...) {}
        if (wnd) InvalidateRect(wnd, nullptr, FALSE);
        return;
    }
    try {
        if (IsPlaying()) g_cur->Pause(); else g_cur->Play();
    } catch (...) {}
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void NextTrack(int d) {
    if (g_queue.empty()) return;
    if (g_fading) FinishFade();
    int p = g_pos + d;
    if (p >= (int)g_queue.size()) {
        if (g_repeat == 1) p = 0;
        else { try { if (g_cur) g_cur->Pause(); } catch (...) {} return; }
    }
    if (p < 0) p = 0;
    PlayIndex(p);
}

void SeekTo(double secs) {
    if (g_eqOn && g_eq.ready && g_eq.node) {
        try { g_eq.node.Seek(winrt::Windows::Foundation::TimeSpan((long long)(std::max(0.0, secs) * 1e7))); } catch (...) {}
    }
    try {
        if (g_cur) g_cur->PlaybackSession().Position(winrt::Windows::Foundation::TimeSpan((long long)(std::max(0.0, secs) * 1e7)));
    } catch (...) {}
}

double PosSecs() {
    if (g_eqOn && g_eq.ready && g_eq.node) return EqPos();
    try { return g_cur ? g_cur->PlaybackSession().Position().count() / 1e7 : 0; } catch (...) { return 0; }
}

double LenSecs() {
    if (g_eqOn && g_eq.ready && g_eq.node) return EqLen();
    try { return g_cur ? g_cur->PlaybackSession().NaturalDuration().count() / 1e7 : 0; } catch (...) { return 0; }
}

bool IsPlaying() {
    if (g_eqOn && g_eq.ready && g_eq.node) return g_eq.playing;
    try { return g_cur && g_cur->PlaybackSession().PlaybackState() == wmp::MediaPlaybackState::Playing; } catch (...) { return false; }
}

void SetVolume(float v) {
    g_volume = std::clamp(v, 0.f, 1.f);
    if (g_eqOn && g_eq.ready && g_eq.node) {
        try { g_eq.node.OutgoingGain(g_volume); } catch (...) {}
        return;
    }
    if (!g_fading) ApplyVolumes(g_cur == &g_pa ? g_volume : 0.f, g_cur == &g_pb ? g_volume : 0.f);
}

int CurIndex() {
    // A faixa atual é identificada pelo caminho: a varredura reordena g_songs e os índices da fila mudam.
    if (!g_nowPath.empty()) {
        int k = FindSong(g_nowPath);
        if (k >= 0) {
            if (g_pos >= 0 && g_pos < (int)g_queue.size()) g_queue[g_pos] = k;
            return k;
        }
        return -1;
    }
    return g_pos >= 0 && g_pos < (int)g_queue.size() ? g_queue[g_pos] : -1;
}

void QueueRepath() {
    // Depois de LibScan/LibLoad: mantém a fila apontando para as mesmas faixas (índices novos).
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_queuePaths.size() < g_queue.size()) g_queuePaths.resize(g_queue.size());
    for (size_t i = 0; i < g_queue.size(); i++) {
        if (g_queuePaths[i].empty()) continue;
        int k = FindSong(g_queuePaths[i]);
        if (k >= 0) g_queue[i] = k;
    }
    if (!g_nowPath.empty()) {
        int k = FindSong(g_nowPath);
        if (k >= 0 && g_pos >= 0 && g_pos < (int)g_queue.size()) g_queue[g_pos] = k;
    }
}

void PlayerTick() {
    DWORD now = GetTickCount();
    double dt = (now - g_lastTick) / 1000.0;
    g_lastTick = now;
    if (g_eqOn) {
        // Mantém o grafo em sincronia com o MediaPlayer-sombra: teclas de mídia e a Central
        // de Controle pausam/retomam a sombra, e o áudio real segue o mesmo estado.
        if (g_eq.ready && g_eq.node && g_cur) {
            bool shadowPlaying = false;
            try { shadowPlaying = g_cur->PlaybackSession().PlaybackState() == wmp::MediaPlaybackState::Playing; } catch (...) {}
            if (shadowPlaying && !g_eq.playing) {
                try {
                    g_eq.node.Start();
                    g_eq.playing = true;
                    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
                } catch (...) {}
            } else if (!shadowPlaying && g_eq.playing) {
                double pos = EqPos(), len = EqLen();
                // perto do fim, deixa o evento de conclusão do próprio grafo cuidar da fila
                if (len <= 0 || pos < len - 1.0) {
                    try {
                        g_eq.node.Stop();
                        g_eq.playing = false;
                        if (wnd) InvalidateRect(wnd, nullptr, FALSE);
                    } catch (...) {}
                }
            }
        }
        return;
    }
    if (!g_xfade || g_pos < 0 || !g_cur || g_queue.empty()) return;
    if (g_repeat == 2) return;
    if (g_fading) {
        g_fadeT += std::clamp(dt, 0.0, 0.5);
        double k = std::clamp(g_fadeT / std::max(1, g_xfadeSecs), 0.0, 1.0);
        float out = (float)std::cos(k * 3.14159265358979 / 2), in = (float)std::sin(k * 3.14159265358979 / 2);
        float a = g_fadeFrom == &g_pa ? g_volume * out : 0.f;
        float b = g_fadeFrom == &g_pb ? g_volume * out : 0.f;
        if (g_fadeTo == &g_pa) a = g_volume * in;
        if (g_fadeTo == &g_pb) b = g_volume * in;
        ApplyVolumes(a, b);
        if (k >= 1.0) FinishFade();
        return;
    }
    double len = LenSecs(), pos = PosSecs();
    if (len <= 1 || pos <= 0) return;
    int next = g_pos + 1;
    if (next >= (int)g_queue.size()) {
        if (g_repeat != 1) return;
        next = 0;
    }
    if (next == g_pos) return;
    double remain = len - pos;
    if (remain > g_xfadeSecs || remain <= 0.15) return;
    if (!EnsureB()) { g_xfade = false; return; }
    wmp::MediaPlayer* from = g_cur;
    wmp::MediaPlayer* to = from == &g_pa ? &g_pb : &g_pa;
    if (!to) return;
    int si = g_queue[next];
    if (si < 0 || si >= (int)g_songs.size()) return;
    try {
        to->CommandManager().IsEnabled(false);
        to->Source(Item(g_songs[si]));
        to->Volume(0);
        to->Play();
    } catch (...) { return; }
    g_fadeFrom = from; g_fadeTo = to; g_fadeNext = next; g_fadeNextPath = g_songs[si].path; g_fadeT = 0; g_fading = true;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void PlayerEnded(bool fromB, bool fromEq) {
    if (g_eqOn) {
        // Com o EQ ligado, o MediaPlayer toca mudo apenas como sombra: o fim da faixa
        // que vale é o evento do nó do AudioGraph (wParam 2), nunca o da sombra.
        if (!fromEq || g_eq.endGen != g_eq.gen) return;
        g_eq.endGen = -1;
        g_eq.playing = false;
        if (g_repeat == 2) {
            PlayIndex(g_pos);  // recarrega a mesma faixa (o nó concluído é recriado do zero)
            return;
        }
        NextTrack(1);
        return;
    }
    g_eq.playing = false;
    wmp::MediaPlayer* who = fromB ? &g_pb : &g_pa;
    if (g_fading) {
        if (g_fadeFrom == who) FinishFade();
        return;
    }
    if (g_cur != who) return;
    if (g_repeat == 2) { SeekTo(0); try { g_cur->Play(); } catch (...) {} return; }
    NextTrack(1);
}

void PlayerSkip(int d) {
    if (d < 0 && PosSecs() > 3) { SeekTo(0); return; }
    NextTrack(d);
}

bool EqSetEnabled(bool on) {
    if (on) {
        if (g_eqOn) return true;
        if (g_fading) FinishFade();  // evita dois players soando junto com o grafo
        if (g_pos < 0 || g_nowPath.empty()) { g_eqOn = true; return true; }  // liga; monta ao tocar
        int si = CurIndex();
        if (si < 0) { g_eqOn = true; return true; }
        if (!EqBuild()) return false;
        double pos = PosSecs();
        bool wasPlaying = IsPlaying();
        if (!EqPlaySong(g_songs[si], pos, wasPlaying)) return false;
        g_eqOn = true;
        try { if (g_cur) g_cur->Volume(0.f); } catch (...) {}  // sombra muda: o áudio real vem do grafo
        return true;
    }
    if (!g_eqOn) return true;
    double pos = EqPos();
    bool wasPlaying = g_eq.playing;
    EqStopNode();
    g_eqOn = false;
    // volta ao MediaPlayer na mesma posição
    try {
        if (g_cur) {
            g_cur->Volume(g_volume);
            g_cur->PlaybackSession().Position(winrt::Windows::Foundation::TimeSpan((long long)(std::max(0.0, pos) * 1e7)));
            if (wasPlaying) g_cur->Play();
        }
    } catch (...) {}
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
    return true;
}

void EqApplyBands() { EqApplyBandsImpl(); }

bool EqReady() { return g_eq.ready; }

void EqShutdown() {
    EqStopNode();
    try { if (g_eq.graph) { g_eq.graph.Stop(); g_eq.graph.Close(); } } catch (...) {}
    g_eq.graph = nullptr;
    g_eq.out = nullptr;
    g_eq.fx = nullptr;
    g_eq.ready = false;
    g_eq.path.clear();
}

void PlayerClose() {
    EqShutdown();
    try { if (g_pa) { g_pa.Pause(); g_pa.Close(); } } catch (...) {}
    try { if (g_pb) { g_pb.Pause(); g_pb.Close(); } } catch (...) {}
}

}  // namespace musica
