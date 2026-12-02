/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Biblioteca: índice binário (indice.bin), leitura direta das tags e das capas embutidas, varredura
// em segundo plano e watcher da pasta Música.
#include "musica.h"

namespace musica {
namespace {

// ---------- bytes ----------
inline uint32_t Be32(const BYTE* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
inline uint32_t Le32(const BYTE* p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint64_t Be64(const BYTE* p) { uint64_t v = 0; for (int i = 0; i < 8; i++) v = (v << 8) | p[i]; return v; }
inline uint32_t Syncsafe(const BYTE* p) { return ((p[0] & 0x7F) << 21) | ((p[1] & 0x7F) << 14) | ((p[2] & 0x7F) << 7) | (p[3] & 0x7F); }
inline uint32_t Be24(const BYTE* p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

bool ReadAt(const std::wstring& path, long long off, size_t len, std::vector<BYTE>& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{}; li.QuadPart = off;
    if (off && !SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) { CloseHandle(h); return false; }
    out.resize(len);
    DWORD got = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)len, &got, nullptr);
    CloseHandle(h);
    out.resize(ok ? got : 0);
    return ok && got > 0;
}

bool ReadWhole(const std::wstring& path, std::vector<BYTE>& out, size_t maxLen) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{}; GetFileSizeEx(h, &sz);
    if (sz.QuadPart <= 0 || (uint64_t)sz.QuadPart > maxLen) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr);
    CloseHandle(h);
    out.resize(ok ? got : 0);
    return ok && got > 0;
}

// UTF-8 válido? (enc=0 de taggers antigos costuma ser UTF-8 na prática)
bool ValidUtf8(const BYTE* p, size_t n) {
    size_t i = 0;
    int mult = 0;
    while (i < n) {
        BYTE b = p[i];
        if (!b) break;
        if (b < 0x80) { i++; continue; }
        int need = (b & 0xE0) == 0xC0 ? 1 : (b & 0xF0) == 0xE0 ? 2 : (b & 0xF8) == 0xF0 ? 3 : -1;
        if (need < 0 || i + (size_t)need >= n) return false;
        for (int k = 1; k <= need; k++) if ((p[i + k] & 0xC0) != 0x80) return false;
        mult++; i += need + 1;
    }
    return mult > 0;
}

std::wstring DecodeUtf8(const BYTE* p, size_t n) {
    std::wstring s;
    uint32_t cp = 0; int need = 0;
    for (size_t i = 0; i < n; i++) {
        BYTE b = p[i];
        if (!b) break;
        if (!need) {
            if (b < 0x80) s += (wchar_t)b;
            else if ((b & 0xE0) == 0xC0) { cp = b & 0x1F; need = 1; }
            else if ((b & 0xF0) == 0xE0) { cp = b & 0x0F; need = 2; }
            else if ((b & 0xF8) == 0xF0) { cp = b & 0x07; need = 3; }
            else s += L'\uFFFD';
        } else {
            if ((b & 0xC0) != 0x80) { s += L'\uFFFD'; cp = 0; need = 0; continue; }
            cp = (cp << 6) | (b & 0x3F);
            if (--need == 0) {
                if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) s += L'\uFFFD';
                else if (cp > 0xFFFF) { cp -= 0x10000; s += (wchar_t)(0xD800 + (cp >> 10)); s += (wchar_t)(0xDC00 + (cp & 0x3FF)); }
                else s += (wchar_t)cp;
                cp = 0;
            }
        }
    }
    return s;
}

std::wstring DecodeUtf16(const BYTE* p, size_t n, bool be) {
    std::wstring s;
    for (size_t i = 0; i + 1 < n; i += 2) {
        wchar_t c = be ? (wchar_t)((p[i] << 8) | p[i + 1]) : (wchar_t)(p[i] | (p[i + 1] << 8));
        if (!c) break;
        s += c;
    }
    return s;
}

// Árabe/tifinagh/latim valem mais que CJK: um BOM trocado (LE lido como BE) transforma árabe
// (0x0645 0x0631…) em ideogramas chineses (0x4506 0x3106…), o mojibake clássico.
int TextScore(const std::wstring& s) {
    int good = 0, bad = 0;
    for (wchar_t c : s) {
        if (!c || c == 0xFEFF) continue;
        if (c < 0x20) { bad++; continue; }
        if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0x2D30 && c <= 0x2D7F) ||
            (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) good += 3;
        else if ((c >= 0x0020 && c <= 0x024F) || (c >= 0x0370 && c <= 0x058F) || (c >= 0x0400 && c <= 0x04FF)) good += 2;
        else if (c >= 0x4E00 && c <= 0x9FFF) bad += 2;
        else if (c >= 0xE000 && c <= 0xF8FF) bad += 3;
        else good += 1;
    }
    return good - bad;
}

std::wstring DecodeText(const BYTE* p, size_t n, int enc) {
    if (!p || !n) return L"";
    // O BOM manda mais que o byte de codificação declarado (taggers erram com frequência).
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) { enc = 3; p += 3; n -= 3; }
    else if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) { enc = 1; p += 2; n -= 2; }
    else if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) { enc = 2; p += 2; n -= 2; }

    std::wstring s;
    if (enc == 1 || enc == 2) {
        std::wstring le = DecodeUtf16(p, n, false);
        std::wstring be = DecodeUtf16(p, n, true);
        bool useBe = enc == 2;
        int sl = TextScore(le), sb = TextScore(be);
        // Se a ordem declarada vira mojibake e a outra lê como árabe/tifinagh/latim, confia nos bytes.
        if (useBe ? (sb + 4 < sl) : (sl + 4 < sb)) useBe = !useBe;
        s = useBe ? be : le;
    } else if (enc == 3) {
        s = DecodeUtf8(p, n);
    } else {
        if (ValidUtf8(p, n)) s = DecodeUtf8(p, n);  // declarado latim, mas é UTF-8
        else for (size_t i = 0; i < n; i++) { BYTE b = p[i]; if (!b) break; s += (wchar_t)b; }
    }
    std::wstring out;
    out.reserve(s.size());
    // Descarta BOM, caracteres de substituição e controles C0/C1. O primeiro byte de um quadro
    // de texto ID3v2 é o byte de codificação; quando ele escapava para cá virava o "ø" antes do
    // título (ex.: "øTHE DEVIL"). O chamador agora pula esse byte, e esta limpeza é a rede de segurança.
    for (wchar_t c : s) {
        if (c == 0xFEFF || c == 0xFFFD) continue;
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) continue;
        out += c;
    }
    return Trim(out);
}

// ---------- ID3v2 ----------
void ParseApic(const BYTE* p, size_t n, std::vector<BYTE>& art) {
    if (n < 4) return;
    int enc = p[0];
    size_t i = 1;
    while (i < n && p[i]) i++;  // mime
    if (i < n) i++;
    if (i >= n) return;
    i++;  // tipo da imagem
    if (enc == 1 || enc == 2) {
        while (i + 1 < n && !(p[i] == 0 && p[i + 1] == 0)) i += 2;
        i += 2;
    } else {
        while (i < n && p[i]) i++;
        i++;
    }
    if (i < n) art.assign(p + i, p + n);
}

bool ParseId3v2(const std::vector<BYTE>& d, Song& s, std::vector<BYTE>& art) {
    if (d.size() < 10 || memcmp(d.data(), "ID3", 3) != 0) return false;
    int ver = d[3];
    BYTE flags = d[5];
    size_t tagSize = Syncsafe(&d[6]);
    size_t pos = 10;
    if (flags & 0x40) {  // cabeçalho estendido
        if (ver == 4) pos += Syncsafe(&d[10]);
        else { if (pos + 4 <= d.size()) pos += 4 + Be32(&d[10]); }
    }
    size_t end = std::min(d.size(), 10 + tagSize);
    while (pos + 10 <= end) {
        char id[5] = { 0 };
        memcpy(id, &d[pos], 4);
        if (!id[0]) break;  // padding
        size_t sz = ver == 4 ? Syncsafe(&d[pos + 4]) : Be32(&d[pos + 4]);
        if (!sz || pos + 10 + sz > end) break;
        const BYTE* p = &d[pos + 10];
        // Todo quadro de texto começa com 1 byte de codificação (0 latim, 1 UTF-16 c/ BOM,
        // 2 UTF-16 BE, 3 UTF-8). Ele NÃO faz parte do texto: pular esse byte é o que mantém
        // o BOM alinhado e impede o primeiro caractere de virar "ø"/lixo.
        auto field = [](const BYTE* q, size_t len) -> std::wstring {
            if (!len) return L"";
            int e = q[0];
            if (e < 0 || e > 3) e = 0;
            return DecodeText(q + 1, len - 1, e);
        };
        if (!strcmp(id, "TIT2")) s.title = field(p, sz);
        else if (!strcmp(id, "TPE1")) s.artist = field(p, sz);
        else if (!strcmp(id, "TALB")) s.album = field(p, sz);
        else if (!strcmp(id, "TRCK")) {
            std::wstring t = field(p, sz);
            s.track = _wtoi(t.c_str());
        } else if (!strcmp(id, "TLEN")) {
            std::wstring t = field(p, sz);
            double ms = _wtof(t.c_str());
            if (ms > 0 && s.secs <= 0) s.secs = ms / 1000.0;
        } else if (!strcmp(id, "APIC") && art.empty()) {
            ParseApic(p, sz, art);
        }
        pos += 10 + sz;
    }
    return true;
}

void ParseId3v1(const std::vector<BYTE>& d, Song& s) {
    if (d.size() < 128) return;
    const BYTE* p = &d[d.size() - 128];
    if (memcmp(p, "TAG", 3) != 0) return;
    auto fld = [](const BYTE* q, size_t n) {
        size_t k = n;
        while (k && (q[k - 1] == 0 || q[k - 1] == ' ')) k--;
        return DecodeText(q, k, 0);
    };
    if (s.title.empty()) s.title = fld(p + 3, 30);
    if (s.artist.empty()) s.artist = fld(p + 33, 30);
    if (s.album.empty()) s.album = fld(p + 63, 30);
}

// ---------- FLAC ----------
bool ParseFlac(const std::vector<BYTE>& d, Song& s, std::vector<BYTE>& art) {
    if (d.size() < 8 || memcmp(d.data(), "fLaC", 4) != 0) return false;
    size_t pos = 4;
    while (pos + 4 <= d.size()) {
        BYTE b = d[pos];
        int type = b & 0x7F;
        bool last = (b & 0x80) != 0;
        size_t len = Be24(&d[pos + 1]);
        size_t body = pos + 4;
        if (body + len > d.size()) break;
        if (type == 0 && len >= 18) {  // STREAMINFO
            const BYTE* p = &d[body];
            uint32_t rate = ((uint32_t)p[10] << 12) | ((uint32_t)p[11] << 4) | (p[12] >> 4);
            uint64_t total = ((uint64_t)(p[13] & 0x0F) << 32) | ((uint64_t)p[14] << 24) | ((uint64_t)p[15] << 16) |
                             ((uint64_t)p[16] << 8) | p[17];
            if (rate && total) s.secs = (double)total / rate;
        } else if (type == 4) {  // VORBIS_COMMENT
            const BYTE* p = &d[body];
            size_t n = len, i = 0;
            if (i + 4 > n) { pos = body + len; continue; }
            uint32_t vl = Le32(p + i); i += 4;
            if (i + vl > n) { pos = body + len; continue; }
            i += vl;
            if (i + 4 > n) { pos = body + len; continue; }
            uint32_t count = Le32(p + i); i += 4;
            for (uint32_t k = 0; k < count && i + 4 <= n; k++) {
                uint32_t cl = Le32(p + i); i += 4;
                if (i + cl > n) break;
                std::wstring line = DecodeText(p + i, cl, 3);
                i += cl;
                size_t eq = line.find(L'=');
                if (eq == std::wstring::npos) continue;
                std::wstring key = Lower(line.substr(0, eq)), val = line.substr(eq + 1);
                if (key == L"title" && s.title.empty()) s.title = val;
                else if ((key == L"artist" || key == L"albumartist") && s.artist.empty()) s.artist = val;
                else if (key == L"album" && s.album.empty()) s.album = val;
                else if (key == L"tracknumber" && !s.track) s.track = _wtoi(val.c_str());
            }
        } else if (type == 6 && art.empty()) {  // PICTURE
            const BYTE* p = &d[body];
            size_t n = len, i = 0;
            if (i + 4 > n) { pos = body + len; continue; }
            i += 4;  // tipo
            if (i + 4 > n) { pos = body + len; continue; }
            uint32_t ml = Be32(p + i); i += 4;
            if (i + ml > n) { pos = body + len; continue; }
            i += ml;
            if (i + 4 > n) { pos = body + len; continue; }
            uint32_t dl = Be32(p + i); i += 4;
            if (i + dl > n) { pos = body + len; continue; }
            i += dl;
            if (i + 16 > n) { pos = body + len; continue; }
            i += 16;
            if (i + 4 > n) { pos = body + len; continue; }
            uint32_t pl = Be32(p + i); i += 4;
            if (i + pl <= n) art.assign(p + i, p + i + pl);
        }
        pos = body + len;
        if (last) break;
    }
    return true;
}

// ---------- MP4 / M4A ----------
struct Box { size_t body = 0, len = 0; uint32_t type = 0; };

bool NextBox(const BYTE* d, size_t n, size_t& pos, Box& b) {
    if (pos + 8 > n) return false;
    uint64_t sz = Be32(d + pos);
    b.type = Be32(d + pos + 4);
    size_t hdr = 8;
    if (sz == 1) {
        if (pos + 16 > n) return false;
        sz = Be64(d + pos + 8);
        hdr = 16;
    } else if (sz == 0) sz = n - pos;
    if (sz < hdr || pos + sz > n) return false;
    b.body = pos + hdr;
    b.len = (size_t)sz - hdr;
    pos += (size_t)sz;
    return true;
}

bool FindBox(const BYTE* d, size_t n, size_t start, size_t len, uint32_t type, Box& out) {
    size_t pos = start, end = start + len;
    while (pos < end) {
        Box b;
        size_t before = pos;
        if (!NextBox(d, end, pos, b)) break;
        if (b.type == type) { out = b; return true; }
        (void)before;
    }
    return false;
}

void Mp4Data(const BYTE* d, const Box& item, std::wstring& text, std::vector<BYTE>& art) {
    size_t pos = item.body, end = item.body + item.len;
    while (pos < end) {
        Box b;
        if (!NextBox(d, end, pos, b)) break;
        if (b.type != 0x64617461) continue;  // 'data'
        if (b.len < 8) continue;
        uint32_t kind = Be32(d + b.body);
        const BYTE* p = d + b.body + 8;
        size_t n = b.len - 8;
        if (kind == 1 || kind == 2) text = DecodeText(p, n, kind == 2 ? 1 : 3);
        else if (kind == 13 || kind == 14) art.assign(p, p + n);
        else if (n && text.empty()) text = DecodeText(p, n, 3);
    }
}

bool ParseMp4(const std::vector<BYTE>& d, Song& s, std::vector<BYTE>& art) {
    const BYTE* p = d.data();
    size_t n = d.size();
    Box moov;
    if (!FindBox(p, n, 0, n, 0x6D6F6F76, moov)) return false;  // 'moov'
    // duração: mvhd
    Box mvhd;
    if (FindBox(p, n, moov.body, moov.len, 0x6D766864, mvhd) && mvhd.len >= 20) {
        const BYTE* m = p + mvhd.body;
        uint32_t timescale = 0; uint64_t dur = 0;
        if (m[0] == 1 && mvhd.len >= 32) {
            timescale = Be32(m + 20);
            dur = Be64(m + 24);
        } else {
            timescale = Be32(m + 12);
            dur = Be32(m + 16);
        }
        if (timescale) s.secs = (double)dur / timescale;
    }
    Box udta;
    if (!FindBox(p, n, moov.body, moov.len, 0x75647461, udta)) return true;  // 'udta'
    Box meta;
    if (!FindBox(p, n, udta.body, udta.len, 0x6D657461, meta)) return true;  // 'meta'
    Box ilst;
    if (!FindBox(p, n, meta.body + 4, meta.len > 4 ? meta.len - 4 : 0, 0x696C7374, ilst)) return true;  // 'ilst'
    size_t pos = ilst.body, end = ilst.body + ilst.len;
    while (pos < end) {
        Box item;
        if (!NextBox(p, end, pos, item)) break;
        if (item.type == 0xA96E616D) Mp4Data(p, item, s.title, art);       // ©nam
        else if (item.type == 0xA9415254) Mp4Data(p, item, s.artist, art); // ©ART
        else if (item.type == 0xA9616C62) Mp4Data(p, item, s.album, art);  // ©alb
        else if (item.type == 0x636F7672) Mp4Data(p, item, s.title, art);  // covr (não mexe no título)
        else if (item.type == 0x74726B6E && item.len >= 8) {               // trkn
            size_t q = item.body, e = item.body + item.len;
            Box db;
            while (q < e && NextBox(p, e, q, db)) {
                if (db.type == 0x64617461 && db.len >= 8) {
                    const BYTE* t = p + db.body + 8;
                    size_t tn = db.len - 8;
                    if (tn >= 4) s.track = (t[2] << 8) | t[3];
                }
            }
        }
    }
    return true;
}

// ---------- OGG / Opus ----------
int B64(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}
std::vector<BYTE> Base64Decode(const std::string& s) {
    std::vector<BYTE> out;
    int val = 0, bits = 0;
    for (char c : s) {
        int v = B64((unsigned char)c);
        if (v < 0) continue;
        val = (val << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((BYTE)((val >> bits) & 0xFF)); }
    }
    return out;
}

bool ParseOgg(const std::vector<BYTE>& d, Song& s, std::vector<BYTE>& art) {
    const BYTE* p = d.data();
    size_t n = d.size();
    size_t at = (size_t)-1;
    for (size_t i = 0; i + 8 < n; i++) {
        if (!memcmp(p + i, "OpusTags", 8)) { at = i + 8; break; }
        if (p[i] == 0x03 && !memcmp(p + i + 1, "vorbis", 6)) { at = i + 7; break; }
    }
    if (at == (size_t)-1 || at + 4 > n) return false;
    size_t i = at;
    uint32_t vl = Le32(p + i); i += 4;
    if (i + vl > n) return false;
    i += vl;
    if (i + 4 > n) return false;
    uint32_t count = Le32(p + i); i += 4;
    for (uint32_t k = 0; k < count && i + 4 <= n; k++) {
        uint32_t cl = Le32(p + i); i += 4;
        if (i + cl > n) break;
        std::wstring line = DecodeText(p + i, cl, 3);
        i += cl;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = Lower(line.substr(0, eq)), val = line.substr(eq + 1);
        if (key == L"title" && s.title.empty()) s.title = val;
        else if ((key == L"artist" || key == L"albumartist") && s.artist.empty()) s.artist = val;
        else if (key == L"album" && s.album.empty()) s.album = val;
        else if (key == L"tracknumber" && !s.track) s.track = _wtoi(val.c_str());
        else if (key == L"metadata_block_picture" && art.empty()) {
            std::string b64;
            b64.reserve(val.size());
            for (wchar_t c : val) if (c < 128) b64.push_back((char)c);
            std::vector<BYTE> pic = Base64Decode(b64);
            // o bloco PICTURE do FLAC, sem o cabeçalho fLaC: mesmo formato do tipo 6
            if (pic.size() > 32) {
                size_t q = 4;
                uint32_t ml = Be32(&pic[q]); q += 4;
                if (q + ml + 4 <= pic.size()) {
                    q += ml;
                    uint32_t dl = Be32(&pic[q]); q += 4;
                    if (q + dl + 16 + 4 <= pic.size()) {
                        q += dl + 16;
                        uint32_t pl = Be32(&pic[q]); q += 4;
                        if (q + pl <= pic.size()) art.assign(pic.begin() + q, pic.begin() + q + pl);
                    }
                }
            }
        }
    }
    return true;
}

// ---------- WAV ----------
bool ParseWav(const std::vector<BYTE>& d, Song& s, std::vector<BYTE>& art) {
    if (d.size() < 12 || memcmp(d.data(), "RIFF", 4) || memcmp(d.data() + 8, "WAVE", 4)) return false;
    const BYTE* p = d.data();
    size_t n = d.size(), pos = 12;
    uint32_t byteRate = 0, dataSize = 0;
    while (pos + 8 <= n) {
        uint32_t id = Be32(p + pos);
        uint32_t sz = Le32(p + pos + 4);
        size_t body = pos + 8;
        if (body + sz > n) break;
        if (id == 0x666D7420 && sz >= 16) byteRate = Le32(p + body + 8);            // 'fmt '
        else if (id == 0x64617461) dataSize = sz;                                   // 'data'
        else if (id == 0x4C495354 && sz >= 4) {                                     // 'LIST'
            if (!memcmp(p + body, "INFO", 4)) {
                size_t q = body + 4, e = body + sz;
                while (q + 8 <= e) {
                    uint32_t iid = Be32(p + q), l = Le32(p + q + 4);
                    if (q + 8 + l > e) break;
                    std::wstring v = DecodeText(p + q + 8, l, 0);
                    if (iid == 0x494E414D && s.title.empty()) s.title = v;      // INAM
                    else if (iid == 0x49415254 && s.artist.empty()) s.artist = v;  // IART
                    else if (iid == 0x49505244 && s.album.empty()) s.album = v;  // IPRD
                    q += 8 + l + (l & 1);
                }
            }
        } else if (id == 0x69643320 && art.empty()) {                                // 'id3 '
            std::vector<BYTE> tag(p + body, p + body + sz);
            ParseId3v2(tag, s, art);
        }
        pos = body + sz + (sz & 1);
    }
    if (byteRate && dataSize) s.secs = (double)dataSize / byteRate;
    return true;
}

// ---------- capa em PNG ----------
bool SaveCoverPng(const std::wstring& file, const BYTE* data, size_t n) {
    if (!data || n < 32) return false;
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) return false;
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICBitmapScaler* sc = nullptr;
    IWICFormatConverter* cv = nullptr;
    IWICStream* out = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* ef = nullptr;
    bool ok = false;
    if (SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, (DWORD)n)) &&
        SUCCEEDED(wic->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr))) {
        UINT w = 0, h = 0;
        fr->GetSize(&w, &h);
        if (w && h) {
            float k = std::min(1.f, 512.f / (float)std::max(w, h));
            UINT nw = std::max(1u, (UINT)(w * k)), nh = std::max(1u, (UINT)(h * k));
            IWICBitmapSource* src = fr;
            if ((nw != w || nh != h) && SUCCEEDED(wic->CreateBitmapScaler(&sc)) &&
                SUCCEEDED(sc->Initialize(fr, nw, nh, WICBitmapInterpolationModeFant))) src = sc;
            if (SUCCEEDED(wic->CreateFormatConverter(&cv)) &&
                SUCCEEDED(cv->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
                src = cv;
            if (SUCCEEDED(wic->CreateStream(&out)) && SUCCEEDED(out->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
                SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(out, WICBitmapEncoderNoCache)) &&
                SUCCEEDED(enc->CreateNewFrame(&ef, nullptr)) && SUCCEEDED(ef->Initialize(nullptr))) {
                ef->SetSize(nw, nh);
                WICPixelFormatGUID pf = GUID_WICPixelFormat32bppPBGRA;
                ef->SetPixelFormat(&pf);
                if (SUCCEEDED(ef->WriteSource(src, nullptr)) && SUCCEEDED(ef->Commit()) && SUCCEEDED(enc->Commit())) ok = true;
            }
        }
    }
    if (ef) ef->Release();
    if (enc) enc->Release();
    if (out) out->Release();
    if (cv) cv->Release();
    if (sc) sc->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    if (st) st->Release();
    wic->Release();
    if (!ok) DeleteFileW(file.c_str());
    return ok;
}

// ---------- cache ----------
const wchar_t* kCacheMagic = L"WMUS";
const uint32_t kCacheVersion = 6;  // 6: pula o byte de codificação dos quadros ID3v2 (fim do "ø" no começo)

void WStr(FILE* f, const std::wstring& s) {
    uint32_t n = (uint32_t)std::min<size_t>(s.size(), 0xFFFF);
    fwrite(&n, 4, 1, f);
    if (n) fwrite(s.data(), 2, n, f);
}
bool RStr(FILE* f, std::wstring& s) {
    uint32_t n = 0;
    if (fread(&n, 4, 1, f) != 1 || n > 0xFFFF) return false;
    s.assign(n, L'\0');
    if (n && fread(s.data(), 2, n, f) != n) return false;
    return true;
}

std::wstring Prop(IPropertyStore* ps, const PROPERTYKEY& k) {
    PROPVARIANT v; PropVariantInit(&v);
    std::wstring out;
    if (SUCCEEDED(ps->GetValue(k, &v))) {
        if (v.vt == VT_LPWSTR && v.pwszVal) out = v.pwszVal;
        else if (v.vt == (VT_VECTOR | VT_LPWSTR) && v.calpwstr.cElems) out = v.calpwstr.pElems[0];
    }
    PropVariantClear(&v);
    return Trim(out);
}

void ShellTags(const std::wstring& path, Song& s) {
    IPropertyStore* ps = nullptr;
    if (FAILED(SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&ps))) || !ps) return;
    if (s.title.empty()) s.title = Prop(ps, PKEY_Title);
    if (s.artist.empty()) {
        s.artist = Prop(ps, PKEY_Music_Artist);
        if (s.artist.empty()) s.artist = Prop(ps, PKEY_Music_AlbumArtist);
    }
    if (s.album.empty()) s.album = Prop(ps, PKEY_Music_AlbumTitle);
    PROPVARIANT pv; PropVariantInit(&pv);
    if (s.secs <= 0 && SUCCEEDED(ps->GetValue(PKEY_Media_Duration, &pv)) && pv.vt == VT_UI8) s.secs = pv.uhVal.QuadPart / 1e7;
    PropVariantClear(&pv);
    if (!s.track && SUCCEEDED(ps->GetValue(PKEY_Music_TrackNumber, &pv)) && pv.vt == VT_UI4) s.track = pv.ulVal;
    PropVariantClear(&pv);
    ps->Release();
}

// ---------- watcher ----------
HANDLE g_watchStop = nullptr;
std::thread g_watchThread;
std::atomic<bool> g_watchRun{ false };

std::wstring ExtOf(const std::wstring& name) {
    size_t p = name.find_last_of(L'.');
    return p == std::wstring::npos ? L"" : name.substr(p);
}

}  // namespace

std::wstring Trim(std::wstring s) {
    while (!s.empty() && (s.back() == L'\0' || s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n')) s.pop_back();
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n' || s[a] == 0xFEFF)) a++;
    if (a) s.erase(0, a);
    return s;
}

std::wstring MusicRoot() { return g_root; }

std::wstring CoverDir() {
    std::wstring d = DataPath(L"musica");
    CreateDirectoryW(d.c_str(), nullptr);
    d += L"\\capas";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

std::wstring CoverKey(const Song& s) {
    std::wstring k = Lower(s.album) + L"\x1f" + Lower(s.artist);
    if (s.album.empty()) k = Lower(s.path);
    uint64_t h = 1469598103934665603ull;
    for (wchar_t c : k) { h ^= (uint64_t)c; h *= 1099511628211ull; }
    wchar_t b[32];
    swprintf_s(b, L"%016llx", (unsigned long long)h);
    return b;
}

std::wstring CoverFile(const std::wstring& key) { return CoverDir() + L"\\" + key + L".png"; }

void LibInit() {
    g_root.clear();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i + 1 < argc; i++) if (!wcscmp(argv[i], L"--pasta")) g_root = argv[i + 1];
    if (argv) LocalFree(argv);
    if (g_root.empty()) {  // pasta escolhida pelo botão «Pasta» da barra lateral
        auto v = ReadLines(DataPath(L"musica\\pasta.txt"));
        if (!v.empty()) {
            std::wstring p = Trim(v[0]);
            DWORD a = p.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(p.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) g_root = p;
        }
    }
    if (g_root.empty()) {
        PWSTR p = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &p))) g_root = p;
        CoTaskMemFree(p);
    }
    g_rootGen++;
    // Índices antigos podem ter guardado títulos com o mojibake de UTF-16; apaga uma única vez.
    std::wstring dir = DataPath(L"musica");
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring marker = DataPath(L"musica\\indice.v6");
    if (GetFileAttributesW(marker.c_str()) == INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(DataPath(L"musica\\indice.bin").c_str());
        DeleteFileW(DataPath(L"musica\\indice.v5").c_str());
        WriteLines(marker, { L"6" });
    }
    CoverDir();
}

void LibSetRoot(HWND hwnd, const std::wstring& path) {
    DWORD a = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return;
    LibStopWatch();
    g_root = path;
    g_rootGen++;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_songs.clear();
    }
    CreateDirectoryW(DataPath(L"musica").c_str(), nullptr);
    WriteLines(DataPath(L"musica\\pasta.txt"), { g_root });
    LibSave();
    if (hwnd) PostMessageW(hwnd, WM_LIB_DONE, 0, 0);  // limpa já a lista na interface
    LibScan(hwnd, true);
    LibWatch(hwnd);
}

bool LibLoad() {
    FILE* f = nullptr;
    if (_wfopen_s(&f, DataPath(L"musica\\indice.bin").c_str(), L"rb") || !f) return false;
    wchar_t magic[4]{}; uint32_t ver = 0, count = 0;
    bool ok = fread(magic, 2, 4, f) == 4 && !wmemcmp(magic, kCacheMagic, 4) &&
              fread(&ver, 4, 1, f) == 1 && ver == kCacheVersion &&
              fread(&count, 4, 1, f) == 1 && count < 200000;
    if (!ok) { fclose(f); return false; }
    std::vector<Song> v;
    v.reserve(count);
    std::wstring root;
    if (!RStr(f, root)) { fclose(f); return false; }
    if (Lower(root) != Lower(g_root)) { fclose(f); return false; }  // cache de outra pasta
    for (uint32_t i = 0; i < count; i++) {
        Song s;
        if (!RStr(f, s.path) || !RStr(f, s.title) || !RStr(f, s.artist) || !RStr(f, s.album) || !RStr(f, s.cover)) { ok = false; break; }
        uint32_t tr = 0;
        if (fread(&tr, 4, 1, f) != 1) { ok = false; break; }
        s.track = (int)tr;
        if (fread(&s.secs, 8, 1, f) != 1) { ok = false; break; }
        if (fread(&s.added, sizeof(FILETIME), 1, f) != 1) { ok = false; break; }
        if (fread(&s.size, 8, 1, f) != 1) { ok = false; break; }
        if (fread(&s.write, sizeof(FILETIME), 1, f) != 1) { ok = false; break; }
        v.push_back(std::move(s));
    }
    fclose(f);
    if (!ok) return false;
    std::lock_guard<std::mutex> lk(g_mx);
    g_songs = std::move(v);
    return true;
}

void LibSave() {
    std::vector<Song> copy;
    { std::lock_guard<std::mutex> lk(g_mx); copy = g_songs; }
    std::wstring path = DataPath(L"musica\\indice.bin"), tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") || !f) return;
    uint32_t count = (uint32_t)copy.size();
    fwrite(kCacheMagic, 2, 4, f);
    fwrite(&kCacheVersion, 4, 1, f);
    fwrite(&count, 4, 1, f);
    WStr(f, g_root);
    for (auto& s : copy) {
        WStr(f, s.path); WStr(f, s.title); WStr(f, s.artist); WStr(f, s.album); WStr(f, s.cover);
        uint32_t tr = (uint32_t)s.track;
        fwrite(&tr, 4, 1, f);
        fwrite(&s.secs, 8, 1, f);
        fwrite(&s.added, sizeof(FILETIME), 1, f);
        fwrite(&s.size, 8, 1, f);
        fwrite(&s.write, sizeof(FILETIME), 1, f);
    }
    fclose(f);
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool HasArabicTifinagh(const std::wstring& s) {
    for (wchar_t c : s)
        if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0x2D30 && c <= 0x2D7F) ||
            (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF)) return true;
    return false;
}
bool HasCjkBlock(const std::wstring& s) {
    for (wchar_t c : s)
        if ((c >= 0x3400 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF)) return true;
    return false;
}

Song ReadSong(const std::wstring& path) {
    Song s;
    s.path = path;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) {
        s.added = fa.ftCreationTime;
        s.write = fa.ftLastWriteTime;
        s.size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    }
    std::wstring ext = Lower(ExtOf(path));
    std::vector<BYTE> art;
    try {
        if (ext == L".mp3") {
            std::vector<BYTE> head;
            if (ReadAt(path, 0, 10, head) && head.size() == 10 && !memcmp(head.data(), "ID3", 3)) {
                size_t tagSize = Syncsafe(&head[6]);
                std::vector<BYTE> tag;
                if (ReadAt(path, 0, std::min<size_t>(tagSize + 10, 24u * 1024 * 1024), tag)) ParseId3v2(tag, s, art);
            }
            if (s.title.empty() || s.artist.empty() || s.album.empty() || s.secs <= 0) {
                std::vector<BYTE> whole;
                if (ReadWhole(path, whole, 64u * 1024 * 1024)) ParseId3v1(whole, s);
            }
        } else if (ext == L".flac") {
            std::vector<BYTE> d;
            if (ReadWhole(path, d, 128u * 1024 * 1024)) ParseFlac(d, s, art);
        } else if (ext == L".m4a" || ext == L".aac") {
            std::vector<BYTE> d;
            if (ReadWhole(path, d, 192u * 1024 * 1024)) ParseMp4(d, s, art);
        } else if (ext == L".ogg" || ext == L".opus") {
            std::vector<BYTE> d;
            if (ReadWhole(path, d, 64u * 1024 * 1024)) ParseOgg(d, s, art);
        } else if (ext == L".wav") {
            std::vector<BYTE> d;
            if (ReadWhole(path, d, 128u * 1024 * 1024)) ParseWav(d, s, art);
        }
    } catch (...) {}
    if (s.title.empty() || s.artist.empty() || s.album.empty() || s.secs <= 0) ShellTags(path, s);
    std::wstring base = path.substr(path.find_last_of(L'\\') + 1);
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos) base = base.substr(0, dot);
    // Se o nome do arquivo é árabe/tifinagh e a tag virou ideogramas chineses, o UTF-16 foi trocado:
    // usa o nome do arquivo, que o Windows entrega em UTF-16 correto.
    bool fileArabic = HasArabicTifinagh(base);
    if (fileArabic && HasCjkBlock(s.title) && !HasArabicTifinagh(s.title)) s.title.clear();
    if (s.title.empty() || s.title.find(L'\uFFFD') != std::wstring::npos) {
        if (!base.empty()) s.title = base;
    }
    if (s.artist.find(L'\uFFFD') != std::wstring::npos || (fileArabic && HasCjkBlock(s.artist) && !HasArabicTifinagh(s.artist))) s.artist.clear();
    if (s.album.find(L'\uFFFD') != std::wstring::npos || (fileArabic && HasCjkBlock(s.album) && !HasArabicTifinagh(s.album))) s.album.clear();
    if (s.title.empty()) {
        std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
        size_t dot = name.find_last_of(L'.');
        s.title = dot == std::wstring::npos ? name : name.substr(0, dot);
    }
    if (s.artist.empty()) s.artist = Tr(L"Artista Desconhecido");
    if (s.album.empty()) s.album = Tr(L"Álbum Desconhecido");
    s.title = Trim(s.title); s.artist = Trim(s.artist); s.album = Trim(s.album);
    std::wstring ck = CoverKey(s);
    if (!art.empty()) {
        std::wstring file = CoverFile(ck);
        if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES && !SaveCoverPng(file, art.data(), art.size())) ck.clear();
    } else if (GetFileAttributesW(CoverFile(ck).c_str()) == INVALID_FILE_ATTRIBUTES) {
        ck.clear();
    }
    s.cover = ck;
    return s;
}

int FindSong(const std::wstring& path) {
    for (int i = 0; i < (int)g_songs.size(); i++) if (!_wcsicmp(g_songs[i].path.c_str(), path.c_str())) return i;
    return -1;
}

void LibScan(HWND hwnd, bool force) {
    if (g_scanning.exchange(true)) return;
    g_scanCount = 0;
    HWND h = hwnd;
    std::thread([h, force] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        int gen = g_rootGen;
        std::wstring root = g_root;
        std::map<std::wstring, Song> old;
        {
            std::lock_guard<std::mutex> lk(g_mx);
            for (auto& s : g_songs) old[s.path] = s;
        }
        std::vector<Song> found;
        std::vector<std::wstring> dirs{ root };
        while (!dirs.empty() && !root.empty()) {
            std::wstring d = dirs.back(); dirs.pop_back();
            WIN32_FIND_DATAW fd;
            HANDLE hf = FindFirstFileExW((d + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (hf == INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.cFileName[0] == L'.' || (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
                std::wstring path = d + L"\\" + fd.cFileName;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { dirs.push_back(path); continue; }
                if (!IsAudioExt(ExtOf(fd.cFileName))) continue;
                unsigned long long size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                auto it = old.find(path);
                if (!force && it != old.end() && it->second.size == size && !CompareFileTime(&it->second.write, &fd.ftLastWriteTime)) {
                    found.push_back(it->second);
                } else {
                    found.push_back(ReadSong(path));
                }
                g_scanCount = (int)found.size();
            } while (FindNextFileW(hf, &fd));
            FindClose(hf);
        }
        auto lo = [](const std::wstring& s) { return Lower(s); };
        std::stable_sort(found.begin(), found.end(), [&](const Song& a, const Song& b) { return lo(a.title) < lo(b.title); });
        if (gen != g_rootGen) {  // a pasta mudou durante a varredura: descarta e varre a nova
            g_scanning = false;
            if (h) PostMessageW(h, WM_LIB_CHANGED, 0, 0);
            CoUninitialize();
            return;
        }
        {
            std::lock_guard<std::mutex> lk(g_mx);
            // mantém o que foi aberto de fora da pasta Música nesta sessão
            std::set<std::wstring> seen;
            for (auto& s : found) seen.insert(Lower(s.path));
            for (auto& s : g_songs) {
                if (seen.count(Lower(s.path))) continue;
                if (!root.empty() && Lower(s.path).rfind(Lower(root), 0) == 0) continue;
                found.push_back(s);
            }
            g_songs = std::move(found);
        }
        LibSave();
        g_scanning = false;
        if (h) PostMessageW(h, WM_LIB_DONE, 0, 0);
        CoUninitialize();
    }).detach();
}

void LibWatch(HWND hwnd) {
    if (g_watchRun.exchange(true)) return;
    g_watchStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HWND h = hwnd;
    HANDLE stop = g_watchStop;
    g_watchThread = std::thread([h, stop] {
        HANDLE dir = CreateFileW(g_root.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (dir == INVALID_HANDLE_VALUE) return;
        std::vector<BYTE> buf(64 * 1024);
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
            ResetEvent(ov.hEvent);
            DWORD got = 0;
            BOOL ok = ReadDirectoryChangesW(dir, buf.data(), (DWORD)buf.size(), TRUE,
                                            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                                            &got, &ov, nullptr);
            if (!ok) break;
            HANDLE waits[2] = { stop, ov.hEvent };
            DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (w == WAIT_OBJECT_0) break;
            if (w != WAIT_OBJECT_0 + 1) break;
            GetOverlappedResult(dir, &ov, &got, FALSE);
            // debounce: junta as rajadas de uma cópia/renomeação
            if (WaitForSingleObject(stop, 400) == WAIT_OBJECT_0) break;
            if (h) PostMessageW(h, WM_LIB_CHANGED, 0, 0);
        }
        CloseHandle(ov.hEvent);
        CloseHandle(dir);
    });
}

void LibStopWatch() {
    if (g_watchStop) SetEvent(g_watchStop);
    if (g_watchThread.joinable()) g_watchThread.join();
    if (g_watchStop) { CloseHandle(g_watchStop); g_watchStop = nullptr; }
    g_watchRun = false;
}

}  // namespace musica
