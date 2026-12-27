Installiere für mich die Koop-Mod „HM Co-op" für HITMAN World of Assassination auf diesem Windows-PC. Arbeite die Schritte der Reihe nach ab und erkläre mir am Ende kurz auf Deutsch, was du gemacht hast.

Quelle (nur diese verwenden):
- Projekt: https://github.com/skbenni/story-koop
- Datei: https://github.com/skbenni/story-koop/releases/download/v0.15.0-hm1/HM-Co-op-0.15.0-hm1.zip
- SHA-256: 0339845c949539906f759509563d3fad985241a8fbe95801e373d2355bf27de1

Schritte:
1. Prüfe, ob HITMAN3.exe läuft. Wenn ja, bitte mich, das Spiel zu schließen, und warte. Beende es nicht selbst.
2. Finde den Spielordner. Steam: Lies den Steam-Pfad aus der Registry (HKCU\Software\Valve\Steam, Wert SteamPath) und alle Bibliotheken aus steamapps\libraryfolders.vdf, dann suche steamapps\common\HITMAN 3\Retail\HITMAN3.exe. Epic: Sieh in C:\ProgramData\Epic\EpicGamesLauncher\Data\Manifests nach. Findest du nichts, frag mich nach dem Ordner. Die Game-Pass-Version geht nicht: dann abbrechen.
3. Prüfe die Dateiversion von HITMAN3.exe. Erwartet wird 3.300.1. Bei einer anderen Version sag mir Bescheid und frag, bevor du weitermachst.
4. Lade die ZIP-Datei in einen neuen, leeren Ordner in meinem Download-Ordner und vergleiche die SHA-256-Prüfsumme. Stimmt sie nicht, sofort abbrechen und nichts installieren.
5. Entpacke sie dort und lies LIESMICH.txt.
6. Sieh im Retail-Ordner des Spiels nach, ob es dort schon mods.ini, dinput8.dll, ZHMModSDK.dll oder einen Ordner mods gibt. Wenn ja, sichere diese Dateien zuerst in einen Ordner „HM-Co-op-Sicherung" neben dem entpackten Ordner. Eine ältere Fassung heißt „Story-Koop" und hat dieselbe Datei mods\HitmanCoop.dll: Die darf nach der Sicherung ersetzt werden. Liegen dort andere Mods, nenne sie mir und frag, bevor du etwas überschreibst.
7. Kopiere den INHALT des entpackten Ordners „Retail" in den Retail-Ordner des Spiels. Gab es schon eine mods.ini, ersetze sie nicht, sondern ergänze nur die Zeile [HitmanCoop], falls sie fehlt.
8. Vergleiche danach jede kopierte Datei mit dem Original (außer einer ergänzten mods.ini).

Regeln:
- Lösche und ändere sonst nichts, auch keine Spielstände.
- Schalte Virenscanner, Firewall oder andere Schutzfunktionen nicht ab und lege keine Ausnahmen an. Wird eine Datei blockiert, stopp und sag mir, welche.
- Braucht das Kopieren Adminrechte, frag mich vorher.
- Starte das Spiel nicht selbst.

Erklär mir zum Schluss: wo die Mod liegt, wie ich sie wieder entferne und wie wir zusammen spielen (beide dieselbe Mission starten, F2 drücken, einer klickt „Host" und lädt den anderen über „Invite" ein, der andere nimmt an).
