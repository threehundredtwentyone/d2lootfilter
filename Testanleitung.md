# D2 Lootfilter für den Test mit 1.13c und PlugY

Der lokale Branch `test/filter-workflow` enthält eine Win32-Testversion. Die automatisierten Tests verwenden simulierte Spielaufrufe und englische Gegenstandsnamen. Der Test im laufenden Spiel steht noch aus.

## Einrichtung in der Testkopie

1. Spiel beenden, die bisherige `d2lootfilter.dll` der Testkopie sichern und dort gegen die Test-DLL austauschen. Die PDB gehört zur Fehlersuche und kann separat aufbewahrt werden.
2. Die bestehende `item.filter` und `d2lootfilter.ini` behalten. Den Ordner `profiles` neben die von `Path` bezeichnete Filterdatei legen. Bei einem anderen Dateinamen die letzte Zeile in `farming.filter` entsprechend anpassen.
3. Zum Zurückwechseln das Spiel beenden und die gesicherte DLL wiederherstellen. Der Standardfilter enthält keine neuen Anweisungen.

## Bedienung und kurzer Spieltest

- **Alt** zeigt die Namen der laut Filter sichtbaren Bodenfunde. **Ende** gedrückt halten, um auch ausgeblendete Gegenstände einzublenden. **Alt + Ende** kombiniert beides. Ende loslassen oder das Fenster wechseln und prüfen, ob der Filter wieder greift. Debug-Modus, Soundregeln und Chat bleiben unabhängig davon. Die optionale Einstellung `RevealKey=35` unter `[Setting]` entspricht Ende, `RevealKey=0` deaktiviert die Funktion.
- **/profile farming** lädt `profiles/farming.filter`. Das Beispiel ergänzt das Itemlevel bei seltenen und einzigartigen Gegenständen. Anschließend wendet es über `Include "../item.filter"` die gewohnten Regeln an. Spätere Namensersetzungen können den Zusatz überschreiben.
- **/profile** meldet das aktuelle Profil. **/profile default** kehrt zur Basisdatei zurück. Beim nächsten Spielstart gilt wieder der Standard. Profilnamen dürfen aus 1 bis 64 Buchstaben von A bis Z, Ziffern, Unterstrichen oder Bindestrichen bestehen.
- **/reload** oder **Strg + R** lädt das aktive Profil samt eingebundener Dateien erneut. Auf dem Boden liegende Gegenstände sollen keine erneuten Chatmeldungen auslösen.
- **/profile fehlt** prüft die Fehlerbehandlung, sofern dieses Profil nicht existiert. Die vorherige Auswahl und die Darstellung müssen erhalten bleiben. Beim ersten Start mit fehlerhaftem Filter bleibt der Loot ungefiltert. Nach der Korrektur erneut **/reload** eingeben.
- **/debug** nennt die Regelnummern nach dem Einfügen aller Dateien. **/test 123** zeigt für eine vorhandene Regel am Gegenstand unter dem Mauszeiger auch die ursprüngliche Datei und Zeile.

## Eigene Filter aufteilen

`Include` steht zwischen abgeschlossenen Blöcken. Relative Pfade beziehen sich auf die einbindende Datei. Die Reihenfolge zählt. Ein Treffer ohne `Continue` beendet die Auswertung auch über Dateigrenzen hinweg. Jeder Stilname und `PlayHiddenDrops` dürfen im gesamten Profil jeweils nur einmal definiert werden. Bis zu 16 Dateien können ineinander verschachtelt werden.

Fehlende Dateien, ungültige Ausdrücke, unbekannte Variablen und rekursive Verweise brechen den Ladeversuch ab. Der erste erkannte Fehler erscheint im Spiel und bei Schreibzugriff in `d2lootfilter-errors.log`. Bei lokalisierten Spielversionen müssen die verwendeten Gegenstandsnamen zu den Spieltabellen passen.
