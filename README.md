# HM Co-op

HITMAN World of Assassination zu zweit spielen, mit Schwerpunkt auf Story-Missionen.

> Hieß bis story5 „Story-Koop“.
>
> **Veränderte Fassung, nicht das offizielle HITMAN Co-op.** Sie basiert auf
> [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop) und wird von
> Jordan Rodrigues weder erstellt noch unterstützt oder empfohlen. Bitte melde Fehler dieser Fassung
> nicht dort. Wer die offizielle Mod möchte, bekommt sie im verlinkten Projekt.
> Ein Fanprojekt, nicht von IO Interactive.

**[Download 0.15.0-hm1](../../releases/tag/v0.15.0-hm1)** für Windows, Steam oder Epic, Spielversion 3.300.1.
Beide Spieler brauchen genau dieselbe Version.

## Teststand

hm1 lief mit einem Test-Bot als zweitem Spieler im echten Spiel (Trainingsgelände und die drei
Zusatzmissionen unten): speichern, laden, neu starten, Rausfliegen und Zurückkommen, Kills, Missionsziele,
Leichen, Kleidung und Gegenstände. **Mit zwei echten Spielern ist
diese Version noch nicht getestet**, eine ganze Mission bis zum Ende auch nicht.
Sichert eure Spielstände.

## Installieren

Von Hand: ZIP entpacken, den Inhalt von `Retail` in `...\HITMAN 3\Retail` kopieren, Details in der
`LIESMICH.txt`. Oder [PROMPT.md](PROMPT.md) einer KI geben, die auf dem PC arbeiten kann.

## Spielen

1. Beide starten dieselbe Mission (beide müssen den Ort besitzen).
2. F2 drücken. Einer klickt „Host“ und dann „Invite“ neben dem Steam-Freund, der andere nimmt an.

## Zusatzmissionen

HM Co-op funktioniert auch in **Traditions of the Trade 1.0.0** von TEAM TRADITIONS: drei neue Missionen im
Hotel in Budapest (Nacht, Tag, „Conventions of the Craft“). Man braucht dafür den Ort Bangkok.
Die Mission gehört nicht zu diesem Projekt und ist hier nicht enthalten.

Beide Spieler installieren sie, bei geschlossenem Spiel:

1. [Simple Mod Framework 3](https://github.com/hitman-rs/simple-mod-framework/releases) (`Windows.zip`) in einen neuen Ordner
   im Spielordner entpacken, zum Beispiel `...\HITMAN 3\Simple Mod Framework`, und starten.
2. [`mod.framework.7z`](https://github.com/kercyx/Tradition-of-the-Trade/releases) dort als Mod hinzufügen und einschalten,
   in den Optionen der Mission **Play offline** anhaken, dann Deploy.
3. HITMAN **offline** spielen (unten steht dann „Go Online“): Online zeigt das Spiel nur die Orte vom Server.
   Unter Destinations steht jetzt **Budapest**, gleich nach Hokkaido. HM Co-op selbst braucht weiter Internet.
   Falls das Spiel immer online startet: Internet beim Start kurz trennen und danach wieder verbinden
   (diesen Weg haben wir nicht getestet).

Getestet mit Framework 3.0.7. Nach einem Spiel-Update muss man neu „Deploy“ drücken.

## Änderungen (Dezember 2026)

Grundlage: [Fork von Aaron3219](https://github.com/Aaron3219/hitman-coop), Commit `07f196e`.

- Fenster (F2), Anzeige im Spiel und Pausenbild neu gestaltet: Blau bist du, Lila ist dein Partner,
  Gold heißt warten, Rot heißt Problem. Neuer Name.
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
