// Capa online: Deezer e iTunes Search. Regra rígida: o artista e o álbum normalizados
// têm de bater exatamente e a fonte só pode devolver um único resultado utilizável.
// Qualquer ambiguidade mantém a capa atual (ou o ícone padrão). Chaves opcionais em
// .env (git-ignored): DEEZER_APP_ID=... e MUSICA_NO_ONLINE=1.
#include "musica.h"
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace musica {
namespace {

struct OnlineResult {
    std::wstring path;
    std::wstring key;
    bool ok = false;
};

std::mutex g_onMx;
std::set<std::wstring> g_onAsked;

std::string Utf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string a((size_t)std::max(0, n), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), a.data(), n, nullptr, nullptr);
    return a;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring o((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), o.data(), n);
    return o;
}

std::wstring Env(const wchar_t* name) {
    std::wstring val;
    const wchar_t* files[2] = { L"musica\\.env", L"..\\.env" };
    for (auto f : files) {
        for (auto& raw : ReadLines(DataPath(f))) {
            std::wstring l = Trim(raw);
            if (l.empty() || l[0] == L'#') continue;
            size_t eq = l.find(L'=');
            if (eq == std::wstring::npos) continue;
            if (_wcsicmp(Trim(l.substr(0, eq)).c_str(), name) == 0) val = Trim(l.substr(eq + 1));
        }
        if (!val.empty()) break;
    }
    return val;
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

bool HttpGet(const std::wstring& url, std::vector<BYTE>& body, int& status) {
    body.clear();
    status = 0;
    URL_COMPONENTS uc{ sizeof(uc) };
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return false;
    HINTERNET ses = WinHttpOpen(L"WacOSMusic/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 4500, 4500, 8000, 8000);
    bool ok = false;
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    if (con) {
        DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET req = WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD code = 0, len = sizeof(code);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &len, nullptr);
            status = (int)code;
            if (code == 200) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(req, &avail) && avail) {
                    size_t old = body.size();
                    if (old + avail > 12u * 1024 * 1024) break;
                    body.resize(old + avail);
                    DWORD got = 0;
                    if (!WinHttpReadData(req, &body[old], avail, &got) || !got) break;
                    body.resize(old + got);
                }
                ok = !body.empty();
            }
        }
        if (req) WinHttpCloseHandle(req);
        WinHttpCloseHandle(con);
    }
    WinHttpCloseHandle(ses);
    return ok;
}

std::wstring Fold(std::wstring s) {
    // minúsculas + remoção de acentos latinos comuns (o suficiente para comparar tags)
    static const wchar_t* from = L"áàâãäåéèêëíìîïóòôõöúùûüçñýÿœæ";
    static const wchar_t* to = L"aaaaaaeeeeiiiiooooouuuucnyyoa";
    std::wstring o;
    for (wchar_t c : s) {
        wchar_t l = (wchar_t)towlower(c);
        const wchar_t* p = wcschr(from, l);
        if (p && p - from < (int)wcslen(to)) l = to[p - from];
        if (iswalnum(l)) o += l;
        else if (l == L'&') o += L'a';
        // o resto (espaços, pontuação, parênteses) some: "Abbey Road" == "abbeyroad"
    }
    if (o == L"a") o.clear();  // "&" sozinho não vira "a"
    return o;
}

std::wstring JsonField(const std::wstring& j, const wchar_t* key) {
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
            if (n == L'/' || n == L'\\' || n == L'"') out += n;
            else if (n == L'n') out += L'\n';
            else if (n == L't') out += L'\t';
            else if (n == L'u' && p + 4 < j.size()) {
                wchar_t b[5] = { j[p + 1], j[p + 2], j[p + 3], j[p + 4], 0 };
                out += (wchar_t)wcstoul(b, nullptr, 16);
                p += 4;
            }
        } else out += c;
    }
    return out;
}

// Fatia os objetos de um array JSON de primeiro nível ("data":[...] ou "results":[...]).
std::vector<std::wstring> Objects(const std::wstring& j, const wchar_t* arrayKey) {
    std::vector<std::wstring> out;
    size_t p = j.find(std::wstring(L"\"") + arrayKey + L"\"");
    if (p == std::wstring::npos) return out;
    p = j.find(L'[', p);
    if (p == std::wstring::npos) return out;
    p++;
    int depth = 0;
    size_t start = std::wstring::npos;
    bool inStr = false, esc = false;
    for (size_t i = p; i < j.size(); i++) {
        wchar_t c = j[i];
        if (inStr) {
            if (esc) esc = false;
            else if (c == L'\\') esc = true;
            else if (c == L'"') inStr = false;
            continue;
        }
        if (c == L'"') { inStr = true; continue; }
        if (c == L'{') { if (depth++ == 0) start = i; }
        else if (c == L'}') {
            if (--depth == 0 && start != std::wstring::npos) {
                out.push_back(j.substr(start, i - start + 1));
                start = std::wstring::npos;
            }
        } else if (c == L']' && depth == 0) break;
    }
    return out;
}

struct Hit {
    std::wstring url;
    std::wstring artist;
    std::wstring album;
};

bool StrictMatch(const Song& s, const Hit& h) {
    std::wstring a = Fold(s.artist), b = Fold(s.album);
    if (a.empty() || b.empty()) return false;
    return Fold(h.artist) == a && Fold(h.album) == b;
}

bool FromDeezer(const Song& s, std::wstring& url) {
    std::wstring q = L"artist:\"" + s.artist + L"\" album:\"" + s.album + L"\"";
    std::wstring path = L"/search/album?q=" + UrlEncode(q);
    std::wstring app = Env(L"DEEZER_APP_ID");
    if (!app.empty()) path += L"&app_id=" + UrlEncode(app);
    std::vector<BYTE> bin;
    int st = 0;
    if (!HttpGet(L"https://api.deezer.com" + path, bin, st)) return false;
    std::wstring j = Wide(std::string((const char*)bin.data(), bin.size()));
    std::vector<Hit> hits;
    for (auto& o : Objects(j, L"data")) {
        Hit h;
        h.album = JsonField(o, L"title");
        h.url = JsonField(o, L"cover_xl");
        if (h.url.empty()) h.url = JsonField(o, L"cover_big");
        size_t ar = o.find(L"\"artist\"");
        if (ar != std::wstring::npos) {
            std::wstring sub = o.substr(ar);
            h.artist = JsonField(sub, L"name");
        }
        if (!h.url.empty() && StrictMatch(s, h)) hits.push_back(h);
    }
    if (hits.size() != 1) return false;  // ambíguo ou nenhum: mantém a capa
    url = hits[0].url;
    return true;
}

bool FromItunes(const Song& s, std::wstring& url) {
    std::wstring term = s.artist + L" " + s.album;
    std::wstring path = L"/search?term=" + UrlEncode(term) + L"&entity=album&limit=50";
    std::vector<BYTE> bin;
    int st = 0;
    if (!HttpGet(L"https://itunes.apple.com" + path, bin, st)) return false;
    std::wstring j = Wide(std::string((const char*)bin.data(), bin.size()));
    std::vector<Hit> hits;
    for (auto& o : Objects(j, L"results")) {
        Hit h;
        h.artist = JsonField(o, L"artistName");
        h.album = JsonField(o, L"collectionName");
        h.url = JsonField(o, L"artworkUrl100");
        if (h.url.empty() || !StrictMatch(s, h)) continue;
        // 100x100bb -> 600x600bb (a maior capa quadrada servida pelo iTunes)
        size_t p = h.url.find(L"100x100bb");
        if (p != std::wstring::npos) h.url.replace(p, 9, L"600x600bb");
        hits.push_back(h);
    }
    if (hits.size() != 1) return false;
    url = hits[0].url;
    return true;
}

}  // namespace

void ArtFetchOnline(const Song& s) {
    if (s.path.empty() || !s.cover.empty()) return;
    if (Env(L"MUSICA_NO_ONLINE") == L"1") return;
    if (s.artist.empty() || s.album.empty()) return;
    std::wstring key = CoverKey(s);
    if (GetFileAttributesW(CoverFile(key).c_str()) != INVALID_FILE_ATTRIBUTES) return;
    {
        std::lock_guard<std::mutex> lk(g_onMx);
        if (!g_onAsked.insert(key).second) return;
    }
    Song copy = s;
    std::thread([copy, key] {
        std::wstring url;
        bool found = FromDeezer(copy, url);
        if (!found) found = FromItunes(copy, url);
        auto* r = new OnlineResult{ copy.path, key, false };
        if (found && !url.empty()) {
            std::vector<BYTE> img;
            int st = 0;
            if (HttpGet(url, img, st) && !img.empty())
                r->ok = SaveArtPng(CoverFile(key), img.data(), img.size());
        }
        if (wnd) {
            if (!PostMessageW(wnd, WM_ART_ONLINE, 0, (LPARAM)r)) delete r;
        } else delete r;
    }).detach();
}

void ArtOnlineMessage(LPARAM l) {
    auto* r = (OnlineResult*)l;
    if (!r) return;
    if (r->ok) {
        ArtRetry(r->key);
        int i = FindSong(r->path);
        if (i >= 0) Art(g_songs[i]);
    }
    delete r;
    if (wnd) InvalidateRect(wnd, nullptr, FALSE);
}

}  // namespace musica
