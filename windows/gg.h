// Glowgraph für Windows – gemeinsame Typen.
// Portiert aus der Mac-Fassung (Bestoug/glowgraph 0.9.2, Quellen/Kern): gleiche Auslegung, gleiche Zufallsfolgen,
// damit dieselbe Notiz auf Mac und PC an derselben Stelle leuchtet.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <set>
#include <mutex>
#include <functional>
#define _USE_MATH_DEFINES
#include <cmath>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ---- kleine Vektoren (statt simd) ----
struct V3 {
    double x = 0, y = 0, z = 0;
    V3() {}
    V3(double a, double b, double c) : x(a), y(b), z(c) {}
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
    V3 operator/(double s) const { return {x / s, y / s, z / s}; }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    V3& operator-=(const V3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    V3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
};
inline double laenge2(const V3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
inline double laenge(const V3& v) { return std::sqrt(laenge2(v)); }

struct F3 { float x = 0, y = 0, z = 0; };
struct F4 { float x = 0, y = 0, z = 0, w = 0; };

// ---- Stabiler Zufall (FNV-1a über UTF-16 + Xorshift), gleich wie in der Mac-Fassung ----
struct Zufall {
    uint32_t h;
    explicit Zufall(const std::wstring& text) {
        uint32_t x = 2166136261u;
        for (wchar_t c : text) { x ^= (uint32_t)(uint16_t)c; x *= 16777619u; }
        h = x == 0 ? 1 : x;
    }
    double next() {
        h ^= h << 13; h ^= h >> 17; h ^= h << 5;
        return double(h % 1000003u) / 1000003.0;
    }
};

// ---- Graph ----
struct Knoten { std::wstring id, t, g; };              // Pfad (mit /), Titel, oberster Ordner („/“ = direkt im Vault)
struct GraphDaten {
    std::string sha;
    std::vector<Knoten> nodes;
    std::vector<std::pair<std::wstring, std::wstring>> links;
    static const wchar_t* wurzel() { return L"/"; }
};
struct Punkt { std::wstring id; F3 p; std::wstring g; float ph; float inhalt; bool lose = false; int loseNr = 0; };
struct Szene {
    std::vector<Punkt> punkte;
    std::vector<std::pair<int, int>> links;
    float massstab = 1;
};
struct VaultDatei { std::wstring pfad; int64_t groesse; double geaendert; };

// vault.cpp
namespace VaultLeser {
    bool dateien(const std::wstring& wurzel, std::vector<VaultDatei>& aus);
    std::string stand(const std::vector<VaultDatei>& d);
    GraphDaten graph(const std::wstring& wurzel, const std::vector<VaultDatei>& d);
    std::vector<std::wstring> bekannteVaults();
}
Szene auslegen(const GraphDaten& d, const std::map<std::wstring, F3>& alt,
               const std::map<std::wstring, int64_t>& groessen, std::map<std::wstring, F3>& lageAus);

// Quelle: hält den Graphen aktuell (alle 15 s ein Blick auf Namen, Größen, Zeiten; nur bei Änderung neu auslegen)
class Quelle {
public:
    std::wstring vault;
    GraphDaten daten;
    Szene szene;
    bool hatDaten = false;
    bool problem = false;
    std::function<void()> beiNeu;      // läuft im Hauptfaden (per PostMessage)
    void pruefenImHintergrund(HWND melden, UINT nachricht);
    void ergebnisUebernehmen();        // Hauptfaden
    void wechseln(const std::wstring& v);
private:
    std::mutex m;
    bool laeuft = false;
    bool neuBereit = false, problemNeu = false;
    GraphDaten neuDaten; Szene neuSzene; std::wstring neuFuer;
};

// ohne Faden: Graph lesen und mit gemerkter Lage auslegen (Bildschirmschoner)
bool szeneLaden(const std::wstring& vault, Szene& aus);

// app.cpp
std::wstring datenOrdner();
void protokoll(const std::wstring& s);
std::wstring utf8zuW(const std::string& s);
std::string wZuUtf8(const std::wstring& s);
std::wstring kleinschreibung(const std::wstring& s);
bool deutsch();
inline const wchar_t* T(const wchar_t* de, const wchar_t* en) { return deutsch() ? de : en; }
