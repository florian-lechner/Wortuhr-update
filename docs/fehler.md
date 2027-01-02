# Bekannte Fehler und ihre Ursachen

Für alle, die an der Firmware weiterarbeiten, auch zusammen mit Claude. Zu jedem Fehler steht, woran man ihn
erkennt, was die Ursache war und wie sicher das ist.

## Einstellungen sind nach einem Neustart weg

**Betroffen:** einzelne Uhren bis Version 2026.12.25.2. **Behoben in:** 2027.1.2.

**Anzeichen:** Farben, Netzteil, Animation oder Nachtmodus stehen nach einem Stromausfall oder Update wieder auf
Standard (Netzteil 500 mA, Helligkeit 50 %). Das WLAN bleibt, weil der ESP8266 es an anderer Stelle speichert. Ab
Version 2026.12.25 meldet die Einstellungsseite außerdem „Speichern fehlgeschlagen“.

**Ursache:** Die Einstellungen lagen als Datei im SPIFFS, einem veralteten Dateisystem. Auf einer Uhr schlug dort
jeder Schreibversuch fehl, die Werte galten nur bis zum nächsten Neustart. Der Speicherchip war in Ordnung: Außerhalb
des Dateisystems ließ er sich sofort beschreiben.

**Nicht bewiesen:** wodurch das SPIFFS beschädigt wurde. Naheliegend sind Abstürze der alten Firmware während des
Schreibens.

**Verlauf:**

1. 2026.12.25.2 schrieb zuerst eine neue Datei, prüfte sie, entfernte doppelte Dateien und versuchte es bis zu
   dreimal. Im Test mit dem SPIFFS-Code des ESP8266 half das gegen doppelte Dateien. Auf der betroffenen Uhr reichte
   es nicht.
2. 2027.1.2 umgeht das Dateisystem (`src/store.cpp`). Auf derselben Uhr blieben danach alle Einstellungen nach einem
   Neustart erhalten.

**Warum nicht einfach neu formatieren?** Das dauert lange, ein Stromausfall dabei löscht alles, und die Uhr bliebe vom
SPIFFS abhängig.

### So wird jetzt gespeichert

| Adresse im Flash | Inhalt |
|---|---|
| `0x000000` | Firmware, dahinter Platz für das Update per WLAN |
| `0x200000`–`0x3FA000` | SPIFFS: alte Einstellungen (werden nur noch gelesen), Startzähler für den Notbetrieb |
| `0x3FA000` | Einstellungen, Platz 1 |
| `0x3FB000` | Einstellungen, Platz 2 (sonst EEPROM-Bereich) |
| ab `0x3FC000` | Funk- und WLAN-Daten des ESP8266, nicht anfassen |

- Jeder Platz enthält eine laufende Nummer, die Länge, eine Prüfsumme und die Einstellungen als JSON.
- Geschrieben wird immer der ältere Platz. Bei einem Stromausfall gilt der andere weiter.
- Nach dem Schreiben liest die Uhr alles zurück und vergleicht es. Scheitert es, zeigt die Seite den Grund.
- Ist auf beiden Plätzen nichts Gültiges, liest die Uhr die alte Datei `/wordclock_config.json`.
- `EEPROM.h` darf deshalb nicht zusätzlich verwendet werden, und die Flash-Einteilung muss „4MB (FS:2MB)“ bleiben.

## Uhr zeigt trotz passendem Zeitserver die falsche Zeitzone

**Anzeichen:** Mit `uk.pool.ntp.org` zeigt die Uhr weiter deutsche Zeit.

**Ursache:** Ein Zeitserver liefert nur die Weltzeit, egal aus welchem Land. Die Zeitzone ist eine eigene Einstellung.
Bis 2026.12.25.2 gab es nur Mitteleuropa oder einen festen Abstand ohne Sommerzeit.

**Lösung:** Seit 2027.1.2 gibt es eine Auswahl. Gespeichert wird die Regel, zum Beispiel `GMT0BST,M3.5.0/1,M10.5.0`.

## Drehung ging beim Update verloren

**Betroffen:** Umstieg von 2026.12.25 auf 2026.12.25.1. **Behoben in:** 2026.12.25.2.

**Ursache:** Die Einstellung für die Drehung wurde umbenannt, der alte Name aber nicht mehr gelesen.

**Regel daraus:** Wird eine Einstellung umbenannt, muss `Config::load()` den alten Namen weiter verstehen.

## LEDs flackern wild, während der Chip per USB ausgelesen wird

**Ursache:** Die LEDs hängen an D4 (GPIO2). Der Bootloader des ESP8266 gibt dort die Daten der seriellen Schnittstelle
noch einmal aus. Die LEDs deuten sie als Farben, können hell aufleuchten und den USB-Anschluss überlasten. Die Uhr ist
dabei nicht defekt.

**Abhilfe:** Updates per WLAN einspielen oder die LEDs zum Auslesen abstecken.

## Abstürze der alten Firmware

**Vermutung, nicht bewiesen:** zu wenig Arbeitsspeicher. Die neue Firmware belegt fest rund 32 KB statt 47 KB, und die
E-Mail-Funktion ist entfernt.

**Wenn es wieder passiert:** Die Einstellungsseite zeigt unter „Zustand“ den Grund des letzten Starts, die Abstürze seit
dem Einschalten und den niedrigsten freien Speicher. Fällt die Uhr dreimal kurz nach dem Start aus, läuft sie schwach
beleuchtet und ohne Animation weiter, damit ein Update möglich bleibt.

## Eine Uhr untersuchen

Dieser Befehl liest alle Einstellungen und den Zustand aus und ändert nichts:

```bash
curl http://wortuhr.local/api/config
```

| Feld | Bedeutung |
|---|---|
| `version`, `hardware` | Installierte Version und Bauart |
| `lastStart`, `crashes` | Grund des letzten Starts, Abstürze seit dem Einschalten |
| `heap`, `lowestHeap` | Freier Arbeitsspeicher jetzt und niedrigster Wert, in Byte |
| `safeMode` | `true` = Notbetrieb |
| `flashSize` | Größe des Speicherchips, erwartet `4194304` (ab 2027.1.2) |
| `now`, `tz` | Uhrzeit in Minuten seit Mitternacht, Zeitzone |

Ob eine Uhr dauerhaft speichert, zeigt dieser Test: eine Einstellung ändern, speichern, Uhr vom Strom trennen und
nachsehen, ob die Änderung noch da ist.

## Noch offen

- Mehrere Tage Dauerbetrieb mit 2027.1.2 sind nicht bestätigt.
- Der Startzähler für den Notbetrieb liegt weiter im SPIFFS. Ist es beschädigt, greift der Notbetrieb möglicherweise
  nicht.
