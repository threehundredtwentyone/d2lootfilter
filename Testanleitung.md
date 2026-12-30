# D2 Lootfilter für den Test mit 1.13c und PlugY

Der lokale Branch `test/filter-workflow` enthält eine Win32-Testversion. Die automatisierten Tests verwenden simulierte Spielaufrufe und englische Gegenstandsnamen. Der Test im laufenden Spiel steht noch aus.

## Einrichtung in der Testkopie

1. Spiel beenden, die bisherige `d2lootfilter.dll` der Testkopie sichern und dort gegen die Test-DLL austauschen. Die PDB gehört zur Fehlersuche und kann separat aufbewahrt werden.
2. Die bestehende `item.filter` und `d2lootfilter.ini` behalten. Den Ordner `profiles` neben die von `Path` bezeichnete Filterdatei legen. Bei einem anderen Dateinamen die letzte Zeile in `farming.filter` entsprechend anpassen.
3. Zum Zurückwechseln das Spiel beenden und die gesicherte DLL wiederherstellen. Der Standardfilter enthält keine neuen Anweisungen.

## Bedienung und kurzer Spieltest

### Mit einer Hand zwischen drei Ansichten wechseln

Auf dem geprüften 1.13c-Client ist der Schalter standardmäßig aktiv. Die **linke Alt-Taste** kurz drücken und wieder loslassen. Die rechte Hand kann an der Maus bleiben.

| Tastendruck | Sichtbare Namen am Boden |
|---|---|
| 1. Alt | Alle laut Filter sichtbaren Funde |
| 2. Alt | Alle Funde einschließlich ausgeblendeter Gegenstände |
| 3. Alt | Daueranzeige aus, Filter aktiv. Namen beim Überfahren wie gewohnt |

Danach beginnt der Durchlauf von vorn. Die Umschaltung ändert weder Chat- noch Soundregeln. AltGr und Tastenkombinationen schalten nicht weiter.

**Inventar und Händler** — Ist nur das Inventar geöffnet, bleiben links die Bodennamen gemäß der gewählten Alt-Stufe sichtbar. Rechts kannst du die Tooltips deiner Ausrüstung und der Gegenstände im Rucksack lesen. Mit der linken Alt-Taste kannst du die Stufe auch bei offenem Inventar wechseln. Beim Händler, an der Truhe und in anderen Seitenfenstern pausiert die Bodenanzeige. Das gilt auch, wenn der Filter das Inventar nicht sicher erkennt. Beim Schließen der Fenster bleibt die Auswahl erhalten, auch mit Escape. Escape in der freien Spielwelt und der Wechsel in ein anderes Programm setzen die Daueranzeige zurück.

**Spieltest für Tooltips** — Lege einen sichtbaren und einen vom Filter ausgeblendeten Gegenstand auf den Boden. Öffne das Inventar und halte die Maus über einen Gegenstand im Rucksack. Schalte mit der linken Alt-Taste von „Aus“ über „Gefiltert“ und „Alle“ zurück zu „Aus“. Links sollten nacheinander ein Name, beide Namen und dann keine dauerhaften Namen erscheinen. Der Tooltip soll dabei sichtbar bleiben und beim Wechsel zu einem Ausrüstungsteil mitwechseln. Prüfe in beiden aktiven Stufen auch die Tooltips beim Händler und an der Truhe. Schließe die Fenster einmal mit Escape und einmal per Mausklick. Danach sollte die jeweils gewählte Stufe wieder sichtbar sein.

**Spieltest für Objektnamen** — Den Mauszeiger auf eine Truhe, Tür oder einen Gebietsausgang stellen, dessen Name ohne Alt erscheint. Die linke Alt-Taste dreimal einzeln drücken und jeweils loslassen. Der Objektname soll in allen drei Ansichten sichtbar bleiben. In beiden Daueransichten die Maus vom Objekt wegbewegen und erneut darauf zeigen. Der Name soll verschwinden und wieder erscheinen. Ein direkt anvisierter Itemname hat Vorrang. Zusätzlich das Anklicken von Objekt und Item prüfen. Dieser Praxistest steht noch aus.

**Rückfalloption** — In der vorhandenen `d2lootfilter.ini` unter `[Setting]` mit `AltToggle=0` und `/reload` zur bisherigen Alt-Haltefunktion zurückkehren. Mit `AltToggle=1` wieder einschalten. Ohne passende 1.13c-Erkennung bleibt die Alt-Haltefunktion erhalten. Die optionale Taste Ende blendet versteckte Funde zusätzlich für die Dauer des Tastendrucks ein. `RevealKey=0` deaktiviert sie.

### Profile und Neuladen

- **/profile farming** lädt `profiles/farming.filter`. Das Beispiel ergänzt das Itemlevel bei seltenen und einzigartigen Gegenständen. Anschließend wendet es über `Include "../item.filter"` die gewohnten Regeln an. Spätere Namensersetzungen können den Zusatz überschreiben.
- **/profile** meldet das aktuelle Profil. **/profile default** kehrt zur Basisdatei zurück. Beim nächsten Spielstart gilt wieder der Standard. Profilnamen dürfen aus 1 bis 64 Buchstaben von A bis Z, Ziffern, Unterstrichen oder Bindestrichen bestehen.
- **/reload** oder **Strg + R** lädt das aktive Profil samt eingebundener Dateien erneut. Auf dem Boden liegende Gegenstände sollen keine erneuten Chatmeldungen auslösen.
- **/profile fehlt** prüft die Fehlerbehandlung, sofern dieses Profil nicht existiert. Die vorherige Auswahl und die Darstellung müssen erhalten bleiben. Beim ersten Start mit fehlerhaftem Filter bleibt der Loot ungefiltert. Nach der Korrektur erneut **/reload** eingeben.
- **/debug** nennt die Regelnummern nach dem Einfügen aller Dateien. **/test 123** zeigt für eine vorhandene Regel am Gegenstand unter dem Mauszeiger auch die ursprüngliche Datei und Zeile.

## Eigene Filter aufteilen

`Include` steht zwischen abgeschlossenen Blöcken. Relative Pfade beziehen sich auf die einbindende Datei. Die Reihenfolge zählt. Ein Treffer ohne `Continue` beendet die Auswertung auch über Dateigrenzen hinweg. Jeder Stilname und `PlayHiddenDrops` dürfen im gesamten Profil jeweils nur einmal definiert werden. Bis zu 16 Dateien können ineinander verschachtelt werden.

Fehlende Dateien, ungültige Ausdrücke, unbekannte Variablen und rekursive Verweise brechen den Ladeversuch ab. Der erste erkannte Fehler erscheint im Spiel und bei Schreibzugriff in `d2lootfilter-errors.log`. Bei lokalisierten Spielversionen müssen die verwendeten Gegenstandsnamen zu den Spieltabellen passen.
