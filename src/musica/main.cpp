/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Música (WacOSMusic) — janela e laço de mensagens. A interface está em ui.cpp, a biblioteca em
// biblioteca.cpp, as capas em capas.cpp, as listas em listas.cpp e o tocador em tocador.cpp.
#include "musica.h"
#include <timeapi.h>

#pragma comment(lib, "winmm.lib")

namespace {

// Relógio de quadro independente do WM_TIMER. O WM_MOUSEMOVE de um mouse rápido inunda
// a fila e o WM_TIMER (baixa prioridade) só chega quando ela esvazia — era isso que
// congelava o equalizador e o fundo ambiente. O laço abaixo chama FrameTick() mesmo com
// a fila cheia; o carimbo de tempo compartilhado evita dois quadros no mesmo passo.
double QpcNow() {
    static LARGE_INTEGER freq{};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return freq.QuadPart ? (double)c.QuadPart / (double)freq.QuadPart : 0.0;
}

double g_lastFrame = -1;
void FrameTick(HWND h) {
    double now = QpcNow();
    if (g_lastFrame < 0) { g_lastFrame = now; return; }
    double dt = now - g_lastFrame;
    if (dt < 0.014) return;  // ~60–66 FPS, sem acumular atraso
    g_lastFrame = now;
    dt = std::clamp(dt, 0.0, 0.10);
    musica::g_tick += dt;
    musica::PlayerTick();
    musica::LyricsTick();
    if (h && !IsIconic(h)) InvalidateRect(h, nullptr, FALSE);
}

// Laço sem bloqueio: PeekMessage drena a fila, o relógio QPC define o quadro e
// MsgWaitForMultipleObjects dorme no máximo 3 ms (acordando na hora com entrada).
int RunMusicLoop(HWND h) {
    if (!app2d::FotoPath().empty() && h) SetTimer(nullptr, 0, 1800, app2d::FotoTick);
    MSG m;
    for (;;) {
        int guard = 0;
        while (guard++ < 64 && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return (int)m.wParam;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        FrameTick(h);
        MsgWaitForMultipleObjectsEx(0, nullptr, 3, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        ::BeginPaint(h, &ps);
        if (!IsIconic(h)) musica::PaintAll();
        ::EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: OnSize(l); return 0;
    case WM_ACTIVATE:
        musica::g_windowActive = LOWORD(w) != WA_INACTIVE;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_NCACTIVATE:
        musica::g_windowActive = w != FALSE;
        break;
    case WM_NCCALCSIZE:
        // Cliente de borda a borda: o DWM arredonda o contorno externo e a interface desenha a
        // moldura de 1 px. Sem isso, o WS_THICKFRAME deixa uma faixa escura serrilhada nos cantos.
        if (w) return 0;
        break;
    case WM_DPICHANGED: OnDpi(w, l); return 0;
    case WM_SETTINGCHANGE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_GETMINMAXINFO: {
        auto* mm = (MINMAXINFO*)l;
        float s = GetDpiForWindow(h) / 96.f;
        mm->ptMinTrackSize.x = (LONG)(880 * s);
        mm->ptMinTrackSize.y = (LONG)(560 * s);
        // WS_POPUP sozinho maximiza sobre a barra de tarefas; limita à área de trabalho do monitor.
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
            mm->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
            mm->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
            mm->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
            mm->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
        }
        return 0;
    }
    case WM_NCHITTEST: {
        // Sem barra de título do Windows: a faixa de 52 pt no alto arrasta a janela, menos os
        // semáforos (que são clicáveis) e as bordas de redimensionar.
        LRESULT r = DefWindowProcW(h, m, w, l);
        if (r != HTCLIENT) return r;
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        float s = GetDpiForWindow(h) / 96.f;
        if (s <= 0) s = 1;
        RECT rc{}; GetClientRect(h, &rc);
        float x = p.x / s, y = p.y / s, ww = rc.right / s, hh = rc.bottom / s;
        bool left = x < 6, right = x >= ww - 6, top = y < 6, bottom = y >= hh - 6;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
        // Botões interativos que vivem dentro da faixa arrastável de 52 pt (engrenagem de
        // Ajustes, voltar/avançar, busca, fechar da tela cheia). Sem isto o DefWindowProc
        // devolvia HTCAPTION e o clique virava arrasto da janela.
        if (musica::UiTopBarHit(x, y)) return HTCLIENT;
        if (musica::g_overlay) {
            D2D1_SIZE_F _sz = app2d::Size();
            if (x >= _sz.width - 66 && x <= _sz.width - 14 && y >= 12 && y <= 56) return HTCLIENT;
        }
        if (y < (BAR > 0 ? BAR : 52)) return x < 96 ? HTCLIENT : HTCAPTION;
        return HTCLIENT;
    }
    case WM_TIMER:
        // Reserva para os laços modais do Windows (arrastar/redimensionar a janela):
        // o laço principal também chama FrameTick, e o relógio compartilhado deduplica.
        if (w == 1) FrameTick(h);
        return 0;
    case WM_MOUSELEAVE:
        musica::UiMouseLeave();
        return 0;
    case musica::WM_LYRICS:
        musica::LyricsMessage(l);
        return 0;
    case musica::WM_ART_ONLINE:
        musica::ArtOnlineMessage(l);
        return 0;
    case musica::WM_LIB_DONE:
        musica::QueueRepath();  // a varredura reordenou g_songs: reencontra a fila pelos caminhos
        musica::BuildRows();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case musica::WM_LIB_CHANGED:
        musica::LibScan(h, false);
        return 0;
    case musica::WM_ART:
        musica::ArtMessage(l);
        return 0;
    case musica::WM_ART_FAIL:
        musica::ArtFail(l);
        return 0;
    case musica::WM_ENDED:
        musica::PlayerEnded(w != 0, w == 2);
        return 0;
    case musica::WM_SKIP:
        musica::PlayerSkip((int)w);
        return 0;
    case WM_COPYDATA: {
        auto* cd = (COPYDATASTRUCT*)l;
        if (cd->dwData == 0x4D555343 && cd->cbData >= 2) {
            std::wstring p((const wchar_t*)cd->lpData, cd->cbData / 2);
            while (!p.empty() && !p.back()) p.pop_back();
            if (!p.empty()) {
                std::lock_guard<std::mutex> lk(musica::g_mx);
                int i = musica::FindSong(p);
                if (i < 0) { musica::g_songs.push_back(musica::ReadSong(p)); i = (int)musica::g_songs.size() - 1; }
                std::vector<int> q{ i };
                musica::PlayFrom(q, 0);
            }
        }
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        SetForegroundWindow(h);
        return TRUE;
    }
    case WM_MOUSEWHEEL: {
        float s = Sc();
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        musica::UiWheel(p.x / s, p.y / s, GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        float s = Sc();
        musica::UiLButtonDown(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s, m == WM_LBUTTONDBLCLK);
        return 0;
    }
    case WM_LBUTTONUP: {
        float s = Sc();
        musica::UiLButtonUp(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tm{ sizeof(tm), TME_LEAVE, h, 0 };
        TrackMouseEvent(&tm);
        float s = Sc();
        musica::UiMouseMove(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s);
        return 0;
    }
    case WM_RBUTTONUP: {
        float s = Sc();
        musica::UiRButtonUp(GET_X_LPARAM(l) / s, GET_Y_LPARAM(l) / s);
        return 0;
    }
    case WM_KEYDOWN:
        musica::UiKeyDown(w);
        return 0;
    case WM_CHAR:
        musica::UiChar(w);
        return 0;
    case WM_DESTROY:
        musica::PlayerClose();
        musica::LibStopWatch();
        musica::AmbientDrop();
        timeEndPeriod(1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

std::wstring FirstFile() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring out;
    for (int i = 1; argv && i < argc; i++) {
        std::wstring a = argv[i];
        if (a == L"--foto" || a == L"--tema" || a == L"--pasta" || a == L"--vista") { i++; continue; }
        if (a.rfind(L"--", 0) == 0) continue;
        out = a;
        break;
    }
    if (argv) LocalFree(argv);
    return out;
}

// --vista <0..5> (teste, com o --foto): abre já numa seção (Recentes, Artistas, Álbuns, Músicas, Favoritos, Lista)
int VistaArg() {
    int n = 0, out = -1;
    LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; a && i + 1 < n; i++) {
        if (!wcscmp(a[i], L"--vista")) {
            out = _wtoi(a[i + 1]);
            if (out < 0 || out > 5) out = -1;
        }
    }
    if (a) LocalFree(a);
    return out;
}

// --tela (teste, com o --foto): abre direto na tela cheia "Tocando agora"
bool TelaArg() {
    int n = 0;
    LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n);
    bool on = false;
    for (int i = 1; a && i < n; i++) if (!wcscmp(a[i], L"--tela")) on = true;
    if (a) LocalFree(a);
    return on;
}

// Janela realmente sem moldura: WS_POPUP + moldura de redimensionar do DWM, sem a barra branca do
// Windows. Os semáforos são desenhados (e clicados) pela interface, e a faixa de 52 pt no alto
// arrasta a janela pelo WM_NCHITTEST.
HWND CreateFrameless(HINSTANCE hi, const wchar_t* cls, const wchar_t* title, WNDPROC proc, int w, int h) {
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = hi;
    wc.lpszClassName = cls;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);
    MONITORINFO mi{ sizeof(mi) };
    POINT c; GetCursorPos(&c);
    GetMonitorInfoW(MonitorFromPoint(c, MONITOR_DEFAULTTOPRIMARY), &mi);
    float s = GetDpiForSystem() / 96.f;
    int W = (int)(w * s), H = (int)(h * s);
    wnd = CreateWindowExW(WS_EX_APPWINDOW, cls, title,
                          WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                          mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - W) / 2,
                          mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - H) / 2, W, H,
                          nullptr, nullptr, hi, nullptr);
    if (!wnd) return nullptr;
    BAR = 52;  // o conteúdo começa abaixo da faixa arrastável / dos semáforos
    BOOL dark = TRUE;
    DwmSetWindowAttribute(wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(wnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    COLORREF border = 0xFFFFFFFE;  // DWMWA_COLOR_NONE: nenhuma borda branca do sistema
    DwmSetWindowAttribute(wnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
    MARGINS mg{ 1, 1, 1, 1 };
    DwmExtendFrameIntoClientArea(wnd, &mg);
    SetWindowPos(wnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Lembrar(wnd);
    return wnd;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show) {
    timeBeginPeriod(1);
    std::wstring file = FirstFile();
    if (HWND other = FindWindowW(L"MusicaJanela", nullptr)) {
        if (!file.empty()) {
            COPYDATASTRUCT cd{ 0x4D555343, (DWORD)((file.size() + 1) * 2), (PVOID)file.c_str() };
            DWORD_PTR r;
            SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 3000, &r);
        } else {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    if (!Init()) return 1;
    musica::ConfigLoad();  // tema/idioma do app antes de criar fontes e a janela
    if (!CreateFrameless(hi, L"MusicaJanela", Tr(L"Música"), Proc, 1180, 760)) return 1;
    musica::UiInit();
    musica::LibInit();
    musica::ListsLoad();
    musica::LibLoad();   // só o índice binário: a janela aparece antes de qualquer varredura
    musica::BuildRows();
    if (int v = VistaArg(); v >= 0) musica::UiSetView(v);
    if (TelaArg()) musica::UiOverlay(true);
    ShowWindow(wnd, show);
    UpdateWindow(wnd);   // primeiro quadro imediato (< 100 ms)
    musica::PlayerInit(wnd);
    musica::LibScan(wnd, false);  // verificação de arquivos e capas só no worker
    musica::LibWatch(wnd);
    SetTimer(wnd, 1, 16, nullptr);
    if (!file.empty()) {
        std::lock_guard<std::mutex> lk(musica::g_mx);
        int i = musica::FindSong(file);
        if (i < 0) { musica::g_songs.push_back(musica::ReadSong(file)); i = (int)musica::g_songs.size() - 1; }
        std::vector<int> q{ i };
        musica::PlayFrom(q, 0);
    }
    return RunMusicLoop(wnd);
}
