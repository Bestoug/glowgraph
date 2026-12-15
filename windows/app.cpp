// Glowgraph für Windows: zeigt das Netz eines Obsidian-Vaults live als Schreibtisch (hinter den Symbolen),
// als Windows-Bildschirmschoner (.scr) und als Standbild auf dem Sperrbildschirm. Liest nur den gewählten Ordner, kein Netz.
// Übertragen aus der Mac-Fassung (Bestoug/glowgraph 0.9.2, Quellen/App/main.swift).
#include "gg.h"
#include "laterne.h"
#include "menue.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <psapi.h>
#include <shellscalingapi.h>
#include <roapi.h>
#include <winstring.h>
#include <inspectable.h>
#include <asyncinfo.h>
#include <thread>
#include <atomic>
#include <algorithm>
#include <memory>
#include <cstdio>

#define GG_VERSION L"0.2.3"
static const UINT WM_GG_QUELLE = WM_APP + 1, WM_GG_TRAY = WM_APP + 2, WM_GG_STANDBILD = WM_APP + 3;
static const UINT_PTR T_PROBE = 7, T_VAULT = 1, T_SICHT = 2, T_ANZEIGE = 3, T_STANDBILD = 4, T_STATISTIK = 5, T_RAND = 6;
static UINT WM_TASKBARCREATED = 0;

// ---------- Hilfen ----------
std::wstring utf8zuW(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
std::string wZuUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
std::wstring kleinschreibung(const std::wstring& s) {
    if (s.empty()) return s;
    std::wstring o(s.size() + 8, L'\0');
    int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, s.c_str(), (int)s.size(), &o[0], (int)o.size(), nullptr, nullptr, 0);
    if (n <= 0) return s;
    o.resize(n); return o;
}
bool deutsch() { static bool d = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_GERMAN; return d; }

static std::wstring bekannterOrdner(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) r = p;
    CoTaskMemFree(p); return r;
}
std::wstring datenOrdner() {
    static std::wstring o = [] { std::wstring d = bekannterOrdner(FOLDERID_RoamingAppData) + L"\\Glowgraph"; CreateDirectoryW(d.c_str(), nullptr); return d; }();
    return o;
}
static std::wstring exePfad() { wchar_t b[MAX_PATH * 2]; GetModuleFileNameW(nullptr, b, MAX_PATH * 2); return b; }
static std::wstring nameVon(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? p : p.substr(i + 1); }

// Kleines Protokoll für die Fehlersuche (rollt bei 200 KB), nur Zeitpunkte und Zahlen, keine Notiznamen
static std::mutex protokollSperre;
void protokoll(const std::wstring& s) {
    std::lock_guard<std::mutex> g(protokollSperre);
    std::wstring datei = datenOrdner() + L"\\protokoll.txt";
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(datei.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow > 200000) {
        std::wstring alt = datenOrdner() + L"\\protokoll-alt.txt";
        MoveFileExW(datei.c_str(), alt.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    SYSTEMTIME t; GetLocalTime(&t);
    char z[40]; snprintf(z, sizeof z, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::string zeile = std::string(z) + wZuUtf8(s) + "\r\n";
    HANDLE h = CreateFileW(datei.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, zeile.data(), (DWORD)zeile.size(), &w, nullptr); CloseHandle(h);
}

// ---------- Einstellungen (ini im Datenordner) ----------
static std::wstring einstDatei() { return datenOrdner() + L"\\einstellungen.ini"; }
static std::wstring einstLesen(const wchar_t* k, const wchar_t* vor = L"") {
    wchar_t b[4096]; GetPrivateProfileStringW(L"glowgraph", k, vor, b, 4096, einstDatei().c_str()); return b;
}
static void einstSchreiben(const wchar_t* k, const std::wstring& v) { WritePrivateProfileStringW(L"glowgraph", k, v.c_str(), einstDatei().c_str()); }

// ---------- Registry ----------
static std::wstring regLesen(HKEY wurzel, const wchar_t* schluessel, const wchar_t* wert) {
    wchar_t b[2048]; DWORD n = sizeof b;
    if (RegGetValueW(wurzel, schluessel, wert, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, b, &n) != ERROR_SUCCESS) return L"";
    return b;
}
static bool regSchreiben(HKEY wurzel, const wchar_t* schluessel, const wchar_t* wert, const std::wstring& v) {
    HKEY k; if (RegCreateKeyExW(wurzel, schluessel, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, wert, 0, REG_SZ, (const BYTE*)v.c_str(), DWORD((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k); return r == ERROR_SUCCESS;
}
static void regLoeschen(HKEY wurzel, const wchar_t* schluessel, const wchar_t* wert) {
    HKEY k; if (RegOpenKeyExW(wurzel, schluessel, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, wert); RegCloseKey(k); }
}
static const wchar_t* RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* DESKTOP = L"Control Panel\\Desktop";

// ---------- Sperrbildschirm über WinRT (Windows.System.UserProfile.LockScreen) ----------
// Schnittstellen von Hand (IIDs und Reihenfolge laut windows-rs, geprüft 15.12.2026); am PC getestet: SetImageFileAsync geht
// aus einem normalen Programm, TrySetLockScreenImageAsync nicht.
struct ILockScreenStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_OriginalImageFile(IInspectable** v) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetImageStream(IInspectable** v) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetImageFileAsync(IInspectable* datei, IInspectable** op) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetImageStreamAsync(IInspectable* s, IInspectable** op) = 0;
};
struct IStorageFileStatics : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetFileFromPathAsync(HSTRING pfad, IInspectable** op) = 0;
};
struct IUriRuntimeClass : IInspectable { virtual HRESULT STDMETHODCALLTYPE get_AbsoluteUri(HSTRING* v) = 0; };
static const GUID IID_LockScreenStatics = {0x3ee9d3ad, 0xb607, 0x40ae, {0xb4, 0x26, 0x76, 0x31, 0xd9, 0x82, 0x12, 0x69}};
static const GUID IID_StorageFileStatics = {0x5984c710, 0xdaf2, 0x43c8, {0x8b, 0xb4, 0xa4, 0xd3, 0xea, 0xcf, 0xd0, 0x3f}};
static const GUID IID_UriRuntimeClass = {0x9e365e57, 0x48b2, 0x4160, {0x95, 0x6f, 0xc7, 0x38, 0x51, 0x20, 0xbb, 0xfc}};
static const GUID IID_AsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

static bool warten(IInspectable* op, std::wstring& fehler) {
    IAsyncInfo* info = nullptr;
    if (FAILED(op->QueryInterface(IID_AsyncInfo, (void**)&info))) { fehler = L"IAsyncInfo fehlt"; return false; }
    AsyncStatus st = AsyncStatus::Started;
    for (int i = 0; i < 300; i++) { info->get_Status(&st); if (st != AsyncStatus::Started) break; Sleep(50); }
    bool ok = st == AsyncStatus::Completed;
    if (!ok) { HRESULT e = 0; info->get_ErrorCode(&e); fehler = L"Status " + std::to_wstring((int)st) + L", Fehler " + std::to_wstring((long)e); }
    info->Release();
    return ok;
}
static HSTRING hs(const std::wstring& s) { HSTRING h = nullptr; WindowsCreateString(s.c_str(), (UINT32)s.size(), &h); return h; }

// läuft in einem eigenen Faden (MTA); gibt den bisherigen Bildpfad zurück
static bool sperrbildSetzen(const std::wstring& datei, std::wstring& vorher, std::wstring& fehler) {
    ILockScreenStatics* ls = nullptr; IStorageFileStatics* sf = nullptr;
    HSTRING c1 = hs(L"Windows.System.UserProfile.LockScreen"), c2 = hs(L"Windows.Storage.StorageFile");
    HRESULT hr = RoGetActivationFactory(c1, IID_LockScreenStatics, (void**)&ls);
    if (SUCCEEDED(hr)) hr = RoGetActivationFactory(c2, IID_StorageFileStatics, (void**)&sf);
    WindowsDeleteString(c1); WindowsDeleteString(c2);
    if (FAILED(hr)) { fehler = L"Fabrik " + std::to_wstring((long)hr); if (ls) ls->Release(); return false; }
    IInspectable* uri = nullptr;
    if (SUCCEEDED(ls->get_OriginalImageFile(&uri)) && uri) {
        IUriRuntimeClass* u = nullptr;
        if (SUCCEEDED(uri->QueryInterface(IID_UriRuntimeClass, (void**)&u))) {
            HSTRING a = nullptr; if (SUCCEEDED(u->get_AbsoluteUri(&a))) {
                UINT32 n; const wchar_t* p = WindowsGetStringRawBuffer(a, &n);
                wchar_t pfad[MAX_PATH * 2]; DWORD pn = MAX_PATH * 2;
                if (SUCCEEDED(PathCreateFromUrlW(std::wstring(p, n).c_str(), pfad, &pn, 0))) vorher = pfad;
                WindowsDeleteString(a);
            }
            u->Release();
        }
        uri->Release();
    }
    bool ok = false;
    HSTRING hp = hs(datei); IInspectable* op = nullptr;
    if (SUCCEEDED(sf->GetFileFromPathAsync(hp, &op)) && op && warten(op, fehler)) {
        // IAsyncOperation<StorageFile>::GetResults ist der 9. Eintrag der Tabelle (nach IInspectable, put_Completed, get_Completed)
        typedef HRESULT(STDMETHODCALLTYPE * Ergebnis)(IInspectable*, IInspectable**);
        IInspectable* f = nullptr;
        if (SUCCEEDED(((Ergebnis)(*(void***)op)[8])(op, &f)) && f) {
            IInspectable* akt = nullptr;
            if (SUCCEEDED(ls->SetImageFileAsync(f, &akt)) && akt) { ok = warten(akt, fehler); akt->Release(); }
            else if (fehler.empty()) fehler = L"SetImageFileAsync";
            f->Release();
        } else if (fehler.empty()) fehler = L"GetResults";
    } else if (fehler.empty()) fehler = L"GetFileFromPathAsync";
    if (op) op->Release();
    WindowsDeleteString(hp); sf->Release(); ls->Release();
    return ok;
}

// ---------- Schreibtisch: Fenster hinter den Symbolen ----------
struct Schreibtisch {
    HWND progman = nullptr, workerW = nullptr, defView = nullptr;
    bool neuesModell = false;   // 24H2+: Progman mit WS_EX_NOREDIRECTIONBITMAP, eigenes WS_EX_LAYERED-Kind unter DefView
    bool finden() {
        progman = FindWindowW(L"Progman", nullptr);
        if (!progman) return false;
        neuesModell = (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0;
        DWORD_PTR r; SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &r);   // „Schreibtisch anheben“: WorkerW entsteht
        workerW = nullptr; defView = nullptr;
        EnumWindows([](HWND top, LPARAM l) -> BOOL {
            auto* s = (Schreibtisch*)l;
            HWND p = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr);
            if (p) { s->defView = p; s->workerW = FindWindowExW(nullptr, top, L"WorkerW", nullptr); }
            return TRUE; }, (LPARAM)this);
        if (neuesModell) workerW = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
        return neuesModell ? (defView != nullptr) : (workerW != nullptr);
    }
    // Fenster einhängen und auf den Bildschirmbereich (Bildschirmkoordinaten) legen
    int art = 1;
    bool einhaengen(HWND h, const RECT& r) {
        if (neuesModell && (art == 3 || art == 4) && workerW) {   // Probe: als Kind des WorkerW (innerhalb von Progman)
            SetWindowLongPtrW(h, GWL_STYLE, WS_CHILD | WS_VISIBLE);
            if (!SetParent(h, workerW)) return false;
            POINT p = {r.left, r.top}; MapWindowPoints(nullptr, workerW, &p, 1);
            SetWindowPos(h, HWND_TOP, p.x, p.y, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            return true;
        }
        HWND eltern = neuesModell ? progman : workerW;
        SetWindowLongPtrW(h, GWL_STYLE, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS);
        if (neuesModell) {
            SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);
        }
        if (!SetParent(h, eltern)) return false;
        POINT p = {r.left, r.top}; MapWindowPoints(nullptr, eltern, &p, 1);
        HWND danach = neuesModell ? defView : HWND_TOP;   // unter die Symbole, über das Windows-Hintergrundbild
        SetWindowPos(h, danach, p.x, p.y, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (neuesModell && workerW) {
            HWND letztes = GetWindow(defView, GW_HWNDLAST);
            if (letztes != workerW) SetWindowPos(workerW, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return true;
    }
};

// ---------- Bildschirme ----------
struct Bildschirm {
    HMONITOR mon = nullptr;
    RECT rahmen{}, arbeit{};
    double dpr = 1;
    HWND fenster = nullptr;
    std::unique_ptr<Ziel> ziel;
    std::unique_ptr<Laterne> laterne;
    bool verdeckt = false, angezeigt = false;
};

static std::vector<std::unique_ptr<Bildschirm>> schirme;
static Schreibtisch tisch;
static Quelle quelle;
static HWND haupt = nullptr;
static HINSTANCE inst;
static NOTIFYICONDATAW tray = {};
static HANDLE takt = nullptr;
static int taktMs = -1;
static bool musterModus = false; static ULONGLONG musterAb = 0;   // /muster: Prüfbilder von Menü und Ringfarben schreiben
static bool gesperrt = false, anzeigeAus = false, vollbild = false, schonerModus = false;
static std::wstring signatur;
static std::string standbildSha;
static ULONGLONG letztesStandbild = 0;
static std::atomic<bool> standbildLaeuft{false};
// Statistik
static long long bilderSek = 0; static double fpsJetzt = 0; static ULONGLONG fpsZeit = 0;
static long long bilder = 0; static double renderZeit = 0; static ULONGLONG statStart = 0; static ULARGE_INTEGER cpuVorher{};

static double dprVon(HMONITOR m) { UINT x = 96, y = 96; GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &x, &y); return x / 96.0; }

static std::wstring bildschirmSignatur() {
    std::wstring s;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL {
        MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(m, &mi);
        auto* s = (std::wstring*)l; wchar_t b[96];
        swprintf(b, 96, L"%ld,%ld,%ld,%ld@%.2f|", mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom, dprVon(m));
        *s += b; return TRUE; }, (LPARAM)&s);
    return s;
}

// Fensterbaum des Schreibtischs ins Protokoll (Klassen, Lage, Reihenfolge – keine Titel)
static std::wstring fensterText(HWND h) {
    wchar_t k[64] = L""; GetClassNameW(h, k, 64);
    RECT r{}; GetWindowRect(h, &r);
    wchar_t b[256];
    swprintf(b, 256, L"%ls #%llx sichtbar=%d %ld,%ld-%ld,%ld ex=%llx", k, (unsigned long long)(uintptr_t)h, IsWindowVisible(h) ? 1 : 0,
             r.left, r.top, r.right, r.bottom, (unsigned long long)GetWindowLongPtrW(h, GWL_EXSTYLE));
    return b;
}
static void baumProtokollieren() {
    if (!tisch.progman) return;
    protokoll(L"Baum: Progman " + fensterText(tisch.progman));
    int i = 0;
    for (HWND c = GetWindow(GetWindow(tisch.progman, GW_CHILD), GW_HWNDFIRST); c; c = GetWindow(c, GW_HWNDNEXT)) {
        protokoll(L"Baum:  Kind " + std::to_wstring(i++) + L": " + fensterText(c));
        int j = 0; for (HWND e = GetWindow(c, GW_CHILD); e && j < 6; e = GetWindow(e, GW_HWNDNEXT)) protokoll(L"Baum:    Enkel " + std::to_wstring(j++) + L": " + fensterText(e));
    }
    return;
    for (HWND w = FindWindowExW(nullptr, nullptr, L"WorkerW", nullptr); w; w = FindWindowExW(nullptr, w, L"WorkerW", nullptr)) {
        protokoll(L"Baum: oben " + fensterText(w));
        int j = 0; for (HWND c = GetWindow(w, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) protokoll(L"Baum:   Kind " + std::to_wstring(j++) + L": " + fensterText(c));
    }
}

static void raenderAktualisieren() {
    for (auto& s : schirme) {
        MONITORINFO mi = {sizeof mi};
        if (!GetMonitorInfoW(s->mon, &mi)) continue;
        s->arbeit = mi.rcWork;
        if (s->laterne) {
            s->laterne->randOben = (mi.rcWork.top - mi.rcMonitor.top) / s->dpr; s->laterne->randUnten = (mi.rcMonitor.bottom - mi.rcWork.bottom) / s->dpr;
            s->laterne->randLinks = (mi.rcWork.left - mi.rcMonitor.left) / s->dpr; s->laterne->randRechts = (mi.rcMonitor.right - mi.rcWork.right) / s->dpr;
        }
    }
}

static LRESULT CALLBACK schirmProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}

static HWND helfer = nullptr;
static void abbauen() {
    for (auto& s : schirme) { s->ziel.reset(); if (s->fenster) DestroyWindow(s->fenster); }
    schirme.clear();
    if (helfer) { DestroyWindow(helfer); helfer = nullptr; }
}

// Bildtakt: im Lauf ein einmaliger Wecker je Bild (Zeitplan in 100 ns, ohne Rundung auf ganze ms), sonst alle 500 ms
static double naechstesBild = 0;   // in Sekunden (jetztS)
static void weckerIn(double s) { LARGE_INTEGER f; f.QuadPart = -std::max<LONGLONG>(1, (LONGLONG)(s * 1e7)); SetWaitableTimerEx(takt, &f, 0, nullptr, nullptr, nullptr, 0); }
static void taktSetzen(int ms) {
    if (ms == taktMs) return;
    taktMs = ms;
    if (ms == 0) { naechstesBild = jetztS() + 1.0 / std::max(1, aussehen.fps); weckerIn(1.0 / std::max(1, aussehen.fps)); return; }
    LARGE_INTEGER f; f.QuadPart = -10000LL * ms;
    SetWaitableTimerEx(takt, &f, ms, nullptr, nullptr, nullptr, 0);
}
static void naechstesBildPlanen() {
    double iv = 1.0 / std::max(1, aussehen.fps), jetzt = jetztS();
    naechstesBild += iv;
    if (naechstesBild < jetzt) naechstesBild = jetzt + iv * 0.5;   // zu spät: nicht nachholen, nur neu ansetzen
    weckerIn(naechstesBild - jetzt);
}
static void aussehenLaden() {
    aussehen.grund = _wtoi(einstLesen(L"stil_grund", L"0").c_str()); aussehen.punkte = _wtoi(einstLesen(L"stil_punkte", L"0").c_str());
    aussehen.ring = _wtoi(einstLesen(L"stil_ring", L"0").c_str()); aussehen.tempo = _wtoi(einstLesen(L"bewegung", L"1").c_str());
    int f = _wtoi(einstLesen(L"fps", L"30").c_str()); aussehen.fps = (f == 15 || f == 30 || f == 60 || f == 120) ? f : 30;
}

static void anzeigen(Bildschirm& s) {
    if (s.laterne || !quelle.hatDaten) return;
    s.laterne.reset(new Laterne());
    s.laterne->setze(quelle.szene);
    raenderAktualisieren();
    ShowWindow(s.fenster, SW_SHOWNA);
    s.angezeigt = true;
}

static void aufbauen() {
    abbauen();
    signatur = bildschirmSignatur();
    // gemessen 15.12.2026 auf Windows 26300 (Bildschirmfotos beider Monitore): sichtbar ist nur ein geschichtetes Kind von Progman,
    // das direkt als Kind angelegt wird (Art 5, Blt) oder umgehängt mit Flip-Kette (Art 2). Unsichtbar: umgehängt mit Blt (Art 1),
    // Kind des WorkerW (Art 3).
    tisch.art = _wtoi(einstLesen(L"einhaengen", L"5").c_str());
    // Probe: Datei „einhaengen.txt“ neben dem Programm, eine Zahl je Bildschirm (z. B. „2 3“)
    std::vector<int> artJe;
    { std::wstring d = exePfad(); d = d.substr(0, d.find_last_of(L'\\')) + L"\\einhaengen.txt";
      FILE* f = _wfopen(d.c_str(), L"r"); if (f) { int x; while (fscanf(f, "%d", &x) == 1) artJe.push_back(x); fclose(f); } }
    if (!tisch.finden()) { protokoll(L"Schreibtisch nicht gefunden (Progman/WorkerW)"); }
    else protokoll(std::wstring(L"Schreibtisch: ") + (tisch.neuesModell ? L"neues Modell (Progman, WS_EX_NOREDIRECTIONBITMAP)" : L"altes Modell (WorkerW)") + L", Einhänge-Art " + std::to_wstring(tisch.art));
    // gemessen 15.12.2026 (Windows 26300): Kinder des WorkerW werden nur gezeigt, solange Progman auch ein geschichtetes Kind
    // unter SHELLDLL_DefView hat. Dafür ein winziges Helferfenster (1×1 Punkt, schwarz, hinter den Symbolen).
    if (tisch.neuesModell && tisch.defView && _wtoi(einstLesen(L"helfer", L"0").c_str()) == 1) {
        helfer = CreateWindowExW(WS_EX_LAYERED, L"GlowgraphSchirm", L"Glowgraph", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1, tisch.progman, nullptr, inst, nullptr);
        if (helfer) { SetLayeredWindowAttributes(helfer, 0, 255, LWA_ALPHA); SetWindowPos(helfer, tisch.defView, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
        protokoll(helfer ? L"Helferfenster in Progman angelegt" : L"Helferfenster fehlgeschlagen");
    }
    std::vector<HMONITOR> mons;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { ((std::vector<HMONITOR>*)l)->push_back(m); return TRUE; }, (LPARAM)&mons);
    std::wstring liste;
    for (HMONITOR m : mons) {
        auto s = std::make_unique<Bildschirm>();
        MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(m, &mi);
        s->mon = m; s->rahmen = mi.rcMonitor; s->arbeit = mi.rcWork; s->dpr = dprVon(m);
        int b = mi.rcMonitor.right - mi.rcMonitor.left, h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        if (artJe.size() > schirme.size()) tisch.art = artJe[schirme.size()];
        if (tisch.neuesModell && tisch.art == 5 && tisch.defView) {
            POINT p = {mi.rcMonitor.left, mi.rcMonitor.top}; MapWindowPoints(nullptr, tisch.progman, &p, 1);
            s->fenster = CreateWindowExW(WS_EX_LAYERED, L"GlowgraphSchirm", L"Glowgraph", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                         p.x, p.y, b, h, tisch.progman, nullptr, inst, nullptr);
            if (s->fenster) {
                SetLayeredWindowAttributes(s->fenster, 0, 255, LWA_ALPHA);
                SetWindowPos(s->fenster, tisch.defView, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        } else
        s->fenster = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"GlowgraphSchirm", L"Glowgraph", WS_POPUP,
                                     mi.rcMonitor.left, mi.rcMonitor.top, b, h, nullptr, nullptr, inst, nullptr);
        if (!s->fenster) continue;
        if (tisch.progman && tisch.art != 5 && !tisch.einhaengen(s->fenster, mi.rcMonitor)) protokoll(L"Einhängen fehlgeschlagen: " + std::to_wstring(GetLastError()));
        s->ziel.reset(new Ziel());
        std::wstring f;
        bool flip = tisch.art == 2 || tisch.art == 4;
        if (!s->ziel->anlegen(s->fenster, b, h, f, flip)) { protokoll(L"Swapchain: " + f); s->ziel.reset(); }
        protokoll(L"Bildschirm " + std::to_wstring(schirme.size() + 1) + L": Art " + std::to_wstring(tisch.art) + (flip ? L" (Flip)" : L" (Blt)") + (s->ziel ? L"" : L" – keine Swapchain"));
        ShowWindow(s->fenster, SW_HIDE);   // sichtbar erst mit Daten
        liste += std::to_wstring(b) + L"x" + std::to_wstring(h) + L"@" + std::to_wstring(int(s->dpr * 100)) + L"% ";
        schirme.push_back(std::move(s));
    }
    protokoll(L"Bildschirme: " + liste);
    for (auto& s : schirme) anzeigen(*s);
    baumProtokollieren();
}

// ---------- Sichtbarkeit: nur zeichnen, was man sieht ----------
static void sichtbarkeitPruefen() {
    // Vollbild (Spiel, Video, Präsentation) pausiert nur den Bildschirm, den es bedeckt; die anderen laufen weiter
    QUERY_USER_NOTIFICATION_STATE q = QUNS_ACCEPTS_NOTIFICATIONS;
    bool ok = SUCCEEDED(SHQueryUserNotificationState(&q));
    bool war = vollbild;
    vollbild = false;
    HMONITOR vollMon = nullptr;
    if (ok && (q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE || q == QUNS_BUSY)) {
        HWND v = GetForegroundWindow();
        if (v) {
            wchar_t k[64] = L""; GetClassNameW(v, k, 64);
            LONG_PTR ex = GetWindowLongPtrW(v, GWL_EXSTYLE);
            bool schale = !wcscmp(k, L"Progman") || !wcscmp(k, L"WorkerW") || !wcscmp(k, L"Shell_TrayWnd");
            RECT r; GetWindowRect(v, &r);
            HMONITOR m = MonitorFromWindow(v, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(m, &mi);
            bool deckt = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
            // „beschäftigt“ meldet Windows auch bei durchsichtigen Overlays: dann nur, wenn das Fenster den Bildschirm ganz bedeckt
            if (!schale && (q != QUNS_BUSY || (deckt && !(ex & WS_EX_TRANSPARENT)))) { vollbild = true; vollMon = m; }
        }
    }
    if (war != vollbild) protokoll(vollbild ? L"Vollbild-Programm oder Spiel: dieser Bildschirm pausiert, die anderen laufen weiter" : L"Vollbild beendet");
    for (auto& s : schirme) s->verdeckt = vollbild && s->mon == vollMon;
    EnumWindows([](HWND h, LPARAM) -> BOOL {
        if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOPMOST)) return TRUE;   // Overlays zählen nicht
        DWORD versteckt = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &versteckt, sizeof versteckt);
        if (versteckt) return TRUE;
        wchar_t k[64]; GetClassNameW(h, k, 64);
        if (!wcscmp(k, L"Progman") || !wcscmp(k, L"WorkerW") || !wcscmp(k, L"Shell_TrayWnd") || !wcscmp(k, L"Shell_SecondaryTrayWnd")) return TRUE;
        RECT r; if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
        for (auto& s : schirme)
            if (r.left <= s->arbeit.left && r.top <= s->arbeit.top && r.right >= s->arbeit.right && r.bottom >= s->arbeit.bottom) s->verdeckt = true;
        return TRUE; }, 0);
    bool irgendwas = false;
    for (auto& s : schirme) if (s->laterne && s->ziel && !s->verdeckt) irgendwas = true;
    bool laufen = irgendwas && !gesperrt && !anzeigeAus;
    taktSetzen(laufen ? 0 : 500);
}

static void bildZeichnen() {
    if (gesperrt || anzeigeAus) return;
    double t0 = jetztS(); bool etwas = false;
    for (auto& s : schirme) {
        if (!s->laterne || !s->ziel || s->verdeckt || !s->angezeigt) continue;
        s->laterne->zeichnen(*s->ziel, s->dpr);
        HRESULT hr = s->ziel->kette->Present(0, 0);
        static bool gemeldet = false;
        if (hr != S_OK && !gemeldet) { gemeldet = true; wchar_t b[64]; swprintf(b, 64, L"Present: 0x%08lx", (unsigned long)hr); protokoll(b); }
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) { protokoll(L"Grafikkarte zurückgesetzt – baue neu auf"); PostMessageW(haupt, WM_DISPLAYCHANGE, 0, 0); return; }
        etwas = true;
    }
    if (etwas) { bilder++; bilderSek++; renderZeit += jetztS() - t0; }
}

static void statistik() {
    ULONGLONG jetzt = GetTickCount64();
    FILETIME a, e, k, u; GetProcessTimes(GetCurrentProcess(), &a, &e, &k, &u);
    ULARGE_INTEGER kk, uu, cpu; kk.LowPart = k.dwLowDateTime; kk.HighPart = k.dwHighDateTime; uu.LowPart = u.dwLowDateTime; uu.HighPart = u.dwHighDateTime; cpu.QuadPart = kk.QuadPart + uu.QuadPart;
    PROCESS_MEMORY_COUNTERS_EX pm = {sizeof pm}; GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
    SYSTEM_INFO si; GetSystemInfo(&si);
    double sek = (jetzt - statStart) / 1000.0;
    if (statStart && sek > 0) {
        double cpuProzent = double(cpu.QuadPart - cpuVorher.QuadPart) / 1e7 / sek * 100.0;
        wchar_t b[256];
        swprintf(b, 256, L"Messung %.0f s: %.1f Bilder/s, CPU %.1f %% eines Kerns (%.2f %% aller %u), %.2f ms je Bild, RAM %.0f MB (privat %.0f MB)",
                 sek, bilder / sek, cpuProzent, cpuProzent / si.dwNumberOfProcessors, si.dwNumberOfProcessors,
                 bilder ? renderZeit / bilder * 1000 : 0.0, pm.WorkingSetSize / 1048576.0, pm.PrivateUsage / 1048576.0);
        protokoll(b);
    }
    statStart = jetzt; cpuVorher = cpu; bilder = 0; renderZeit = 0;
}

// ---------- Standbild → Sperrbildschirm ----------
static std::wstring bilderOrdner() { std::wstring o = bekannterOrdner(FOLDERID_Pictures) + L"\\Glowgraph"; CreateDirectoryW(o.c_str(), nullptr); return o; }
static bool sperrbildAn() { return einstLesen(L"sperrbild", L"1") == L"1"; }

static void standbildPlanen() {
    if (!sperrbildAn()) return;
    ULONGLONG seit = (GetTickCount64() - letztesStandbild) / 1000;
    UINT warte = letztesStandbild == 0 ? 8 : (UINT)std::max<long long>(8, 600 - (long long)seit);   // höchstens alle 10 Minuten
    SetTimer(haupt, T_STANDBILD, warte * 1000, nullptr);
}

static void standbildMachen(bool erzwingen) {
    KillTimer(haupt, T_STANDBILD);
    if (!quelle.hatDaten || standbildLaeuft) return;
    if (!erzwingen && (!sperrbildAn() || quelle.daten.sha == standbildSha)) return;
    Bildschirm* s = nullptr;
    for (auto& x : schirme) if (x->laterne && x->rahmen.left == 0 && x->rahmen.top == 0) s = x.get();
    if (!s) for (auto& x : schirme) if (x->laterne) { s = x.get(); break; }
    if (!s) return;
    int w = s->rahmen.right - s->rahmen.left, h = s->rahmen.bottom - s->rahmen.top;
    std::string sha = quelle.daten.sha;
    std::wstring name = L"standbild-" + utf8zuW(sha.substr(0, 12)) + L"-" + std::to_wstring((long long)time(nullptr)) + L".png";
    std::wstring datei = bilderOrdner() + L"\\" + name;
    if (!s->laterne->standbild(w, h, s->dpr, datei)) { protokoll(L"Standbild: kein Bild"); return; }
    standbildSha = sha; letztesStandbild = GetTickCount64();
    standbildLaeuft = true;
    std::thread([datei, name, w, h]() {
        RoInitialize(RO_INIT_MULTITHREADED);
        std::wstring vorher, fehler;
        bool ok = sperrbildSetzen(datei, vorher, fehler);
        // das Original merken (für „Windows-Bild zurück“), nie eines unserer eigenen Bilder
        if (ok && !vorher.empty() && vorher.find(L"\\Glowgraph\\standbild-") == std::wstring::npos) einstSchreiben(L"sperrbildOriginal", vorher);
        protokoll(ok ? L"Sperrbildschirm: " + name + L" (" + std::to_wstring(w) + L"x" + std::to_wstring(h) + L")" : L"Sperrbildschirm setzen fehlgeschlagen: " + fehler);
        // nur das aktuelle und ein Ersatzbild behalten
        std::vector<std::pair<ULONGLONG, std::wstring>> alle;
        WIN32_FIND_DATAW f; HANDLE hf = FindFirstFileW((bilderOrdner() + L"\\standbild-*.png").c_str(), &f);
        if (hf != INVALID_HANDLE_VALUE) {
            do { ULARGE_INTEGER t; t.LowPart = f.ftLastWriteTime.dwLowDateTime; t.HighPart = f.ftLastWriteTime.dwHighDateTime; alle.push_back({t.QuadPart, f.cFileName}); } while (FindNextFileW(hf, &f));
            FindClose(hf);
        }
        std::sort(alle.begin(), alle.end(), [](auto& a, auto& b) { return a.first > b.first; });
        for (size_t i = 2; i < alle.size(); i++) DeleteFileW((bilderOrdner() + L"\\" + alle[i].second).c_str());
        RoUninitialize();
        standbildLaeuft = false;
    }).detach();
}

static void sperrbildZurueck() {
    std::wstring orig = einstLesen(L"sperrbildOriginal");
    if (orig.empty() || GetFileAttributesW(orig.c_str()) == INVALID_FILE_ATTRIBUTES) { protokoll(L"Sperrbildschirm: kein gemerktes Originalbild"); return; }
    std::thread([orig]() {
        RoInitialize(RO_INIT_MULTITHREADED);
        std::wstring vorher, fehler;
        bool ok = sperrbildSetzen(orig, vorher, fehler);
        protokoll(ok ? L"Sperrbildschirm: Originalbild zurückgesetzt" : L"Sperrbildschirm zurücksetzen fehlgeschlagen: " + fehler);
        RoUninitialize();
    }).detach();
}

// ---------- Bildschirmschoner (.scr) ----------
static std::wstring scrPfad() {
    std::wstring o = bekannterOrdner(FOLDERID_LocalAppData) + L"\\Glowgraph"; CreateDirectoryW(o.c_str(), nullptr);
    return o + L"\\Glowgraph.scr";
}
static bool schonerIstUnserer() { return kleinschreibung(regLesen(HKEY_CURRENT_USER, DESKTOP, L"SCRNSAVE.EXE")) == kleinschreibung(scrPfad()); }
static int schonerMinuten() {
    if (!schonerIstUnserer() || regLesen(HKEY_CURRENT_USER, DESKTOP, L"ScreenSaveActive") != L"1") return 0;
    return _wtoi(regLesen(HKEY_CURRENT_USER, DESKTOP, L"ScreenSaveTimeOut").c_str()) / 60;
}
static void scrAktualisieren() {
    // die .scr ist eine Kopie dieses Programms; nach einem Update neu kopieren
    if (!schonerIstUnserer()) return;
    WIN32_FILE_ATTRIBUTE_DATA a, b;
    bool gleich = GetFileAttributesExW(exePfad().c_str(), GetFileExInfoStandard, &a) && GetFileAttributesExW(scrPfad().c_str(), GetFileExInfoStandard, &b) &&
                  a.nFileSizeLow == b.nFileSizeLow && CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) == 0;
    if (!gleich && CopyFileW(exePfad().c_str(), scrPfad().c_str(), FALSE)) protokoll(L"Bildschirmschoner-Datei aktualisiert");
}
static void schonerSetzen(int minuten) {
    einstSchreiben(L"schoner", std::to_wstring(std::max(0, minuten)));
    if (minuten <= 0) {
        if (schonerIstUnserer()) { regSchreiben(HKEY_CURRENT_USER, DESKTOP, L"ScreenSaveActive", L"0"); SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, FALSE, nullptr, SPIF_SENDCHANGE); }
        protokoll(L"Bildschirmschoner aus"); return;
    }
    if (!CopyFileW(exePfad().c_str(), scrPfad().c_str(), FALSE)) { protokoll(L"Bildschirmschoner kopieren fehlgeschlagen: " + std::to_wstring(GetLastError())); return; }
    regSchreiben(HKEY_CURRENT_USER, DESKTOP, L"SCRNSAVE.EXE", scrPfad());
    regSchreiben(HKEY_CURRENT_USER, DESKTOP, L"ScreenSaveActive", L"1");
    regSchreiben(HKEY_CURRENT_USER, DESKTOP, L"ScreenSaveTimeOut", std::to_wstring(minuten * 60));
    SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, minuten * 60, nullptr, SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, SPIF_SENDCHANGE);
    protokoll(L"Bildschirmschoner: Glowgraph nach " + std::to_wstring(minuten) + L" Minuten");
}

// ---------- Autostart ----------
static bool autostartAn() { return !regLesen(HKEY_CURRENT_USER, RUN, L"Glowgraph").empty(); }
static void autostartSetzen(bool an) {
    if (!an) regLoeschen(HKEY_CURRENT_USER, RUN, L"Glowgraph");
    else regSchreiben(HKEY_CURRENT_USER, RUN, L"Glowgraph", L"\"" + exePfad() + L"\"");
    einstSchreiben(L"autostart", an ? L"1" : L"0");
    protokoll(autostartAn() ? L"Autostart an" : L"Autostart aus");
}
static void autostartUmschalten() { autostartSetzen(!autostartAn()); }

// ---------- Vault ----------
static void vaultSetzen(const std::wstring& v) {
    einstSchreiben(L"vault", v);
    for (auto& s : schirme) { s->laterne.reset(); s->angezeigt = false; ShowWindow(s->fenster, SW_HIDE); }   // frisch aufbauen, sonst leuchtet alles als „neu“
    standbildSha.clear();
    quelle.wechseln(v);
    protokoll(L"Vault gewählt (" + nameVon(v) + L")");
    quelle.pruefenImHintergrund(haupt, WM_GG_QUELLE);
}
static void ordnerWaehlen(HWND besitzer = nullptr) {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return;
    DWORD o; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(T(L"Wähle den Ordner deines Obsidian-Vaults", L"Choose your Obsidian vault folder"));
    d->SetOkButtonLabel(T(L"Auswählen", L"Choose"));
    if (!besitzer) { besitzer = haupt; SetForegroundWindow(haupt); }
    if (SUCCEEDED(d->Show(besitzer))) {
        IShellItem* i = nullptr;
        if (SUCCEEDED(d->GetResult(&i))) { PWSTR p = nullptr; if (SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) { vaultSetzen(p); CoTaskMemFree(p); } i->Release(); }
    }
    d->Release();
}


// ---------- Abgleich-Zustand des Vaults (liest nur Dateien in .git, kein Netz) ----------
// 0 = aktuell, 1 = Hinweis, 2 = Problem; Text kurz für die Pille, Detail für den Hinweis beim Darüberfahren
struct Abgleich { int stufe = 0; std::wstring kurz, detail; };
static std::string dateiText(const std::wstring& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "";
    char b[4096]; DWORD n = 0; ReadFile(h, b, sizeof b, &n, nullptr); CloseHandle(h);
    return std::string(b, n);
}
static bool gibtEs(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static double alterMin(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d; if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return -1;
    FILETIME jetzt; GetSystemTimeAsFileTime(&jetzt);
    ULARGE_INTEGER a, b; a.LowPart = d.ftLastWriteTime.dwLowDateTime; a.HighPart = d.ftLastWriteTime.dwHighDateTime; b.LowPart = jetzt.dwLowDateTime; b.HighPart = jetzt.dwHighDateTime;
    return b.QuadPart > a.QuadPart ? (b.QuadPart - a.QuadPart) / 6e8 : 0;
}
static std::string refLesen(const std::wstring& git, const std::string& ref) {
    std::string s = dateiText(git + L"\\" + utf8zuW(ref));
    if (s.size() >= 40) return s.substr(0, 40);
    std::string p = dateiText(git + L"\\packed-refs");
    size_t i = p.find(" " + ref + "\n"); if (i == std::string::npos) i = p.find(" " + ref + "\r");
    if (i != std::string::npos && i >= 40) return p.substr(i - 40, 40);
    return "";
}
static ULONGLONG ungleichSeit = 0;
static Abgleich abgleichPruefen() {
    Abgleich z;
    if (quelle.vault.empty()) return z;
    if (quelle.problem) { z.stufe = 2; z.kurz = T(L"Vault nicht lesbar", L"Vault not readable"); z.detail = T(L"Der Ordner ist nicht erreichbar: ", L"The folder can't be reached: ") + quelle.vault; return z; }
    std::wstring git = quelle.vault + L"\\.git";
    if (!gibtEs(git)) { z.kurz = T(L"lokal", L"local"); return z; }   // kein Git: nichts abzugleichen
    if (gibtEs(git + L"\\MERGE_HEAD") || gibtEs(git + L"\\rebase-merge") || gibtEs(git + L"\\rebase-apply")) {
        z.stufe = 2; z.kurz = T(L"Abgleich hängt", L"Sync stuck");
        z.detail = T(L"Ein Zusammenführen ist nicht abgeschlossen (Konflikt). Bis das gelöst ist, kommen keine neuen Notizen an.", L"A merge is unfinished (conflict). No new notes arrive until it is resolved.");
        return z;
    }
    double lock = alterMin(git + L"\\index.lock");
    if (lock > 10) { z.stufe = 2; z.kurz = T(L"Abgleich hängt", L"Sync stuck"); z.detail = T(L"Git ist seit über 10 Minuten gesperrt (index.lock).", L"Git has been locked for over 10 minutes (index.lock)."); return z; }
    double fetch = alterMin(git + L"\\FETCH_HEAD");
    std::string head = dateiText(git + L"\\HEAD"), zweig = head.rfind("ref: ", 0) == 0 ? head.substr(5) : "";
    while (!zweig.empty() && (zweig.back() == '\n' || zweig.back() == '\r' || zweig.back() == ' ')) zweig.pop_back();
    std::string lokal = zweig.empty() ? head.substr(0, 40) : refLesen(git, zweig);
    std::string fern = zweig.empty() ? "" : refLesen(git, "refs/remotes/origin/" + zweig.substr(zweig.rfind('/') + 1));
    if (fetch < 0 || fetch > 20) {
        z.stufe = 1; z.kurz = T(L"Abgleich alt", L"Sync stale");
        wchar_t b[200];
        if (fetch < 0) swprintf(b, 200, T(L"Noch kein Abgleich mit GitHub gefunden. Läuft Obsidian?", L"No sync with GitHub found yet. Is Obsidian running?"));
        else if (fetch < 120) swprintf(b, 200, T(L"Letzter Abgleich mit GitHub vor %d Minuten. Läuft Obsidian?", L"Last sync with GitHub %d minutes ago. Is Obsidian running?"), (int)fetch);
        else swprintf(b, 200, T(L"Letzter Abgleich mit GitHub vor %d Stunden. Läuft Obsidian?", L"Last sync with GitHub %d hours ago. Is Obsidian running?"), (int)(fetch / 60));
        z.detail = b; return z;
    }
    if (!lokal.empty() && !fern.empty() && lokal != fern) {
        if (!ungleichSeit) ungleichSeit = GetTickCount64();
        if (GetTickCount64() - ungleichSeit > 10 * 60 * 1000) {
            z.stufe = 1; z.kurz = T(L"nicht gleich", L"out of step");
            z.detail = T(L"Dieser PC und GitHub haben seit über 10 Minuten einen anderen Stand.", L"This PC and GitHub have differed for over 10 minutes.");
            return z;
        }
    } else ungleichSeit = 0;
    z.kurz = T(L"aktuell", L"up to date");
    return z;
}

// ---------- Infobereich ----------
static void symbolAktualisieren() {
    bool fehlt = quelle.vault.empty() || quelle.problem;
    tray.uFlags = NIF_ICON | NIF_TIP;
    tray.hIcon = fehlt ? LoadIconW(nullptr, IDI_WARNING) : nullptr;
    if (!fehlt) LoadIconMetric(inst, MAKEINTRESOURCEW(2), LIM_SMALL, &tray.hIcon);
    wcsncpy(tray.szTip, fehlt ? T(L"Glowgraph: Vault nicht gefunden – im Menü einen Ordner wählen", L"Glowgraph: vault not found – choose a folder in the menu") : L"Glowgraph", 127);
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}
static void trayAnlegen() {
    tray.cbSize = sizeof tray; tray.hWnd = haupt; tray.uID = 1; tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; tray.uCallbackMessage = WM_GG_TRAY;
    LoadIconMetric(inst, MAKEINTRESOURCEW(2), LIM_SMALL, &tray.hIcon);
    wcscpy(tray.szTip, L"Glowgraph");
    Shell_NotifyIconW(NIM_ADD, &tray);
    tray.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &tray);
    symbolAktualisieren();
}

enum { M_VAULT0 = 100, M_ORDNER = 199, M_SCHONER0 = 200, M_SCHONER_JETZT = 260, M_STANDBILD = 300, M_SPERRBILD = 301, M_SPERR_ZURUECK = 302,
       M_AUTOSTART = 400, M_UEBER = 401, M_ENDE = 402, M_PROTOKOLL = 403 };
static std::vector<std::wstring> menueVaults;

static void vaultMenue() {
    HMENU vm = CreatePopupMenu();
    menueVaults = VaultLeser::bekannteVaults();
    for (size_t i = 0; i < menueVaults.size() && i < 90; i++)
        AppendMenuW(vm, MF_STRING | (kleinschreibung(menueVaults[i]) == kleinschreibung(quelle.vault) ? MF_CHECKED : 0), M_VAULT0 + i, nameVon(menueVaults[i]).c_str());
    if (!menueVaults.empty()) AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(vm, MF_STRING, M_ORDNER, T(L"Ordner wählen …", L"Choose folder …"));
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(haupt);
    UINT c = TrackPopupMenu(vm, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_BOTTOMALIGN, p.x, p.y, 0, haupt, nullptr);
    DestroyMenu(vm); PostMessageW(haupt, WM_NULL, 0, 0);
    if (c >= M_VAULT0 && c < M_VAULT0 + menueVaults.size()) vaultSetzen(menueVaults[c - M_VAULT0]);
    else if (c == M_ORDNER) ordnerWaehlen();
}

static MenueDaten menueDaten() {
    MenueDaten d;
    d.vault = quelle.vault.empty() ? L"" : nameVon(quelle.vault);
    d.notizen = quelle.hatDaten ? quelle.daten.nodes.size() : 0; d.verbindungen = quelle.hatDaten ? quelle.daten.links.size() : 0;
    int aktiv = 0; for (auto& s : schirme) if (s->laterne && !s->verdeckt) aktiv++;
    Abgleich ab = abgleichPruefen();
    d.sync = ab.stufe; d.syncDetail = ab.detail; d.fpsIst = fpsJetzt;
    if (quelle.problem) { d.status = ab.kurz; d.laeuft = false; }
    else if (gesperrt || anzeigeAus) { d.status = T(L"Pausiert · Bildschirm aus", L"Paused · display off"); d.laeuft = false; }
    else if (aktiv == 0) { d.status = vollbild ? T(L"Pausiert · Vollbild", L"Paused · full screen") : T(L"Pausiert · verdeckt", L"Paused · covered"); d.laeuft = false; }
    else { d.status = std::wstring(T(L"Läuft", L"Running")) + (ab.kurz.empty() ? L"" : L" · " + ab.kurz); }
    d.autostart = autostartAn(); d.sperrbild = sperrbildAn(); d.schoner = schonerMinuten(); d.version = GG_VERSION;
    d.umriss = formRegeln.umriss; d.dichte = formRegeln.dichte; d.ring = formRegeln.ring;
    menueVaults = VaultLeser::bekannteVaults();
    if (!quelle.vault.empty() && std::none_of(menueVaults.begin(), menueVaults.end(), [](const std::wstring& v) { return kleinschreibung(v) == kleinschreibung(quelle.vault); }))
        menueVaults.insert(menueVaults.begin(), quelle.vault);
    for (size_t i = 0; i < menueVaults.size() && i < 12; i++) {
        d.vaults.push_back(nameVon(menueVaults[i]));
        if (kleinschreibung(menueVaults[i]) == kleinschreibung(quelle.vault)) d.vaultAktiv = (int)i;
    }
    d.grund = aussehen.grund; d.punkte = aussehen.punkte; d.ringFarbe = aussehen.ring; d.tempo = aussehen.tempo; d.fps = aussehen.fps;
    return d;
}
static void menueAktion(int a, int wert) {
    switch (a) {
    case MA_VAULT: vaultMenue(); break;
    case MA_AUTOSTART: autostartUmschalten(); break;
    case MA_SPERRBILD: { bool an = !sperrbildAn(); einstSchreiben(L"sperrbild", an ? L"1" : L"0"); if (an) { standbildSha.clear(); standbildPlanen(); } else sperrbildZurueck(); break; }
    case MA_SCHONER: schonerSetzen(wert); break;
    case MA_SCHONER_JETZT: {
        STARTUPINFOW si = {sizeof si}; PROCESS_INFORMATION pi;
        std::wstring cmd = L"\"" + exePfad() + L"\" /s";
        if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
        break;
    }
    case MA_STANDBILD: standbildSha.clear(); standbildMachen(true); break;
    case MA_PROTOKOLL: ShellExecuteW(nullptr, L"open", (datenOrdner() + L"\\protokoll.txt").c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case MA_ENDE: DestroyWindow(haupt); break;
    case MA_VAULT_WAHL:
        if (wert >= 0 && wert < (int)menueVaults.size() && kleinschreibung(menueVaults[wert]) != kleinschreibung(quelle.vault)) vaultSetzen(menueVaults[wert]);
        break;
    case MA_ORDNER: ordnerWaehlen(menuePanelFenster()); break;
    case MA_STIL: {
        int kat = wert / 10, i = wert % 10;
        int* z = kat == 0 ? &aussehen.grund : kat == 1 ? &aussehen.punkte : &aussehen.ring;
        *z = i;
        einstSchreiben(kat == 0 ? L"stil_grund" : kat == 1 ? L"stil_punkte" : L"stil_ring", std::to_wstring(i));
        for (auto& s : schirme) if (s->laterne) s->laterne->stilAnwenden();
        standbildSha.clear(); standbildPlanen();
        break;
    }
    case MA_TEMPO: aussehen.tempo = wert; einstSchreiben(L"bewegung", std::to_wstring(wert)); break;
    case MA_FPS: aussehen.fps = wert; einstSchreiben(L"fps", std::to_wstring(wert)); protokoll(L"Bildrate " + std::to_wstring(wert) + L" Bilder/s");
        if (taktMs == 0) { taktMs = -1; taktSetzen(0); } break;
    case MA_FORM: {
        bool* f = wert == 0 ? &formRegeln.umriss : wert == 1 ? &formRegeln.dichte : &formRegeln.ring;
        *f = !*f;
        const wchar_t* k = wert == 0 ? L"form_umriss" : wert == 1 ? L"form_dichte" : L"form_ring";
        einstSchreiben(k, *f ? L"1" : L"0");
        standbildSha.clear(); standbildPlanen();
        break;
    }
    }
}


// ---------- Prüfbilder (/muster) ----------
static void musterSchreiben() {
    Bildschirm* s = nullptr;
    for (auto& x : schirme) if (x->laterne && x->rahmen.left == 0 && x->rahmen.top == 0) s = x.get();
    if (!s || !quelle.hatDaten) return;
    musterModus = false;
    std::wstring o = datenOrdner() + L"\\muster"; CreateDirectoryW(o.c_str(), nullptr);
    MenueDaten d = menueDaten();
    bool ok = menueBildSpeichern(o + L"\\menue-allgemein.png", d, 0, false, false);
    ok &= menueBildSpeichern(o + L"\\menue-vaultliste.png", d, 0, true, false);
    ok &= menueBildSpeichern(o + L"\\menue-aussehen.png", d, 1, false, false);
    MenueDaten f = d; f.sync = 2; f.status = T(L"Läuft · Abgleich hängt", L"Running · Sync stuck");
    f.syncDetail = T(L"Ein Zusammenführen ist nicht abgeschlossen (Konflikt). Bis das gelöst ist, kommen keine neuen Notizen an.", L"A merge is unfinished (conflict). No new notes arrive until it is resolved.");
    ok &= menueBildSpeichern(o + L"\\menue-hinweis.png", f, 0, false, true);
    int w = s->rahmen.right - s->rahmen.left, h = s->rahmen.bottom - s->rahmen.top;
    int altRing = aussehen.ring;
    for (int i = 0; i < 6; i++) {
        aussehen.ring = i; s->laterne->stilAnwenden();
        ok &= s->laterne->standbild(w, h, s->dpr, o + L"\\ring-" + std::to_wstring(i) + L".png");
    }
    aussehen.ring = altRing; s->laterne->stilAnwenden();
    protokoll(ok ? L"Prüfbilder geschrieben: " + o : L"Prüfbilder: nicht alle geschrieben");
}

static void menueZeigen() {
    menuePanelOeffnen(inst, menueDaten, menueAktion);
}

static void altesMenueZeigen() {
    HMENU m = CreatePopupMenu();
    std::wstring kopf;
    if (!quelle.vault.empty()) kopf = quelle.problem ? std::wstring(T(L"„", L"“")) + nameVon(quelle.vault) + T(L"“ nicht lesbar", L"” not readable")
                                                     : nameVon(quelle.vault) + L": " + std::to_wstring(quelle.daten.nodes.size()) + T(L" Notizen", L" notes");
    else kopf = T(L"Kein Vault gewählt", L"No vault selected");
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, kopf.c_str());
    HMENU vm = CreatePopupMenu();
    menueVaults = VaultLeser::bekannteVaults();
    for (size_t i = 0; i < menueVaults.size() && i < 90; i++)
        AppendMenuW(vm, MF_STRING | (kleinschreibung(menueVaults[i]) == kleinschreibung(quelle.vault) ? MF_CHECKED : 0), M_VAULT0 + i, nameVon(menueVaults[i]).c_str());
    if (!menueVaults.empty()) AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(vm, MF_STRING, M_ORDNER, T(L"Ordner wählen …", L"Choose folder …"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)vm, L"Vault");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    HMENU sm = CreatePopupMenu(); int jetzt = schonerMinuten();
    for (int mins : {0, 2, 5, 10, 15, 30}) {
        std::wstring t = mins == 0 ? T(L"Aus", L"Off") : std::wstring(T(L"nach ", L"after ")) + std::to_wstring(mins) + T(L" Minuten", L" minutes");
        AppendMenuW(sm, MF_STRING | (mins == jetzt ? MF_CHECKED : 0), M_SCHONER0 + mins, t.c_str());
    }
    AppendMenuW(sm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sm, MF_STRING, M_SCHONER_JETZT, T(L"Jetzt starten", L"Start now"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)sm, T(L"Bildschirmschoner", L"Screen saver"));
    HMENU bm = CreatePopupMenu();
    AppendMenuW(bm, MF_STRING | (sperrbildAn() ? MF_CHECKED : 0), M_SPERRBILD, T(L"Glowgraph zeigen", L"Show Glowgraph"));
    AppendMenuW(bm, MF_STRING, M_STANDBILD, T(L"Standbild jetzt neu setzen", L"Refresh still image now"));
    AppendMenuW(bm, MF_STRING | (einstLesen(L"sperrbildOriginal").empty() ? MF_GRAYED : 0), M_SPERR_ZURUECK, T(L"Vorheriges Bild wiederherstellen", L"Restore previous picture"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)bm, T(L"Sperrbildschirm", L"Lock screen"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (autostartAn() ? MF_CHECKED : 0), M_AUTOSTART, T(L"Beim Anmelden starten", L"Open at login"));
    AppendMenuW(m, MF_STRING, M_PROTOKOLL, T(L"Protokoll öffnen", L"Open log"));
    AppendMenuW(m, MF_STRING, M_UEBER, T(L"Über Glowgraph", L"About Glowgraph"));
    AppendMenuW(m, MF_STRING, M_ENDE, T(L"Glowgraph beenden", L"Quit Glowgraph"));
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(haupt);
    UINT c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, p.x, p.y, 0, haupt, nullptr);
    DestroyMenu(m);
    PostMessageW(haupt, WM_NULL, 0, 0);
    if (c >= M_VAULT0 && c < M_VAULT0 + menueVaults.size()) vaultSetzen(menueVaults[c - M_VAULT0]);
    else if (c == M_ORDNER) ordnerWaehlen();
    else if (c >= M_SCHONER0 && c <= M_SCHONER0 + 30) schonerSetzen(c - M_SCHONER0);
    else if (c == M_SCHONER_JETZT) {
        STARTUPINFOW si = {sizeof si}; PROCESS_INFORMATION pi;
        std::wstring cmd = L"\"" + exePfad() + L"\" /s";
        if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }
    else if (c == M_STANDBILD) { standbildSha.clear(); standbildMachen(true); }
    else if (c == M_SPERRBILD) { bool an = !sperrbildAn(); einstSchreiben(L"sperrbild", an ? L"1" : L"0"); if (an) { standbildSha.clear(); standbildPlanen(); } else sperrbildZurueck(); }
    else if (c == M_SPERR_ZURUECK) { einstSchreiben(L"sperrbild", L"0"); sperrbildZurueck(); }
    else if (c == M_AUTOSTART) autostartUmschalten();
    else if (c == M_PROTOKOLL) ShellExecuteW(nullptr, L"open", (datenOrdner() + L"\\protokoll.txt").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else if (c == M_UEBER) MessageBoxW(haupt, (std::wstring(L"Glowgraph für Windows ") + GG_VERSION + L"\n\nBestougStudio\n" +
        T(L"Dein Obsidian-Vault als leuchtender Schreibtisch. Liest nur den gewählten Ordner, kein Netz.\n\nGrafik: ", L"Your Obsidian vault as a glowing desktop. Reads only the chosen folder, no network.\n\nGraphics: ") + grafik.adapter).c_str(),
        L"Glowgraph", MB_OK | MB_ICONINFORMATION);
    else if (c == M_ENDE) DestroyWindow(haupt);
}

// ---------- Hauptfenster ----------
static void neueDaten() {
    for (auto& s : schirme) { if (s->laterne) s->laterne->setze(quelle.szene); else anzeigen(*s); }
    SetTimer(haupt, 7, 4000, nullptr);
    sichtbarkeitPruefen();
    standbildPlanen();
    symbolAktualisieren();
}

static LRESULT CALLBACK hauptProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TASKBARCREATED && WM_TASKBARCREATED) { protokoll(L"Explorer neu gestartet – neu einhängen"); trayAnlegen(); aufbauen(); return 0; }
    switch (m) {
    case WM_GG_QUELLE: {
        bool warProblem = quelle.problem;
        quelle.ergebnisUebernehmen();
        if (warProblem != quelle.problem) symbolAktualisieren();
        return 0;
    }
    case WM_GG_TRAY:
        if (LOWORD(l) == WM_CONTEXTMENU || LOWORD(l) == NIN_SELECT || LOWORD(l) == NIN_KEYSELECT) {
            static ULONGLONG letzter = 0; ULONGLONG t = GetTickCount64();
            if (t - letzter > 400) { letzter = t; menueZeigen(); }
        }
        return 0;
    case WM_TIMER:
        if (w == T_VAULT) quelle.pruefenImHintergrund(h, WM_GG_QUELLE);
        else if (w == T_SICHT) {
            sichtbarkeitPruefen();
            ULONGLONG t = GetTickCount64(); if (fpsZeit) fpsJetzt = bilderSek * 1000.0 / std::max<ULONGLONG>(1, t - fpsZeit);
            fpsZeit = t; bilderSek = 0;
            if (musterModus && GetTickCount64() - musterAb > 6000) musterSchreiben();
        }
        else if (w == T_STANDBILD) standbildMachen(false);
        else if (w == T_STATISTIK) statistik();
        else if (w == T_RAND) {
            raenderAktualisieren();
            for (auto& s : schirme) if (!IsWindow(s->fenster) || !IsWindow(GetParent(s->fenster)) || GetParent(s->fenster) == nullptr) {
                protokoll(L"Schreibtisch-Fenster verloren – neu einhängen"); aufbauen(); sichtbarkeitPruefen(); break;
            }
        }
        else if (w == T_PROBE) {
            KillTimer(h, T_PROBE);
            HDC dc = GetDC(nullptr); int i = 0;
            for (auto& s : schirme) {
                std::wstring z = L"Bildprobe Bildschirm " + std::to_wstring(++i) + L":";
                for (double fx : {0.55, 0.7, 0.85}) for (double fy : {0.3, 0.6}) {
                    int x = s->rahmen.left + int((s->rahmen.right - s->rahmen.left) * fx), y = s->rahmen.top + int((s->rahmen.bottom - s->rahmen.top) * fy);
                    COLORREF c = GetPixel(dc, x, y); wchar_t b[32]; swprintf(b, 32, L" (%d,%d,%d)", GetRValue(c), GetGValue(c), GetBValue(c)); z += b;
                }
                protokoll(z);
            }
            ReleaseDC(nullptr, dc);
        }
        else if (w == T_ANZEIGE) {
            KillTimer(h, T_ANZEIGE);
            if (bildschirmSignatur() != signatur) { protokoll(L"Bildschirme geändert – neu aufbauen"); aufbauen(); sichtbarkeitPruefen(); }
            else raenderAktualisieren();
        }
        return 0;
    case WM_DISPLAYCHANGE: case WM_DPICHANGED:
        SetTimer(h, T_ANZEIGE, 1000, nullptr);   // erst nach einer Sekunde Ruhe neu aufbauen
        return 0;
    case WM_SETTINGCHANGE:
        if (w == SPI_SETWORKAREA) raenderAktualisieren();   // Taskleiste verschoben: Netz gleitet langsam in die neue Mitte
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK) { gesperrt = true; protokoll(L"Gesperrt"); }
        else if (w == WTS_SESSION_UNLOCK) { gesperrt = false; protokoll(L"Entsperrt"); }
        sichtbarkeitPruefen();
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_POWERSETTINGCHANGE) {
            auto* p = (POWERBROADCAST_SETTING*)l;
            if (IsEqualGUID(p->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) && p->DataLength >= sizeof(DWORD)) {
                anzeigeAus = *(DWORD*)p->Data == 0; protokoll(anzeigeAus ? L"Bildschirm aus" : L"Bildschirm an"); sichtbarkeitPruefen();
            }
        } else if (w == PBT_APMRESUMEAUTOMATIC) { SetTimer(h, T_ANZEIGE, 2000, nullptr); }
        return TRUE;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &tray);
        abbauen();
        if (!tisch.neuesModell) SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, nullptr, SPIF_UPDATEINIFILE);   // altes Modell: Bild neu zeichnen lassen
        protokoll(L"Ende");
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------- Bildschirmschoner-Modus (/s) ----------
static POINT schonerMaus{-1, -1};
static ULONGLONG schonerStart = 0;
static double schonerEnde = -1;
static LRESULT CALLBACK schonerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto beenden = [&]() { if (schonerEnde < 0) schonerEnde = jetztS(); };
    switch (m) {
    case WM_SETCURSOR: SetCursor(nullptr); return TRUE;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
        POINT p; GetCursorPos(&p);
        if (schonerMaus.x < 0) schonerMaus = p;
        else if (abs(p.x - schonerMaus.x) > 6 || abs(p.y - schonerMaus.y) > 6) { if (GetTickCount64() - schonerStart > 800) beenden(); }
        return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_MOUSEWHEEL: beenden(); return 0;
    case WM_ACTIVATEAPP: if (!w && GetTickCount64() - schonerStart > 1500) beenden(); return 0;
    case WM_SYSCOMMAND: if (w == SC_SCREENSAVE || w == SC_CLOSE) return 0; break;
    case WM_CLOSE: beenden(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int schonerLaufen() {
    schonerModus = true;
    WNDCLASSW wc = {}; wc.lpfnWndProc = schonerProc; wc.hInstance = inst; wc.lpszClassName = L"GlowgraphSchoner"; wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&wc);
    std::wstring v = einstLesen(L"vault");
    std::vector<HMONITOR> mons;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { ((std::vector<HMONITOR>*)l)->push_back(m); return TRUE; }, (LPARAM)&mons);
    std::wstring f;
    bool grafikOk = grafik.starten(f);
    // Graph laden (Lage ist gemerkt, geht schnell)
    Szene szene; bool daten = !v.empty() && szeneLaden(v, szene);
    if (!daten) protokoll(L"Bildschirmschoner: kein Vault lesbar");
    struct S { HWND h; std::unique_ptr<Ziel> z; std::unique_ptr<Laterne> l; double dpr; };
    std::vector<S> ss;
    for (HMONITOR m : mons) {
        MONITORINFO mi = {sizeof mi}; GetMonitorInfoW(m, &mi);
        int b = mi.rcMonitor.right - mi.rcMonitor.left, h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        HWND hw = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"GlowgraphSchoner", L"Glowgraph", WS_POPUP | WS_VISIBLE,
                                  mi.rcMonitor.left, mi.rcMonitor.top, b, h, nullptr, nullptr, inst, nullptr);
        S s{hw, nullptr, nullptr, dprVon(m)};
        if (grafikOk && daten) {
            s.z.reset(new Ziel()); std::wstring e;
            if (!s.z->anlegen(hw, b, h, e)) s.z.reset();
            else { s.l.reset(new Laterne()); s.l->setze(szene); }
        }
        ss.push_back(std::move(s));
    }
    if (!ss.empty()) { SetForegroundWindow(ss[0].h); SetFocus(ss[0].h); }
    ShowCursor(FALSE);
    schonerStart = GetTickCount64();
    double t0 = jetztS();
    HANDLE tk = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!tk) tk = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    aussehenLaden(); formRegeln.umriss = einstLesen(L"form_umriss", L"1") == L"1"; formRegeln.dichte = einstLesen(L"form_dichte", L"1") == L"1"; formRegeln.ring = einstLesen(L"form_ring", L"1") == L"1";
    int per = std::max(1, (int)std::lround(1000.0 / aussehen.fps));
    LARGE_INTEGER due; due.QuadPart = -10000LL * per; SetWaitableTimer(tk, &due, per, nullptr, nullptr, FALSE);
    MSG msg;
    while (true) {
        DWORD r = MsgWaitForMultipleObjectsEx(1, &tk, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) goto ende; TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (r == WAIT_OBJECT_0) {
            double jetzt = jetztS();
            double hell = std::min(1.0, (jetzt - t0) / 1.6);                       // sanft einblenden
            if (schonerEnde >= 0) { hell *= std::max(0.0, 1 - (jetzt - schonerEnde) / 0.5); if (jetzt - schonerEnde > 0.5) break; }
            for (auto& s : ss) if (s.l && s.z) { s.l->zeichnen(*s.z, s.dpr, hell); s.z->kette->Present(0, 0); }
        }
    }
ende:
    ShowCursor(TRUE);
    for (auto& s : ss) { s.z.reset(); DestroyWindow(s.h); }
    return 0;
}

// ---------- Start ----------
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
    inst = hi;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring a1 = argc > 1 ? kleinschreibung(argv[1]) : L"";
    if (a1.size() >= 2 && (a1[0] == L'/' || a1[0] == L'-')) {
        wchar_t k = a1[1];
        if (k == L's') return schonerLaufen();
        if (k == L'p') return 0;   // keine Vorschau im kleinen Fenster der Einstellungen
        if (a1 == L"/muster") { musterModus = true; musterAb = GetTickCount64(); }
        else if (k == L'c') { MessageBoxW(nullptr, T(L"Glowgraph wird über sein Symbol im Infobereich der Taskleiste eingestellt.", L"Glowgraph is set up from its icon in the taskbar notification area."), L"Glowgraph", MB_OK | MB_ICONINFORMATION); return 0; }
    }
    HANDLE einmal = CreateMutexW(nullptr, TRUE, L"Local\\GlowgraphWindows");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // neuer Start löst die laufende Fassung ab (bequem nach einem Update)
        HWND alt = FindWindowW(L"GlowgraphHaupt", nullptr);
        if (alt) { DWORD_PTR r; SendMessageTimeoutW(alt, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 5000, &r); }
        DWORD w = WaitForSingleObject(einmal, 8000);
        if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) return 0;
        protokoll(L"Vorherige Fassung beendet");
    }
    protokoll(std::wstring(L"Start ") + GG_VERSION + L" (" + nameVon(exePfad()) + L")");
    WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc = {}; wc.lpfnWndProc = hauptProc; wc.hInstance = hi; wc.lpszClassName = L"GlowgraphHaupt";
    RegisterClassW(&wc);
    WNDCLASSW ws = {}; ws.lpfnWndProc = schirmProc; ws.hInstance = hi; ws.lpszClassName = L"GlowgraphSchirm"; ws.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&ws);
    haupt = CreateWindowExW(WS_EX_TOOLWINDOW, L"GlowgraphHaupt", L"Glowgraph", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, hi, nullptr);
    ChangeWindowMessageFilterEx(haupt, WM_TASKBARCREATED, MSGFLT_ALLOW, nullptr);
    WTSRegisterSessionNotification(haupt, NOTIFY_FOR_THIS_SESSION);
    RegisterPowerSettingNotification(haupt, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
    std::wstring f;
    if (!grafik.starten(f)) { protokoll(L"Direct3D nicht verfügbar: " + f); MessageBoxW(nullptr, (L"Direct3D 11: " + f).c_str(), L"Glowgraph", MB_ICONERROR); return 1; }
    protokoll(L"Grafik: " + grafik.adapter);
    takt = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!takt) takt = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    taktSetzen(500);
    formRegeln.umriss = einstLesen(L"form_umriss", L"1") == L"1";
    formRegeln.dichte = einstLesen(L"form_dichte", L"1") == L"1";
    formRegeln.ring = einstLesen(L"form_ring", L"1") == L"1";
    aussehenLaden();
    trayAnlegen();
    { std::wstring as = einstLesen(L"autostart");
      if (as == L"1" && (!autostartAn() || kleinschreibung(regLesen(HKEY_CURRENT_USER, RUN, L"Glowgraph")) != kleinschreibung(L"\"" + exePfad() + L"\""))) autostartSetzen(true);
      else if (as == L"0" && autostartAn()) autostartSetzen(false); }
    { std::wstring sc = einstLesen(L"schoner");
      if (!sc.empty() && _wtoi(sc.c_str()) != schonerMinuten()) schonerSetzen(_wtoi(sc.c_str())); }
    scrAktualisieren();
    std::wstring v = einstLesen(L"vault");
    if (v.empty()) { auto b = VaultLeser::bekannteVaults(); if (!b.empty()) { v = b[0]; einstSchreiben(L"vault", v); protokoll(L"Vault aus Obsidian übernommen"); } }
    quelle.beiNeu = neueDaten;
    if (!v.empty()) quelle.wechseln(v);
    aufbauen();
    symbolAktualisieren();
    if (!v.empty()) quelle.pruefenImHintergrund(haupt, WM_GG_QUELLE);
    else ordnerWaehlen();
    SetTimer(haupt, T_VAULT, 15000, nullptr);
    SetTimer(haupt, T_SICHT, 1000, nullptr);
    SetTimer(haupt, T_RAND, 3000, nullptr);
    SetTimer(haupt, T_STATISTIK, 60000, nullptr);
    statistik();
    MSG msg;
    while (true) {
        DWORD r = MsgWaitForMultipleObjectsEx(1, &takt, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { CloseHandle(einmal); return 0; }
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
        if (r == WAIT_OBJECT_0 && taktMs == 0) { bildZeichnen(); naechstesBildPlanen(); }
    }
}
