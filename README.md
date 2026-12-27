# Story-Koop

HITMAN World of Assassination zu zweit spielen, mit Schwerpunkt auf Story-Missionen.

> **Veränderte Fassung, nicht das offizielle HITMAN Co-op.** Sie basiert auf
> [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop) und wird von
> Jordan Rodrigues weder erstellt noch unterstützt oder empfohlen. Bitte melde Fehler dieser Fassung
> nicht dort. Wer die offizielle Mod möchte, bekommt sie im verlinkten Projekt.
> Ein Fanprojekt, nicht von IO Interactive.

**[Download 0.15.0-story5](../../releases/tag/v0.15.0-story5)** für Windows, Steam oder Epic, Spielversion 3.300.1.
Beide Spieler brauchen genau dieselbe Version.

## Teststand

story5 lief mit einem Test-Bot als zweitem Spieler im echten Spiel (Paris und Trainingsgelände):
speichern, laden, neu starten, Menüs, Kills, Kleidung und Gegenstände. **Mit zwei echten Spielern ist
diese Version noch nicht getestet**, eine ganze Mission bis zum Ende auch nicht.
Sichert eure Spielstände.

## Installieren

Von Hand: ZIP entpacken, den Inhalt von `Retail` in `...\HITMAN 3\Retail` kopieren, Details in der
`LIESMICH.txt`. Oder [PROMPT.md](PROMPT.md) einer KI geben, die auf dem PC arbeiten kann.

## Spielen

1. Beide starten dieselbe Mission (beide müssen den Ort besitzen).
2. F2 drücken. Einer klickt HOST und dann INVITE neben dem Steam-Freund, der andere nimmt an.

## Änderungen (Dezember 2026)

Grundlage: [Fork von Aaron3219](https://github.com/Aaron3219/hitman-coop), Commit `07f196e`.

- Missionsobjekte des Partners gehen nicht mehr verloren, wenn er sie 10 Sekunden lang nicht annehmen
  konnte (`core/include/coop/MissionQueue.h`).
- Missionsschritte haben ein eigenes Nachrichtenlimit und werden nicht mehr mit Zonenmeldungen verworfen.
- Entfernen von Gegenständen und Markierungen an Wänden auf 3.300.1, aus der Beta 0.16.0 des Originals.
- Ein Neustart für den Partner wartet, bis das sicher ist, aus dem
  [Fork von axrzw](https://github.com/axrzw/hitman-coop) (`c95d827`).
- **Der Host speichert für beide.** Zu jedem Spielstand des Hosts (von Hand und automatisch) merkt sich die
  Mod Kleidung, Gegenstände und Ort des Partners, wer tot ist, Leichen und Missionsfortschritt. Lädt der
  Host ihn, sind beide wieder auf diesem Stand. Die Dateien liegen beim Host in `Retail\mods\story-koop-saves`.
  Spielstände von vor story5 haben den Teil des Partners nicht.
- Fliegt der Partner raus und kommt zurück, bekommt er Kleidung, Gegenstände und Ort wieder.
- Das Menü des einen hält das Spiel des anderen nicht mehr an (in den Einstellungen umschaltbar).
- Nur der Neustart des Hosts startet beide neu.
- Der Hänger nach dem Laden ist kürzer, und die Maus bleibt nicht mehr in einer Bildschirmhälfte hängen.
- Lädt der Partner selbst einen Spielstand, spielt der Host weiter. Wer geladen hat, bekommt
  danach mitgeteilt, wer beim anderen tot oder bewusstlos ist und welche Missionsobjekte da sind.
- Auto-Update auf das Original ist aus. Name und Hinweise geändert.

## Bauen

Siehe [BUILDING.md](BUILDING.md). Setup, Installer und CI des Originals sind hier nicht enthalten.
Liegt der Ordner unter `%TEMP%`, immer mit `--clean-first` bauen, sonst mischt MSBuild alte und neue Teile.

## Lizenz und Credits

GPL-3.0 mit Zusatzbedingungen, siehe [LICENSE](LICENSE), [CREDITS.md](CREDITS.md) und
[DISCLAIMER.md](DISCLAIMER.md). Basiert auf [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK).
