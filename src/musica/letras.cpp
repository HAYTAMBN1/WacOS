/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Letras: lê SYLT/USLT do ID3v2, arquivo .lrc ao lado da música e, se não houver nada,
// consulta o lrclib.net (sem chave). O resultado chega à interface por WM_LYRICS.
#include "musica.h"
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace musica {
namespace {

struct LyricResult {
    std::wstring path;
    std::vector<LyricLine> lines;
    std::wstring status;
};

std::atomic<int> g_lyricToken{ 0 };
std::wstring g_lyricsPending;

bool ReadAt(const std::wstring& path, long long off, size_t len, std::vector<BYTE>& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{}; li.QuadPart = off;
    if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) { CloseHandle(h); return false; }
    out.resize(len);
    DWORD got = 0;
    bool ok = ReadFile(h, out.data(), (DWORD)len, &got, nullptr) != 0 && got == len;
    if (!ok) out.resize(got);
    CloseHandle(h);
    return ok;
}

std::wstring Decode(const BYTE* p, size_t n, int enc) {
    while (n && p[n - 1] == 0) n--;
    if (!n) return L"";
    std::wstring out;
    if (enc == 1 || enc == 2) {
        bool be = enc == 2;
        size_t i = 0;
        if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE) || (p[0] == 0xFE && p[1] == 0xFF))) {
            be = p[0] == 0xFE;
            i = 2;
        }
        for (; i + 1 < n; i += 2) {
            wchar_t c = be ? (wchar_t)((p[i] << 8) | p[i + 1]) : (wchar_t)(p[i] | (p[i + 1] << 8));
            if (c) out += c;
        }
    } else if (enc == 3) {
        int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char*)p, (int)n, nullptr, 0);
        if (len <= 0) len = MultiByteToWideChar(CP_ACP, 0, (const char*)p, (int)n, nullptr, 0);
        if (len > 0) {
            out.resize((size_t)len);
            MultiByteToWideChar(CP_UTF8, 0, (const char*)p, (int)n, out.data(), len);
        }
    } else {
        int len = MultiByteToWideChar(CP_ACP, 0, (const char*)p, (int)n, nullptr, 0);
        if (len > 0) {
            out.resize((size_t)len);
            MultiByteToWideChar(CP_ACP, 0, (const char*)p, (int)n, out.data(), len);
        }
    }
    return Trim(out);
}

double TimeOf(const std::wstring& s, size_t& i) {
    size_t a = i;
    while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') i++;
    int mm = a < i ? _wtoi(s.substr(a, i - a).c_str()) : 0;
    double sec = 0;
    if (i < s.size() && s[i] == L':') {
        i++;
        size_t b = i;
        while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') i++;
        sec = _wtof(s.substr(b, i - b).c_str());
        if (i < s.size() && (s[i] == L'.' || s[i] == L',')) {
            i++;
            size_t c = i;
            while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') i++;
            std::wstring frac = s.substr(c, i - c);
            double f = _wtof(frac.c_str());
            for (size_t k = 0; k < frac.size(); k++) f /= 10.0;
            sec += f;
        }
    }
    return mm * 60.0 + sec;
}

// [mm:ss.xx]texto, vários carimbos por linha
bool ParseLrc(const std::wstring& text, std::vector<LyricLine>& out) {
    size_t pos = 0;
    std::vector<LyricLine> tmp;
    while (pos <= text.size()) {
        size_t e = text.find(L'\n', pos);
        if (e == std::wstring::npos) e = text.size();
        std::wstring line = text.substr(pos, e - pos);
        pos = e + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
        std::vector<double> ts;
        size_t i = 0;
        while (i < line.size() && line[i] == L'[') {
            size_t close = line.find(L']', i);
            if (close == std::wstring::npos) break;
            std::wstring inside = line.substr(i + 1, close - i - 1);
            if (!inside.empty() && (inside[0] >= L'0' && inside[0] <= L'9')) {
                size_t j = 0;
                ts.push_back(TimeOf(inside, j));
                i = close + 1;
            } else break;  // [ar:], [ti:] etc.
        }
        std::wstring body = Trim(line.substr(i));
        if (ts.empty() || body.empty()) continue;
        for (double t : ts) tmp.push_back({ t, body });
    }
    std::stable_sort(tmp.begin(), tmp.end(), [](const LyricLine& a, const LyricLine& b) { return a.t < b.t; });
    out = std::move(tmp);
    return !out.empty();
}

bool ParseId3Lyrics(const std::wstring& path, std::vector<LyricLine>& out) {
    std::vector<BYTE> head;
    if (!ReadAt(path, 0, 10, head) || head.size() < 10 || memcmp(head.data(), "ID3", 3) != 0) return false;
    int ver = head[3];
    size_t tagSize = ((head[6] & 0x7F) << 21) | ((head[7] & 0x7F) << 14) | ((head[8] & 0x7F) << 7) | (head[9] & 0x7F);
    std::vector<BYTE> tag;
    if (!ReadAt(path, 0, std::min<size_t>(tagSize + 10, 4u * 1024 * 1024), tag)) return false;
    size_t p = 10;
    if (head[5] & 0x40) p += ver == 4 ? (((tag[10] & 0x7F) << 21) | ((tag[11] & 0x7F) << 14) | ((tag[12] & 0x7F) << 7) | (tag[13] & 0x7F)) : 4;
    std::vector<LyricLine> synced, plain;
    while (p + 10 <= tag.size()) {
        char id[5] = { 0 };
        memcpy(id, &tag[p], 4);
        if (!id[0]) break;
        size_t sz = ver == 4 ? (((tag[p + 4] & 0x7F) << 21) | ((tag[p + 5] & 0x7F) << 14) | ((tag[p + 6] & 0x7F) << 7) | (tag[p + 7] & 0x7F))
                             : ((tag[p + 4] << 24) | (tag[p + 5] << 16) | (tag[p + 6] << 8) | tag[p + 7]);
        if (p + 10 + sz > tag.size()) break;
        const BYTE* q = &tag[p + 10];
        if (!strcmp(id, "SYLT") && sz > 6) {
            int enc = q[0];
            int stamp = q[4];
            size_t i = 6;
            if (enc == 1 || enc == 2) {
                while (i + 1 < sz && !(q[i] == 0 && q[i + 1] == 0)) i += 2;
                i += 2;
            } else {
                while (i < sz && q[i]) i++;
                i++;
            }
            while (i < sz) {
                size_t start = i;
                if (enc == 1 || enc == 2) {
                    while (i + 1 < sz && !(q[i] == 0 && q[i + 1] == 0)) i += 2;
                    size_t n = i - start;
                    i += 2;
                    if (i + 4 > sz) break;
                    int32_t tm = (q[i] << 24) | (q[i + 1] << 16) | (q[i + 2] << 8) | q[i + 3];
                    i += 4;
                    std::wstring s = Decode(q + start, n, enc);
                    if (!s.empty() && stamp == 2) synced.push_back({ tm / 1000.0, s });
                } else {
                    while (i < sz && q[i]) i++;
                    size_t n = i - start;
                    i++;
                    if (i + 4 > sz) break;
                    int32_t tm = (q[i] << 24) | (q[i + 1] << 16) | (q[i + 2] << 8) | q[i + 3];
                    i += 4;
                    std::wstring s = Decode(q + start, n, enc);
                    if (!s.empty() && stamp == 2) synced.push_back({ tm / 1000.0, s });
                }
            }
        } else if (!strcmp(id, "USLT") && sz > 4) {
            int enc = q[0];
            size_t i = 4;
            if (enc == 1 || enc == 2) {
                while (i + 1 < sz && !(q[i] == 0 && q[i + 1] == 0)) i += 2;
                i += 2;
            } else {
                while (i < sz && q[i]) i++;
                i++;
            }
            std::wstring body = Decode(q + i, sz - std::min(i, sz), enc);
            size_t a = 0;
            while (a <= body.size()) {
                size_t e = body.find(L'\n', a);
                if (e == std::wstring::npos) e = body.size();
                std::wstring l = Trim(body.substr(a, e - a));
                if (!l.empty()) plain.push_back({ -1.0, l });
                a = e + 1;
            }
        }
        p += 10 + sz;
    }
    if (!synced.empty()) {
        std::stable_sort(synced.begin(), synced.end(), [](const LyricLine& a, const LyricLine& b) { return a.t < b.t; });
        out = std::move(synced);
        return true;
    }
    if (!plain.empty()) {
        out = std::move(plain);
        return true;
    }
    return false;
}

std::string Utf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string a((size_t)std::max(0, n), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), a.data(), n, nullptr, nullptr);
    return a;
}

std::wstring UrlEncode(const std::wstring& s) {
    std::string u = Utf8(s);
    std::wstring o;
    const wchar_t* hex = L"0123456789ABCDEF";
    for (unsigned char c : u) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            o += (wchar_t)c;
        else if (c == ' ') o += L'+';
        else { o += L'%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

std::wstring HttpGet(const wchar_t* host, const std::wstring& path) {
    std::wstring out;
    HINTERNET ses = WinHttpOpen(L"WacOSMusic/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return out;
    WinHttpSetTimeouts(ses, 4000, 4000, 7000, 7000);
    HINTERNET con = WinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (con) {
        HINTERNET req = WinHttpOpenRequest(con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (req && WinHttpSendRequest(req, L"Accept: application/json\r\n", (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD code = 0, len = sizeof(code);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &len, nullptr);
            if (code == 200) {
                std::string body;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(req, &avail) && avail) {
                    size_t old = body.size();
                    body.resize(old + avail);
                    DWORD got = 0;
                    if (!WinHttpReadData(req, &body[old], avail, &got) || !got) break;
                    body.resize(old + got);
                    if (body.size() > 2u * 1024 * 1024) break;
                }
                int n = MultiByteToWideChar(CP_UTF8, 0, body.data(), (int)body.size(), nullptr, 0);
                if (n > 0) {
                    out.resize((size_t)n);
                    MultiByteToWideChar(CP_UTF8, 0, body.data(), (int)body.size(), out.data(), n);
                }
            }
        }
        if (req) WinHttpCloseHandle(req);
        WinHttpCloseHandle(con);
    }
    WinHttpCloseHandle(ses);
    return out;
}

std::wstring JsonString(const std::wstring& j, const wchar_t* key) {
    std::wstring pat = std::wstring(L"\"") + key + L"\"";
    size_t p = j.find(pat);
    if (p == std::wstring::npos) return L"";
    p = j.find(L':', p + pat.size());
    if (p == std::wstring::npos) return L"";
    p = j.find(L'"', p);
    if (p == std::wstring::npos) return L"";
    p++;
    std::wstring out;
    for (; p < j.size(); p++) {
        wchar_t c = j[p];
        if (c == L'"') break;
        if (c == L'\\' && p + 1 < j.size()) {
            wchar_t n = j[++p];
            switch (n) {
            case L'n': out += L'\n'; break;
            case L'r': out += L'\r'; break;
            case L't': out += L'\t'; break;
            case L'u': {
                if (p + 4 < j.size()) {
                    wchar_t b[5] = { j[p + 1], j[p + 2], j[p + 3], j[p + 4], 0 };
                    out += (wchar_t)wcstoul(b, nullptr, 16);
                    p += 4;
                }
                break;
            }
            default: out += n; break;
            }
        } else out += c;
    }
    return out;
}

void PostResult(const std::wstring& path, std::vector<LyricLine>&& lines, const std::wstring& status, int token) {
    if (token != g_lyricToken.load()) return;
    auto* r = new LyricResult{ path, std::move(lines), status };
    if (wnd) PostMessageW(wnd, WM_LYRICS, 0, (LPARAM)r);
    else delete r;
}

void LookupOnline(const Song& s, int token) {
    std::wstring path = L"/api/get?artist_name=" + UrlEncode(s.artist) + L"&track_name=" + UrlEncode(s.title);
    if (!s.album.empty()) path += L"&album_name=" + UrlEncode(s.album);
    if (s.secs > 0) path += L"&duration=" + std::to_wstring((int)std::lround(s.secs));
    std::wstring j = HttpGet(L"lrclib.net", path);
    std::vector<LyricLine> lines;
    if (!j.empty()) {
        std::wstring synced = JsonString(j, L"syncedLyrics");
        if (!synced.empty() && ParseLrc(synced, lines)) {
            PostResult(s.path, std::move(lines), L"lrclib", token);
            return;
        }
        std::wstring plain = JsonString(j, L"plainLyrics");
        if (!plain.empty()) {
            size_t a = 0;
            while (a <= plain.size()) {
                size_t e = plain.find(L'\n', a);
                if (e == std::wstring::npos) e = plain.size();
                std::wstring l = Trim(plain.substr(a, e - a));
                if (!l.empty()) lines.push_back({ -1.0, l });
                a = e + 1;
            }
            if (!lines.empty()) {
                PostResult(s.path, std::move(lines), L"lrclib", token);
                return;
            }
        }
    }
    PostResult(s.path, {}, L"", token);
}

}  // namespace

bool LyricsTimed() {
    for (const auto& l : g_lyrics)
        if (l.t >= 0) return true;
    return false;
}

int LyricActive() {
    if (g_lyrics.empty()) return -1;
    double pos = PosSecs();
    int best = -1;
    for (int i = 0; i < (int)g_lyrics.size(); i++) {
        if (g_lyrics[i].t < 0) continue;
        if (g_lyrics[i].t <= pos + 0.02) best = i;
        else if (g_lyrics[i].t > pos + 0.02) break;  // linhas em ordem de tempo
    }
    return best;
}

void LyricsTick() {
    if (!g_lyricsOpen) return;
    int act = LyricActive();
    if (act != g_lyricSel) {
        g_lyricSel = act;
        g_lyricT0 = g_tick;
        g_anim = true;
    }
}

void LyricsSetOpen(bool on) {
    if (on) {
        if (g_settingsOpen) UiSettingsOpen(false);
        if (g_editOpen) UiEditClose(false);
    }
    g_lyricsOpen = on;
    g_lyricSel = LyricActive();
    g_lyricT0 = g_tick;
    g_lyricScroll = 0;
    if (on && !g_lyricsFor.empty()) {
        int ci = CurIndex();
        if (ci >= 0) {
            if (g_lyricsFor != g_songs[ci].path) LyricsLoad(g_songs[ci]);
        }
    }
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

void LyricsDrawCacheReset() {}

void LyricsOnSong(const Song& s) {
    if (s.path.empty()) return;
    if (g_lyricsFor == s.path) return;
    LyricsLoad(s);
}

void LyricsLoad(const Song& s) {
    int token = ++g_lyricToken;
    g_lyrics.clear();
    g_lyricsFor = s.path;
    g_lyricsStatus = TrPick(L"Buscando letras…", L"Looking for lyrics…");
    g_lyricSel = -1;
    g_lyricsPending = s.path;
    g_lyricsLoading = true;
    Song copy = s;
    std::thread([copy, token] {
        std::vector<LyricLine> lines;
        std::wstring path = copy.path;
        std::wstring side = path;
        size_t dot = side.find_last_of(L'.');
        if (dot != std::wstring::npos) side = side.substr(0, dot);
        side += L".lrc";
        bool ok = false;
        if (GetFileAttributesW(side.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::vector<std::wstring> raw = ReadLines(side);
            std::wstring text;
            for (auto& l : raw) { text += l; text += L'\n'; }
            ok = ParseLrc(text, lines);
        }
        if (!ok) ok = ParseId3Lyrics(path, lines);
        if (ok) {
            PostResult(path, std::move(lines), L"file", token);
            return;
        }
        LookupOnline(copy, token);
    }).detach();
}

void LyricsMessage(LPARAM l) {
    auto* r = (LyricResult*)l;
    if (!r) return;
    if (r->path != g_lyricsFor) { delete r; return; }
    g_lyrics = std::move(r->lines);
    g_lyricsStatus = g_lyrics.empty() ? Tr(L"Sem letras disponíveis") : L"";
    g_lyricSel = -1;
    g_lyricScroll = 0;
    g_lyricsLoading = false;
    delete r;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

}  // namespace musica
