/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Listas: arquivos .m3u8 em %APPDATA%\Shell\musica\listas. Favoritos é uma lista normal (Favoritos.m3u8),
// o que deixa importar/exportar e editar à mão sem formato proprietário.
#include "musica.h"

namespace musica {
namespace {

std::wstring SafeName(std::wstring n) {
    n = Trim(n);
    for (auto& c : n) if (wcschr(L"<>:\"/\\|?*", c) || c < 32) c = L'_';
    while (!n.empty() && (n.back() == L'.' || n.back() == L' ')) n.pop_back();
    if (n.empty()) n = L"Lista";
    return n;
}

std::wstring FileOf(const std::wstring& name) { return ListasDir() + L"\\" + SafeName(name) + L".m3u8"; }
std::wstring MetaOf(const std::wstring& name) { return ListasDir() + L"\\" + SafeName(name) + L".json"; }

std::wstring JsonEsc(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') o += L'\\';
        if (c == L'\n') { o += L"\\n"; continue; }
        if (c == L'\r') continue;
        o += c;
    }
    return o;
}

std::wstring JsonUnesc(const std::wstring& s) {
    std::wstring o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            wchar_t n = s[++i];
            o += n == L'n' ? L'\n' : n == L't' ? L'\t' : n;
        } else o += s[i];
    }
    return o;
}

std::wstring JsonVal(const std::wstring& path, const wchar_t* key) {
    for (auto& raw : ReadLines(path)) {
        std::wstring l = Trim(raw);
        size_t p = l.find(std::wstring(L"\"") + key + L"\"");
        if (p == std::wstring::npos) continue;
        p = l.find(L':', p);
        if (p == std::wstring::npos) continue;
        size_t a = l.find(L'"', p), b = a == std::wstring::npos ? std::wstring::npos : l.rfind(L'"');
        if (a == std::wstring::npos || b == std::wstring::npos || b <= a) return L"";
        return JsonUnesc(l.substr(a + 1, b - a - 1));
    }
    return L"";
}

std::vector<std::wstring> ParseM3u(const std::wstring& file) {
    std::vector<std::wstring> out;
    std::wstring dir = file.substr(0, file.find_last_of(L'\\'));
    for (auto& raw : ReadLines(file)) {
        std::wstring l = Trim(raw);
        if (l.empty() || l[0] == L'#') continue;
        if (PathIsRelativeW(l.c_str())) {
            wchar_t buf[MAX_PATH * 2] = {};
            if (PathCombineW(buf, dir.c_str(), l.c_str())) l = buf;
        }
        out.push_back(l);
    }
    return out;
}

void WriteM3u(const std::wstring& file, const std::vector<std::wstring>& paths) {
    std::vector<std::wstring> lines;
    lines.push_back(L"#EXTM3U");
    for (auto& p : paths) {
        const Song* s = nullptr;
        int i = FindSong(p);
        if (i >= 0) s = &g_songs[i];
        std::wstring info = L"#EXTINF:";
        info += std::to_wstring((int)(s ? s->secs : 0));
        info += L",";
        if (s) info += s->artist + L" - " + s->title;
        else {
            std::wstring n = p.substr(p.find_last_of(L'\\') + 1);
            size_t d = n.find_last_of(L'.');
            info += d == std::wstring::npos ? n : n.substr(0, d);
        }
        lines.push_back(info);
        lines.push_back(p);
    }
    WriteLines(file, lines);
}

}  // namespace

std::wstring ListasDir() {
    std::wstring d = DataPath(L"musica");
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\listas";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

std::wstring FavName() { return L"Favoritos"; }

int PlaylistIndex(const std::wstring& name) {
    for (int i = 0; i < (int)g_playlists.size(); i++) if (!_wcsicmp(g_playlists[i].name.c_str(), name.c_str())) return i;
    return -1;
}

Playlist* ListsFind(const std::wstring& name) {
    int i = PlaylistIndex(name);
    return i < 0 ? nullptr : &g_playlists[i];
}

void ListsLoad() {
    g_playlists.clear();
    std::wstring dir = ListasDir();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.m3u8").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring name = fd.cFileName;
            size_t dot = name.find_last_of(L'.');
            if (dot != std::wstring::npos) name = name.substr(0, dot);
            Playlist p;
            p.name = name;
            p.paths = ParseM3u(dir + L"\\" + fd.cFileName);
            PlaylistMetaLoad(p);
            g_playlists.push_back(std::move(p));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!ListsFind(FavName())) {
        Playlist p; p.name = FavName();
        g_playlists.push_back(p);
        ListsSave(g_playlists.back());
    }
    std::stable_sort(g_playlists.begin(), g_playlists.end(), [](const Playlist& a, const Playlist& b) {
        bool fa = !_wcsicmp(a.name.c_str(), FavName().c_str()), fb = !_wcsicmp(b.name.c_str(), FavName().c_str());
        if (fa != fb) return fa;
        return Lower(a.name) < Lower(b.name);
    });
}

void ListsSave(const Playlist& p) { WriteM3u(FileOf(p.name), p.paths); }

void CoversDirEnsure() {
    std::wstring d = ListasDir() + L"\\capas";
    CreateDirectoryW(d.c_str(), nullptr);
}

std::wstring PlaylistCoverFile(const std::wstring& name) {
    int i = PlaylistIndex(name);
    if (i >= 0 && !g_playlists[i].cover.empty() &&
        GetFileAttributesW(g_playlists[i].cover.c_str()) != INVALID_FILE_ATTRIBUTES)
        return g_playlists[i].cover;
    return ListasDir() + L"\\capas\\" + SafeName(name) + L".png";
}

void PlaylistMetaLoad(Playlist& p) {
    std::wstring f = MetaOf(p.name);
    if (GetFileAttributesW(f.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    p.description = JsonVal(f, L"description");
    std::wstring cover = JsonVal(f, L"cover");
    if (!cover.empty() && GetFileAttributesW(cover.c_str()) != INVALID_FILE_ATTRIBUTES) p.cover = cover;
}

void PlaylistMetaSave(const Playlist& p) {
    CoversDirEnsure();
    std::vector<std::wstring> v;
    v.push_back(L"{");
    v.push_back(L"  \"name\": \"" + JsonEsc(p.name) + L"\",");
    v.push_back(L"  \"description\": \"" + JsonEsc(p.description) + L"\",");
    v.push_back(L"  \"cover\": \"" + JsonEsc(p.cover) + L"\"");
    v.push_back(L"}");
    WriteLines(MetaOf(p.name), v);
}

void PlaylistRename(const std::wstring& from, const std::wstring& to) {
    if (Trim(to).empty() || !_wcsicmp(from.c_str(), to.c_str())) return;
    if (ListsFind(to)) return;  // já existe: mantém o nome atual
    Playlist* p = ListsFind(from);
    if (!p) return;
    std::wstring oldFile = FileOf(from), oldMeta = MetaOf(from);
    p->name = Trim(to);
    ListsSave(*p);
    PlaylistMetaSave(*p);
    DeleteFileW(oldFile.c_str());
    DeleteFileW(oldMeta.c_str());
    if (!_wcsicmp(g_playlistSel.c_str(), from.c_str())) g_playlistSel = p->name;
    if (!_wcsicmp(g_playlistSel.c_str(), FavName().c_str())) g_playlistSel = FavName();
}

bool SetPlaylistCover(const std::wstring& name, const std::wstring& image) {
    Playlist* p = ListsFind(name);
    if (!p || image.empty()) return false;
    CoversDirEnsure();
    std::wstring ext = image.substr(image.find_last_of(L'.') == std::wstring::npos ? image.size() : image.find_last_of(L'.'));
    ext = Lower(ext);
    if (ext != L".png" && ext != L".jpg" && ext != L".jpeg" && ext != L".bmp" && ext != L".webp") return false;
    std::wstring dst = ListasDir() + L"\\capas\\" + SafeName(name) + ext;
    if (GetFileAttributesW(dst.c_str()) != INVALID_FILE_ATTRIBUTES) DeleteFileW(dst.c_str());
    if (!CopyFileW(image.c_str(), dst.c_str(), FALSE)) return false;
    // remove a capa anterior com outra extensão
    if (!p->cover.empty() && _wcsicmp(p->cover.c_str(), dst.c_str())) DeleteFileW(p->cover.c_str());
    p->cover = dst;
    PlaylistMetaSave(*p);
    return true;
}

void ListsDelete(const std::wstring& name) {
    if (!_wcsicmp(name.c_str(), FavName().c_str())) {  // Favoritos não some: só esvazia
        if (Playlist* p = ListsFind(name)) { p->paths.clear(); ListsSave(*p); }
        return;
    }
    DeleteFileW(FileOf(name).c_str());
    DeleteFileW(MetaOf(name).c_str());
    int i = PlaylistIndex(name);
    if (i >= 0) {
        if (!g_playlists[i].cover.empty()) DeleteFileW(g_playlists[i].cover.c_str());
        g_playlists.erase(g_playlists.begin() + i);
    }
    if (!_wcsicmp(g_playlistSel.c_str(), name.c_str())) { g_playlistSel.clear(); g_view = 3; }
}

bool IsFav(const std::wstring& path) {
    Playlist* p = ListsFind(FavName());
    if (!p) return false;
    for (auto& x : p->paths) if (!_wcsicmp(x.c_str(), path.c_str())) return true;
    return false;
}

void ToggleFav(const std::wstring& path) {
    Playlist* p = ListsFind(FavName());
    if (!p) return;
    for (size_t i = 0; i < p->paths.size(); i++) {
        if (!_wcsicmp(p->paths[i].c_str(), path.c_str())) {
            p->paths.erase(p->paths.begin() + i);
            ListsSave(*p);
            return;
        }
    }
    p->paths.push_back(path);
    ListsSave(*p);
}

void AddToPlaylist(const std::wstring& name, const std::wstring& path) {
    Playlist* p = ListsFind(name);
    if (!p) {
        Playlist np; np.name = name; np.paths.push_back(path);
        g_playlists.push_back(np);
        ListsSave(g_playlists.back());
        return;
    }
    for (auto& x : p->paths) if (!_wcsicmp(x.c_str(), path.c_str())) return;
    p->paths.push_back(path);
    ListsSave(*p);
}

void RemoveFromPlaylist(const std::wstring& name, int index) {
    Playlist* p = ListsFind(name);
    if (!p || index < 0 || index >= (int)p->paths.size()) return;
    p->paths.erase(p->paths.begin() + index);
    ListsSave(*p);
}

void MoveInPlaylist(const std::wstring& name, int from, int to) {
    Playlist* p = ListsFind(name);
    if (!p) return;
    int n = (int)p->paths.size();
    if (from < 0 || from >= n) return;
    to = std::clamp(to, 0, n - 1);
    if (from == to) return;
    std::wstring v = p->paths[from];
    p->paths.erase(p->paths.begin() + from);
    p->paths.insert(p->paths.begin() + to, v);
    ListsSave(*p);
}

bool ImportM3u(const std::wstring& file) {
    std::vector<std::wstring> paths = ParseM3u(file);
    if (paths.empty()) return false;
    std::wstring name = file.substr(file.find_last_of(L'\\') + 1);
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name = name.substr(0, dot);
    Playlist* p = ListsFind(name);
    if (!p) {
        Playlist np; np.name = SafeName(name);
        g_playlists.push_back(np);
        p = &g_playlists.back();
    }
    for (auto& x : paths) {
        bool has = false;
        for (auto& y : p->paths) if (!_wcsicmp(y.c_str(), x.c_str())) { has = true; break; }
        if (!has) p->paths.push_back(x);
    }
    ListsSave(*p);
    return true;
}

bool ExportM3u(const std::wstring& name, const std::wstring& file) {
    Playlist* p = ListsFind(name);
    if (!p) return false;
    WriteM3u(file, p->paths);
    return true;
}

}  // namespace musica
