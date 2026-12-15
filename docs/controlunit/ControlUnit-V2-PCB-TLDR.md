# ControlUnit V2 | PCB-Briefing

> Stand 15.12.2026 · Entwurf für Schaltplan und Layout. Vor Fertigung die offenen Werte in der Langfassung freigeben. Änderungen gelten für die ControlUnit. Bahn und Fahrzeug bleiben serienmäßig.

## 01 / Vier Lagen und Stromführung

**L1** Bauteile, kurze Leistungs- und Gate-Schleifen, Kelvin-Paare. **L2** durchgehende GND-Referenz. **L3** ruhige Versorgung und Verteilung. **L4** langsame Signale mit gesichertem Rückweg. Keine Signale über Versorgungsspalten. Motorstrom vom ADC fernhalten. Kupfer, Vias, Stecker und Kühlung für Dauerstrom und Impulse auslegen.

## 02 / RJ12 mit Versorgungsausgang

**J5 braucht V_RX_OUT, GND, SYNC und DATA.** V1 hat keinen Versorgungsausgang. Kontakt, Blickrichtung, Kabel, Ausgangsspannung, Anlauf- und Dauerstrom am Original prüfen. Bis dahin keine feste Pin- oder Spannungszuordnung. Geregelten, strombegrenzten und rückspeisefesten Zweig vorsehen. ESD-Schutz an der Buchse, lokale Pufferung, PA6 sendet SYNC, PA7 empfängt DATA. Pegelanpassung und Pull-ups nach Messung.

## 03 / Gleis bei Daten-LOW aktiv auf Masse ziehen

**HIGH speist, LOW entlädt, AUS sperrt beide Schalter.** PA8 bleibt Datenleitung. Separate Freigabe mit Hardware-Pulldown. Gate-Treiber mit gegenseitiger Verriegelung, garantierter Totzeit und Unterspannungsschutz. Lange HIGH-Pausen und Start prüfen. Entladestrom und Rückspeisung begrenzen. C13 unbestückt lassen. Transientenschutz neu bewerten.

## 04 / Spannungsabfall direkt am Shunt messen

**R24 Gesamtstrom, R27 Bahnstrom.** Je zwei eigene Kelvin-Leitungen direkt an den Widerstandspads. Vier zugängliche Prüfpunkte `SUPP+`, `SUPP-`, `RAIL+`, `RAIL-` für die Differenzspannung. Kein Laststrom in den Messleitungen. INA-Ausgänge vor Filter und PA0/PA1 dahinter zugänglich machen. R010 und Verstärkung 50 am Aufbau bestätigen. Filter für das 20-µs-Abtastfenster neu bemessen.

## 05 / Abschaltung und Versorgung

Eingang vor beiden Zweigen gegen Verpolung, Überstrom und Transienten schützen. Bahnfehler per schnellem Hardwarepfad direkt am Treiber verriegeln. LOW-Zweig separat absichern. Fehler an MCU melden. Reset, Spannungsausfall und Fehler erzwingen AUS. Quittierung und erneute Freigabe trennen. ADC-, Messausfall- und Keepalive-Schutz erhalten. Grenzwerte und Abschaltzeit nachweisen.

## 06 / Schnittstellen und Prüfzugang

V1-Symbol STM32G030 gegen das STM32L071-Ziel in CubeMX prüfen. Alle Pads, Versorgungspins, Boot, Takt, IR, SWD, Reset und MOXA/RS-232 abgleichen. Pins für EN, FAULT und Quittierung reservieren. Messpunkte für Versorgung, RJ12, PA8, Gates mit Source, Gleis, Schutz und UART mit passenden Bezugspunkten beschriften.

> Vor Bestellung Pinliste, Schutzlogik, Totzeit, Lastbudget, ERC/DRC, Stückliste und DNP prüfen. Am Muster Signal unter Last, Shuntspannung, ADC, Abschaltzeit, Wiederanlauf und Erwärmung messen. Keine automatische Wiederfreigabe.
