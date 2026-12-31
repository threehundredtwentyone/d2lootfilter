# D2 Lootfilter für den Test mit 1.13c und PlugY

Der lokale Branch `test/filter-workflow` enthält eine Win32-Testversion. Die automatisierten Tests verwenden simulierte Spielaufrufe und englische Gegenstandsnamen. Der Test im laufenden Spiel steht noch aus.

## Einrichtung in der Testkopie

1. Spiel beenden, die bisherige `d2lootfilter.dll` der Testkopie sichern und dort gegen die Test-DLL austauschen. Die PDB gehört zur Fehlersuche und kann separat aufbewahrt werden.
2. Die bestehende `item.filter` und `d2lootfilter.ini` behalten. Den Ordner `profiles` neben die von `Path` bezeichnete Filterdatei legen. Bei einem anderen Dateinamen die letzte Zeile in `farming.filter`, `properties.filter`, `vendor.filter` und `runewords.filter` entsprechend anpassen.
3. Zum Zurückwechseln das Spiel beenden und die gesicherte DLL wiederherstellen. Der Standardfilter enthält keine neuen Anweisungen.

## Bedienung und kurzer Spieltest

### Mit einer Hand zwischen drei Ansichten wechseln

Unter **Esc → Optionen → Steuerung** die Aktion **Gegenstände anzeigen** (englisch **Show Items**) suchen. In einem der beiden Felder die gewünschte Tastaturtaste eintragen und die Änderungen übernehmen. Soll die linke Alt-Taste weiterhin funktionieren, ihre Belegung im anderen Feld stehen lassen. Die Änderung gilt direkt für den aktuellen Charakter. Ein Neustart oder `/reload` ist dafür nicht nötig.

Die gewählte Taste kurz drücken und wieder loslassen. Beide Tasten schalten dieselbe Anzeige weiter. Ausgehend von „Off“ ist die Reihenfolge wie folgt.

| Tastendruck | Sichtbare Namen am Boden |
|---|---|
| 1. Tastendruck | Alle laut Filter sichtbaren Funde |
| 2. Tastendruck | Alle Funde einschließlich ausgeblendeter Gegenstände |
| 3. Tastendruck | Daueranzeige aus, Filter aktiv. Namen beim Überfahren wie gewohnt |

Danach beginnt der Durchlauf von vorn. Wenn du beide Felder leerst, ist der Umschalter unbelegt. Wenn du Ende als Umschalter verwendest, entfällt das temporäre Einblenden über dieselbe Taste. Die Umschaltung ändert weder Chat- noch Soundregeln. AltGr und Tastenkombinationen schalten nicht weiter.

**Anzeige im Spiel** — Beim Betreten eines Spiels zeigt eine einzige Meldung das aktive Profil, beide Level und die Anzeigestufe an.

`Profile: farming | FilterLevel: 3 | PingLevel: 0 | DisplayMode: Filtered`

Nach dem Umschalten erscheint nur `DisplayMode: Off`, `DisplayMode: Filtered` oder `DisplayMode: All`. Ohne gespeicherte Einstellungen ist die Daueranzeige aus. Ein Profilwechsel, Alt-Tab und das kurzzeitige Einblenden mit Ende ändern die Auswahl nicht. `AltToggle=0` setzt die gespeicherte Stufe nur aus.

**Eine gemeinsame Datei für alle Charaktere** — Neben `d2lootfilter.ini` liegt die Datei `d2lootfilter.state`. Jeder Charaktername hat darin einen eigenen Abschnitt für Anzeige, Profil, Filterlevel und Pinglevel.

```ini
[Alex]
DisplayMode=filtered
Profile=farming
FilterLevel=3
PingLevel=0
D2SCreatedUtc=2026-01-07T12:00:00.1230000Z

[Blair]
DisplayMode=all
Profile=default
FilterLevel=1
PingLevel=4
```

**Umstieg** — Beim ersten erfolgreichen Laden eines Charakters legt der Filter dessen Abschnitt an. Dabei übernimmt er vorhandene Einstellungen aus der bisherigen Einzeldatei, etwa `d2lootfilter-Alex.state`. Fehlende Level kommen aus der INI. Ein vorhandener Abschnitt hat Vorrang. Die alten Einzeldateien bleiben als Sicherung erhalten. Eine frühere globale Anzeigestufe in `d2lootfilter.state` bleibt als Kommentar erhalten. Gleichnamige Charaktere im selben Ordner teilen sich einen Abschnitt.

**Wiederverwendete Namen** — Beim Betreten eines lokalen Spiels liest der Filter im Speicherordner des 1.13c-Clients den Erstellungszeitpunkt der passenden `.d2s`-Datei. Beim ersten erfolgreichen Abgleich ergänzt er `D2SCreatedUtc` im vorhandenen Abschnitt und behält alle Einstellungen bei. Ein späterer Erstellungszeitpunkt setzt denselben Abschnitt auf `default`, die beiden Level aus `d2lootfilter.ini` und `DisplayMode: Off` zurück. Bei ungültigem Basisfilter oder einem Schreibfehler bleiben die bisherigen Werte erhalten.

**Kopien und fehlende Dateien** — Bei einem älteren Erstellungsdatum oder einer letzten Änderung vor dem Erstellungsdatum geht der Filter von einer möglichen Rücksicherung aus und übernimmt nur den neuen Zeitstempel. Ein unverändertes Erstellungsdatum, ein unbekannter Speicherpfad, eine fehlende oder leere Datei und Realm-Spiele lösen keinen Reset aus. Der Filter verändert keine Spielstände. Das Löschen eines Spielstands allein entfernt keinen Abschnitt aus der Statusdatei.

**Grenzen der Erkennung** — Ein Ersatzspielstand mit identischem Zeitstempel kann die bisherigen Werte übernehmen. Dafür bleibt `/resetfilter` verfügbar. Umgekehrt kann eine Kopie mit neuerem Erstellungsdatum und anschließender Änderung wie ein neuer Charakter aussehen.

**Spieltest** — In der Testkopie einen Testcharakter laden und den Zeitstempel in `d2lootfilter.state` prüfen. Ein eigenes Profil wählen, regulär speichern und mit diesem Charakter erneut ein Spiel starten. Die Auswahl soll erhalten bleiben. Für einen Test der Namenserkennung genügt es, bei geschlossenem Spiel in einer Kopie der Statusdatei einen früheren Zeitstempel einzutragen und diese in der Testumgebung zu verwenden. Die letzte Änderung der Testfigur muss mindestens so neu sein wie die Erstellung ihrer Datei.

**Spieltest für Level und Meldungen** — Mit Charakter A `/fl 3` und `/pl 0` setzen, mit B `/fl 1` und `/pl 4`. Nach dem Neustart bei beiden die Level in der Lademeldung prüfen. Mit demselben Charakter noch ein Spiel starten. Beim Beitritt soll genau eine gemeinsame Meldung erscheinen, beim Umschalten nur die Anzeigestufe. Ein `/reload` oder ein Händlerbesuch soll keine zusätzliche Meldung zur Anzeigestufe auslösen.

**Spieltest für Escape** — In der freien Spielwelt ohne offene Seitenfenster einmal Escape drücken. Das Spielmenü soll sich sofort öffnen. Die Bodenanzeige pausiert. Das Menü einmal mit Escape, beim nächsten Versuch per Maus schließen. Die gewählte Stufe soll jeweils zurückkehren. Dies in „Off“, „Filtered“ und „All“ testen. Bei geöffnetem Inventar schließt Escape zuerst das Inventar.

**Spieltest für den Charakterwechsel** — Mit Charakter A „Filtered“ wählen und über „Speichern und Beenden“ zum Auswahlbildschirm zurückkehren. Mit Charakter B „All“ wählen. Zurück zu A wechseln und prüfen, ob wieder „Filtered“ aktiv ist. Nach einem vollständigen Neustart mit B prüfen, ob auch die ausgeblendeten Funde sichtbar sind.

**Spieltest für die Belegung** — Zum Beispiel die Leertaste und Alt eintragen. Mit der Leertaste auf „Filtered“ und mit Alt auf „All“ wechseln. Dann Alt aus der Belegung entfernen und prüfen, dass nur noch die Leertaste umschaltet. Ein Leerzeichen im Chat soll die Stufe unverändert lassen.

**Inventar und Händler** — Ist nur das Inventar geöffnet, bleiben links die Bodennamen gemäß der gewählten Alt-Stufe sichtbar. Rechts kannst du die Tooltips deiner Ausrüstung und der Gegenstände im Rucksack lesen. Mit der gewählten Taste kannst du die Stufe auch bei offenem Inventar wechseln. Beim Händler, an der Truhe und in anderen Seitenfenstern pausiert die Bodenanzeige. Das gilt auch, wenn der Filter das Inventar nicht sicher erkennt. Beim Schließen der Fenster bleibt die Auswahl erhalten, auch mit Escape.

**Spieltest für Tooltips** — Lege einen sichtbaren und einen vom Filter ausgeblendeten Gegenstand auf den Boden. Öffne das Inventar und halte die Maus über einen Gegenstand im Rucksack. Schalte mit der gewählten Taste von „Off“ über „Filtered“ und „All“ zurück zu „Off“. Links sollten nacheinander ein Name, beide Namen und dann keine dauerhaften Namen erscheinen. Der Tooltip soll dabei sichtbar bleiben und beim Wechsel zu einem Ausrüstungsteil mitwechseln. Prüfe in beiden aktiven Stufen auch die Tooltips beim Händler und an der Truhe. Schließe die Fenster einmal mit Escape und einmal per Mausklick. Danach sollte die jeweils gewählte Stufe wieder sichtbar sein.

**Spieltest für Objektnamen** — Den Mauszeiger auf eine Truhe, Tür oder einen Gebietsausgang stellen, dessen Name bei ausgeschalteter Daueranzeige erscheint. Die gewählte Taste dreimal einzeln drücken und jeweils loslassen. Der Objektname soll in allen drei Ansichten sichtbar bleiben. In beiden Daueransichten die Maus vom Objekt wegbewegen und erneut darauf zeigen. Der Name soll verschwinden und wieder erscheinen. Ein direkt anvisierter Itemname hat Vorrang. Zusätzlich das Anklicken von Objekt und Item prüfen. Dieser Praxistest steht noch aus.

**Rückfalloption** — In der vorhandenen `d2lootfilter.ini` unter `[Setting]` mit `AltToggle=0` und `/reload` zur normalen Haltefunktion zurückkehren. Mit `AltToggle=1` wieder einschalten. Erkennt der Filter die Tastenbelegung eines veränderten Clients nicht, bleibt die linke Alt-Taste der Umschalter. Ohne passende 1.13c-Erkennung bleibt die normale Haltefunktion erhalten. Die optionale Taste Ende blendet versteckte Funde zusätzlich für die Dauer des Tastendrucks ein. `RevealKey=0` deaktiviert sie.

### Verwaiste Charaktereinträge entfernen

1. Ein lokales Spiel mit einem bereits gespeicherten Charakter starten und im Chat `/cleanup` eingeben. Die Vorschau zeigt Namen, für die im **aktiven Speicherordner** keine passende `.d2s` vorhanden ist. Die Statusdatei bleibt unverändert.
2. Die Namen prüfen. Wer dieselbe Statusdatei für mehrere Mods, Speicherordner oder Realms verwendet, kann hier auch weiterhin genutzte Namen sehen. In diesem Fall die Vorschau unbestätigt lassen.
3. Im selben Spiel `/cleanup confirm` eingeben. Der Filter prüft Ordner, Statusdatei und fehlende Namen erneut. Bei Änderungen die Vorschau mit `/cleanup` wiederholen. Realm-Spiele, eine fehlende oder leere Datei des aktiven Charakters und Zugriffsfehler verhindern die Bereinigung.
4. Zum Gegenprüfen in einer Testkopie bei geschlossenem Spiel einen Abschnitt mit einem unbenutzten Namen und `DisplayMode=off` ergänzen. Nach der Bestätigung sollte nur dieser Abschnitt fehlen, sofern alle anderen Spielstände vorhanden sind.

**Sicherung** — Der Filter legt vor dem Ersetzen von `d2lootfilter.state` eine Sicherung unter `d2lootfilter.state.bak` an. Die nächste Bereinigung verwendet dieselbe Sicherungsdatei. Zum Wiederherstellen alle Spielinstanzen schließen und die Sicherung über `d2lootfilter.state` kopieren. Spielstände und alte Einzeldateien bleiben unverändert. Eine alte Einzeldatei kann bei erneuter Verwendung des Namens wieder importiert werden.

### Profile und Neuladen

Auf dem unterstützten 1.13c-Client merkt sich der Filter die letzte erfolgreiche Profilwahl je Charaktername, auch mit `AltToggle=0`. Die Profildateien bleiben gemeinsam nutzbar. Änderungen an einer Profildatei gelten für alle Charaktere, die sie verwenden. Die INI liefert die Standardwerte für `FilterLevel` und `PingLevel`. Persönliche Werte haben Vorrang.

- **/fl 3** oder **/filterlevel 3** setzt das Filterlevel auf 3.
- **/pl 0** oder **/pinglevel 0** setzt das Pinglevel auf 0.

Beide Level erlauben ganze Zahlen ab 0. Die bestehenden Bodenfunde werden sofort neu bewertet. Bei einem Schreibfehler bleibt das bisherige Level aktiv.

- **/profile farming** lädt `profiles/farming.filter`. Das Beispiel ergänzt das Itemlevel bei seltenen und einzigartigen Gegenständen. Anschließend wendet es über `Include "../item.filter"` die gewohnten Regeln an. Spätere Namensersetzungen können den Zusatz überschreiben.
- **/profile** meldet das aktuelle Profil. **/profile default** kehrt zur Basisdatei zurück und speichert diese Wahl für den aktuellen Charakter. Profilnamen dürfen aus 1 bis 64 Buchstaben von A bis Z, Ziffern, Unterstrichen oder Bindestrichen bestehen.
- **/reload** oder **Strg + R** lädt das aktive Profil samt eingebundener Dateien erneut. Auf dem Boden liegende Gegenstände sollen keine erneuten Chatmeldungen auslösen.
- **/profile fehlt** prüft die Fehlerbehandlung, sofern dieses Profil nicht existiert. Die vorherige Auswahl und die Darstellung müssen erhalten bleiben. Fehlt beim Start oder Charakterwechsel das gespeicherte Profil oder enthält es Fehler, lädt der Filter vorübergehend die Basisdatei. Die gespeicherte Auswahl bleibt erhalten. Ist auch die Basisdatei fehlerhaft, bleiben alle Funde sichtbar. Nach der Korrektur das Profil mit **/profile farming** oder dem eigenen Profilnamen erneut laden.
- **/debug** nennt die Regelnummern nach dem Einfügen aller Dateien. **/test 123** zeigt für eine vorhandene Regel am Gegenstand unter dem Mauszeiger auch die ursprüngliche Datei und Zeile.

**Spieltest für Profile** — Mit Charakter A `/profile farming` eingeben, mit B `/profile default`. Nach einem Charakterwechsel und einem vollständigen Neustart mit `/profile` jeweils die Auswahl prüfen. Die Anzeigestufen beider Charaktere sollen unverändert bleiben.

### Runenwort-Rohlinge und Schwierigkeitsgrad testen

Mit `/profile runewords` das Beispielprofil laden. Es markiert passende Rohlinge und führt im Tooltip alle passenden Rezepte auf. Spirit, Insight, Enigma und Stealth haben Vorrang. Für alle übrigen Gegenstände gelten die eingebundenen Regeln der `item.filter`. Mit `/profile default` oder dem vorherigen Profilnamen zurückwechseln.

1. Ein geeignetes Kristallschwert mit vier leeren Sockeln sollte bei freigeschaltetem Spirit den grünen Zusatz `[Spirit]` erhalten. Im Tooltip steht die Reihenfolge der Runen. Zur Kontrolle einen bereits teilweise belegten oder magischen Gegenstand vergleichen. Bei beiden bleibt der Zusatz aus.
2. Ein ungesockeltes normales Kristallschwert mit Itemlevel 26 bis 40 sollte den goldenen Zusatz `[Larzuk 4: Spirit]` erhalten. Die Quest muss dafür nicht eingelöst werden. Ein entsprechendes Schwert ab Itemlevel 41 bekommt diesen Zusatz nicht.
3. Die beiden Listen in `profiles/runewords.filter` lassen sich unabhängig bearbeiten. Der erste Treffer bestimmt den Namenszusatz. `Any` am Ende ergänzt die übrigen Treffer in der Reihenfolge der Spieltabelle. Nach Änderungen `/reload` eingeben. Ein unbekannter Name soll die bisherige Auswahl aktiv lassen.

`RunewordBase` verlangt genau die passende Zahl leerer Sockel. `RunewordPotential` prüft ungesockelte Gegenstände anhand der Larzuk-Prognose. Beide werten die geladenen 1.13c-Rezepte aus und überspringen weiterhin als serverexklusiv markierte Einträge. Die Anzeige prüft weder den Runenbestand noch die Verfügbarkeit der Quest.

**Kompakte Anzeige** — `{RunewordList}` zeigt die passenden Runenwörter der aktuellen Regel mit weißen Namen und orangefarbenen Runenfolgen ohne Leerzeichen. Zwei kurze Einträge trennt ein grauer Strich. Ab dem dritten Eintrag oder bei mehr als 50 sichtbaren Zeichen für ein Paar beginnt eine neue Zeile. Das Spiel zeichnet die erste Zeile unten.

Die folgende Regel kann die bisherigen händischen Rezeptblöcke ersetzen. `Continue` lässt weitere Filterregeln greifen. Das abschließende `Any` ergänzt weitere mögliche Runenwörter. Ohne `, Any` erscheinen nur Treffer aus den drei angegebenen Rezepten.

```text
Show
    Rarity Normal
    RunewordBase "Spirit", "Passion", "Oath", Any
    SetDescription {Description}{RunewordList}{Newline}
    Continue
```

Für den ersten Treffer funktionieren `{Runeword}`, `{RunewordRunes}` und `{RunewordInfo}` im Namen und im Tooltip derselben Regel. Dieses Beispiel beschränkt die Anzeige auf Bodenfunde ab Alptraum.

```text
Show
    Location Ground
    Difficulty >= nightmare
    RunewordBase "Spirit", "Insight"
    SetName {Name} {Green}[{Runeword}]
    SetDescription {Description}{Newline}{RunewordInfo}
```

`Difficulty` akzeptiert `Normal` (0), `Nightmare` (1) und `Hell` (2) unabhängig von der Groß- und Kleinschreibung. Auch `Difficulty normal, nightmare` und `Difficulty = hell` sind gültig.

### Händlerfilter testen

Mit `/profile vendor` das Beispielprofil aktivieren. Die Profilwahl gilt für den aktuellen Charakter. Zurück geht es mit `/profile default` oder dem vorherigen Profilnamen.

1. Bei Akara einen Gegenstand im Angebot ansehen. Der Preis in eckigen Klammern sollte dem Kaufpreis im Spiel entsprechen. Grün bedeutet ausreichend Gold, Rot bedeutet zu wenig Gold. Der Tooltip nennt den Händler und zeigt `Affordable: True` oder `Affordable: False`.
2. Mit dem Gold im Inventar und in der persönlichen Truhe vergleichen. Bei exakt passendem Betrag ist der Preis grün. Separates PlugY-Gemeinschaftsgold und freier Inventarplatz zählen bei diesem Vergleich nicht mit.
3. Den Händler wechseln und bei Gheed auch das Glücksspiel prüfen. Nach einem Kauf sollte der Preiszusatz am eigenen Gegenstand verschwinden. Die übrigen Angebote sollen sich an den neuen Goldbestand anpassen.

Die Bedingungen greifen nur bei erkannter Händlerware im unterstützten 1.13c-Client. Fehlt ein Wert, erscheint im entsprechenden Platzhalter `-`. Auch `Affordable False` setzt einen bekannten Kaufpreis voraus. `Price` behält seine bisherige Bedeutung als Verkaufswert.

Dieses Beispiel markiert bezahlbare Angebote bis einschließlich 25.000 Gold bei zwei Händlern.

```text
Show
    VendorName Akara, Drognan
    BuyPrice <= 25000
    Affordable True
    SetName {Green}[{BuyPrice}] {Name}
    SetDescription {Description}{Newline}{VendorName} | Affordable: {Affordable}
```

### Location, LarzukSockets und CraftLevel testen

Mit `/profile properties` das mitgelieferte Beispiel aktivieren. Es bindet am Ende die bisherige `item.filter` ein. Spätere Regeln können die Beispieltexte überschreiben. Mit `/profile default` oder dem vorherigen Profilnamen zurückwechseln. Die Profilwahl wird für den aktuellen Charakter gespeichert.

1. **Location** — Einen Gegenstand zwischen Rucksack, Würfel und Truhe verschieben. Im Tooltip soll `Inventory`, `Cube` bzw. `Stash` stehen. Beim Händler die angebotene Ware (`Vendor`) mit einem eigenen Gegenstand vergleichen. Weitere Werte sind `Ground` (einschließlich fallender Gegenstände), `Equipped`, `Belt`, `Cursor`, `Socket` und `Unknown`.
2. **LarzukSockets** — Ein ungesockeltes normales Kristallschwert prüfen. Bis Itemlevel 25 sind es 3 Sockel, von 26 bis 40 sind es 4 und ab 41 sind es 6. Bei magischen Gegenständen mit zufälligem Ergebnis zeigt der Platzhalter `1-2` an. Die Bedingung verwendet dann die garantierte Mindestzahl 1. Bereits gesockelte oder ungeeignete Gegenstände liefern 0 und erhalten im Testprofil keinen Zusatz. Die Quest muss für den Test nicht eingelöst werden.
3. **CraftLevel** — Ein magisches Amulett mit Itemlevel 89 sollte bei Charakterlevel 93 im Tooltip den Wert 90 anzeigen. Beide Level werden einzeln halbiert und abgerundet. Mit Charakterlevel 94 wird daraus 91. Der Wert beschreibt das erwartete Itemlevel beim Craften. Die Rezeptauswahl erfolgt über weitere Bedingungen.

Alle drei Platzhalter funktionieren in `SetName` und `SetDescription`. Diese einzelne Beispielregel markiert ungesockelte Kristallschwerter mit vier vorhergesagten Sockeln.

```text
Show
    Location Ground
    Code crs
    Rarity Normal, Superior
    LarzukSockets 4
    SetName {Name} [Larzuk: {LarzukSockets}]
```

## Eigene Filter aufteilen

`Include` steht zwischen abgeschlossenen Blöcken. Relative Pfade beziehen sich auf die einbindende Datei. Die Reihenfolge zählt. Ein Treffer ohne `Continue` beendet die Auswertung auch über Dateigrenzen hinweg. Jeder Stilname und `PlayHiddenDrops` dürfen im gesamten Profil jeweils nur einmal definiert werden. Bis zu 16 Dateien können ineinander verschachtelt werden.

Fehlende Dateien, ungültige Ausdrücke, unbekannte Variablen und rekursive Verweise brechen den Ladeversuch ab. Der erste erkannte Fehler erscheint im Spiel und bei Schreibzugriff in `d2lootfilter-errors.log`. Bei lokalisierten Spielversionen müssen die verwendeten Gegenstandsnamen zu den Spieltabellen passen.
