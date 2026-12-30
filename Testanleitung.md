# D2 Lootfilter für den Test mit 1.13c und PlugY

Der lokale Branch `test/filter-workflow` enthält eine Win32-Testversion. Die automatisierten Tests verwenden simulierte Spielaufrufe und englische Gegenstandsnamen. Der Test im laufenden Spiel steht noch aus.

## Einrichtung in der Testkopie

1. Spiel beenden, die bisherige `d2lootfilter.dll` der Testkopie sichern und dort gegen die Test-DLL austauschen. Die PDB gehört zur Fehlersuche und kann separat aufbewahrt werden.
2. Die bestehende `item.filter` und `d2lootfilter.ini` behalten. Den Ordner `profiles` neben die von `Path` bezeichnete Filterdatei legen. Bei einem anderen Dateinamen die letzte Zeile in `farming.filter` entsprechend anpassen.
3. Zum Zurückwechseln das Spiel beenden und die gesicherte DLL wiederherstellen. Der Standardfilter enthält keine neuen Anweisungen.

## Bedienung und kurzer Spieltest

### Mit einer Hand zwischen drei Ansichten wechseln

Unter **Esc → Optionen → Steuerung** die Aktion **Gegenstände anzeigen** (englisch **Show Items**) suchen. In einem der beiden Felder die gewünschte Tastaturtaste eintragen und die Änderungen übernehmen. Soll die linke Alt-Taste weiterhin funktionieren, ihre Belegung im anderen Feld stehen lassen. Die Änderung gilt direkt für den aktuellen Charakter. Ein Neustart oder `/reload` ist dafür nicht nötig.

Die gewählte Taste kurz drücken und wieder loslassen. Beide Tasten schalten dieselbe Anzeige weiter. Ausgehend von „Aus“ ist die Reihenfolge wie folgt.

| Tastendruck | Sichtbare Namen am Boden |
|---|---|
| 1. Tastendruck | Alle laut Filter sichtbaren Funde |
| 2. Tastendruck | Alle Funde einschließlich ausgeblendeter Gegenstände |
| 3. Tastendruck | Daueranzeige aus, Filter aktiv. Namen beim Überfahren wie gewohnt |

Danach beginnt der Durchlauf von vorn. Wenn du beide Felder leerst, ist der Umschalter unbelegt. Wenn du Ende als Umschalter verwendest, entfällt das temporäre Einblenden über dieselbe Taste. Die Umschaltung ändert weder Chat- noch Soundregeln. AltGr und Tastenkombinationen schalten nicht weiter.

**Gespeicherte Anzeige** — Beim ersten Start ist die Daueranzeige aus. Danach merkt sich der Filter die zuletzt gewählte Stufe „Aus“, „Gefiltert“ oder „Alle“ für alle Charaktere und Profile im selben Filterordner. Die Stufe bleibt beim Spielwechsel, nach einem Neustart, bei Escape und bei Alt-Tab erhalten. Das kurzzeitige Einblenden mit Ende ändert die Auswahl nicht.

Die Datei `d2lootfilter.state` entsteht beim Umschalten neben `d2lootfilter.ini`. Fehlt sie beim Start oder ist ihr Inhalt ungültig, beginnt die Anzeige bei „Aus“. Schlägt das Speichern fehl, gilt die neue Stufe im laufenden Spiel. Die vorherige Datei bleibt erhalten. `AltToggle=0` setzt die gespeicherte Stufe nur aus.

**Spieltest für den Neustart** — „Gefiltert“ wählen und über „Speichern und Beenden“ ein neues Spiel starten. Die gefilterten Bodennamen sollen ohne Tastendruck erscheinen. Dann auf „Alle“ wechseln, Diablo II vollständig schließen und wieder starten. Nun sollen auch ausgeblendete Gegenstände sichtbar sein. Ein weiterer Tastendruck schaltet auf „Aus“. Auch diese Auswahl soll den nächsten Start überdauern.

**Spieltest für die Belegung** — Zum Beispiel die Leertaste und Alt eintragen. Mit der Leertaste auf „Gefiltert“ und mit Alt auf „Alle“ wechseln. Dann Alt aus der Belegung entfernen und prüfen, dass nur noch die Leertaste umschaltet. Ein Leerzeichen im Chat soll die Stufe unverändert lassen.

**Inventar und Händler** — Ist nur das Inventar geöffnet, bleiben links die Bodennamen gemäß der gewählten Alt-Stufe sichtbar. Rechts kannst du die Tooltips deiner Ausrüstung und der Gegenstände im Rucksack lesen. Mit der gewählten Taste kannst du die Stufe auch bei offenem Inventar wechseln. Beim Händler, an der Truhe und in anderen Seitenfenstern pausiert die Bodenanzeige. Das gilt auch, wenn der Filter das Inventar nicht sicher erkennt. Beim Schließen der Fenster bleibt die Auswahl erhalten, auch mit Escape.

**Spieltest für Tooltips** — Lege einen sichtbaren und einen vom Filter ausgeblendeten Gegenstand auf den Boden. Öffne das Inventar und halte die Maus über einen Gegenstand im Rucksack. Schalte mit der gewählten Taste von „Aus“ über „Gefiltert“ und „Alle“ zurück zu „Aus“. Links sollten nacheinander ein Name, beide Namen und dann keine dauerhaften Namen erscheinen. Der Tooltip soll dabei sichtbar bleiben und beim Wechsel zu einem Ausrüstungsteil mitwechseln. Prüfe in beiden aktiven Stufen auch die Tooltips beim Händler und an der Truhe. Schließe die Fenster einmal mit Escape und einmal per Mausklick. Danach sollte die jeweils gewählte Stufe wieder sichtbar sein.

**Spieltest für Objektnamen** — Den Mauszeiger auf eine Truhe, Tür oder einen Gebietsausgang stellen, dessen Name bei ausgeschalteter Daueranzeige erscheint. Die gewählte Taste dreimal einzeln drücken und jeweils loslassen. Der Objektname soll in allen drei Ansichten sichtbar bleiben. In beiden Daueransichten die Maus vom Objekt wegbewegen und erneut darauf zeigen. Der Name soll verschwinden und wieder erscheinen. Ein direkt anvisierter Itemname hat Vorrang. Zusätzlich das Anklicken von Objekt und Item prüfen. Dieser Praxistest steht noch aus.

**Rückfalloption** — In der vorhandenen `d2lootfilter.ini` unter `[Setting]` mit `AltToggle=0` und `/reload` zur normalen Haltefunktion zurückkehren. Mit `AltToggle=1` wieder einschalten. Erkennt der Filter die Tastenbelegung eines veränderten Clients nicht, bleibt die linke Alt-Taste der Umschalter. Ohne passende 1.13c-Erkennung bleibt die normale Haltefunktion erhalten. Die optionale Taste Ende blendet versteckte Funde zusätzlich für die Dauer des Tastendrucks ein. `RevealKey=0` deaktiviert sie.

### Profile und Neuladen

- **/profile farming** lädt `profiles/farming.filter`. Das Beispiel ergänzt das Itemlevel bei seltenen und einzigartigen Gegenständen. Anschließend wendet es über `Include "../item.filter"` die gewohnten Regeln an. Spätere Namensersetzungen können den Zusatz überschreiben.
- **/profile** meldet das aktuelle Profil. **/profile default** kehrt zur Basisdatei zurück. Beim nächsten Spielstart gilt wieder der Standard. Profilnamen dürfen aus 1 bis 64 Buchstaben von A bis Z, Ziffern, Unterstrichen oder Bindestrichen bestehen.
- **/reload** oder **Strg + R** lädt das aktive Profil samt eingebundener Dateien erneut. Auf dem Boden liegende Gegenstände sollen keine erneuten Chatmeldungen auslösen.
- **/profile fehlt** prüft die Fehlerbehandlung, sofern dieses Profil nicht existiert. Die vorherige Auswahl und die Darstellung müssen erhalten bleiben. Beim ersten Start mit fehlerhaftem Filter bleibt der Loot ungefiltert. Nach der Korrektur erneut **/reload** eingeben.
- **/debug** nennt die Regelnummern nach dem Einfügen aller Dateien. **/test 123** zeigt für eine vorhandene Regel am Gegenstand unter dem Mauszeiger auch die ursprüngliche Datei und Zeile.

## Eigene Filter aufteilen

`Include` steht zwischen abgeschlossenen Blöcken. Relative Pfade beziehen sich auf die einbindende Datei. Die Reihenfolge zählt. Ein Treffer ohne `Continue` beendet die Auswertung auch über Dateigrenzen hinweg. Jeder Stilname und `PlayHiddenDrops` dürfen im gesamten Profil jeweils nur einmal definiert werden. Bis zu 16 Dateien können ineinander verschachtelt werden.

Fehlende Dateien, ungültige Ausdrücke, unbekannte Variablen und rekursive Verweise brechen den Ladeversuch ab. Der erste erkannte Fehler erscheint im Spiel und bei Schreibzugriff in `d2lootfilter-errors.log`. Bei lokalisierten Spielversionen müssen die verwendeten Gegenstandsnamen zu den Spieltabellen passen.
