# ControlUnit V2 | Änderungen an Schaltung und Layout

## 01 / Aufgaben und Entwurfsstand

> Stand 15.12.2026 · Technische Grundlage für Schaltplan, PCB-Layout und Inbetriebnahme. Die konkreten Bauteile und noch offenen Grenzwerte werden vor der jeweiligen Freigabe festgelegt.

### Vier verbindliche Änderungen

| Bereich | Ergebnis, das V2 liefern soll |
| --- | --- |
| RJ12 | Die ControlUnit versorgt den Wireless-Empfänger über die Buchse. Der Ausgang ist geschützt und am Stecker messbar. |
| Leiterplatte | Vier Kupferlagen mit durchgehender Bezugsebene und kurzen Stromschleifen. |
| Bahnsignal | Bei freigegebenem Daten-LOW zieht die Endstufe den Bahnausgang aktiv auf Masse. Bei AUS sind beide Treiber gesperrt. |
| Strommessung | Der Spannungsabfall über jedem Shunt ist direkt am Bauteil differenziell messbar. Die Verstärker erhalten eigene Kelvin-Abgriffe. |

### Was der Fahrversuch zeigt

Mit Fahrstufe 3 sank der mittlere Bahnstrom bei aufgesetztem Fahrzeug von 1022 auf 65 mA innerhalb der ersten vier Messfenster. Bei angehobenen Hinterrädern lagen die Mittelwerte ab etwa 320 ms im Schnitt bei 224 mA. Beide Fahrten endeten manuell. Die ControlUnit meldete nach AUS jeweils `0x4100`. Andere Fahrten mit echter Überstromverriegelung sind getrennt dokumentiert.

Am Gleis zeigten sich steile steigende und abgerundete fallende Flanken. Die Aufnahme entstand mit drehendem Motor und angehobenen Rädern. Sie belegt die Flankenform in diesem Betriebsfall. Der Zusammenhang mit dem Stillstand unter Last bleibt offen. C13 ist auf dem untersuchten Board unbestückt. Die serienmäßigen Bauteile von Bahn und Fahrzeug bleiben unverändert.

### Umfang der Überarbeitung

Die folgenden Seiten unterscheiden die geforderte Funktion von möglichen Schaltungslösungen. Eine Halbbrücke ist ein Kandidat für den aktiven Entladepfad. Separate Treiberfreigabe, schnelle Hardwareabschaltung und ein geschützter Empfängerzweig sind Empfehlungen für den V2-Entwurf. Bestehende Schutzfunktionen bleiben erhalten.

Die Referenzbezeichnungen beziehen sich auf `CarerraController_V1/Controller.kicad_pcb`. Maßgeblich für die Firmware ist `source/libraries/core/ControlUnit.ioc`. Die Sollschaltung der V1 und die tatsächliche Bestückung sind getrennt zu prüfen. Die Messdaten stehen in `UART-Fehleranalyse.md`, Abschnitt „Direkter Vergleich mit und ohne Radlast“.

> Das Board darf erst nach Prüfung der offenen Anschlussdaten, des Strombudgets und der Schutzlogik zur Fertigung freigegeben werden. Seite 8 enthält die Prüfliste.

## 02 / RJ12 mit Versorgungsausgang

> Die ControlUnit liefert dem Wireless-Empfänger über J5 eine eigene Versorgung mit Massebezug. Kontakt, Spannung, Toleranz, Dauerstrom und Einschaltstrom sind noch offen.

### Anschlussbelegung zuerst am Original klären

**Stand 15.12.2026** – [RJ12-Messprotokoll und nächste Prüfung](Wireless-RJ12.md). DATA wurde mit 3,30 V / 0,36 V gemessen. Am vermuteten CLK liegen laut Messung 14,4 V / 0,20 V an. Vor Festlegung des Treibers zuerst mit dem Bahnsignal vergleichen. PA6/PA7 sind die geplanten MCU-Funktionen der V1. Die elektrische Anbindung bleibt offen.

Im V1-Layout führt J5 an Pad 1 DATA, an Pad 2 GND und an Pad 6 CLOCK. Pads 3 bis 5 sind unbeschaltet. Diese Angaben beschreiben nur die V1-Platine. Ältere Unterlagen zeigen unterschiedliche Blickrichtungen. Der in den Messnotizen erwähnte Wert von etwa 4,34 V ist ein Hinweis für die Prüfung. Er ist kein freigegebener Sollwert.

| Prüfpunkt | Vor der Schaltplanfreigabe eintragen |
| --- | --- |
| Buchse und Kabel | Foto mit markierter Rastnase und Kontakt 1. Frontansicht, Footprint und Gegenstecker über Durchgangsmessung zuordnen. |
| Empfängerspeisung | Kontakt für V_RX_OUT und GND. Spannung im Leerlauf, beim Anstecken und im Betrieb am Empfänger. Zulässige Toleranz klären. |
| Strombudget | Einschaltspitze samt Dauer, Dauerstrom, Kabelabfall und Temperaturreserve für Regler, Schalter und Leiterbahnen. |
| Datenleitungen | SYNC und DATA am Original erfassen. Ruhelage, Spannung, Flanken, Pull-up-Quelle und Verhalten bei ausgeschaltetem Empfänger festhalten. |

### Eigener geschützter Abgang

Den Abgang hinter dem Gesamtshunt R24 und außerhalb des Bahnzweigs R27 vorsehen. Nach Bestätigung der Spannung den passenden Regler und einen strombegrenzten Lastschalter mit Rückstromsperre oder gleichwertiger Funktion dimensionieren. Den vorhandenen 5-V-Zweig erst nach Prüfung von Eingangsreserve, Verlustleistung und Einschaltstrom verwenden. Keine direkte Brücke auf 3,3 V, 5 V oder Bahnspannung vorsehen.

Einen trennbaren Serienlink für Strommessungen, einen Messpunkt direkt an der Buchse sowie lokale Abblockung einplanen. Den Link vor der ersten Inbetriebnahme offen lassen. Die Ausgangskapazität mit der Strombegrenzung des Schalters abstimmen. Ein Fehler im Kabel darf die MCU-Versorgung nicht unkontrolliert herunterziehen.

### Signale und Steckerschutz

PA6 liefert SYNC über eine zur Messung passende Treiberstufe. PA7 liest DATA hochohmig ein. Für einen Open-Drain-Bus genau eine definierte Pull-up-Quelle vorsehen. ESD-Schutz dicht an J5 und kurze Ableitung zur Masse. Platz für Serienwiderstände und Pegelanpassung vorsehen. Auch bei unversorgtem Empfänger darf keine unerwünschte Speisung über Signalleitungen auftreten.

**Nachweis** mit Originalkabel und Empfänger bei Einstecken, laufendem Funkbetrieb und Abschalten. Die Empfängerspeisung darf keine Fahrfreigabe auslösen.

## 03 / Aktiver Entladepfad am Gleis

> „Aktiv LOW“ bezeichnet den elektrischen Zustand der Schiene während eines Datenimpulses. PA8 behält seine Polarität. Eine eigene Freigabe trennt den Datenbetrieb vom sicheren AUS.

### Drei Ausgangszustände

V1 schaltet mit Q9 die positive Bahnversorgung. Q10 und R3 steuern das Gate. Sobald Q9 sperrt, bestimmen Fahrzeug und Bahn die Entladung des Ausgangs mit. V2 benötigt einen definierten Strompfad von J2 Bahn+ zum Leistungsrückleiter. Die Kapazität des gesamten Aufbaus ist unbekannt. C13 bleibt als unbestückte Option gekennzeichnet.

| Freigabe und Daten | High-Side | Low-Side | Ergebnis an J2 |
| --- | --- | --- | --- |
| EN = 1, PA8 = 1 | EIN | AUS | Bahn wird gespeist, auch in der Paketpause. |
| EN = 1, PA8 = 0 | AUS | EIN | Bahnausgang wird aktiv gegen GND entladen. |
| Wechsel, Totzeit | AUS | AUS | Kurze Sperrzeit zwischen den Schaltzuständen. |
| EN = 0 oder Fehler | AUS | AUS | Beide Schalter gesperrt, Restspannung separat prüfen. |

### Ansteuerung und Fehlerverhalten

Als bevorzugte Variante eine Halbbrücke mit Treiber prüfen. Hardware muss gleichzeitiges Leiten verhindern. Totzeit aus den ungünstigsten Ein- und Ausschaltzeiten bestimmen und an beiden Gate-Source-Spannungen kontrollieren. Die tatsächliche Totzeit und eine Eingangssperre gegen widersprüchliche Befehle sind getrennt zu prüfen. Gate-Widerstände getrennt abstimmbar halten. Für EN einen externen Pulldown vorsehen. Treiberunterspannung oder ein gespeicherter Fehler übersteuern EN und PA8.

Die vorhandene Firmware setzt PA8 bei AUS auf LOW. Eine reine Invertierung für den zweiten MOSFET würde dann den Entladezweig dauerhaft einschalten. V2 braucht einen eigenen Freigabeausgang. Beim Stoppen zuerst die Freigabe entziehen, dann den Signaltimer anhalten. Nach Fehlerquittierung bleibt EN aus. Beim Start zuerst einen definierten Anfangspegel laden und erst danach freigeben.

### Timing und Belastung

Eine Manchester-Hälfte dauert 50 µs, ein Bit 100 µs. Paketstarts liegen 7,5 ms auseinander. Ein ACT-Paket mit acht Bits lässt 6,7 ms HIGH-Pause zuzüglich angrenzender HIGH-Halbbitzeiten. Der Treiber muss die High-Side auch beim ersten Einschalten und während langer HIGH-Phasen zuverlässig halten. Bei Bootstrap-Versorgung die Ladungsbilanz und Nachladezeit nachweisen. Keine zusätzlichen LOW-Impulse in die Datenfolge einfügen.

Die Pulslast der Entladung und mögliche Rückspeisung am Gleis separat prüfen. Einen ungeschützten Kurzschlusspfad gegen eine Fremdspeisung ausschließen. [TI zur Bootstrap-Auslegung](https://www.ti.com/lit/an/slua887a/slua887a.pdf) und [Beispiel für Treiberverriegelung](https://www.ti.com/lit/ds/symlink/ucc27282.pdf) dienen als Entwurfshilfen.

## 04 / Kelvin-Abgriffe an beiden Shunts

> Die Messgröße ist die Differenz zwischen den beiden Enden desselben Widerstands. Ein eigener Leiter pro Anschluss führt diese Spannung vom Shunt zum Messverstärker. Die Leistungsbahnen tragen den Laststrom.

### Messstellen in V2

| Strompfad | Positive Seite | Negative Seite | Auswertung |
| --- | --- | --- | --- |
| R24 gesamt | SUPP+ am Eingangspad | SUPP- vor der Verzweigung | IC6 auf PA0 |
| R27 Bahn | RAIL+ am Zweigbeginn | RAIL- zur High-Side | IC5 auf PA1 |

```text
Quelle =======[ Pad + | R010 | Pad - ]======= Last
                   |              |
                 TP +           TP -
                   |              |
                  IN+            IN-    zum Messverstärker
```

### Layout und Prüfzugang

Beide Abgriffe am Widerstand nach dem Kelvin-Landepattern des Herstellers platzieren. Bei einem Zweipol-Shunt die Sense-Leiter symmetrisch direkt an den Padkanten zum Widerstandskörper abführen. Keine gemeinsamen Engstellen, Vias oder Kupferabschnitte mit dem Lastpfad. Bei Bedarf einen echten Vierpol-Shunt mit getrennten Sense-Anschlüssen auswählen.

Die beiden dünnen Messleitungen kurz und eng nebeneinander führen. IC5 und IC6 jeweils nahe am eigenen Shunt platzieren. Keine Schaltknoten unter den Paaren führen. Die vier Messpads als zwei gut erreichbare Paare mit eindeutiger Polarität ausführen. Kurze Abgriffe vermeiden lange Messstummel. Die Verbindung von R24 zu R27 kann dasselbe Netz sein. Trotzdem braucht jeder Widerstand seine eigene lokale Messstelle.

### Rechenkontrolle mit der V1-Bestückung

R010 entspricht 10 mΩ. Mit INA180A2 und Verstärkung 50 ergeben sich ideal 10 mV pro Ampere über dem Shunt und 0,5 V pro Ampere am Verstärker. Bei 3 A sind das 30 mV, 1,50 V und 90 mW im Shunt. Das ist ein Rechenbeispiel. Schon 1 mΩ zusätzlich mitgemessenes Kupfer verursacht bei 10 mΩ einen Fehler von 10 Prozent.

**Messhinweis** Beide Shuntanschlüsse liegen auf der positiven Versorgungsseite. Die Markierung „-“ ist der negative Messeingang. Keine geerdete Oszi-Masseklemme dort anschließen. Für die kleine Differenzspannung eine geeignete differenzielle Messung mit ausreichender Gleichtaktunterdrückung verwenden. [TI INA180, Layout 9.4](https://www.ti.com/lit/ds/symlink/ina180.pdf#page=27) und [Tektronix zur Messsicherheit](https://www.tek.com/en/documents/technical-brief/floating-oscilloscope-measurements-and-operator-protection).

## 05 / Strommessung und Abschaltung

> V2 benötigt einen schnellen, eigenständigen Abschaltpfad und einen kalibrierbaren Messpfad. Die Messdaten sollen eine Abschaltung erklären können. Die Hardware muss auch bei blockierter Firmware eingreifen.

### Das Filter vor dem ADC neu bewerten

Im V1-Layout bilden R23/C19 für PA1 und R25/C20 für PA0 jeweils 1 kΩ und 100 nF. Bei dieser Bestückung beträgt die Zeitkonstante 100 µs. Die Firmware löst die Messung alle 400 µs aus. Der Sollversatz zum Halbbitraster beträgt 20 µs. Reale Abtastzeit, Kanalreihenfolge und Verzögerung der Endstufe kommen hinzu.

Bei einem idealen Sprung erreicht ein solches RC-Glied nach 20 µs erst rund 18 % der Änderung. Das ist eine Modellrechnung für einen einzelnen Sprung. Die tatsächliche Vorgeschichte und Bestückung sind zu prüfen. Der ADC-Wert kann also noch vom vorigen Pegel abhängen. Er ist kein verlässliches Maß für die ungefilterte Stromspitze.

**Layoutauftrag** Je Kanal einen Messpunkt direkt am Verstärkerausgang und einen hinter dem Filter vorsehen. TP7 und TP8 aus V1 entsprechen den ADC-Seiten. Serienwiderstand und Kondensator getrennt bestückbar machen. Gemeinsam mit Firmware und Messtechnik Grenzfrequenz, ADC-Quellimpedanz, Wandlungszeit und zulässigen Fehler zum Abtastzeitpunkt festlegen.

### Schutz unabhängig vom Messfilter

| Funktion | Umsetzung und Nachweis |
| --- | --- |
| Schnelle Abschaltung | Geeigneten Stromkomparator oder Treiber mit Stromschutz verwenden. Das Fehlersignal sperrt den Treiber direkt und bleibt bis zur Quittierung gespeichert. |
| Entladezweig | R27 liegt vor der High-Side. Strom aus dem Gleis durch die Low-Side kann R27 umgehen. Diesen Fehlerfall durch Strombegrenzung oder eigenen Schutz abdecken. |
| Firmware | HIGH-Proben weiterhin mit PA8 zeitlich verknüpfen. Messausfall, fehlende HIGH-Proben, Keepalive und Timerfehler führen zu AUS. PA0 gesondert überwachen. |
| Diagnose | Ursache, Spitzenwert, letzte gültige Messung und Zeitpunkt sichern. Hardwarefehler getrennt vom allgemeinen ADC- oder Timerfehler ausweisen. |

Aktuell stehen 3000 mA und 20 aufeinanderfolgende gültige HIGH-Überschreitungen in der Firmware. Mindestens 7,6 ms liegen zwischen erster und zwanzigster Probe. LOW-Phasen können diese Zeit verlängern. Dieser Wert ist keine garantierte Abschaltzeit. Grenzstrom, zulässige Pulsenergie und maximale Reaktionszeit aus der Belastbarkeit des schwächsten Glieds ableiten und messen. [TI zeigt ein Beispiel für einen Stromkomparator mit Verriegelung](https://www.ti.com/product/INA301).

## 06 / Vier Lagen und Energieverteilung

> V1 verwendet zwei Kupferlagen. V2 erhält vier Lagen. Die folgende Aufteilung ist der Vorschlag für die Abstimmung mit dem Leiterplattenhersteller. Durchgehende Rückwege und kleine Schaltstromschleifen bestimmen die Platzierung.

### Empfohlener Lagenaufbau

| Lage | Aufgabe | Layoutregel |
| --- | --- | --- |
| L1 | Bauteile und schnelle Signale | Treiber, MOSFETs, lokale Stützung und Shunts kompakt platzieren. Daten und Kelvin-Paare getrennt führen. |
| L2 | Durchgehende Masse | Keine Trennschlitze unter Signalen. Kurze GND-Vias direkt an Treiber, Abblockkondensatoren, MCU und Verstärkern. |
| L3 | Versorgung | Ruhige Spannungsflächen für Logik und Verteilung. Geschaltetes Bahnnetz lokal halten. Rückwege von L4 prüfen. |
| L4 | Langsame Signale und Kupferflächen | Keine Signale über Unterbrechungen ihrer Referenz. Bei unsicherem Rückweg auf L1 ausweichen. |

### Stromführung vom Eingang bis zur Schiene

```text
J4 -> Eingangsschutz -> R24 -> Verteilung -> R27 -> Endstufe -> J2
                               |-> Logikregler -> MCU und Schnittstellen
                               |-> geschützter Regler -> V_RX_OUT an J5
```

V1 führt F2 und U2 zum Reglerzweig. D1 liegt am Netz IN_BUCK. Der Bahnzweig geht nach R24 direkt über R27 zur Endstufe. Für V2 den gesamten Eingang einschließlich Bahn gegen Verpolung, Überstrom und Transienten auslegen. Bestehende Schutzteile im Reglerzweig allein decken diesen Pfad nicht ab. Auslösekennlinien, TVS-Klemmspannung, Energie und Spannungsfestigkeit gemeinsam prüfen.

### Platzierung und thermische Auslegung

J4, Leistungsschutz, R24, R27, Endstufe und J2 entlang eines kurzen Lastpfades platzieren. Stützkondensatoren nahe der Brücke auf der Versorgung vorsehen. Ihre Lage relativ zum Shunt beeinflusst den gemessenen Impulsstrom. Den Entladestrom lokaler Speicher im Fehlerfall berücksichtigen. Keine große Pufferkapazität direkt am modulierten Bahnausgang ergänzen.

Leistungsrückstrom an J2 gezielt zum Leistungsteil zurückführen. Schaltregler, Gate-Schleifen und Bahnknoten von ADC, Oszillatoren und RJ12 fernhalten. Für Layerwechsel geeignete Rückstrompfade vorsehen. Kupferdicke, Leiterbreiten, Engstellen an Pads und Via-Gruppen mit dem Fertiger für Temperaturanstieg, Spannungsabfall und Fehlerenergie rechnen. [TI zur Leiterplattenauslegung für Leistungstreiber](https://www.ti.com/lit/an/slva959/slva959.pdf).

## 07 / MCU, Schnittstellen und Testpunkte

> Vor dem Routing eine Pinliste aus tatsächlichem Bauteil, Symbol, Footprint und CubeMX erstellen. Die V1-Netzliste benennt IC2 als STM32G030C6T6. Die aktuelle IOC-Datei nennt STM32L071CZT6TR im LQFP48. Ein gleiches Gehäuse garantiert keine gleiche Anschlussbelegung.

### Zuordnung für den Schaltplan

| Signalgruppe | Ziel und Prüfung |
| --- | --- |
| PA0 / PA1 | PA0 Gesamtstrom über IC6, PA1 Bahnstrom über IC5. Analoge Eingänge, kurze Wege und saubere Referenz für VDDA/VSSA. |
| PA2 / PA3 | USART2 TX/RX mit 3,3-V-Logik. Pegelwandler und MOXA-Anschluss getrennt beschriften. TX/RX aus Sicht der ControlUnit dokumentieren. |
| PA6 / PA7 | SYNC-Ausgang und DATA-Eingang zum RJ12-Frontend. Timerfunktion und Eingangspegel vor der Pinfreigabe prüfen. |
| PA8 und neue Netze | PA8 für Bahndaten. Freie Pins für TRACK_EN, FAULT und gegebenenfalls FAULT_CLR reservieren. Hardwareabschaltung hat Vorrang. |
| IR und Debug | IOC ordnet IR1 PA15 und IR2 bis IR8 PB3 bis PB9 zu. V1-Symbol weicht ab. SWDIO, SWCLK, NRST und Referenzspannung zugänglich halten. |

Alle Versorgungspins einschließlich VDDIO2, Abblockung, Masse, BOOT0, Reset und Taktoptionen nach dem [ST-Datenblatt, LQFP48](https://www.st.com/resource/en/datasheet/stm32l071cz.pdf#page=38) abgleichen. Die aktuelle Firmware nutzt den internen 16-MHz-Takt. Bestückung und Lastkapazitäten externer Quarze gesondert entscheiden. Für SWD Pin 1 und Spannungsreferenz markieren. Eine Rückspeisung über Debug- oder UART-Anschlüsse ausschließen.

### Prüfzugang ohne angelötete Hilfsdrähte

| Gruppe | Zugängliche und eindeutig markierte Messstellen |
| --- | --- |
| Versorgung | Eingang, geschützte Versorgung, 5 V, 3V3, VDDA, V_RX_OUT und mehrere nahe GND-Pads. |
| Leistung | PA8, EN, FAULT, beide Gates jeweils mit Source-Bezug, Bahn+ und Bahn-Rückleiter. Optional Fehlerspeicher-Reset. |
| Strom | SUPP+/SUPP- und RAIL+/RAIL- unmittelbar am Shunt. Beide INA-Ausgänge vor Filter sowie beide ADC-Eingänge danach. |
| Kommunikation | J5 SYNC und DATA, UART TX/RX auf der MCU-Seite, RS-232 separat kennzeichnen. SWD und Reset bei montiertem Board erreichbar. |

Messpunkte außerhalb von Steckern, Kühlflächen und Gehäusekanten anordnen. Tastkopf- und Greiferabstände im 3D-Modell prüfen. Kritische Nachbarpads gegen unbeabsichtigtes Überbrücken schützen. Die Beschriftung der Shunt-Minusanschlüsse muss eine Verwechslung mit GND ausschließen.

## 08 / Freigabe und Prüfung am Muster

> Vor der Bestellung müssen die Schaltung und das Prüfverfahren feststehen. Erst am bestückten Muster lassen sich Signalqualität, Messgenauigkeit, Abschaltzeit und thermische Reserven bestätigen.

### Vor Schaltplan- und Layoutfreigabe

| Zuständig | Zu dokumentierendes Ergebnis |
| --- | --- |
| System und RJ12 | Kontaktplan einschließlich Blickrichtung, Typ des Kabels, Spannung mit Toleranz, Spitzen- und Dauerstrom, Signalpegel sowie Pull-ups. |
| Leistungselektronik | Zulässige Ein- und Ausgangsspannung, Lastbereich, Grenzwerte beider Schalter, Totzeit, Schutzschwelle, maximale Fehlerdauer und Abschaltenergie. |
| MCU und Firmware | Exakte Bestellnummer, Pinliste, aktive Pegel, sicherer Reset, Verriegelung und Freigabeablauf. Messfenster mit zulässigem Fehler definieren. |
| PCB-Design | Vierlagenaufbau mit Fertiger bestätigen. Kelvin-Abgriffe, Rückwege und Wärmeabfuhr prüfen. ERC/DRC dokumentieren. Stückliste, DNP, Gerber, Bohrdaten und Bestückungsplan abgleichen. |

### Prüfablauf in dieser Reihenfolge

1. **Ohne Bahn und Empfänger** die Versorgung mit externer Strombegrenzung hochfahren. Reset, Spannungseinbruch und fehlende MCU-Ansteuerung prüfen. Beide Leistungsschalter müssen gesperrt bleiben.
2. **RJ12** zuerst mit definierter Ersatzlast prüfen. Danach den bestätigten Empfänger anschließen. Versorgung am Stecker, Einschaltstrom, SYNC und DATA erfassen. Bei abgeschaltetem Ausgang Rückspeisung prüfen.
3. **Treiber** an abgesicherter Prüflast messen. PA8, beide Gate-Source-Spannungen und J2 vergleichen. Überlappung ausschließen. Start, 50-µs-Halbbit, lange HIGH-Pause, Restspannung nach AUS und Rückspeisung prüfen.
4. **Stromkanäle** bei Nullstrom und mehreren bekannten Lastpunkten vergleichen. Differenz am Shunt, INA-Ausgang, ADC-Pin, Rohcode und mA zusammen festhalten. Mit Lastsprüngen Einschwingen und Zeitversatz bestimmen.
5. **Schutzfunktionen** zunächst über Testsignale und anschließend an einer kontrollierten, unabhängig begrenzten Last prüfen. Kein direkter Kurzschluss am Gleis. Zeit vom Grenzübertritt bis zum gesperrten Ausgang erfassen. ADC-Ausfall, fehlenden Keepalive und Quittierung ohne Wiederanlauf prüfen.
6. **Fahrbetrieb** an gleicher Bahn und mit gleichem Fahrzeug vergleichen. Die ersten 300 ms und den Zeitpunkt des Stillstands aufzeichnen. Danach Dauerlauf, Temperatur und UART-Fehlerzähler protokollieren. Original-CU und V2 nur einzeln anschließen.

**Abnahmeprotokoll** Pro Prüfung Boardrevision, Bestückung, Firmwarestand, Last, Grenzwert, Messwert, Oszillogramm und Ergebnis festhalten. Offene Abweichungen vor einer weiteren Fertigung bewerten.
