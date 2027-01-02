#pragma once
#include <Arduino.h>

// Speicherplatz fuer die Einstellungen ausserhalb des Dateisystems. Ein beschaedigtes
// SPIFFS verhinderte auf einzelnen Uhren das Speichern dauerhaft.
namespace Store {
  const size_t MAX_SIZE = 2048;

  // Laenge des gespeicherten Textes, 0 = nichts Gueltiges vorhanden. out braucht MAX_SIZE Bytes.
  size_t load(char* out);
  bool save(const char* text, size_t length);
  const char* error();  // Warum save() zuletzt gescheitert ist
}
