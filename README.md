# Story-Koop

HITMAN World of Assassination zu zweit spielen, mit Schwerpunkt auf Story-Missionen.

> **Veränderte Fassung, nicht das offizielle HITMAN Co-op.** Sie basiert auf
> [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop) und wird von
> Jordan Rodrigues weder erstellt noch unterstützt oder empfohlen. Bitte melde Fehler dieser Fassung
> nicht dort. Wer die offizielle Mod möchte, bekommt sie im verlinkten Projekt.
> Ein Fanprojekt, nicht von IO Interactive.

**[Download 0.15.0-story3](../../releases/tag/v0.15.0-story3)** für Windows, Steam oder Epic, Spielversion 3.300.1.
Beide Spieler brauchen genau dieselbe Version.

## Teststand

Start und Koop-Fenster liefen im echten Spiel mit der Vorversion story2; story3 ändert danach nur
Namen und Texte. Kern-, Plugin- und Netzwerktests bestehen. **Eine ganze Mission zu zweit ist noch
nicht getestet.** Sichert eure Spielstände.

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
- Auto-Update auf das Original ist aus. Name und Hinweise geändert.

## Bauen

Siehe [BUILDING.md](BUILDING.md). Setup, Installer und CI des Originals sind hier nicht enthalten.
Liegt der Ordner unter `%TEMP%`, immer mit `--clean-first` bauen, sonst mischt MSBuild alte und neue Teile.

## Lizenz und Credits

GPL-3.0 mit Zusatzbedingungen, siehe [LICENSE](LICENSE), [CREDITS.md](CREDITS.md) und
[DISCLAIMER.md](DISCLAIMER.md). Basiert auf [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK).
