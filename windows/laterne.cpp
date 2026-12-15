// Glowgraph für Windows – Darstellung „Laterne“ (Direct3D 11), übertragen aus LaterneMetal.swift.
// 30 Bilder/s, ruhige Drehung (eine Runde in ca. 3,5 Min.), Ströme und Kaskaden. Die CPU projiziert nur die Notizen,
// Verläufe, Rauch, Linien und Licht rechnet die Grafikkarte.
#include "laterne.h"
#include "shader.h"
#include <d3dcompiler.h>
#include <wincodec.h>
#include <algorithm>
#include <tuple>

Grafik grafik;
FormRegeln formRegeln;

template <class T> static void frei(T*& p) { if (p) { p->Release(); p = nullptr; } }

double jetztS() {
    static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }();
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    return double(t.QuadPart) / double(f.QuadPart);
}
// Zeit in ms wie in der Graph-Seite (Date.now() % 1e9): läuft mit der Uhr, kein Springen nach Pause oder Neustart
static double zeitMs() {
    FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
    ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    double ms = (double(u.QuadPart) - 116444736000000000.0) / 1e4;
    return std::fmod(ms, 1e9);
}

// Stil „laterne“: Farbe je oberstem Ordner, Notizen direkt im Vault warmweiß
static const F3 PALETTE[8] = {{255, 170, 70}, {110, 230, 205}, {240, 214, 170}, {130, 160, 200}, {190, 128, 74}, {214, 160, 190}, {150, 200, 120}, {120, 96, 72}};
Aussehen aussehen;
// Hintergründe: Verlauf (innen, Mitte, außen) und drei gemalte Lichtflecken, alle dunkel und gedämpft
struct GrundStil { F3 a, m, e, f[3]; };
static const GrundStil GRUENDE[5] = {
    {{27, 19, 12}, {13, 9, 7}, {4, 3, 2}, {{150, 86, 32}, {110, 46, 24}, {24, 70, 70}}},      // Laterne
    {{14, 18, 28}, {7, 9, 15}, {2, 3, 5}, {{44, 64, 112}, {30, 42, 84}, {24, 74, 84}}},      // Nacht
    {{16, 22, 18}, {8, 11, 9}, {2, 4, 3}, {{62, 92, 62}, {42, 70, 56}, {92, 82, 42}}},        // Salbei
    {{26, 16, 22}, {12, 8, 11}, {4, 2, 4}, {{112, 62, 92}, {92, 52, 62}, {62, 52, 102}}},     // Pflaume
    {{20, 20, 21}, {10, 10, 11}, {3, 3, 3}, {{72, 72, 78}, {52, 52, 58}, {84, 78, 66}}}};      // Graphit
const std::vector<Vorgabe>& grundVorgaben() {
    static std::vector<Vorgabe> v = {{L"Laterne", L"Lantern", {58, 38, 22}}, {L"Nacht", L"Night", {28, 36, 62}}, {L"Salbei", L"Sage", {34, 50, 38}},
                                     {L"Pflaume", L"Plum", {56, 32, 48}}, {L"Graphit", L"Graphite", {44, 44, 48}}};
    return v;
}
// Punktfarben: „Ordner“ = je Ordner eine Farbe aus der ruhigen Palette, sonst ein Ton mit leichter Abstufung je Ordner
static const F3 TOENE[6] = {{0, 0, 0}, {255, 190, 120}, {240, 230, 210}, {170, 210, 180}, {170, 200, 230}, {230, 182, 190}};
const std::vector<Vorgabe>& punktVorgaben() {
    static std::vector<Vorgabe> v = {{L"Ordner", L"Folders", {190, 150, 110}}, {L"Messing", L"Brass", {255, 190, 120}}, {L"Elfenbein", L"Ivory", {240, 230, 210}},
                                     {L"Salbei", L"Sage", {170, 210, 180}}, {L"Eis", L"Ice", {170, 200, 230}}, {L"Rosé", L"Rosé", {230, 182, 190}}};
    return v;
}
// Ringfarben: deutlich verschieden in Helligkeit und Ton (auch bei Rot-Schwäche über Blau/Gelb und hell/dunkel trennbar), trotzdem gedämpft
static const F3 RINGE[6] = {{0, 0, 0}, {205, 208, 218}, {232, 160, 72}, {118, 196, 150}, {104, 156, 236}, {226, 132, 168}};
const std::vector<Vorgabe>& ringVorgaben() {
    static std::vector<Vorgabe> v = {{L"Wie oben", L"As above", {150, 130, 110}}, {L"Silber", L"Silver", {205, 208, 218}}, {L"Bernstein", L"Amber", {232, 160, 72}},
                                     {L"Jade", L"Jade", {118, 196, 150}}, {L"Blau", L"Blue", {104, 156, 236}}, {L"Rosé", L"Rosé", {226, 132, 168}}};
    return v;
}
static const double TEMPI[3] = {0.3, 0.5, 0.75};   // Standard ist „Ruhig“
const std::vector<Vorgabe>& tempoVorgaben() {
    static std::vector<Vorgabe> v = {{L"Langsam", L"Slow", {}}, {L"Ruhig", L"Calm", {}}, {L"Lebhaft", L"Lively", {}}};
    return v;
}
static int klemm(int i, int n) { return i < 0 ? 0 : i >= n ? n - 1 : i; }
static F3 farbe(const std::wstring& g, bool lose) {
    int r = klemm(aussehen.ring, 6), p = klemm(aussehen.punkte, 6);
    if (lose && r > 0) return {RINGE[r].x / 255.f, RINGE[r].y / 255.f, RINGE[r].z / 255.f};
    if (p > 0) {   // ein Ton, je Ordner leicht heller oder dunkler, damit Gruppen erkennbar bleiben
        Zufall z(g); float s = g == GraphDaten::wurzel() ? 1.0f : float(0.78 + 0.22 * z.next());
        return {TOENE[p].x / 255.f * s, TOENE[p].y / 255.f * s, TOENE[p].z / 255.f * s};
    }
    if (g == GraphDaten::wurzel()) return {255 / 255.f, 236 / 255.f, 200 / 255.f};
    Zufall z(g); F3 c = PALETTE[int(z.next() * 8.0) % 8];
    return {c.x / 255.f, c.y / 255.f, c.z / 255.f};
}
static F3 linienFarbe() {
    int p = klemm(aussehen.punkte, 6);
    if (p == 0) return {190 / 255.f, 128 / 255.f, 74 / 255.f};
    return {TOENE[p].x / 255.f * 0.72f, TOENE[p].y / 255.f * 0.72f, TOENE[p].z / 255.f * 0.72f};
}
static const F3 FUNKE = {110 / 255.f, 230 / 255.f, 205 / 255.f}, WEISS = {220 / 255.f, 255 / 255.f, 245 / 255.f};
static const float FLECK_A[3] = {0.26f, 0.18f, 0.16f};

struct BildDaten {
    float groesse[2]; float dpr; float mitteY;
    F4 fleckPos[3]; F4 fleckFarbe[3]; F4 rauch[3];
    float zeitKurz; float einblend; float hell; float frei_;
    F4 grundA, grundM, grundE;
};
struct SpriteI { F4 a, b; };
struct LinieI { F4 ab, p, farbe; };

// ---------- Grafik ----------
static ID3DBlob* uebersetzen(const char* einstieg, const char* ziel, std::wstring& fehler) {
    ID3DBlob *b = nullptr, *f = nullptr;
    HRESULT hr = D3DCompile(laterneHLSL, strlen(laterneHLSL), "laterne", nullptr, nullptr, einstieg, ziel, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &f);
    if (FAILED(hr)) { if (f) { fehler = utf8zuW(std::string((const char*)f->GetBufferPointer(), f->GetBufferSize())); f->Release(); } return nullptr; }
    if (f) f->Release();
    return b;
}

// Rauchschwaden wie in der Seite: 70 weiche Kreise auf 512×512, einmal vorberechnet (vormultipliziert)
static ID3D11ShaderResourceView* rauchBild(int i) {
    const int n = 512;
    std::vector<float> px(n * n * 4, 0.f);
    Zufall z(L"rauch-" + std::to_wstring(i));
    const float cr = 1.f, cg = 220 / 255.f, cb = 180 / 255.f;
    for (int k = 0; k < 70; k++) {
        double x = 256 + (z.next() - 0.5) * 330, y = 256 + (z.next() - 0.5) * 160, r = 40 + z.next() * 90;
        int x0 = std::max(0, int(x - r)), x1 = std::min(n - 1, int(x + r) + 1), y0 = std::max(0, int(y - r)), y1 = std::min(n - 1, int(y + r) + 1);
        for (int yy = y0; yy <= y1; yy++) for (int xx = x0; xx <= x1; xx++) {
            double d = std::sqrt((xx + 0.5 - x) * (xx + 0.5 - x) + (yy + 0.5 - y) * (yy + 0.5 - y)) / r;
            if (d >= 1) continue;
            float a = float(0.10 * (1 - d));
            float* p = &px[(size_t(n - 1 - yy) * n + xx) * 4];   // Zeilen wie im Mac-Bild (Ursprung unten)
            p[0] = cr * a + p[0] * (1 - a); p[1] = cg * a + p[1] * (1 - a); p[2] = cb * a + p[2] * (1 - a); p[3] = a + p[3] * (1 - a);
        }
    }
    std::vector<uint8_t> b(n * n * 4);
    for (size_t j = 0; j < b.size(); j++) b[j] = (uint8_t)std::lround(std::min(1.f, px[j]) * 255);
    D3D11_TEXTURE2D_DESC d = {}; d.Width = n; d.Height = n; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA s = {b.data(), UINT(n * 4), 0};
    ID3D11Texture2D* t = nullptr; ID3D11ShaderResourceView* v = nullptr;
    if (SUCCEEDED(grafik.geraet->CreateTexture2D(&d, &s, &t))) { grafik.geraet->CreateShaderResourceView(t, nullptr, &v); t->Release(); }
    return v;
}

bool Grafik::starten(std::wstring& fehler) {
    D3D_FEATURE_LEVEL stufen[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, stufen, 4, D3D11_SDK_VERSION, &geraet, nullptr, &ctx);
    if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, stufen + 1, 3, D3D11_SDK_VERSION, &geraet, nullptr, &ctx);
    if (FAILED(hr)) { fehler = L"D3D11CreateDevice " + std::to_wstring((long)hr); return false; }
    IDXGIDevice* dd = nullptr; IDXGIAdapter* ad = nullptr;
    geraet->QueryInterface(__uuidof(IDXGIDevice), (void**)&dd);
    if (dd) { dd->GetAdapter(&ad); dd->SetGPUThreadPriority(-7); dd->Release(); }   // niedrigste Priorität: Spiele gehen vor
    if (ad) { DXGI_ADAPTER_DESC ds; if (SUCCEEDED(ad->GetDesc(&ds))) adapter = ds.Description; ad->GetParent(__uuidof(IDXGIFactory2), (void**)&fabrik); ad->Release(); }
    if (!fabrik) { fehler = L"IDXGIFactory2 fehlt"; return false; }
    struct VS { const char* n; ID3D11VertexShader** z; } vs[] = {{"vollV", &vollV}, {"spriteV", &spriteV}, {"linieV", &linieV}};
    struct PS { const char* n; ID3D11PixelShader** z; } ps[] = {{"grundF", &grundF}, {"grundKopieF", &grundKopieF}, {"spriteF", &spriteF}, {"linieF", &linieF}, {"abschlussF", &abschlussF}};
    for (auto& v : vs) { ID3DBlob* b = uebersetzen(v.n, "vs_5_0", fehler); if (!b) return false; geraet->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, v.z); b->Release(); }
    for (auto& p : ps) { ID3DBlob* b = uebersetzen(p.n, "ps_5_0", fehler); if (!b) return false; geraet->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, p.z); b->Release(); }
    D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = (sizeof(BildDaten) + 15) & ~15u; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    geraet->CreateBuffer(&bd, nullptr, &bildPuffer);
    D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
    geraet->CreateSamplerState(&sd, &probe);
    D3D11_BLEND_DESC bl = {}; auto& r = bl.RenderTarget[0];
    r.BlendEnable = TRUE; r.SrcBlend = D3D11_BLEND_ONE; r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOp = D3D11_BLEND_OP_ADD;
    r.SrcBlendAlpha = D3D11_BLEND_ONE; r.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; r.BlendOpAlpha = D3D11_BLEND_OP_ADD; r.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    geraet->CreateBlendState(&bl, &mischen);
    D3D11_RASTERIZER_DESC rd = {}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    geraet->CreateRasterizerState(&rd, &raster);
    for (int i = 0; i < 3; i++) rauch[i] = rauchBild(i);
    return bildPuffer && probe && mischen && raster && rauch[0];
}

// ---------- Ziel ----------
bool Ziel::anlegen(HWND h, int b, int hh, std::wstring& fehler, bool flip) {
    fenster = h; breite = std::max(1, b); hoehe = std::max(1, hh);
    DXGI_SWAP_CHAIN_DESC1 d = {};
    d.Width = breite; d.Height = hoehe; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = flip ? 2 : 1;
    d.SwapEffect = flip ? DXGI_SWAP_EFFECT_FLIP_DISCARD : DXGI_SWAP_EFFECT_DISCARD;    // Blt-Modell: geht auch in der Fensterhierarchie des Schreibtischs (WS_EX_LAYERED)
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    HRESULT hr = grafik.fabrik->CreateSwapChainForHwnd(grafik.geraet, h, &d, nullptr, nullptr, &kette);
    if (FAILED(hr)) { fehler = L"CreateSwapChainForHwnd " + std::to_wstring((long)hr); return false; }
    grafik.fabrik->MakeWindowAssociation(h, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    ID3D11Texture2D* bb = nullptr; kette->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (bb) { grafik.geraet->CreateRenderTargetView(bb, nullptr, &kettenRTV); bb->Release(); }
    return zwischenbilder();
}
bool Ziel::zwischenbilder() {
    frei(szeneSRV); frei(szeneRTV); frei(szeneTex);
    for (int i = 0; i < 2; i++) { frei(grundSRV[i]); frei(grundRTV[i]); frei(grundTex[i]); }
    D3D11_TEXTURE2D_DESC d = {}; d.Width = breite; d.Height = hoehe; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(grafik.geraet->CreateTexture2D(&d, nullptr, &szeneTex))) return false;
    grafik.geraet->CreateRenderTargetView(szeneTex, nullptr, &szeneRTV); grafik.geraet->CreateShaderResourceView(szeneTex, nullptr, &szeneSRV);
    d.Width = std::max(1, breite / 2); d.Height = std::max(1, hoehe / 2);   // Grund: halbe Auflösung
    for (int i = 0; i < 2; i++) {
        if (FAILED(grafik.geraet->CreateTexture2D(&d, nullptr, &grundTex[i]))) return false;
        grafik.geraet->CreateRenderTargetView(grundTex[i], nullptr, &grundRTV[i]); grafik.geraet->CreateShaderResourceView(grundTex[i], nullptr, &grundSRV[i]);
    }
    return kettenRTV || !kette;
}
bool Ziel::groesse(int b, int hh) {
    b = std::max(1, b); hh = std::max(1, hh);
    if (b == breite && hh == hoehe) return true;
    breite = b; hoehe = hh;
    frei(kettenRTV);
    grafik.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    if (kette) {
        if (FAILED(kette->ResizeBuffers(0, breite, hoehe, DXGI_FORMAT_UNKNOWN, 0))) return false;
        ID3D11Texture2D* bb = nullptr; kette->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
        if (bb) { grafik.geraet->CreateRenderTargetView(bb, nullptr, &kettenRTV); bb->Release(); }
    }
    return zwischenbilder();
}
void Ziel::freigeben() {
    frei(szeneSRV); frei(szeneRTV); frei(szeneTex);
    for (int i = 0; i < 2; i++) { frei(grundSRV[i]); frei(grundRTV[i]); frei(grundTex[i]); }
    frei(kettenRTV); frei(kette);
}

// ---------- Laterne ----------
Laterne::Laterne() : zufall(std::random_device{}()) { start = jetztS(); letzt = start; }
Laterne::~Laterne() { for (int i = 0; i < 2; i++) { frei(instSRV[i]); frei(instPuffer[i]); } }

double Laterne::uebergang(double t) const {
    double u = std::min(1.0, std::max(0.0, (t - uebergangAb) / 2.4));
    return u * u * u * (u * (u * 6 - 15) + 10);
}

void Laterne::stilAnwenden() { for (auto& k : knoten) k.farbe = farbe(k.gruppe, k.lose); grundZeit = -1; }

void Laterne::setze(const Szene& s) {
    std::unordered_map<std::wstring, std::tuple<double, double, double>> alt;
    std::unordered_map<std::wstring, std::pair<V3, double>> altLage;
    for (auto& k : knoten) { alt.emplace(k.id, std::make_tuple(k.feuer, k.neuAb, k.neuGross)); altLage.emplace(k.id, std::make_pair(k.b, k.r)); }
    bool warSchon = !knoten.empty();
    std::vector<std::wstring> altIds; for (auto& k : knoten) altIds.push_back(k.id);
    auto paarS = [](const std::wstring& a, const std::wstring& b) { return a < b ? a + L"|" + b : b + L"|" + a; };
    std::set<std::wstring> altPaare; std::unordered_map<std::wstring, double> altKantenFeuer;
    for (auto& k : kanten) { auto s2 = paarS(altIds[k.a], altIds[k.b]); altPaare.insert(s2); altKantenFeuer.emplace(s2, k.feuer); }
    struct AP { std::wstring v, n; double t, vv, hell; };
    std::vector<AP> altPulse; for (auto& p : pulse) altPulse.push_back({altIds[p.von], altIds[p.nach], p.t, p.v, p.hell});
    std::set<std::wstring> alteGruppen; for (auto& k : knoten) alteGruppen.insert(k.gruppe);
    double t = jetztS() - start;
    int neuZaehler = 0;
    massstabVon = warSchon ? massstab : double(s.massstab); massstabZiel = double(s.massstab); massstab = massstabVon; radius = 300;
    uebergangAb = warSchon ? t : -100;
    std::vector<K> neu; neu.reserve(s.punkte.size());
    for (auto& p : s.punkte) {
        double rOrig = 2.0 + 2.2 * double(p.inhalt);   // Größe nach Inhalt, nicht nach Verbindungen
        K k; k.id = p.id; k.b = V3(p.p.x, p.p.y, p.p.z); k.r = rOrig * massstab; k.ph = p.ph; k.farbe = farbe(p.g, p.lose);
        k.gruppe = p.g; k.inhalt = p.inhalt; k.lose = p.lose; k.loseNr = p.loseNr; k.zielB = k.b; k.zielR = rOrig * double(s.massstab);
        auto l = altLage.find(p.id);
        if (l != altLage.end()) { k.vonB = l->second.first; k.vonR = l->second.second; }   // bekannte Notiz gleitet von dort, wo sie ist
        else if (warSchon) { k.vonB = k.zielB; k.vonR = 0; }                                // neue Notiz wächst an ihrem Platz
        else { k.vonB = k.zielB; k.vonR = k.zielR; }                                         // erster Start: sofort da
        k.b = k.vonB; k.r = k.vonR;
        auto a = alt.find(p.id);
        if (a != alt.end()) { k.feuer = std::get<0>(a->second); k.neuAb = std::get<1>(a->second); k.neuGross = std::get<2>(a->second); }
        else if (warSchon) { k.neuAb = t + neuZaehler * 0.7; neuZaehler++; k.neuGross = alteGruppen.count(p.g) ? 1 : 1.6; }
        neu.push_back(std::move(k));
    }
    knoten = std::move(neu);
    kanten.clear();
    for (auto& l : s.links) {
        const std::wstring &ia = s.punkte[l.first].id, &ib = s.punkte[l.second].id;
        Zufall z(paarS(ia, ib) + L"#bogen");
        float seite = (z.next() < 0.5 ? 1.f : -1.f) * (ia < ib ? 1.f : -1.f);
        Kante k{l.first, l.second, seite};
        auto f = altKantenFeuer.find(paarS(ia, ib)); k.feuer = f == altKantenFeuer.end() ? 0 : f->second;
        k.neu = warSchon && !altPaare.count(paarS(ia, ib));
        kanten.push_back(k);
    }
    kanteVon.clear();
    for (size_t k = 0; k < kanten.size(); k++) {
        auto& l = kanten[k]; knoten[l.a].nb.push_back(l.b); knoten[l.b].nb.push_back(l.a);
        kanteVon[(long long)l.a * 100000 + l.b] = (int)k; kanteVon[(long long)l.b * 100000 + l.a] = (int)k;
    }
    std::unordered_map<std::wstring, int> neuIndex; for (size_t i = 0; i < knoten.size(); i++) neuIndex.emplace(knoten[i].id, (int)i);
    pulse.clear();
    for (auto& p : altPulse) {
        auto v = neuIndex.find(p.v), n = neuIndex.find(p.n); if (v == neuIndex.end() || n == neuIndex.end()) continue;
        auto l = kanteVon.find((long long)v->second * 100000 + n->second); if (l == kanteVon.end()) continue;
        pulse.push_back({v->second, n->second, l->second, p.t, p.vv, p.hell});
    }
    kaskaden.clear(); verzoegert.clear();
}

void Laterne::proj(K& k, const V3& v) const {
    double cy = std::cos(rotY), sy = std::sin(rotY), cx = std::cos(rotX), sx = std::sin(rotX);
    double x1 = v.x * cy - v.z * sy, z1 = v.x * sy + v.z * cy, y1 = v.y * cx - z1 * sx, z2 = v.y * sx + z1 * cx;
    double dist = radius * 3.4, tiefe = dist + z2;
    double s = std::min(W, H) * 0.34 * zoom * atmen / radius * dist / tiefe;
    k.px = W * mitteX + x1 * s; k.py = H * mitteY + y1 * s; k.ps = s; k.pz = z2;
}

void Laterne::schritt(double dt, double jetzt) {
    std::uniform_real_distribution<double> gl(0.0, 1.0);
    for (auto& k : knoten) k.feuer = std::max(0.0, k.feuer - dt * 0.0005);
    for (auto& k : kanten) k.feuer = std::max(0.0, k.feuer - dt * 0.0006);
    if (!kanten.empty() && gl(zufall) < dt * 0.006) {
        int k = std::uniform_int_distribution<int>(0, (int)kanten.size() - 1)(zufall); bool r = gl(zufall) < 0.5;
        pulse.push_back({r ? kanten[k].b : kanten[k].a, r ? kanten[k].a : kanten[k].b, k, 0, 0.003 + gl(zufall) * 0.003, 0.6});
    }
    naechsteKaskade -= dt;
    if (naechsteKaskade < 0) {
        std::vector<int> kand; for (size_t i = 0; i < knoten.size(); i++) if (knoten[i].nb.size() >= 3) kand.push_back((int)i);
        if (!kand.empty()) { int s = kand[std::uniform_int_distribution<int>(0, (int)kand.size() - 1)(zufall)]; knoten[s].feuer = 1; kaskaden.push_back({{s}, {s}, 0, 0}); }
        naechsteKaskade = 12000 + gl(zufall) * 6000;
    }
    for (int k = (int)kaskaden.size() - 1; k >= 0; k--) {
        auto& ka = kaskaden[k];
        ka.warte -= dt;
        if (ka.warte > 0) continue;
        if (ka.tiefe >= 2 || ka.front.empty()) { kaskaden.erase(kaskaden.begin() + k); continue; }
        std::vector<int> neu;
        for (int n : ka.front) {
            std::vector<int> nb; for (int m : knoten[n].nb) if (!ka.besucht.count(m)) nb.push_back(m);
            std::shuffle(nb.begin(), nb.end(), zufall);
            size_t grenze = ka.tiefe == 0 ? 6 : 2; if (nb.size() > grenze) nb.resize(grenze);
            for (int m : nb) {
                ka.besucht.insert(m); neu.push_back(m);
                auto l = kanteVon.find((long long)n * 100000 + m);
                if (l != kanteVon.end()) { kanten[l->second].feuer = 1; pulse.push_back({n, m, l->second, 0, 0.012 + gl(zufall) * 0.006, 1.15}); }
                verzoegert.emplace_back(jetzt + 1100, m, 0.7 - double(ka.tiefe) * 0.25);
            }
        }
        ka.front = neu; ka.tiefe++; ka.warte = 1100;
    }
    verzoegert.erase(std::remove_if(verzoegert.begin(), verzoegert.end(), [&](const std::tuple<double, int, double>& e) {
        if (std::get<0>(e) <= jetzt) { int i = std::get<1>(e); if (i < (int)knoten.size()) knoten[i].feuer = std::max(knoten[i].feuer, std::get<2>(e)); return true; }
        return false; }), verzoegert.end());
}

bool Laterne::instanzen(int platz, const void* daten, UINT stride, UINT anzahl) {
    UINT laenge = stride * anzahl;
    if (instGroesse[platz] < laenge) {
        frei(instSRV[platz]); frei(instPuffer[platz]);
        UINT neu = std::max(laenge * 2, stride * 256);
        D3D11_BUFFER_DESC d = {}; d.ByteWidth = neu; d.Usage = D3D11_USAGE_DYNAMIC; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; d.StructureByteStride = stride;
        if (FAILED(grafik.geraet->CreateBuffer(&d, nullptr, &instPuffer[platz]))) { instGroesse[platz] = 0; return false; }
        D3D11_SHADER_RESOURCE_VIEW_DESC v = {}; v.Format = DXGI_FORMAT_UNKNOWN; v.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; v.Buffer.FirstElement = 0; v.Buffer.NumElements = neu / stride;
        grafik.geraet->CreateShaderResourceView(instPuffer[platz], &v, &instSRV[platz]);
        instGroesse[platz] = neu;
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(grafik.ctx->Map(instPuffer[platz], 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, daten, laenge); grafik.ctx->Unmap(instPuffer[platz], 0);
    return true;
}

void Laterne::kodieren(ID3D11RenderTargetView* szeneRTV, ID3D11ShaderResourceView* szeneSRV, ID3D11RenderTargetView* ausRTV,
                       ID3D11RenderTargetView* grundRTV[2], ID3D11ShaderResourceView* grundSRV[2], int pxW, int pxH,
                       double dpr, double dt, double laufzeit, double hell) {
    W = std::max(1.0, pxW / dpr); H = std::max(1.0, pxH / dpr);
    // Bewegungszeit: startet bei der Uhrzeit (kein Springen nach Neustart), läuft dann mit dem gewählten Tempo
    double tempo = TEMPI[klemm(aussehen.tempo, 3)];
    if (bewegt < 0) bewegt = zeitMs();
    bewegt += dt * tempo;
    double z = bewegt;
    rotY = 0.6 + z * 0.00003; rotX = -0.2 + std::sin(z * 0.00006) * 0.08; atmen = 1 + std::sin(z * 0.00011) * 0.02;
    double zoomBasis = W / H > 1.4 ? 1.38 : 1.15;
    schritt(dt * tempo, z);
    double u = uebergang(laufzeit);
    massstab = massstabVon + (massstabZiel - massstabVon) * u;
    for (auto& k : knoten) { k.b = k.vonB + (k.zielB - k.vonB) * u; k.r = k.vonR + (k.zielR - k.vonR) * u; }
    double wackel = 1.2 * massstab;
    double freiW = std::max(100.0, W - randLinks - randRechts), freiH = std::max(100.0, H - randOben - randUnten);
    // Anzeigelage je Notiz nach den Form-Regeln (Umriss, Ring); die eigentliche Lage b bleibt unverändert
    {
        std::vector<double> hy, hr;
        for (auto& k : knoten) if (!k.lose) { hy.push_back(std::fabs(k.b.y)); hr.push_back(std::sqrt(k.b.x * k.b.x + k.b.z * k.b.z)); }
        double Ry = 10, Rh = 10;
        if (!hy.empty()) {
            size_t q = std::min(hy.size() - 1, (size_t)(hy.size() * 0.98));
            std::nth_element(hy.begin(), hy.begin() + q, hy.end()); std::nth_element(hr.begin(), hr.begin() + q, hr.end());
            Ry = std::max(10.0, hy[q]); Rh = std::max(10.0, hr[q]);
        }
        // Umriss: ruhige Ellipse im Seitenverhältnis der freien Fläche, Ausreißer weich nach innen
        double ziel = (0.44 * freiH) / (0.47 * freiW);
        double fy = formRegeln.umriss ? std::min(1.6, std::max(0.5, ziel * Rh / Ry)) : 1.0;
        double ringR = Rh * 1.14, Ey = formRegeln.umriss ? Rh * ziel : Ry;
        for (auto& k : knoten) {
            if (k.lose && formRegeln.ring) {
                // Ring: lose Notizen gleichmäßig (goldener Winkel) auf einem flachen Ring
                double w = k.loseNr * 2.399963229728653, rr = ringR * (1 + 0.035 * std::sin(k.loseNr * 1.7));
                k.d = V3(rr * std::cos(w), Ey * 0.06 * std::sin(k.loseNr * 0.9), rr * std::sin(w));
                continue;
            }
            V3 p = V3(k.b.x, k.b.y * fy, k.b.z);
            if (formRegeln.umriss && !k.lose) {
                double h = std::sqrt(p.x * p.x + p.z * p.z), e = std::sqrt((h / Rh) * (h / Rh) + (p.y / Ey) * (p.y / Ey));
                if (e > 0.85) { double e2 = 0.85 + 0.15 * std::tanh((e - 0.85) / 0.15); p = p * (e2 / e); }
            }
            k.d = p;
        }
    }
    // Skulptur in die freie Fläche einpassen (über der Taskleiste): Höhe = 98 % der Notizen, Breite = 98 % des Drehradius
    if (!knoten.empty()) {
        std::vector<double> hy, hr; hy.reserve(knoten.size()); hr.reserve(knoten.size());
        for (auto& k : knoten) { hy.push_back(std::fabs(k.d.y)); hr.push_back(std::sqrt(k.d.x * k.d.x + k.d.z * k.d.z)); }
        size_t q = std::min(hy.size() - 1, (size_t)(hy.size() * 0.98));
        std::nth_element(hy.begin(), hy.begin() + q, hy.end()); std::nth_element(hr.begin(), hr.begin() + q, hr.end());
        double yMax = std::max(10.0, hy[q] + wackel), rMax = std::max(10.0, hr[q] + wackel);
        double k0 = std::min(W, H) * 0.34 * atmen / radius, dist = radius * 3.4, m = dist / std::max(dist * 0.3, dist - rMax);
        double zz = std::min({zoomBasis * 1.3, 0.45 * freiH / (yMax * k0 * m), 0.48 * freiW / (rMax * k0 * m)});
        zoom = zoomGesetzt ? zoom + (zz - zoom) * std::min(1.0, dt / 2500) : zz;
        zoomGesetzt = true;
    } else zoom = zoomBasis;
    auto projAlle = [&]() {
        for (auto& k : knoten) {
            double w = z * 0.0004 + k.ph;
            proj(k, V3(k.d.x + std::sin(w) * wackel, k.d.y + std::cos(w * 1.13) * wackel, k.d.z + std::sin(w * 0.87) * wackel));
        }
    };
    projAlle();
    // Netz mittig halten: gewichteter Median des sichtbaren Lichts auf die Mitte der freien Fläche ziehen, langsam
    if (!knoten.empty()) {
        std::vector<std::pair<double, double>> xs, ys;
        for (auto& n : knoten) {
            double r = std::max(1.1, n.r * n.ps * 0.85), al = std::max(0.28, std::min(1.0, 0.95 - n.pz / (radius * 2.4)));
            double g = r * r * al; xs.push_back({n.px, g}); ys.push_back({n.py, g});
        }
        auto wMedian = [](std::vector<std::pair<double, double>>& w) {
            std::sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.first < b.first; });
            double halb = 0; for (auto& e : w) halb += e.second; halb /= 2;
            double summe = 0; for (auto& e : w) { summe += e.second; if (summe >= halb) return e.first; }
            return w.empty() ? 0.0 : w.back().first;
        };
        double sx = wMedian(xs), sy = wMedian(ys);
        double zielX = (randLinks + W - randRechts) / 2, zielY = (randOben + H - randUnten) / 2;
        double k = zentriert ? std::min(1.0, dt / 6000) : 1;
        mitteX += (zielX - sx) / W * k; mitteY += (zielY - sy) / H * k;
        mitteX = std::min(0.6, std::max(0.4, mitteX)); mitteY = std::min(0.65, std::max(0.35, mitteY));
        if (!zentriert) { zentriert = true; projAlle(); }
    }
    // Rahmendaten
    BildDaten bd = {};
    bd.groesse[0] = float(W); bd.groesse[1] = float(H); bd.dpr = float(dpr); bd.mitteY = float(mitteY);
    double M = std::max(W, H);
    const double fx[3] = {0.28, 0.74, 0.62}, fy[3] = {0.32, 0.70, 0.22}, fr[3] = {0.62, 0.5, 0.55};
    for (int k = 0; k < 3; k++) {
        double v = 0.00003 + k * 0.00001, ph = k * 1.7;
        bd.fleckPos[k] = F4{float(W * (fx[k] + std::sin(z * v + ph) * 0.05)), float(H * (fy[k] + std::cos(z * v * 1.3 + ph) * 0.05)), float(M * fr[k]), FLECK_A[k]};
        const GrundStil& gs = GRUENDE[klemm(aussehen.grund, 5)];
        bd.fleckFarbe[k] = F4{gs.f[k].x / 255, gs.f[k].y / 255, gs.f[k].z / 255, 1};
        if (k == 0) { bd.grundA = F4{gs.a.x / 255, gs.a.y / 255, gs.a.z / 255, 1}; bd.grundM = F4{gs.m.x / 255, gs.m.y / 255, gs.m.z / 255, 1}; bd.grundE = F4{gs.e.x / 255, gs.e.y / 255, gs.e.z / 255, 1}; }
    }
    for (int i = 0; i < 3; i++) {
        double x = W * (0.5 + std::sin(z * 0.00002 * (i + 1) + i * 2) * 0.35), y = H * (0.35 + i * 0.22 + std::cos(z * 0.000025 * (i + 1)) * 0.06);
        bd.rauch[i] = F4{float(x), float(y), float(M * (0.9 + i * 0.2)), float(std::sin(z * 0.00001 + i) * 0.3)};
    }
    bd.zeitKurz = float(laufzeit); bd.einblend = float(std::min(1.0, laufzeit / 1.6)); bd.hell = float(hell);
    // Linien: Grund (Messing, darüber gemalt) und Feuer (Funke, addiert)
    double dichte = formRegeln.dichte ? std::min(1.0, std::max(0.35, std::sqrt(1200.0 / std::max<size_t>(1, knoten.size() + kanten.size() / 3)))) : 1.0;
    std::vector<LinieI> linien; linien.reserve(kanten.size() + 32);
    const F3 lf = linienFarbe();
    for (auto& l : kanten) {
        auto &a = knoten[l.a], &b = knoten[l.b];
        float deck = float((l.neu ? 0.16 * u : 0.16) * dichte);
        linien.push_back({F4{float(a.px), float(a.py), float(b.px), float(b.py)}, F4{l.seite, 0.7f, deck, 0}, F4{lf.x, lf.y, lf.z, 1}});
    }
    for (auto& l : kanten) if (l.feuer * 0.45 >= 0.02) {
        auto &a = knoten[l.a], &b = knoten[l.b];
        linien.push_back({F4{float(a.px), float(a.py), float(b.px), float(b.py)}, F4{l.seite, 1.1f, float(l.feuer * 0.45), 1}, F4{FUNKE.x, FUNKE.y, FUNKE.z, 1}});
    }
    std::vector<SpriteI> licht; licht.reserve(knoten.size() * 3 + pulse.size() * 5 + 16);
    auto sprite = [&](double x, double y, double g, double a, const F3& c) { licht.push_back({F4{float(x), float(y), float(g), float(a)}, F4{c.x, c.y, c.z, 0}}); };
    // Ströme
    for (int k = (int)pulse.size() - 1; k >= 0; k--) {
        pulse[k].t += pulse[k].v * dt / 16;
        if (pulse[k].t >= 1) { pulse.erase(pulse.begin() + k); continue; }
        Puls p = pulse[k]; auto& l = kanten[p.l]; auto &a = knoten[p.von], &b = knoten[p.nach];
        bool vor = l.a == p.von; const K& A = vor ? a : b; const K& B = vor ? b : a;
        auto pos = [&](double tt, double& ox, double& oy) {
            double t2 = vor ? tt : 1 - tt, dx = B.px - A.px, dy = B.py - A.py;
            double cx = (A.px + B.px) / 2 - dy * 0.12 * l.seite, cy = (A.py + B.py) / 2 + dx * 0.12 * l.seite, uu = 1 - t2;
            ox = uu * uu * A.px + 2 * uu * t2 * cx + t2 * t2 * B.px; oy = uu * uu * A.py + 2 * uu * t2 * cy + t2 * t2 * B.py;
        };
        double sch = std::sin(p.t * M_PI), basis = (2 + 1.8 * std::min(1.5, knoten[p.von].ps * massstab * 1.2)) * p.hell;
        for (int s2 = 0; s2 < 4; s2++) {
            double tt = p.t - s2 * 0.018; if (tt < 0) break;
            double qx, qy; pos(tt, qx, qy);
            sprite(qx, qy, basis * (1 - s2 / 4.0) * 2, sch * (1 - s2 / 4.0) * 0.55, FUNKE);
        }
        double qx, qy; pos(p.t, qx, qy);
        sprite(qx, qy, basis * 0.7, sch * 0.9, WEISS);
    }
    // Neue Notizen: warmes, weiches Licht – 1,5 s anschwellen, dann über etwa 10 s ausklingen
    const F3 warm = {255 / 255.f, 236 / 255.f, 200 / 255.f};
    for (auto& k : knoten) if (k.neuAb >= 0) {
        double t = laufzeit - k.neuAb;
        if (t < 0) continue;
        if (t > 14) { k.neuAb = -1; continue; }
        double kurve = t < 1.5 ? (1 - std::cos(t / 1.5 * M_PI)) / 2 : std::exp(-(t - 1.5) / 3.5);
        double r = std::max(1.1, k.r * k.ps * 0.85);
        double g = r * (9 + 5 * k.neuGross) * (0.85 + 0.15 * kurve);
        sprite(k.px, k.py, g, 0.42 * kurve * std::sqrt(k.neuGross), warm);
    }
    // Notizen: nur Licht, ohne Umriss. Mehr Inhalt = etwas größer und heller, gedeckelt
    for (auto& n : knoten) {
        double t = n.inhalt, r = std::max(1.1, n.r * n.ps * 0.85);
        double al = std::max(0.28, std::min(1.0, 0.95 - n.pz / (radius * 2.4)));
        double hl = 0.45 + 0.55 * t, glanz = (0.25 + 0.2 * t) + n.feuer * 0.9;
        // eigene Ringfarbe: lose Notizen sind meist klein und leer, ohne Hilfe bleibt die Farbe ein 2-px-Fleck (gemessen am Prüfbild)
        bool ringFarbig = n.lose && aussehen.ring > 0;
        if (ringFarbig) { r = std::max(r, 1.9); hl = std::max(hl, 0.95); glanz = std::max(glanz * 1.6, 0.5); al = std::max(al, 0.6); }
        const F3& f = n.feuer > 0.3 ? FUNKE : n.farbe;
        double sz = r * (4 + 1.5 * t + n.feuer * 4) * (ringFarbig ? 1.5 : 1.0);
        sprite(n.px, n.py, sz, std::min(1.0, al * glanz * (0.55 + 0.45 * dichte)), f);
        sprite(n.px, n.py, r * 1.6, al * hl, n.farbe);
        sprite(n.px, n.py, r * 0.5, al * (0.25 + 0.75 * t) * (ringFarbig ? 0.35 : 1.0), WEISS);
    }

    auto* c = grafik.ctx;
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(c->Map(grafik.bildPuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { memcpy(m.pData, &bd, sizeof bd); c->Unmap(grafik.bildPuffer, 0); }
    c->VSSetConstantBuffers(0, 1, &grafik.bildPuffer); c->PSSetConstantBuffers(0, 1, &grafik.bildPuffer);
    c->PSSetSamplers(0, 1, &grafik.probe);
    c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->RSSetState(grafik.raster);
    ID3D11ShaderResourceView* nichts[3] = {};
    // Grund bewegt sich in Minuten kaum: halbe Auflösung, nur zweimal je Sekunde neu (zwei Puffer im Wechsel)
    if (grundZeit < 0 || laufzeit - grundZeit >= 0.5 || dt == 0) {
        int ziel = 1 - grundAktiv;
        D3D11_VIEWPORT vp = {0, 0, float(std::max(1, pxW / 2)), float(std::max(1, pxH / 2)), 0, 1};
        c->RSSetViewports(1, &vp);
        c->OMSetRenderTargets(1, &grundRTV[ziel], nullptr);
        c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        c->VSSetShader(grafik.vollV, nullptr, 0); c->PSSetShader(grafik.grundF, nullptr, 0);
        c->PSSetShaderResources(0, 3, grafik.rauch);
        c->Draw(3, 0);
        c->PSSetShaderResources(0, 3, nichts);
        grundAktiv = ziel; grundZeit = laufzeit;
    }
    D3D11_VIEWPORT vp = {0, 0, float(pxW), float(pxH), 0, 1};
    c->RSSetViewports(1, &vp);
    c->OMSetRenderTargets(1, &szeneRTV, nullptr);
    c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    c->VSSetShader(grafik.vollV, nullptr, 0); c->PSSetShader(grafik.grundKopieF, nullptr, 0);
    c->PSSetShaderResources(0, 1, &grundSRV[grundAktiv]);
    c->Draw(3, 0);
    c->PSSetShaderResources(0, 1, nichts);
    float faktor[4] = {0, 0, 0, 0};
    c->OMSetBlendState(grafik.mischen, faktor, 0xffffffff);
    if (!linien.empty() && instanzen(0, linien.data(), sizeof(LinieI), (UINT)linien.size())) {
        c->VSSetShader(grafik.linieV, nullptr, 0); c->PSSetShader(grafik.linieF, nullptr, 0);
        c->VSSetShaderResources(0, 1, &instSRV[0]);
        c->DrawInstanced(48, (UINT)linien.size(), 0, 0);
    }
    if (!licht.empty() && instanzen(1, licht.data(), sizeof(SpriteI), (UINT)licht.size())) {
        c->VSSetShader(grafik.spriteV, nullptr, 0); c->PSSetShader(grafik.spriteF, nullptr, 0);
        c->VSSetShaderResources(0, 1, &instSRV[1]);
        c->DrawInstanced(6, (UINT)licht.size(), 0, 0);
    }
    c->VSSetShaderResources(0, 1, nichts);
    // Abschluss: Körnung, Rand, Einblenden → ins eigentliche Bild
    c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    c->OMSetRenderTargets(1, &ausRTV, nullptr);
    c->VSSetShader(grafik.vollV, nullptr, 0); c->PSSetShader(grafik.abschlussF, nullptr, 0);
    c->PSSetShaderResources(0, 1, &szeneSRV);
    c->Draw(3, 0);
    c->PSSetShaderResources(0, 1, nichts);
    c->OMSetRenderTargets(0, nullptr, nullptr);
}

void Laterne::zeichnen(Ziel& z, double dpr, double hell) {
    double jetzt = jetztS();
    double dt = std::min(50.0, (jetzt - letzt) * 1000); letzt = jetzt;
    if (!z.kettenRTV || !z.szeneRTV) return;
    kodieren(z.szeneRTV, z.szeneSRV, z.kettenRTV, z.grundRTV, z.grundSRV, z.breite, z.hoehe, dpr, dt, jetzt - start, hell);
}

bool Laterne::standbild(int w, int h, double dpr, const std::wstring& datei) {
    Ziel z; z.breite = w; z.hoehe = h;
    // eigenes Ausgabebild statt Swapchain
    D3D11_TEXTURE2D_DESC d = {}; d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D* aus = nullptr; ID3D11RenderTargetView* ausRTV = nullptr;
    if (FAILED(grafik.geraet->CreateTexture2D(&d, nullptr, &aus))) return false;
    grafik.geraet->CreateRenderTargetView(aus, nullptr, &ausRTV);
    z.kettenRTV = ausRTV; ausRTV->AddRef();
    std::wstring f;
    // Zwischenbilder anlegen (über groesse(): erst 0 setzen, damit neu angelegt wird)
    z.breite = 0; z.hoehe = 0;
    bool ok = z.groesse(w, h);
    if (ok) {
        int altAktiv = grundAktiv; double altZeit = grundZeit; grundZeit = -1;
        kodieren(z.szeneRTV, z.szeneSRV, ausRTV, z.grundRTV, z.grundSRV, w, h, dpr, 0, std::max(2.0, jetztS() - start), 1.0);
        grundAktiv = altAktiv; grundZeit = altZeit;
        D3D11_TEXTURE2D_DESC sd = d; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D* lesen = nullptr;
        ok = SUCCEEDED(grafik.geraet->CreateTexture2D(&sd, nullptr, &lesen));
        if (ok) {
            grafik.ctx->CopyResource(lesen, aus);
            D3D11_MAPPED_SUBRESOURCE m;
            ok = SUCCEEDED(grafik.ctx->Map(lesen, 0, D3D11_MAP_READ, 0, &m));
            if (ok) {
                std::vector<uint8_t> px(size_t(w) * h * 4);
                for (int y = 0; y < h; y++) memcpy(&px[size_t(y) * w * 4], (uint8_t*)m.pData + size_t(y) * m.RowPitch, size_t(w) * 4);
                grafik.ctx->Unmap(lesen, 0);
                for (size_t i = 3; i < px.size(); i += 4) px[i] = 255;
                IWICImagingFactory* wic = nullptr;
                ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
                IWICStream* st = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* fr = nullptr;
                if (ok) ok = SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(datei.c_str(), GENERIC_WRITE));
                if (ok) ok = SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache));
                if (ok) ok = SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h));
                WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
                if (ok) ok = SUCCEEDED(fr->SetPixelFormat(&fmt)) && IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA);
                if (ok) ok = SUCCEEDED(fr->WritePixels(h, w * 4, (UINT)px.size(), px.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
                if (fr) fr->Release(); if (enc) enc->Release(); if (st) st->Release(); if (wic) wic->Release();
            }
            lesen->Release();
        }
    }
    ausRTV->Release(); aus->Release();
    return ok;
}
