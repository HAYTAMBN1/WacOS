/*
 * Copyright (c) 2026 HAYTAMBN1 (https://github.com/HAYTAMBN1). All rights reserved.
 * Enhanced WacOSMusic module: Liquid Glass UI, AudioGraph 10-Band EQ,
 * Synced Lyrics, Binary Library Cache, and Multi-Language RTL Support.
 */
// Configuração do Música: %APPDATA%\Shell\musica\config.json
// Guarda o tema (Sistema Automático / Escuro / Claro), o idioma do app (Sistema
// Automático ou um dos 15 idiomas) e o equalizador de 10 bandas. A leitura é tolerante:
// qualquer linha que não seja "chave": "valor" é ignorada, então um arquivo antigo ou
// editado à mão nunca impede o app de abrir.
#include "musica.h"

namespace musica {
namespace {

std::wstring ConfigFile() { return DataPath(L"musica\\config.json"); }

std::wstring TrimQuotes(std::wstring s) {
    s = Trim(s);
    while (!s.empty() && (s.back() == L',' || s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    std::wstring out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            wchar_t n = s[++i];
            out += n == L'n' ? L'\n' : n == L't' ? L'\t' : n;
        } else out += s[i];
    }
    return out;
}

std::wstring EscJson(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s) {
        if (c == L'"' || c == L'\\') o += L'\\';
        if (c == L'\n') { o += L"\\n"; continue; }
        if (c == L'\r') continue;
        o += c;
    }
    return o;
}

}  // namespace

bool DarkUi() {
    if (g_theme == 1) return true;
    if (g_theme == 2) return false;
    return Dark();
}

void ApplyLanguage() {
    if (g_lang < 0 || g_lang >= idioma::COUNT) idioma::Reload();  // Sistema Automático: idioma do Shell
    else idioma::Set(g_lang);
}

void ConfigLoad() {
    g_theme = 0;
    g_lang = -1;
    g_eqOn = false;
    for (auto& raw : ReadLines(ConfigFile())) {
        std::wstring l = Trim(raw);
        size_t colon = l.find(L':');
        if (colon == std::wstring::npos) continue;
        std::wstring key = Lower(TrimQuotes(l.substr(0, colon)));
        std::wstring val = TrimQuotes(l.substr(colon + 1));
        std::wstring low = Lower(val);
        if (key == L"theme") {
            g_theme = low == L"dark" ? 1 : low == L"light" ? 2 : 0;
        } else if (key == L"language") {
            g_lang = low == L"system" ? -1 : idioma::FromCode(val);
        } else if (key == L"equalizer" || key == L"eq") {
            g_eqOn = low == L"true" || low == L"1" || low == L"on";
        } else if (key == L"bands" || key == L"eqbands") {
            for (int i = 0; i < 10; i++) {
                size_t start = 0;
                for (int k = 0; k < i && start != std::wstring::npos; k++) {
                    size_t p = val.find_first_of(L",; ", start);
                    start = p == std::wstring::npos ? std::wstring::npos : p + 1;
                }
                if (start == std::wstring::npos) break;
                size_t stop = val.find_first_of(L",; ", start);
                std::wstring num = val.substr(start, stop == std::wstring::npos ? std::wstring::npos : stop - start);
                if (num.empty()) continue;
                g_eqBands[i] = std::clamp((float)_wtof(num.c_str()), -1.f, 1.f);
            }
        }
    }
    ApplyLanguage();
}

void ConfigSave() {
    std::wstring lang = g_lang >= 0 && g_lang < idioma::COUNT ? idioma::kInfo[g_lang].code : L"system";
    std::wstring bands;
    wchar_t b[32];
    for (int i = 0; i < 10; i++) {
        swprintf_s(b, L"%.3f", g_eqBands[i]);
        if (i) bands += L",";
        bands += b;
    }
    std::vector<std::wstring> v;
    v.push_back(L"{");
    v.push_back(L"  \"theme\": \"" + EscJson(g_theme == 1 ? L"dark" : g_theme == 2 ? L"light" : L"system") + L"\",");
    v.push_back(L"  \"language\": \"" + EscJson(lang) + L"\",");
    v.push_back(L"  \"equalizer\": " + std::wstring(g_eqOn ? L"true" : L"false") + L",");
    v.push_back(L"  \"bands\": \"" + bands + L"\"");
    v.push_back(L"}");
    WriteLines(ConfigFile(), v);
}

}  // namespace musica
