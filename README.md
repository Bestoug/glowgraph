<p align="center">
  <img src="bilder/banner.png" alt="Glowgraph – your Obsidian vault as a living desktop" width="100%">
</p>

<p align="center">
  <b>Your Obsidian vault as a living, glowing desktop on the Mac.</b><br>
  Native, quiet, private. Built for people who keep their notes open all day and like to look at them.
</p>

<p align="center">
  <a href="https://github.com/Bestoug/glowgraph/releases/latest"><b>Download for macOS</b></a> ·
  <a href="#windows"><b>Windows</b></a> ·
  <a href="#features">Features</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#privacy">Privacy</a> ·
  <a href="#install">Install</a> ·
  <a href="#deutsch">Deutsch</a>
</p>

<p align="center">
  <img src="bilder/vorschau.gif" alt="Glowgraph in motion: points of light, threads between them, a new note glowing up" width="88%">
  <br><sub>Example vault with invented notes. Real speed, recorded from the app's own renderer.</sub>
</p>

---

## What it is

Glowgraph turns the graph of your [Obsidian](https://obsidian.md) vault into your desktop. Every note becomes a soft point of light, and every `[[link]]` becomes a thin thread that sparks run along. The whole sculpture turns slowly, like a lantern.

The picture is not a screenshot. It reads your vault folder directly and keeps up with you, so the desktop grows a little every time you write.

It's a small native Mac app, under 2 MB, that lives in your menu bar. It doesn't need Obsidian to be running, and it never touches the network.

## Why another wallpaper app?

Live wallpapers usually play a video or render a web page behind your windows. A web page in particular keeps a whole browser engine busy all day. That costs memory and battery for something you mostly see out of the corner of your eye.

Glowgraph draws directly with Apple's Metal at a calm 30 frames per second. It stops drawing completely whenever your desktop is covered, and it uses a fraction of the resources. See the [measurements](#performance) below.

## Features

### A desktop that grows with your notes
- **Live**: new notes and links show up within seconds. There is nothing to export or refresh.
- **New notes glow up**: a fresh note lights up softly and settles in. Several new notes take turns, and a brand-new folder glows a little brighter.
- **Brightness by content**: longer notes shine a bit brighter and larger. The range is capped, so one giant note never outshines everything else.
- **Stable layout**: each note keeps its place between restarts, so your sculpture stays recognisable. A note that gets its first link finds its spot in the web.
- **Smooth changes**: when notes come or go, the sculpture doesn't jump. Everything glides to its new place over a couple of seconds, new notes grow in, and new links fade in.
- **Lonely notes stay visible**: notes without any links form a loose ring around the sculpture.
- **Colour by folder**: each top-level folder gets its own calm colour from a fixed palette.

### Made to stay in the background
- **Works around the menu bar and the Dock**: the sculpture centres itself in the free area of each screen. When the Dock moves to another display, it glides over slowly instead of jumping.
- **Every display**: one view per screen. It only rebuilds when your screens really change, not on every Dock wobble.
- **Pauses when hidden**: nothing is drawn while a full-screen app or your windows cover the desktop.
- **Built-in screen saver**: after 2, 5, 10, 15 or 30 minutes idle (your choice), with a gentle fade. It won't start while a video keeps the display awake, and any key or mouse movement ends it.
- **Lock screen too**: Glowgraph sets a still image of your vault as the real desktop picture, so the lock screen shows your notes instead of black. It is refreshed at most every 10 minutes and only the last two images are kept.
- **Open at login**: one tick in the menu.

### Respectful by design
- **No network access at all**: no account, no analytics, no update pings.
- **Read-only**: it reads `.md` files and never writes to your vault.
- **Small and native**: Swift and Metal, no Electron and no web view. The app is under 2 MB.
- **English and German**: the menu follows your system language.

## Performance

Measured with macOS Activity Monitor on a MacBook Pro (Apple silicon) with a real vault of about 260 notes. All figures are from the author's machine and are not a benchmark suite.

| | Memory | CPU | Setup |
|---|---|---|---|
| **Glowgraph** | **70–72 MB** | **≈ 2.5–9 %** | 30 fps; one display at the low end, MacBook display plus an external 2560×1440 screen at the high end |
| Same graph rendered in a web view (WebKit) | ≈ 350 MB | ≈ 72 % | 60 fps, the author's earlier web-based version |
| Same graph as a web page through a website-wallpaper app | ≈ 794 MB | ≈ 37 % (graphics process) | before switching to Glowgraph |

CPU is the share of one core, taken as CPU time over several minutes. Some figures were measured with the identical renderer shortly before the app got its public name; the latest run of Glowgraph itself came out at about 4 % CPU and 5 % GPU. Memory is "Physical memory" in Activity Monitor's process info. The two-display number covers both screens together, since each display gets its own view.

## Privacy

- **Reads** only the vault folder you choose, plus Obsidian's own list of vaults (`~/Library/Application Support/obsidian/obsidian.json`), which it uses to find your vault automatically.
- **Writes** only:
  - its settings,
  - the remembered positions of the points (`~/Library/Application Support/Glowgraph/`),
  - a small log with times and counts and no note names,
  - the still images (`~/Pictures/Glowgraph/`).
- **Note contents** are only scanned for `[[links]]` and are never stored anywhere.
- **Network**: none. You can check: the code has no networking at all.

## Install

1. Download **Glowgraph.zip** from the [latest release](https://github.com/Bestoug/glowgraph/releases/latest) and unzip it.
2. Move **Glowgraph.app** into your *Applications* folder.
3. Open it. Glowgraph isn't notarized by Apple yet, so macOS will refuse the first time. Open **System Settings → Privacy & Security**, scroll down and click **Open Anyway** next to Glowgraph. You only need to do this once.
4. A small lantern appears in your menu bar. Glowgraph picks the vault Obsidian last had open. To use a different one, choose **Vault → Choose folder …**.
5. Optional: tick **Open at login**.

**Requirements:** macOS 14 Sonoma or newer and a Mac with Apple silicon (M1 or later).

## The menu

| Item | What it does |
|---|---|
| *Vault name: number of notes* | Shows what Glowgraph is reading. |
| Vault | Switches between the vaults Obsidian knows, or picks any folder. |
| Screen saver | Off, or after 2–30 minutes idle. *Start now* shows it right away. |
| Refresh still image | Sets a fresh lock-screen image immediately. |
| Open at login | Starts Glowgraph with your Mac. |
| About Glowgraph | Version and licence. |
| Quit Glowgraph | Closes the app. |

## How the graph is built

- **Links** are counted the way Obsidian counts them: both [[wikilinks]] (with folders, aliases and headings) and standard Markdown links to your notes. Links to websites and links inside code blocks are ignored.
- **Hidden folders** such as `.obsidian`, `.trash` and `.git` are skipped.
- **Brightness and size** come from a note's length, on a log scale between the 10th and 95th percentile of your vault.
- **The layout** is a small force simulation (repulsion, springs and a pull to the centre), computed once and then remembered.
- **Changes** are picked up with a cheap check of file names, sizes and dates every 15 seconds. Only when something changed are the notes read again, in the background.

## Build it yourself

All you need is Apple's command line tools (`xcode-select --install`). No Xcode project is required.

```sh
git clone https://github.com/Bestoug/glowgraph.git
cd glowgraph
./bauen.sh build
open build/Glowgraph.app
```

A small self-test checks the vault reader against an invented example vault:

```sh
xcrun swiftc -O Quellen/Kern/*.swift Werkzeuge/vaultpruefung/main.swift -o vaultpruefung && ./vaultpruefung
```

## Windows

Glowgraph also runs on Windows 11 (64-bit). Windows 10 may work but hasn't been tested. It's the same idea and the same layout maths, rewritten natively in C++ with Direct3D 11: one `Glowgraph.exe` of about 700 KB, no installer and no runtime to install.

**Download:** [`Glowgraph.exe`](https://github.com/Bestoug/glowgraph/releases/download/windows-v0.2.3/Glowgraph.exe) from the [Windows release](https://github.com/Bestoug/glowgraph/releases/tag/windows-v0.2.3).

1. Put `Glowgraph.exe` in a folder of your choice, for example `Documents\Glowgraph`, and start it.
2. The file isn't code-signed yet, so Windows SmartScreen will warn you the first time. Click **More info → Run anyway**. You only need to do this once.
3. A small icon appears in the notification area of the taskbar (it may be hidden behind the arrow). Click it to open the menu.

**What's different on Windows:**
- **Wide and flat**: the sculpture is turned so its flattest side faces you and is fitted into the free area above the taskbar, on every display.
- **Games stay smooth**: a full-screen game or video pauses only the display it covers. The other displays keep moving.
- **Menu with two tabs**: *General* (vault, open at login, lock screen, screen saver, motion, frames per second) and *Look* (background, note colours, loose-note colours, shape).
- **Calm presets instead of a colour picker**: five dark backgrounds, six note colours and six colours for loose notes, each with a name. They're chosen to work together and to stay distinguishable for colour-blind eyes.
- **Speed and frame rate**: motion *Slow*, *Calm* or *Lively*; 15, 30, 60 or 120 frames per second, with the measured rate shown next to it.
- **Shape rules**, each switchable: a calm elliptical outline, balanced brightness for large vaults, and loose notes on a flat ring.
- **Sync status**: if your vault is a Git repository (for example with the Obsidian Git plugin), the status dot shows whether it's up to date. It's a filled dot when everything is fine and a ring with a word when something needs attention, such as an unfinished merge or no sync for a while. Hover over it for details. Glowgraph only reads a few files in `.git` for this and never runs Git or touches the network.
- **Screen saver and lock screen** work as on the Mac. The screen saver is a real Windows screen saver.

**Measured** on a desktop PC (Ryzen 5 7500F, Radeon RX 9070 XT) with two 1920×1080 displays and a vault of about 1,850 notes: 30 frames per second at about 6.5 % of one CPU core and about 100 MB of memory. These are the author's own measurements, not a benchmark suite.

**Privacy on Windows:** it reads your vault folder, Obsidian's list of vaults (`%APPDATA%\obsidian\obsidian.json`) and, for the sync status, a few files in the vault's `.git` folder. It writes its settings, layout and a small log to `%APPDATA%\Glowgraph`, still images to `Pictures\Glowgraph`, a copy of itself as the screen saver to `%LOCALAPPDATA%\Glowgraph`, and the usual registry entries for open at login and the screen saver. No network.

**Build it yourself** on Linux or WSL with mingw-w64 (`sudo apt install mingw-w64`):

```sh
./windows/bauen.sh build
```

The Windows version is younger than the Mac app. Feedback is welcome.

## FAQ

**Is this an Obsidian plugin?**
No. It's a separate Mac app that reads the same folder Obsidian uses, so it works even while Obsidian is closed.

**Will it slow down my Mac or drain my battery?**
It's designed not to: 30 fps, no drawing while the desktop is hidden, and no web engine. See the [numbers](#performance).

**Does it work with iCloud, Obsidian Sync or Git?**
Yes. Glowgraph just reads the local folder, however it gets synced.

**Big vaults?**
Up to 20,000 notes are read. Very large vaults should work, but they've only been tested with a few hundred notes so far, so feedback is welcome.

**Intel Macs or Windows?**
Windows: yes, see [Windows](#windows). Intel Macs: not yet.

## Licence

MIT, see [`LICENSE`](LICENSE). Use it, change it, share it.

Glowgraph is an independent project. It is not affiliated with or endorsed by Obsidian. "Obsidian" is a trademark of Dynalist Inc.

<p align="center">
  <br>
  <img src="bilder/bestougstudio.png" alt="BestougStudio" width="300"><br>
  <sub>Made with care by <b>BestougStudio</b></sub>
</p>

---

## Deutsch

**Dein Obsidian-Vault als lebendiger Schreibtisch auf dem Mac.** Jede Notiz ist ein weicher Lichtpunkt, jeder `[[Link]]` ein feiner Faden, über den Funken wandern. Das Ganze dreht sich langsam wie eine Laterne.

**Warum Glowgraph?** Die meisten Live-Hintergründe spielen ein Video ab oder zeigen eine Webseite. Das hält den ganzen Tag einen Browser beschäftigt. Glowgraph zeichnet direkt mit Metal, ruhig mit 30 Bildern pro Sekunde. Es pausiert, sobald der Schreibtisch verdeckt ist, und braucht rund 70 MB Arbeitsspeicher statt mehrerer hundert, bei wenigen Prozent CPU.

**Was es kann:**
- Neue Notizen erscheinen live und leuchten kurz sanft auf.
- Ändert sich der Vault, springt nichts: Die Skulptur gleitet in Ruhe an ihre neue Form.
- Längere Notizen leuchten etwas heller, aber begrenzt.
- Es weicht Menüleiste und Dock aus und gleitet langsam hinterher, wenn das Dock den Bildschirm wechselt.
- Jeder Bildschirm bekommt eine eigene Ansicht.
- Eigener Bildschirmschoner und ein Standbild für den Sperrbildschirm.
- Kein Netz, kein Konto, keine Statistik. Glowgraph liest nur deinen Vault-Ordner und schreibt nie hinein.

**Installieren:**
1. `Glowgraph.zip` aus dem [neuesten Release](https://github.com/Bestoug/glowgraph/releases/latest) laden und entpacken.
2. `Glowgraph.app` in *Programme* ziehen.
3. Öffnen. Beim ersten Mal unter **Systemeinstellungen → Datenschutz & Sicherheit** auf **Trotzdem öffnen** klicken.
4. Glowgraph sitzt in der Menüleiste und nimmt den Vault, den Obsidian zuletzt offen hatte. Einen anderen wählst du über **Vault → Ordner wählen …**.

Voraussetzung: macOS 14 oder neuer und ein Mac mit Apple-Chip.

**Windows:** Glowgraph gibt es auch für Windows 11 als einzelne `Glowgraph.exe` ([Download](https://github.com/Bestoug/glowgraph/releases/tag/windows-v0.2.3)). Weil die Datei noch nicht signiert ist, warnt Windows beim ersten Start: **Weitere Informationen → Trotzdem ausführen**. Das Menü sitzt im Infobereich der Taskleiste, mit ruhigen Farbvorlagen, wählbarer Bewegung und Bildrate und einem Punkt, der zeigt, ob dein Vault auf dem neuesten Stand ist.
