// Glowgraph für Windows – Vault lesen, Graph bauen, Notizen auslegen.
// 1:1 aus der Mac-Fassung (Vault.swift, Graph.swift, Quelle.swift). Nur lesen, nichts schreiben, kein Netz.
// Notizinhalte werden nur nach Links durchsucht und nicht gespeichert.
#include "gg.h"
#include <algorithm>
#include <thread>
#include <cstdio>
#include <cwctype>

namespace {
const size_t HOECHSTENS = 20000;            // höchstens so viele Notizen
const int64_t GROESSTE_PRUEFUNG = 2000000;  // größere Dateien nicht nach Links durchsuchen

bool istLeer(wchar_t c) { return c == L' ' || c == L'\t'; }
std::wstring trimmen(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && istLeer(s[a])) a++;
    while (b > a && istLeer(s[b - 1])) b--;
    return s.substr(a, b - a);
}
bool endetMd(const std::wstring& s) {
    if (s.size() < 3) return false;
    std::wstring e = kleinschreibung(s.substr(s.size() - 3));
    return e == L".md";
}
std::wstring ohneMd(const std::wstring& s) { return endetMd(s) ? s.substr(0, s.size() - 3) : s; }
std::wstring letzterTeil(const std::wstring& p) { size_t i = p.rfind(L'/'); return i == std::wstring::npos ? p : p.substr(i + 1); }
std::wstring ordnerVon(const std::wstring& p) { size_t i = p.rfind(L'/'); return i == std::wstring::npos ? L"" : p.substr(0, i); }

void sammeln(const std::wstring& basis, const std::wstring& rel, std::vector<VaultDatei>& aus) {
    if (aus.size() >= HOECHSTENS) return;
    std::wstring relW = rel; std::replace(relW.begin(), relW.end(), L'/', L'\\');
    std::wstring such = basis + (rel.empty() ? L"" : L"\\" + relW) + L"\\*";
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileExW(such.c_str(), FindExInfoBasic, &f, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> ordner;
    do {
        std::wstring n = f.cFileName;
        if (n.empty() || n[0] == L'.') continue;                                     // versteckt (.obsidian, .trash, .git …)
        if (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;            // Verknüpfungen nach außerhalb zählen nicht
        std::wstring r = rel.empty() ? n : rel + L"/" + n;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { ordner.push_back(r); continue; }
        if (!endetMd(n)) continue;
        ULARGE_INTEGER g; g.LowPart = f.nFileSizeLow; g.HighPart = f.nFileSizeHigh;
        ULARGE_INTEGER t; t.LowPart = f.ftLastWriteTime.dwLowDateTime; t.HighPart = f.ftLastWriteTime.dwHighDateTime;
        double unix = (double(t.QuadPart) - 116444736000000000.0) / 1e7;
        aus.push_back({r, (int64_t)g.QuadPart, unix});
        if (aus.size() >= HOECHSTENS) break;
    } while (FindNextFileW(h, &f));
    FindClose(h);
    for (auto& o : ordner) { if (aus.size() >= HOECHSTENS) break; sammeln(basis, o, aus); }
}

// %-Kodierung auflösen; ungültig → nichts ändern (wie removingPercentEncoding → nil)
std::wstring prozentAufloesen(const std::wstring& p) {
    if (p.find(L'%') == std::wstring::npos) return p;
    std::string bytes = wZuUtf8(p), aus;
    for (size_t i = 0; i < bytes.size(); i++) {
        if (bytes[i] == '%') {
            if (i + 2 >= bytes.size() || !isxdigit((unsigned char)bytes[i + 1]) || !isxdigit((unsigned char)bytes[i + 2])) return p;
            aus.push_back((char)strtol(bytes.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2;
        } else aus.push_back(bytes[i]);
    }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, aus.data(), (int)aus.size(), nullptr, 0);
    if (n <= 0 && !aus.empty()) return p;
    return utf8zuW(aus);
}

bool hatSchema(const std::wstring& p) {   // ^[A-Za-z][A-Za-z0-9+.\-]*:
    if (p.empty() || !iswalpha(p[0]) || p[0] > 127) return false;
    for (size_t i = 1; i < p.size(); i++) {
        wchar_t c = p[i];
        if (c == L':') return true;
        if (c > 127 || !(iswalnum(c) || c == L'+' || c == L'.' || c == L'-')) return false;
    }
    return false;
}

bool markdownZiel(std::wstring p, std::wstring& aus) {
    p = trimmen(p);
    if (p.size() >= 2 && p.front() == L'<' && p.back() == L'>') p = p.substr(1, p.size() - 2);
    size_t a = p.find(L'#'); if (a != std::wstring::npos) p = p.substr(0, a);
    p = trimmen(prozentAufloesen(p));
    if (p.empty() || hatSchema(p)) return false;
    aus = p; return true;
}

bool normalisiert(const std::wstring& pfad, std::wstring& aus) {
    std::vector<std::wstring> teile; std::wstring t;
    auto nimm = [&]() -> bool {
        if (t.empty() || t == L".") { t.clear(); return true; }
        if (t == L"..") { if (teile.empty()) return false; teile.pop_back(); t.clear(); return true; }
        teile.push_back(t); t.clear(); return true;
    };
    for (wchar_t c : pfad) { if (c == L'/') { if (!nimm()) return false; } else t.push_back(c); }
    if (!nimm()) return false;
    if (teile.empty()) return false;
    aus.clear();
    for (size_t i = 0; i < teile.size(); i++) { if (i) aus += L"/"; aus += teile[i]; }
    return true;
}

// Code-Blöcke ```…``` entfernen (nicht gierig, wie das Muster der Mac-Fassung)
std::wstring ohneCode(const std::wstring& s) {
    std::wstring aus; size_t i = 0;
    while (true) {
        size_t a = s.find(L"```", i);
        if (a == std::wstring::npos) { aus.append(s, i, std::wstring::npos); break; }
        size_t b = s.find(L"```", a + 3);
        if (b == std::wstring::npos) { aus.append(s, i, std::wstring::npos); break; }
        aus.append(s, i, a - i); i = b + 3;
    }
    return aus;
}
bool istWeiss(wchar_t c) { return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r' || c == L'\f' || c == L'\v'; }
} // namespace

namespace VaultLeser {

bool dateien(const std::wstring& wurzel, std::vector<VaultDatei>& aus) {
    aus.clear();
    std::wstring w = wurzel;
    while (w.size() > 3 && (w.back() == L'\\' || w.back() == L'/')) w.pop_back();
    DWORD a = GetFileAttributesW(w.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return false;
    sammeln(w, L"", aus);
    std::sort(aus.begin(), aus.end(), [](const VaultDatei& x, const VaultDatei& y) { return x.pfad < y.pfad; });
    return true;
}

std::string stand(const std::vector<VaultDatei>& d) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (auto& x : d) {
        std::string z = wZuUtf8(x.pfad) + "|" + std::to_string(x.groesse) + "|" + std::to_string((long long)x.geaendert) + "\n";
        for (unsigned char b : z) { h ^= b; h *= 0x100000001b3ull; }
    }
    char buf[20]; snprintf(buf, sizeof buf, "%012llx", (unsigned long long)(h & 0xffffffffffffull));
    return buf;
}

GraphDaten graph(const std::wstring& wurzel, const std::vector<VaultDatei>& dateien) {
    std::unordered_map<std::wstring, std::vector<std::wstring>> namen;
    for (auto& d : dateien) {
        namen[kleinschreibung(ohneMd(letzterTeil(d.pfad)))].push_back(d.pfad);
        namen[kleinschreibung(ohneMd(d.pfad))].push_back(d.pfad);
    }
    std::set<std::wstring> gesehen;
    GraphDaten g;
    auto verbinde = [&](const std::wstring& von, const std::wstring* ziel) {
        if (!ziel || *ziel == von) return;
        std::wstring a = von < *ziel ? von : *ziel, b = von < *ziel ? *ziel : von;
        if (gesehen.insert(a + L'\0' + b).second) g.links.push_back({a, b});
    };
    auto nachName = [&](const std::wstring& k) -> const std::wstring* {
        auto it = namen.find(k);
        if (it == namen.end()) it = namen.find(letzterTeil(k));
        return it == namen.end() || it->second.empty() ? nullptr : &it->second.front();
    };
    auto nachPfad = [&](const std::wstring& p) -> const std::wstring* {
        std::wstring n; if (!normalisiert(p, n)) return nullptr;
        auto it = namen.find(kleinschreibung(ohneMd(n)));
        return it == namen.end() || it->second.empty() ? nullptr : &it->second.front();
    };
    std::wstring basis = wurzel; while (!basis.empty() && (basis.back() == L'\\' || basis.back() == L'/')) basis.pop_back();
    for (auto& d : dateien) {
        if (d.groesse > GROESSTE_PRUEFUNG) continue;
        std::wstring voll = basis + L"\\" + d.pfad; std::replace(voll.begin(), voll.end(), L'/', L'\\');
        HANDLE h = CreateFileW(voll.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::string roh; roh.resize((size_t)d.groesse); DWORD gelesen = 0;
        BOOL ok = roh.empty() ? TRUE : ReadFile(h, &roh[0], (DWORD)roh.size(), &gelesen, nullptr);
        CloseHandle(h);
        if (!ok) continue;
        roh.resize(gelesen);
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, roh.data(), (int)roh.size(), nullptr, 0);
        if (n <= 0 && !roh.empty()) continue;   // kein gültiges UTF-8 (wie in der Mac-Fassung: überspringen)
        std::wstring text(n, L'\0'); if (n) MultiByteToWideChar(CP_UTF8, 0, roh.data(), (int)roh.size(), &text[0], n);
        std::wstring s = ohneCode(text);
        size_t L = s.size();
        // [[Name]], [[Ordner/Name]], [[Name|Alias]], [[Name#Abschnitt]]
        for (size_t i = 0; i + 1 < L; ) {
            if (s[i] == L'[' && s[i + 1] == L'[') {
                size_t j = i + 2;
                while (j < L && s[j] != L']' && s[j] != L'|' && s[j] != L'#' && s[j] != L'^' && s[j] != L'\n') j++;
                if (j > i + 2) {
                    std::wstring roh2 = trimmen(s.substr(i + 2, j - i - 2));
                    verbinde(d.pfad, nachName(kleinschreibung(ohneMd(roh2))));
                    i = j; continue;
                }
            }
            i++;
        }
        // Markdown-Links [Text](Ziel.md) und [Text](<Ziel mit Leerzeichen.md>): relativ zur Notiz, dann ab dem Vault, dann nach Name
        std::wstring ordner = ordnerVon(d.pfad);
        for (size_t i = 0; i < L; ) {
            if (s[i] != L'[') { i++; continue; }
            size_t j = i + 1;
            while (j < L && s[j] != L']' && s[j] != L'\n') j++;
            if (j + 1 >= L || s[j] != L']' || s[j + 1] != L'(') { i++; continue; }
            size_t k = j + 2;
            while (k < L && istWeiss(s[k])) k++;
            std::wstring ziel; size_t ende = k;
            if (k < L && s[k] == L'<') {
                size_t e = k + 1;
                while (e < L && s[e] != L'>' && s[e] != L'\n') e++;
                if (e < L && s[e] == L'>' && e > k + 1) { ziel = s.substr(k, e - k + 1); ende = e + 1; }
            }
            if (ziel.empty()) {
                size_t e = k;
                while (e < L) {
                    wchar_t c = s[e];
                    if (c != L'(' && c != L')' && !istWeiss(c)) { e++; continue; }
                    if (c == L'(') {
                        size_t f = e + 1;
                        while (f < L && s[f] != L'(' && s[f] != L')' && !istWeiss(s[f])) f++;
                        if (f < L && s[f] == L')') { e = f + 1; continue; }
                    }
                    break;
                }
                if (e > k) { ziel = s.substr(k, e - k); ende = e; }
            }
            if (ziel.empty()) { i++; continue; }
            i = ende;
            std::wstring p; if (!markdownZiel(ziel, p)) continue;
            const std::wstring* treffer = nullptr;
            if (p[0] != L'/') treffer = nachPfad(ordner.empty() ? p : ordner + L"/" + p);
            if (!treffer) treffer = nachPfad(p);
            if (!treffer) treffer = nachName(kleinschreibung(ohneMd(p)));
            verbinde(d.pfad, treffer);
        }
    }
    for (auto& d : dateien) {
        size_t sl = d.pfad.find(L'/');
        g.nodes.push_back({d.pfad, ohneMd(letzterTeil(d.pfad)), sl == std::wstring::npos ? std::wstring(GraphDaten::wurzel()) : d.pfad.substr(0, sl)});
    }
    std::sort(g.links.begin(), g.links.end());
    g.sha = stand(dateien);
    return g;
}

// Vaults, die Obsidian selbst kennt (%APPDATA%\obsidian\obsidian.json), der offene bzw. zuletzt benutzte zuerst
std::vector<std::wstring> bekannteVaults() {
    wchar_t ad[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"APPDATA", ad, MAX_PATH);
    std::vector<std::wstring> aus; if (!n || n >= MAX_PATH) return aus;
    std::wstring datei = std::wstring(ad) + L"\\obsidian\\obsidian.json";
    HANDLE h = CreateFileW(datei.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return aus;
    std::string j; char buf[8192]; DWORD r;
    while (ReadFile(h, buf, sizeof buf, &r, nullptr) && r) j.append(buf, r);
    CloseHandle(h);
    struct E { std::wstring p; bool offen; double ts; };
    std::vector<E> e;
    // einfache Suche nach "path":"…" mit "ts" und "open" im selben Eintrag
    size_t pos = 0;
    while ((pos = j.find("\"path\"", pos)) != std::string::npos) {
        size_t a = j.find('"', j.find(':', pos) + 1); if (a == std::string::npos) break;
        std::string wert; size_t i = a + 1;
        for (; i < j.size() && j[i] != '"'; i++) { if (j[i] == '\\' && i + 1 < j.size()) { i++; char c = j[i]; wert.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c); } else wert.push_back(j[i]); }
        size_t blockEnde = j.find('}', i), blockAnfang = j.rfind('{', pos);
        std::string block = j.substr(blockAnfang, blockEnde - blockAnfang);
        double ts = 0; size_t t = block.find("\"ts\""); if (t != std::string::npos) ts = atof(block.c_str() + block.find(':', t) + 1);
        bool offen = block.find("\"open\":true") != std::string::npos || block.find("\"open\": true") != std::string::npos;
        std::wstring p = utf8zuW(wert);
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) e.push_back({p, offen, ts});
        pos = i;
    }
    std::sort(e.begin(), e.end(), [](const E& x, const E& y) { return x.offen != y.offen ? x.offen : x.ts > y.ts; });
    for (auto& x : e) aus.push_back(x.p);
    return aus;
}
} // namespace VaultLeser

// Kraft-Auslegung (Abstoßung, Federn, Zug zur Mitte); 90 % der verbundenen Notizen im Radius 235
Szene auslegen(const GraphDaten& d, const std::map<std::wstring, F3>& alt,
               const std::map<std::wstring, int64_t>& groessen, std::map<std::wstring, F3>& lageAus) {
    const int N = (int)d.nodes.size();
    std::vector<std::wstring> ids(N), gruppen(N);
    std::unordered_map<std::wstring, int> index;
    for (int i = 0; i < N; i++) { ids[i] = d.nodes[i].id; gruppen[i] = d.nodes[i].g; index[ids[i]] = i; }
    std::vector<std::pair<int, int>> paare; std::set<std::pair<int, int>> gesehen;
    for (auto& l : d.links) {
        auto a = index.find(l.first), b = index.find(l.second);
        if (a == index.end() || b == index.end() || a->second == b->second) continue;
        std::pair<int, int> k = {std::min(a->second, b->second), std::max(a->second, b->second)};
        if (gesehen.insert(k).second) paare.push_back({a->second, b->second});
    }
    std::vector<std::vector<int>> nb(N);
    for (auto& p : paare) { nb[p.first].push_back(p.second); nb[p.second].push_back(p.first); }
    std::vector<V3> x(N), v(N);
    std::map<std::wstring, int> zahl; for (auto& g : gruppen) zahl[g]++;
    std::vector<std::wstring> reihen{GraphDaten::wurzel()};
    { std::vector<std::wstring> rest; for (auto& z : zahl) if (z.first != GraphDaten::wurzel()) rest.push_back(z.first);
      std::sort(rest.begin(), rest.end(), [&](const std::wstring& a, const std::wstring& b) { return zahl[a] != zahl[b] ? zahl[a] > zahl[b] : a < b; });
      reihen.insert(reihen.end(), rest.begin(), rest.end()); }
    int bekannt = 0; for (auto& id : ids) if (alt.count(id)) bekannt++;
    std::vector<char> beweglich(N, 0); bool mitBeweglich = false;
    auto startLage = [&](int i, const std::vector<char>& platziert) {
        Zufall z(ids[i]);
        V3 m; int c = 0;
        for (int j : nb[i]) if (platziert[j]) { m += x[j]; c++; }
        if (c > 0) {
            m = m / double(c);
            double a = z.next(), b = z.next(), cc = z.next();
            x[i] = m + V3((a - 0.5) * 30, (b - 0.5) * 30, (cc - 0.5) * 30);
            return;
        }
        double gi = 0; for (size_t k = 0; k < reihen.size(); k++) if (reihen[k] == gruppen[i]) { gi = double(k); break; }
        double phi = std::acos(1 - 2 * (gi + 0.5) / double(reihen.size())), th = M_PI * (1 + std::sqrt(5.0)) * gi;
        double R = gruppen[i] == GraphDaten::wurzel() ? 0.0 : 120.0;
        double a = z.next(), b = z.next(), cc = z.next();
        x[i] = V3(R * std::sin(phi) * std::cos(th) + (a - 0.5) * 50, R * std::cos(phi) + (b - 0.5) * 50, R * std::sin(phi) * std::sin(th) + (cc - 0.5) * 50);
    };
    auto schritt = [&](double alpha) {
        for (int i = 0; i < N; i++) for (int j = i + 1; j < N; j++) {
            V3 dd = x[i] - x[j]; double d2 = laenge2(dd) + 0.01;
            if (d2 > 250000) continue;
            dd *= alpha * 250 / d2; v[i] += dd; v[j] -= dd;
        }
        for (auto& p : paare) {
            int a = p.first, b = p.second;
            V3 dd = x[b] - x[a]; double dl = laenge(dd) + 0.01;
            double soll = gruppen[a] == gruppen[b] ? 36.0 : 58.0;
            dd *= alpha * (dl - soll) / dl * 0.5;
            v[a] += dd / double(nb[a].size()); v[b] -= dd / double(nb[b].size());
        }
        for (int i = 0; i < N; i++) {
            if (mitBeweglich && !beweglich[i]) { v[i] = V3(); continue; }
            v[i] -= x[i] * (alpha * (nb[i].empty() ? 0.06 : 0.005));
            double l = laenge(v[i]); if (l > 12) v[i] *= 12 / l;
            x[i] += v[i]; v[i] *= 0.6;
        }
    };
    if (N > 0 && double(bekannt) >= double(N) * 0.5) {
        std::vector<char> platziert(N, 0);
        for (int i = 0; i < N; i++) if (!nb[i].empty()) { auto it = alt.find(ids[i]); if (it != alt.end()) { x[i] = V3(it->second.x, it->second.y, it->second.z); platziert[i] = 1; } }
        std::vector<int> frisch; for (int i = 0; i < N; i++) if (!platziert[i]) frisch.push_back(i);
        for (int i : frisch) { startLage(i, platziert); platziert[i] = 1; }
        if (!frisch.empty()) { for (int i : frisch) beweglich[i] = 1; mitBeweglich = true; for (int k = 0; k < 160; k++) schritt(0.6 * (1 - double(k) / 200)); }
    } else if (N > 0) {
        std::vector<char> leer(N, 0);
        for (int i = 0; i < N; i++) startLage(i, leer);
        for (int k = 0; k < 340; k++) schritt(1 - double(k) / 380);
        V3 m; for (auto& p : x) m += p; m = m / double(N);
        for (auto& p : x) p -= m;
    }
    std::vector<int> verbunden; for (int i = 0; i < N; i++) if (!nb[i].empty()) verbunden.push_back(i);
    std::vector<int> basis = verbunden; if (basis.empty()) for (int i = 0; i < N; i++) basis.push_back(i);
    V3 mitte; if (!basis.empty()) { for (int i : basis) mitte += x[i]; mitte = mitte / double(basis.size()); }
    std::vector<double> radien; for (int i : basis) radien.push_back(laenge(x[i] - mitte));
    std::sort(radien.begin(), radien.end());
    double r90 = radien.empty() ? 100 : std::max(1.0, radien[std::min(radien.size() - 1, (size_t)(double(radien.size()) * 0.9))]);
    float s = float(235 / r90);
    // Lage der Skulptur: die flachste Richtung (kleinste Streuung) wird senkrecht gestellt. Weil sich die Skulptur um die
    // senkrechte Achse dreht, bleibt sie so immer breit und flach statt hoch und schmal.
    double R[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    if (basis.size() >= 4) {
        double c[3][3] = {};
        for (int i : basis) { double d[3] = {x[i].x - mitte.x, x[i].y - mitte.y, x[i].z - mitte.z};
            for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) c[r][k] += d[r] * d[k]; }
        double e[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};   // Spalten = Eigenvektoren (Jacobi)
        for (int it = 0; it < 50; it++) {
            int p = 0, q = 1; double m = std::fabs(c[0][1]);
            if (std::fabs(c[0][2]) > m) { p = 0; q = 2; m = std::fabs(c[0][2]); }
            if (std::fabs(c[1][2]) > m) { p = 1; q = 2; m = std::fabs(c[1][2]); }
            if (m < 1e-9) break;
            double th = 0.5 * std::atan2(2 * c[p][q], c[q][q] - c[p][p]), co = std::cos(th), si = std::sin(th);
            for (int k = 0; k < 3; k++) { double a1 = c[k][p], a2 = c[k][q]; c[k][p] = co * a1 - si * a2; c[k][q] = si * a1 + co * a2; }
            for (int k = 0; k < 3; k++) { double a1 = c[p][k], a2 = c[q][k]; c[p][k] = co * a1 - si * a2; c[q][k] = si * a1 + co * a2; }
            for (int k = 0; k < 3; k++) { double a1 = e[k][p], a2 = e[k][q]; e[k][p] = co * a1 - si * a2; e[k][q] = si * a1 + co * a2; }
        }
        int ord[3] = {0, 1, 2};
        std::sort(ord, ord + 3, [&](int a1, int a2) { return c[a1][a1] > c[a2][a2]; });   // groß, mittel, klein
        int zeilen[3] = {ord[0], ord[2], ord[1]};   // x = größte, y = kleinste (senkrecht), z = mittlere
        for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) R[r][k] = e[k][zeilen[r]];
        double det = R[0][0] * (R[1][1] * R[2][2] - R[1][2] * R[2][1]) - R[0][1] * (R[1][0] * R[2][2] - R[1][2] * R[2][0]) + R[0][2] * (R[1][0] * R[2][1] - R[1][1] * R[2][0]);
        if (det < 0) for (int k = 0; k < 3; k++) R[2][k] = -R[2][k];
    }
    std::vector<char> kranz(N, 0);
    std::vector<V3> anzeige(N);
    for (int i = 0; i < N; i++) {
        V3 d = x[i] - mitte;
        anzeige[i] = V3(R[0][0] * d.x + R[0][1] * d.y + R[0][2] * d.z, (R[1][0] * d.x + R[1][1] * d.y + R[1][2] * d.z) * 0.85,
                        R[2][0] * d.x + R[2][1] * d.y + R[2][2] * d.z);
    }
    // Notizen ohne Verbindung: lockerer Kranz rund um die Skulptur (Richtung und Abstand fest je Notiz), flach in der Drehebene
    if (!verbunden.empty()) for (int i = 0; i < N; i++) if (nb[i].empty()) {
        Zufall z(ids[i] + L"#kranz");
        double u = z.next() * 2 - 1, t = z.next() * 2 * M_PI, r = std::sqrt(1 - u * u);
        double abstand = r90 * (1.08 + 0.3 * z.next());
        anzeige[i] = V3(r * std::cos(t), u * 0.45, r * std::sin(t)) * abstand;
        kranz[i] = 1;
    }
    lageAus.clear();
    for (int i : verbunden) lageAus[ids[i]] = F3{float(x[i].x), float(x[i].y), float(x[i].z)};
    std::vector<double> logs;
    for (auto& id : ids) { auto it = groessen.find(id); if (it != groessen.end() && it->second > 0) logs.push_back(std::log(double(it->second))); }
    std::sort(logs.begin(), logs.end());
    auto pz = [&](double q) { return logs.empty() ? 0.0 : logs[std::min(logs.size() - 1, (size_t)(q * double(logs.size() - 1)))]; };
    double lo = pz(0.10), hi = std::max(pz(0.95), lo + 0.1);
    Szene sz; sz.massstab = s; sz.links = paare; int loseZaehler = 0;
    for (int i = 0; i < N; i++) {
        Zufall z(ids[i] + L"#ph");
        float inhalt = 0.5f;
        auto it = groessen.find(ids[i]);
        if (it != groessen.end()) inhalt = float(std::min(1.0, std::max(0.0, (std::log(double(std::max<int64_t>(1, it->second))) - lo) / (hi - lo))));
        Punkt p; p.id = ids[i]; p.g = gruppen[i]; p.lose = kranz[i] != 0; if (p.lose) p.loseNr = loseZaehler++;
        p.p = F3{float(anzeige[i].x) * s, float(anzeige[i].y) * s, float(anzeige[i].z) * s};
        p.ph = float(z.next() * 6.28); p.inhalt = inhalt;
        sz.punkte.push_back(p);
    }
    return sz;
}

// ---- Quelle ----
namespace {
std::wstring lageDatei(const std::wstring& vault) {
    Zufall z(vault); long long k = (long long)(z.next() * 1e9);
    return datenOrdner() + L"\\lage-" + std::to_wstring(k) + L".json";
}
std::string jsonText(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o.push_back((char)c);
    }
    return o + "\"";
}
bool lageLesen(const std::wstring& datei, std::map<std::wstring, F3>& aus) {
    HANDLE h = CreateFileW(datei.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::string j; char buf[65536]; DWORD r;
    while (ReadFile(h, buf, sizeof buf, &r, nullptr) && r) j.append(buf, r);
    CloseHandle(h);
    size_t i = 0;
    auto leer = [&]() { while (i < j.size() && isspace((unsigned char)j[i])) i++; };
    leer(); if (i >= j.size() || j[i] != '{') return false; i++;
    while (true) {
        leer(); if (i >= j.size()) return false;
        if (j[i] == '}') break;
        if (j[i] == ',') { i++; continue; }
        if (j[i] != '"') return false; i++;
        std::string k;
        while (i < j.size() && j[i] != '"') {
            if (j[i] == '\\' && i + 1 < j.size()) {
                i++; char c = j[i];
                if (c == 'u' && i + 4 < j.size()) {
                    unsigned cp = (unsigned)strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16); i += 4;
                    if (cp < 0x80) k.push_back((char)cp);
                    else if (cp < 0x800) { k.push_back((char)(0xC0 | (cp >> 6))); k.push_back((char)(0x80 | (cp & 0x3F))); }
                    else { k.push_back((char)(0xE0 | (cp >> 12))); k.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); k.push_back((char)(0x80 | (cp & 0x3F))); }
                } else k.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == '/' ? '/' : c);
            } else k.push_back(j[i]);
            i++;
        }
        i++; leer(); if (i >= j.size() || j[i] != ':') return false; i++; leer();
        if (i >= j.size() || j[i] != '[') return false; i++;
        float w[3]; int n = 0;
        while (i < j.size() && j[i] != ']') {
            leer(); char* e = nullptr; double d = strtod(j.c_str() + i, &e);
            if (e == j.c_str() + i) { i++; continue; }
            if (n < 3) w[n] = float(d); n++; i = size_t(e - j.c_str()); leer(); if (i < j.size() && j[i] == ',') i++;
        }
        i++;
        if (n == 3) aus[utf8zuW(k)] = F3{w[0], w[1], w[2]};
    }
    return true;
}
void lageSchreiben(const std::wstring& datei, const std::map<std::wstring, F3>& l) {
    std::string o = "{"; bool erst = true; char b[96];
    for (auto& e : l) {
        if (!erst) o += ","; erst = false;
        snprintf(b, sizeof b, ":[%.4f,%.4f,%.4f]", e.second.x, e.second.y, e.second.z);
        o += jsonText(wZuUtf8(e.first)) + b;
    }
    o += "}";
    std::wstring tmp = datei + L".neu";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, o.data(), (DWORD)o.size(), &w, nullptr); CloseHandle(h);
    MoveFileExW(tmp.c_str(), datei.c_str(), MOVEFILE_REPLACE_EXISTING);
}
} // namespace

void Quelle::wechseln(const std::wstring& v) {
    std::lock_guard<std::mutex> g(m);
    vault = v; hatDaten = false; problem = false; daten = GraphDaten(); szene = Szene();
}

void Quelle::pruefenImHintergrund(HWND melden, UINT nachricht) {
    std::wstring v; std::string alterStand;
    {
        std::lock_guard<std::mutex> g(m);
        if (laeuft || vault.empty()) return;
        laeuft = true; v = vault; alterStand = hatDaten ? daten.sha : "";
    }
    std::thread([this, v, alterStand, melden, nachricht]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::vector<VaultDatei> liste;
        bool ok = VaultLeser::dateien(v, liste);
        bool neu = false; GraphDaten g; Szene s;
        if (ok && VaultLeser::stand(liste) != alterStand) {
            g = VaultLeser::graph(v, liste);
            std::map<std::wstring, F3> alt, lage;
            std::wstring ld = lageDatei(v);
            lageLesen(ld, alt);
            std::map<std::wstring, int64_t> groessen;
            for (auto& d : liste) groessen[d.pfad] = d.groesse;
            s = auslegen(g, alt, groessen, lage);
            lageSchreiben(ld, lage);
            neu = true;
        }
        {
            std::lock_guard<std::mutex> lg(m);
            laeuft = false;
            problemNeu = !ok;
            if (neu) { neuBereit = true; neuDaten = std::move(g); neuSzene = std::move(s); }
            neuFuer = v;
        }
        PostMessageW(melden, nachricht, 0, 0);
    }).detach();
}

void Quelle::ergebnisUebernehmen() {
    bool meldeNeu = false;
    {
        std::lock_guard<std::mutex> g(m);
        if (neuFuer != vault) { neuBereit = false; return; }    // inzwischen anderer Vault gewählt
        if (problem != problemNeu) protokoll(problemNeu ? L"Vault nicht lesbar" : L"Vault wieder lesbar");
        problem = problemNeu;
        if (neuBereit) {
            daten = std::move(neuDaten); szene = std::move(neuSzene); hatDaten = true; neuBereit = false; meldeNeu = true;
            protokoll(L"Neuer Stand " + utf8zuW(daten.sha) + L": " + std::to_wstring(daten.nodes.size()) + L" Notizen, " + std::to_wstring(daten.links.size()) + L" Verbindungen");
        }
    }
    if (meldeNeu && beiNeu) beiNeu();
}

bool szeneLaden(const std::wstring& v, Szene& aus) {
    std::vector<VaultDatei> liste;
    if (!VaultLeser::dateien(v, liste)) return false;
    GraphDaten g = VaultLeser::graph(v, liste);
    std::map<std::wstring, F3> alt, lage;
    lageLesen(lageDatei(v), alt);
    std::map<std::wstring, int64_t> groessen;
    for (auto& d : liste) groessen[d.pfad] = d.groesse;
    aus = auslegen(g, alt, groessen, lage);
    return true;
}
