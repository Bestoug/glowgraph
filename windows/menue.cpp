// Glowgraph für Windows – Menü-Panel im Infobereich (Direct2D + DirectWrite).
// Dunkel und warm wie die Laterne, symmetrisch; zwei Reiter (Allgemein, Aussehen) bei fester Höhe.
// Bedeutung nie nur über Farbe: Schalter mit „Ein“/„Aus“, Farbvorgaben mit Namen, Abgleich-Punkt mit Form und Wort.
#include "menue.h"
#include "laterne.h"
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <windowsx.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>

namespace {
HWND panel = nullptr;
ULONGLONG geschlossenUm = 0;
bool dialogOffen = false;
ID2D1Factory* d2d = nullptr;
IDWriteFactory* dw = nullptr;
ID2D1HwndRenderTarget* fensterZiel = nullptr;
ID2D1RenderTarget* ziel = nullptr;   // gerade benutztes Ziel (Fenster oder Prüfbild)
IDWriteTextFormat *fTitel = nullptr, *fText = nullptr, *fRechts = nullptr, *fKlein = nullptr, *fMitte = nullptr, *fIcon = nullptr, *fUmbruch = nullptr, *fKleinRechts = nullptr;
std::function<MenueDaten()> holen;
std::function<void(int, int)> ausfuehren;
MenueDaten daten;
int hover = -1, reiter = 0;
bool vaultOffen = false;
const float BREITE = 352, HOEHE = 660, FUSS = 46;

D2D1_COLOR_F farbe(unsigned rgb, float a = 1) { return D2D1::ColorF(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a); }
D2D1_COLOR_F farbeF(F3 c, float a = 1) { return D2D1::ColorF(c.x / 255.f, c.y / 255.f, c.z / 255.f, a); }
const unsigned GRUND = 0x17110b, LINIE = 0x2e2216, RAND = 0x4a3622, MESSING = 0xbe804a, HELL = 0xefe4d2, MATT = 0xb8a68c, WARM = 0xd9c4a3,
               HOVER = 0x241a11, PUNKT = 0xffd9a0, LEISE = 0x8f7f69, TUERKIS = 0x6ee6cd, BERNSTEIN = 0xf0b040, SCHWEBE = 0x1f170f;

struct Feld { D2D1_RECT_F r; int aktion; int wert; };
std::vector<Feld> felder;
enum { INTERN_REITER = 1000, INTERN_VAULT = 1001, INTERN_INFO = 1002, INTERN_SCHWEBE = 1003 };
size_t schwebeAb = SIZE_MAX;   // Felder ab hier gehören zur aufgeklappten Vault-Liste

template <class T> void frei(T*& p) { if (p) { p->Release(); p = nullptr; } }

IDWriteTextFormat* format(float groesse, DWRITE_FONT_WEIGHT gewicht, DWRITE_TEXT_ALIGNMENT a, bool umbruch = false) {
    IDWriteTextFormat* f = nullptr;
    if (FAILED(dw->CreateTextFormat(L"Segoe UI Variable Text", nullptr, gewicht, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, groesse, L"de-de", &f)))
        dw->CreateTextFormat(L"Segoe UI", nullptr, gewicht, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, groesse, L"de-de", &f);
    if (f) {
        f->SetTextAlignment(a); f->SetParagraphAlignment(umbruch ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        f->SetWordWrapping(umbruch ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return f;
}
bool start() {
    if (d2d) return true;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw))) return false;
    fTitel = format(17, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    fText = format(13, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
    fRechts = format(13, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    fKlein = format(12, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    fKleinRechts = format(12, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    fMitte = format(13, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    fUmbruch = format(12.5f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, true);
    IDWriteTextFormat* fi = nullptr;
    if (SUCCEEDED(dw->CreateTextFormat(L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 15, L"de-de", &fi))) {
        fi->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER); fi->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); fIcon = fi;
    }
    return fTitel && fText && fRechts && fKlein && fMitte && fUmbruch && fKleinRechts;
}

std::wstring tausender(size_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, deutsch() ? L"." : L",");
    return s;
}

ID2D1SolidColorBrush* p = nullptr;
void text(const std::wstring& t, IDWriteTextFormat* f, D2D1_RECT_F r, unsigned c) {
    p->SetColor(farbe(c)); ziel->DrawText(t.c_str(), (UINT32)t.size(), f, r, p, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void icon(wchar_t zeichen, float x, float y, unsigned c) {
    if (!fIcon) return;
    wchar_t s[2] = {zeichen, 0};
    p->SetColor(farbe(c)); ziel->DrawText(s, 1, fIcon, D2D1::RectF(x - 12, y - 12, x + 12, y + 12), p);
}
bool istHover() { return hover == (int)felder.size() - 1; }
void hoverFlaeche(D2D1_RECT_F r) { if (istHover()) { p->SetColor(farbe(HOVER)); ziel->FillRoundedRectangle({r, 6, 6}, p); } }
void schalter(D2D1_RECT_F r, bool an) {
    float sx = r.right - 50, sy = (r.top + r.bottom) / 2;
    text(an ? T(L"Ein", L"On") : T(L"Aus", L"Off"), fRechts, D2D1::RectF(sx - 50, r.top, sx - 8, r.bottom), MATT);
    D2D1_ROUNDED_RECT bahn = {D2D1::RectF(sx, sy - 9, sx + 36, sy + 9), 9, 9};
    if (an) { p->SetColor(farbe(MESSING)); ziel->FillRoundedRectangle(bahn, p); p->SetColor(farbe(GRUND)); ziel->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + 27, sy), 6, 6), p); }
    else { p->SetColor(farbe(0x6b5238)); ziel->DrawRoundedRectangle(bahn, p, 1); p->SetColor(farbe(0x8a7356)); ziel->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + 9, sy), 5, 5), p); }
}
void ueberschrift(float& y, wchar_t sym, const wchar_t* t, const std::wstring& rechts = L"") {
    icon(sym, 30, y + 15, MESSING);
    text(t, fText, D2D1::RectF(48, y, BREITE - 16, y + 30), HELL);
    if (!rechts.empty()) text(rechts, fKleinRechts, D2D1::RectF(BREITE / 2, y, BREITE - 22, y + 30), LEISE);
    y += 32;
}
// Segment-Auswahl (gleich breite Felder)
void segmente(float& y, const std::vector<std::wstring>& namen, int gewaehlt, int aktion, const int* werte = nullptr) {
    float n = (float)namen.size(), zb = (BREITE - 36 - (n - 1) * 6) / n;
    for (size_t i = 0; i < namen.size(); i++) {
        D2D1_RECT_F r = D2D1::RectF(18 + i * (zb + 6), y, 18 + i * (zb + 6) + zb, y + 28);
        felder.push_back({r, aktion, werte ? werte[i] : (int)i});
        bool g = (int)i == gewaehlt;
        if (istHover() && !g) { p->SetColor(farbe(HOVER)); ziel->FillRoundedRectangle({r, 6, 6}, p); }
        p->SetColor(farbe(g ? MESSING : RAND)); ziel->DrawRoundedRectangle({r, 6, 6}, p, g ? 1.2f : 0.75f);
        text(namen[i], n > 4 ? fKlein : fMitte, r, g ? HELL : MATT);
    }
    y += 38;
}
// Farbmuster mit Namen darunter (der Name trägt die Bedeutung, nicht die Farbe allein)
void muster(float& y, const std::vector<Vorgabe>& v, int gewaehlt, int kategorie, bool ordnerMuster) {
    float n = (float)v.size(), zb = (BREITE - 24) / n;
    for (size_t i = 0; i < v.size(); i++) {
        float cx = 12 + zb * (i + 0.5f), cy = y + 17;
        D2D1_RECT_F r = D2D1::RectF(cx - zb / 2 + 2, y, cx + zb / 2 - 2, y + 54);
        felder.push_back({r, MA_STIL, kategorie * 10 + (int)i});
        bool g = (int)i == gewaehlt;
        if (istHover() && !g) { p->SetColor(farbe(HOVER)); ziel->FillRoundedRectangle({r, 6, 6}, p); }
        if (ordnerMuster && i == 0) {   // „Ordner“: vier kleine Punkte aus der Ordner-Palette
            unsigned c[4] = {0xffaa46, 0x6ee6cd, 0x82a0c8, 0xd6a0be};
            for (int q = 0; q < 4; q++) { p->SetColor(farbe(c[q])); ziel->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - 5 + (q % 2) * 10, cy - 5 + (q / 2) * 10), 4.5f, 4.5f), p); }
        } else { p->SetColor(farbeF(v[i].farbe)); ziel->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 11, 11), p); }
        if (g) { p->SetColor(farbe(MESSING)); ziel->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 15, 15), p, 1.4f); }
        else { p->SetColor(farbe(RAND)); ziel->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 11.5f, 11.5f), p, 0.75f); }
        text(deutsch() ? v[i].de : v[i].en, fKlein, D2D1::RectF(r.left - 4, y + 35, r.right + 4, y + 52), g ? HELL : LEISE);
    }
    y += 60;
}
float textBreite(const std::wstring& t, IDWriteTextFormat* f) {
    IDWriteTextLayout* tl = nullptr; float b = 200;
    if (SUCCEEDED(dw->CreateTextLayout(t.c_str(), (UINT32)t.size(), f, 1000, 30, &tl))) { DWRITE_TEXT_METRICS m; tl->GetMetrics(&m); b = m.width; tl->Release(); }
    return b;
}

void zeichnen(bool hinweisZeigen) {
    felder.clear(); schwebeAb = SIZE_MAX;
    ziel->BeginDraw();
    ziel->Clear(farbe(GRUND));
    ziel->CreateSolidColorBrush(farbe(HELL), &p);
    const float W = BREITE;
    // Kopf: kleines leuchtendes Netz, Name, Zahlen, Zustand – alles mittig
    float cx = W / 2;
    D2D1_POINT_2F pt[5] = {{cx - 18, 40}, {cx - 4, 24}, {cx + 12, 32}, {cx + 2, 44}, {cx + 20, 20}};
    p->SetColor(farbe(MESSING, 0.6f));
    int ln[5][2] = {{0, 1}, {1, 2}, {2, 3}, {1, 3}, {2, 4}};
    for (auto& l : ln) ziel->DrawLine(pt[l[0]], pt[l[1]], p, 0.8f);
    float rp[5] = {2, 3, 2.5f, 2, 1.6f};
    for (int i = 0; i < 5; i++) {
        p->SetColor(farbe(PUNKT, 0.18f)); ziel->FillEllipse(D2D1::Ellipse(pt[i], rp[i] * 3, rp[i] * 3), p);
        p->SetColor(farbe(PUNKT)); ziel->FillEllipse(D2D1::Ellipse(pt[i], rp[i], rp[i]), p);
    }
    text(L"Glowgraph", fTitel, D2D1::RectF(0, 54, W, 76), HELL);
    std::wstring unter = daten.vault.empty() ? std::wstring(T(L"Kein Vault gewählt", L"No vault selected"))
        : tausender(daten.notizen) + T(L" Notizen · ", L" notes · ") + tausender(daten.verbindungen) + T(L" Verbindungen", L" links");
    text(unter, fKlein, D2D1::RectF(8, 76, W - 8, 94), MATT);
    // Zustands-Pille: Punkt = Abgleich. Voll = aktuell; Ring = Hinweis oder Problem (das Wort daneben sagt, welches)
    float pb = textBreite(daten.status, fKlein) + 34;
    D2D1_RECT_F pr = D2D1::RectF(cx - pb / 2, 102, cx + pb / 2, 124);
    felder.push_back({pr, INTERN_INFO, 0});
    p->SetColor(farbe(RAND)); ziel->DrawRoundedRectangle({pr, 11, 11}, p, 0.75f);
    D2D1_POINT_2F pp = D2D1::Point2F(pr.left + 13, 113);
    if (!daten.laeuft && daten.sync == 0) { p->SetColor(farbe(MATT)); ziel->FillEllipse(D2D1::Ellipse(pp, 3.5f, 3.5f), p); }
    else if (daten.sync == 0) { p->SetColor(farbe(TUERKIS)); ziel->FillEllipse(D2D1::Ellipse(pp, 3.5f, 3.5f), p); }
    else { p->SetColor(farbe(BERNSTEIN)); ziel->DrawEllipse(D2D1::Ellipse(pp, 4, 4), p, daten.sync == 2 ? 2.0f : 1.3f); }
    text(daten.status, fKlein, D2D1::RectF(pr.left + 18, 102, pr.right - 2, 124), daten.sync ? BERNSTEIN : WARM);
    // Reiter
    float y = 134;
    const wchar_t* rn[2] = {T(L"Allgemein", L"General"), T(L"Aussehen", L"Look")};
    for (int i = 0; i < 2; i++) {
        D2D1_RECT_F r = D2D1::RectF(i == 0 ? 0 : W / 2, y, i == 0 ? W / 2 : W, y + 36);
        felder.push_back({r, INTERN_REITER, i});
        bool g = reiter == i;
        if (istHover() && !g) { p->SetColor(farbe(HOVER)); ziel->FillRectangle(r, p); }
        text(rn[i], fMitte, r, g ? HELL : MATT);
        if (g) { p->SetColor(farbe(MESSING)); ziel->FillRoundedRectangle({D2D1::RectF(r.left + W / 4 - 26, r.bottom - 2.5f, r.left + W / 4 + 26, r.bottom), 1.2f, 1.2f}, p); }
    }
    y += 36;
    p->SetColor(farbe(LINIE)); ziel->DrawLine(D2D1::Point2F(0, y), D2D1::Point2F(W, y), p, 1);
    y += 8;
    D2D1_RECT_F vaultZeile = {};
    if (reiter == 0) {
        vaultZeile = D2D1::RectF(8, y, W - 8, y + 42);
        felder.push_back({vaultZeile, INTERN_VAULT, 0}); hoverFlaeche(vaultZeile);
        icon(0xE8B7, 30, y + 21, MESSING);
        text(L"Vault", fText, D2D1::RectF(48, y, W - 120, y + 42), HELL);
        text(daten.vault.empty() ? std::wstring(T(L"wählen", L"choose")) : daten.vault, fRechts, D2D1::RectF(W - 220, y, W - 42, y + 42), MATT);
        icon(vaultOffen ? 0xE70E : 0xE70D, W - 28, y + 21, MATT);
        y += 42;
        D2D1_RECT_F ra = D2D1::RectF(8, y, W - 8, y + 42);
        felder.push_back({ra, MA_AUTOSTART, 0}); hoverFlaeche(ra);
        icon(0xE7E8, 30, y + 21, MESSING);
        text(T(L"Beim Anmelden starten", L"Open at login"), fText, D2D1::RectF(48, y, W - 120, y + 42), HELL);
        schalter(ra, daten.autostart);
        y += 42;
        D2D1_RECT_F rs = D2D1::RectF(8, y, W - 8, y + 42);
        felder.push_back({rs, MA_SPERRBILD, 0}); hoverFlaeche(rs);
        icon(0xE72E, 30, y + 21, MESSING);
        text(T(L"Auch als Sperrbildschirm", L"Also as lock screen"), fText, D2D1::RectF(48, y, W - 120, y + 42), HELL);
        schalter(rs, daten.sperrbild);
        y += 54;
        ueberschrift(y, 0xE708, T(L"Bildschirmschoner", L"Screen saver"), T(L"startet nach", L"starts after"));
        std::vector<std::wstring> st = {T(L"Aus", L"Off"), L"2 min", L"5 min", L"10 min", L"15 min", L"30 min"};
        const int stufen[6] = {0, 2, 5, 10, 15, 30}; int g = -1;
        for (int i = 0; i < 6; i++) if (stufen[i] == daten.schoner) g = i;
        segmente(y, st, g, MA_SCHONER, stufen);
        y += 12;
        ueberschrift(y, 0xE916, T(L"Bewegung", L"Motion"));
        std::vector<std::wstring> tn; for (auto& t : tempoVorgaben()) tn.push_back(deutsch() ? t.de : t.en);
        segmente(y, tn, daten.tempo, MA_TEMPO);
        y += 12;
        wchar_t gem[48] = L"";
        if (daten.laeuft && daten.fpsIst > 0.5) swprintf(gem, 48, T(L"gemessen %d", L"measured %d"), (int)std::lround(daten.fpsIst));
        ueberschrift(y, 0xE9D9, T(L"Bilder pro Sekunde", L"Frames per second"), gem);
        const int raten[4] = {15, 30, 60, 120}; int gr = -1;
        for (int i = 0; i < 4; i++) if (raten[i] == daten.fps) gr = i;
        segmente(y, {L"15", L"30", L"60", L"120"}, gr, MA_FPS, raten);
    } else {
        ueberschrift(y, 0xE771, T(L"Hintergrund", L"Background"));
        muster(y, grundVorgaben(), daten.grund, 0, false);
        ueberschrift(y, 0xE91F, T(L"Notizen", L"Notes"));
        muster(y, punktVorgaben(), daten.punkte, 1, true);
        ueberschrift(y, 0xEA3A, T(L"Lose Notizen", L"Loose notes"));
        muster(y, ringVorgaben(), daten.ringFarbe, 2, false);
        ueberschrift(y, 0xE790, T(L"Form", L"Shape"));
        auto formZeile = [&](int wert, const wchar_t* name, bool an) {
            D2D1_RECT_F r = D2D1::RectF(8, y, W - 8, y + 36);
            felder.push_back({r, MA_FORM, wert}); hoverFlaeche(r);
            text(name, fText, D2D1::RectF(48, y, W - 120, y + 36), WARM);
            schalter(r, an); y += 36;
        };
        formZeile(0, T(L"Ruhiger Umriss", L"Calm outline"), daten.umriss);
        formZeile(1, T(L"Dichte ausgleichen", L"Balance density"), daten.dichte);
        formZeile(2, T(L"Lose Notizen als Ring", L"Loose notes as ring"), daten.ring);
    }
    // Fuß: drei gleich breite Knöpfe, immer an derselben Stelle
    y = HOEHE - FUSS;
    p->SetColor(farbe(LINIE)); ziel->DrawLine(D2D1::Point2F(0, y), D2D1::Point2F(W, y), p, 1);
    struct K { int a; wchar_t s; const wchar_t* t; } k[3] = {{MA_SCHONER_JETZT, 0xE768, T(L"Schoner", L"Saver")}, {MA_STANDBILD, 0xE72C, T(L"Standbild", L"Still")}, {MA_ENDE, 0xE711, T(L"Beenden", L"Quit")}};
    float kb = W / 3;
    for (int i = 0; i < 3; i++) {
        D2D1_RECT_F r = D2D1::RectF(i * kb, y, (i + 1) * kb, HOEHE);
        felder.push_back({r, k[i].a, 0});
        if (istHover()) { p->SetColor(farbe(HOVER)); ziel->FillRectangle(D2D1::RectF(r.left + 1, r.top + 1, r.right - 1, r.bottom), p); }
        if (i) { p->SetColor(farbe(LINIE)); ziel->DrawLine(D2D1::Point2F(r.left, y), D2D1::Point2F(r.left, HOEHE), p, 1); }
        icon(k[i].s, r.left + kb / 2 - 32, (y + HOEHE) / 2, WARM);
        text(k[i].t, fMitte, D2D1::RectF(r.left + 14, y, r.right, HOEHE), WARM);
    }
    // Schwebende Vault-Liste: liegt über dem Inhalt, das Panel bleibt still
    if (reiter == 0 && vaultOffen) {
        schwebeAb = felder.size();
        size_t n = std::min<size_t>(daten.vaults.size(), 9);
        float oben = vaultZeile.bottom + 2, unten = oben + 8 + 34 * (n + 1);
        D2D1_RECT_F kasten = D2D1::RectF(24, oben, W - 12, unten);
        felder.push_back({kasten, INTERN_SCHWEBE, 0});
        p->SetColor(farbe(0x000000, 0.35f)); ziel->FillRoundedRectangle({D2D1::RectF(kasten.left + 2, kasten.top + 4, kasten.right + 2, kasten.bottom + 6), 10, 10}, p);
        p->SetColor(farbe(SCHWEBE)); ziel->FillRoundedRectangle({kasten, 10, 10}, p);
        p->SetColor(farbe(RAND)); ziel->DrawRoundedRectangle({kasten, 10, 10}, p, 1);
        float yy = oben + 4;
        for (size_t i = 0; i < n; i++) {
            D2D1_RECT_F r = D2D1::RectF(28, yy, W - 16, yy + 34);
            felder.push_back({r, MA_VAULT_WAHL, (int)i}); hoverFlaeche(r);
            bool g = (int)i == daten.vaultAktiv;
            if (g) icon(0xE73E, 46, yy + 17, MESSING);
            text(daten.vaults[i], fText, D2D1::RectF(64, yy, W - 24, yy + 34), g ? HELL : WARM);
            yy += 34;
        }
        D2D1_RECT_F r = D2D1::RectF(28, yy, W - 16, yy + 34);
        felder.push_back({r, MA_ORDNER, 0}); hoverFlaeche(r);
        if (n) { p->SetColor(farbe(LINIE)); ziel->DrawLine(D2D1::Point2F(40, yy), D2D1::Point2F(W - 28, yy), p, 1); }
        icon(0xE8DA, 46, yy + 17, MATT);
        text(T(L"Anderen Ordner wählen", L"Choose another folder"), fText, D2D1::RectF(64, yy, W - 24, yy + 34), MATT);
    }
    // Hinweis zum Abgleich beim Darüberfahren (nur wenn es etwas zu sagen gibt)
    if (hinweisZeigen && !daten.syncDetail.empty()) {
        IDWriteTextLayout* tl = nullptr; float th = 40;
        if (SUCCEEDED(dw->CreateTextLayout(daten.syncDetail.c_str(), (UINT32)daten.syncDetail.size(), fUmbruch, W - 72, 200, &tl))) { DWRITE_TEXT_METRICS m; tl->GetMetrics(&m); th = m.height; }
        D2D1_RECT_F kasten = D2D1::RectF(24, 130, W - 24, 130 + th + 22);
        p->SetColor(farbe(0x000000, 0.35f)); ziel->FillRoundedRectangle({D2D1::RectF(kasten.left + 2, kasten.top + 4, kasten.right + 2, kasten.bottom + 6), 10, 10}, p);
        p->SetColor(farbe(SCHWEBE)); ziel->FillRoundedRectangle({kasten, 10, 10}, p);
        p->SetColor(farbe(BERNSTEIN, 0.6f)); ziel->DrawRoundedRectangle({kasten, 10, 10}, p, 1);
        if (tl) { p->SetColor(farbe(HELL)); ziel->DrawTextLayout(D2D1::Point2F(kasten.left + 12, kasten.top + 11), tl, p); tl->Release(); }
    }
    frei(p);
    HRESULT hr = ziel->EndDraw();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET && ziel == fensterZiel) { frei(fensterZiel); ziel = nullptr; }
}

void zielAnlegen(HWND h) {
    if (fensterZiel) { ziel = fensterZiel; return; }
    RECT rc; GetClientRect(h, &rc);
    float dpi = (float)GetDpiForWindow(h);
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), dpi, dpi);
    d2d->CreateHwndRenderTarget(rp, D2D1::HwndRenderTargetProperties(h, D2D1::SizeU(rc.right, rc.bottom)), &fensterZiel);
    if (fensterZiel) fensterZiel->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    ziel = fensterZiel;
}

// oberstes Feld zuerst: die schwebende Liste liegt über allem anderen
int feldBei(LPARAM l) {
    float s = GetDpiForWindow(panel) / 96.f;
    float x = GET_X_LPARAM(l) / s, y = GET_Y_LPARAM(l) / s;
    for (int i = (int)felder.size() - 1; i >= 0; i--) { auto& r = felder[i].r; if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i; }
    return -1;
}
void neu(HWND h) { hover = -1; InvalidateRect(h, nullptr, FALSE); }
bool hinweisAn() { return hover >= 0 && hover < (int)felder.size() && felder[hover].aktion == INTERN_INFO; }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h, &ps); zielAnlegen(h);
        if (ziel) { daten = holen(); zeichnen(hinweisAn()); }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        int f = feldBei(l);
        if (f != hover) { hover = f; InvalidateRect(h, nullptr, FALSE); }
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE: hover = -1; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_SETCURSOR: {
        if (hover >= 0 && hover < (int)felder.size()) { int a = felder[hover].aktion; if (a != INTERN_INFO && a != INTERN_SCHWEBE) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; } }
        break;
    }
    case WM_LBUTTONUP: {
        int f = feldBei(l);
        if (vaultOffen && (f < 0 || (size_t)f < schwebeAb)) { vaultOffen = false; neu(h); return 0; }   // Klick neben die Liste schließt sie nur
        if (f < 0 || f >= (int)felder.size()) return 0;
        Feld fe = felder[f];
        if (fe.aktion == INTERN_INFO || fe.aktion == INTERN_SCHWEBE) return 0;
        if (fe.aktion == INTERN_REITER) { reiter = fe.wert; vaultOffen = false; neu(h); return 0; }
        if (fe.aktion == INTERN_VAULT) { vaultOffen = !vaultOffen; neu(h); return 0; }
        if (fe.aktion == MA_ORDNER) {   // Ordner-Dialog gehört dem Panel, das Panel bleibt offen
            dialogOffen = true; ausfuehren(MA_ORDNER, 0); dialogOffen = false;
            if (IsWindow(h)) { vaultOffen = false; SetForegroundWindow(h); neu(h); }
            return 0;
        }
        if (fe.aktion == MA_SCHONER_JETZT || fe.aktion == MA_ENDE || fe.aktion == MA_PROTOKOLL) { DestroyWindow(h); ausfuehren(fe.aktion, fe.wert); return 0; }
        ausfuehren(fe.aktion, fe.wert);
        if (fe.aktion == MA_VAULT_WAHL) vaultOffen = false;
        neu(h);
        return 0;
    }
    case WM_RBUTTONUP: { int f = feldBei(l); if (f < 0 || felder[f].aktion == INTERN_INFO) { DestroyWindow(h); ausfuehren(MA_PROTOKOLL, 0); } return 0; }   // Rechtsklick auf den Kopf: Protokoll
    case WM_KEYDOWN: if (w == VK_ESCAPE) { if (vaultOffen) { vaultOffen = false; neu(h); } else DestroyWindow(h); } return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !dialogOffen) DestroyWindow(h); return 0;
    case WM_TIMER: InvalidateRect(h, nullptr, FALSE); return 0;   // Zustand jede Sekunde neu
    case WM_SIZE: if (fensterZiel) fensterZiel->Resize(D2D1::SizeU(LOWORD(l), HIWORD(l))); InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_DESTROY: KillTimer(h, 1); frei(fensterZiel); ziel = nullptr; panel = nullptr; hover = -1; vaultOffen = false; geschlossenUm = GetTickCount64(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
} // namespace

bool menuePanelOffen() { return panel != nullptr; }
void menuePanelSchliessen() { if (panel) DestroyWindow(panel); }
HWND menuePanelFenster() { return panel; }

void menuePanelOeffnen(HINSTANCE inst, std::function<MenueDaten()> h, std::function<void(int, int)> a) {
    if (panel) { DestroyWindow(panel); return; }            // zweiter Klick schließt
    if (GetTickCount64() - geschlossenUm < 300) return;      // der Klick aufs Symbol hat es eben geschlossen
    if (!start()) return;
    holen = h; ausfuehren = a;
    static bool klasse = false;
    if (!klasse) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"GlowgraphMenue"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.style = CS_DROPSHADOW; RegisterClassW(&wc); klasse = true;
    }
    POINT maus; GetCursorPos(&maus);
    HMONITOR mon = MonitorFromPoint(maus, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(mon, &mi);
    UINT dpi = 96, dy = 96; GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dpi, &dy);
    int w = MulDiv((int)BREITE, dpi, 96), hh = MulDiv((int)HOEHE, dpi, 96), abstand = MulDiv(12, dpi, 96);
    int x = std::min<int>(maus.x - w / 2, mi.rcWork.right - w - abstand); x = std::max<int>(x, mi.rcWork.left + abstand);
    int y = mi.rcWork.bottom - hh - abstand;
    if (maus.y < mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top) / 2) y = mi.rcWork.top + abstand;   // Taskleiste oben
    panel = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"GlowgraphMenue", L"Glowgraph", WS_POPUP, x, y, w, hh, nullptr, nullptr, inst, nullptr);
    if (!panel) return;
    BOOL dunkel = TRUE; DwmSetWindowAttribute(panel, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dunkel, sizeof dunkel);
    int ecken = 2 /* DWMWCP_ROUND */; DwmSetWindowAttribute(panel, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &ecken, sizeof ecken);
    COLORREF rand = RGB(0x3a, 0x2a, 0x1a); DwmSetWindowAttribute(panel, 34 /* DWMWA_BORDER_COLOR */, &rand, sizeof rand);
    ShowWindow(panel, SW_SHOW);
    SetForegroundWindow(panel);
    SetTimer(panel, 1, 1000, nullptr);
}

// Prüfbild: dasselbe Panel ohne Fenster über WIC in eine PNG-Datei (doppelte Auflösung)
bool menueBildSpeichern(const std::wstring& datei, const MenueDaten& d, int rt, bool vo, bool hinweis) {
    if (!start()) return false;
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    const UINT bw = UINT(BREITE * 2), bh = UINT(HOEHE * 2);
    IWICBitmap* bmp = nullptr; bool ok = false;
    if (SUCCEEDED(wic->CreateBitmap(bw, bh, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp))) {
        ID2D1RenderTarget* rt2 = nullptr;
        D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 192, 192);
        if (SUCCEEDED(d2d->CreateWicBitmapRenderTarget(bmp, rp, &rt2))) {
            MenueDaten alt = daten; int altR = reiter; bool altV = vaultOffen; ID2D1RenderTarget* altZ = ziel; int altH = hover;
            daten = d; reiter = rt; vaultOffen = vo; ziel = rt2; hover = -1;
            zeichnen(hinweis);
            daten = alt; reiter = altR; vaultOffen = altV; ziel = altZ; hover = altH;
            rt2->Release();
            IWICStream* st = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* fr = nullptr;
            if (SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(datei.c_str(), GENERIC_WRITE)) &&
                SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) &&
                SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->WriteSource(bmp, nullptr)) &&
                SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit())) ok = true;
            if (fr) fr->Release();
            if (enc) enc->Release();
            if (st) st->Release();
        }
        bmp->Release();
    }
    wic->Release();
    return ok;
}
