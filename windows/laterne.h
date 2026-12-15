// Glowgraph für Windows – Darstellung „Laterne“ mit Direct3D 11 (aus LaterneMetal.swift übertragen).
#pragma once
#include "gg.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <random>

// Gemeinsame Grafik: Gerät, Shader, Rauchbilder (einmal für alle Bildschirme)
struct Grafik {
    ID3D11Device* geraet = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGIFactory2* fabrik = nullptr;
    ID3D11VertexShader *vollV = nullptr, *spriteV = nullptr, *linieV = nullptr;
    ID3D11PixelShader *grundF = nullptr, *grundKopieF = nullptr, *spriteF = nullptr, *linieF = nullptr, *abschlussF = nullptr;
    ID3D11Buffer* bildPuffer = nullptr;
    ID3D11SamplerState* probe = nullptr;
    ID3D11BlendState* mischen = nullptr;
    ID3D11RasterizerState* raster = nullptr;
    ID3D11ShaderResourceView* rauch[3] = {};
    std::wstring adapter;
    bool starten(std::wstring& fehler);
};
extern Grafik grafik;

// Ein Zeichenziel: Fenster + Swapchain + Zwischenbilder
struct Ziel {
    HWND fenster = nullptr;
    IDXGISwapChain1* kette = nullptr;
    ID3D11RenderTargetView* kettenRTV = nullptr;
    ID3D11Texture2D* szeneTex = nullptr; ID3D11RenderTargetView* szeneRTV = nullptr; ID3D11ShaderResourceView* szeneSRV = nullptr;
    ID3D11Texture2D* grundTex[2] = {}; ID3D11RenderTargetView* grundRTV[2] = {}; ID3D11ShaderResourceView* grundSRV[2] = {};
    int breite = 0, hoehe = 0;          // Pixel
    bool anlegen(HWND h, int b, int hh, std::wstring& fehler, bool flip = false);
    bool groesse(int b, int hh);
    void freigeben();
    ~Ziel() { freigeben(); }
private:
    bool zwischenbilder();
};

// Form-Regeln (im Menü schaltbar, gelten für alle Bildschirme)
struct FormRegeln { bool umriss = true, dichte = true, ring = true; };
extern FormRegeln formRegeln;
// Aussehen: aufeinander abgestimmte, gedämpfte Vorgaben (keine freie Farbwahl), dazu das Tempo der Bewegung
struct Aussehen { int grund = 0, punkte = 0, ring = 0, tempo = 1, fps = 30; };
extern Aussehen aussehen;
struct Vorgabe { const wchar_t* de; const wchar_t* en; F3 farbe; };   // farbe = Musterfarbe fürs Menü (0…255)
const std::vector<Vorgabe>& grundVorgaben();
const std::vector<Vorgabe>& punktVorgaben();
const std::vector<Vorgabe>& ringVorgaben();
const std::vector<Vorgabe>& tempoVorgaben();

class Laterne {
public:
    Laterne();
    ~Laterne();
    void setze(const Szene& s);
    void stilAnwenden();   // Farben nach „aussehen“ neu setzen
    // zeichnet ein Bild in das Ziel (Größe in Pixeln, dpr = Skalierung), präsentiert nicht
    void zeichnen(Ziel& z, double dpr, double hell = 1.0);
    // Standbild in eine Datei (PNG), Größe in Pixeln
    bool standbild(int w, int h, double dpr, const std::wstring& datei);
    // vom System belegte Ränder (Taskleiste) in Punkten
    double randOben = 0, randLinks = 0, randUnten = 0, randRechts = 0;
    bool leer() const { return knoten.empty(); }
private:
    struct K { std::wstring id; V3 b; double r, ph; F3 farbe; std::vector<int> nb; double feuer = 0; double px = 0, py = 0, ps = 0, pz = 0;
               double neuAb = -1, neuGross = 0; std::wstring gruppe; double inhalt = 0.5; V3 vonB, zielB; double vonR = 0, zielR = 0; bool lose = false; int loseNr = 0; V3 d; };
    struct Kante { int a, b; float seite; double feuer = 0; bool neu = false; };
    struct Puls { int von, nach, l; double t, v, hell; };
    struct Kaskade { std::vector<int> front; std::set<int> besucht; int tiefe; double warte; };
    std::vector<K> knoten; std::vector<Kante> kanten; std::unordered_map<long long, int> kanteVon;
    std::vector<Puls> pulse; std::vector<Kaskade> kaskaden; std::vector<std::tuple<double, int, double>> verzoegert;
    double radius = 300, massstab = 1, naechsteKaskade = 2500;
    double massstabVon = 1, massstabZiel = 1, uebergangAb = -100;
    double rotY = 0.6, rotX = -0.2, zoom = 1.38, atmen = 1, W = 1, H = 1, mitteY = 0.46, mitteX = 0.5;
    bool zentriert = false, zoomGesetzt = false;
    double bewegt = -1;   // Bewegungszeit in ms (läuft mit dem gewählten Tempo)
    double start, letzt;
    std::mt19937 zufall;
    ID3D11Buffer* instPuffer[2] = {}; ID3D11ShaderResourceView* instSRV[2] = {}; UINT instGroesse[2] = {};
    double grundZeit = -1; int grundAktiv = 0;
    double uebergang(double jetztS) const;
    void proj(K& k, const V3& v) const;
    void schritt(double dt, double jetzt);
    void kodieren(ID3D11RenderTargetView* szeneRTV, ID3D11ShaderResourceView* szeneSRV, ID3D11RenderTargetView* ausRTV,
                  ID3D11RenderTargetView* grundRTV[2], ID3D11ShaderResourceView* grundSRV[2], int pxW, int pxH,
                  double dpr, double dt, double laufzeit, double hell);
    bool instanzen(int platz, const void* daten, UINT stride, UINT anzahl);
};

double jetztS();   // monotone Sekunden
