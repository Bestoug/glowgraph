// Glowgraph für Windows – Menü im Infobereich als eigenes Panel (Direct2D), im Stil der Laterne.
#pragma once
#include "gg.h"

struct MenueDaten {
    std::wstring vault;          // Anzeigename
    size_t notizen = 0, verbindungen = 0;
    std::wstring status;         // z. B. „Läuft · 30 Bilder/s · 2 Monitore“
    bool laeuft = true;
    bool autostart = false, sperrbild = false;
    int schoner = 0;             // Minuten, 0 = aus
    bool umriss = true, dichte = true, ring = true;
    std::vector<std::wstring> vaults; int vaultAktiv = -1;   // bekannte Vaults (Anzeigenamen)
    int grund = 0, punkte = 0, ringFarbe = 0, tempo = 1, fps = 30;
    int sync = 0; std::wstring syncDetail; double fpsIst = 0;   // 0 aktuell, 1 Hinweis, 2 Problem
    std::wstring version;
};
enum MenueAktion { MA_VAULT = 1, MA_AUTOSTART, MA_SPERRBILD, MA_SCHONER, MA_SCHONER_JETZT, MA_STANDBILD, MA_ENDE, MA_PROTOKOLL, MA_FORM, MA_VAULT_WAHL, MA_ORDNER, MA_STIL, MA_TEMPO, MA_FPS };

// öffnet das Panel über der Taskleiste beim Mauszeiger; holen liefert den aktuellen Stand, ausfuehren führt eine Aktion aus
void menuePanelOeffnen(HINSTANCE inst, std::function<MenueDaten()> holen, std::function<void(int aktion, int wert)> ausfuehren);
void menuePanelSchliessen();
bool menuePanelOffen();
HWND menuePanelFenster();
// zeichnet das Panel ohne Fenster in eine PNG-Datei (Prüfbild); reiter 0/1, vaultOffen, hinweis = Abgleich-Hinweis zeigen
bool menueBildSpeichern(const std::wstring& datei, const MenueDaten& d, int reiter, bool vaultOffen, bool hinweis);   // für Dialoge, die das Panel als Besitzer brauchen
