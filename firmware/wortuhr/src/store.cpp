#include "store.h"

#include <coredecls.h>
#include <memory>

extern "C" uint32_t _FS_end;

namespace {

// Zwei freie Sektoren hinter dem Dateisystem (Flash-Einteilung 4M2M): eine Luecke und der
// EEPROM-Bereich, den diese Firmware sonst nicht nutzt. Danach folgen Funk- und WLAN-Daten.
// Geschrieben wird immer der aeltere, ein Stromausfall laesst also den letzten Stand stehen.
const uint32_t SECTORS[] = {0x3FA, 0x3FB};
const uint32_t SECTOR_SIZE = 4096;
const uint32_t MAGIC = 0x57554852;

struct Header {
  uint32_t magic;
  uint32_t sequence;
  uint32_t length;
  uint32_t checksum;
};

const char* lastError = "";

uint32_t checksumOf(const Header& header, const void* data) {
  return crc32(data, header.length, crc32(&header.sequence, 2 * sizeof(uint32_t)));
}

// Flash-Zugriffe brauchen ausgerichtete Adressen und Laengen.
size_t aligned(size_t size) { return (size + 3) & ~size_t(3); }

bool read(int slot, Header& header, uint32_t* data) {
  const uint32_t address = SECTORS[slot] * SECTOR_SIZE;
  if (!ESP.flashRead(address, reinterpret_cast<uint32_t*>(&header), sizeof(header))) return false;
  if (header.magic != MAGIC || !header.length || header.length >= Store::MAX_SIZE) return false;
  if (!ESP.flashRead(address + sizeof(header), data, aligned(header.length))) return false;
  return header.checksum == checksumOf(header, data);
}

bool write(int slot, const Header& header, const uint32_t* data, uint32_t* check) {
  const uint32_t address = SECTORS[slot] * SECTOR_SIZE;
  if (!ESP.flashEraseSector(SECTORS[slot])) { lastError = "Speicherchip laesst sich nicht loeschen"; return false; }
  if (!ESP.flashWrite(address, reinterpret_cast<const uint32_t*>(&header), sizeof(header)) ||
      !ESP.flashWrite(address + sizeof(header), data, aligned(header.length))) {
    lastError = "Speicherchip laesst sich nicht beschreiben";
    return false;
  }
  Header stored;
  if (!read(slot, stored, check) || stored.sequence != header.sequence || stored.length != header.length ||
      memcmp(check, data, header.length) != 0) {
    lastError = "Gespeicherte Daten sind nicht lesbar";
    return false;
  }
  return true;
}

using Buffer = std::unique_ptr<uint32_t[]>;
Buffer makeBuffer() { return Buffer(new (std::nothrow) uint32_t[Store::MAX_SIZE / 4]()); }

// Nummer des neuesten gueltigen Sektors oder -1
int newest(Header& header, uint32_t* data) {
  int found = -1;
  for (int slot = 0; slot < 2; slot++) {
    Header candidate;
    if (!read(slot, candidate, data)) continue;
    if (found < 0 || int32_t(candidate.sequence - header.sequence) > 0) { found = slot; header = candidate; }
  }
  return found;
}

// Schuetzt Dateisystem und WLAN-Daten, falls die Firmware mit anderer Einteilung gebaut wurde.
bool usable() {
  return ESP.getFlashChipRealSize() >= 0x400000 &&
         uint32_t(reinterpret_cast<uintptr_t>(&_FS_end)) - 0x40200000 <= SECTORS[0] * SECTOR_SIZE;
}

}  // namespace

size_t Store::load(char* out) {
  Buffer data = makeBuffer();
  if (!data || !usable()) return 0;
  Header header;
  const int slot = newest(header, data.get());
  if (slot < 0 || !read(slot, header, data.get())) return 0;
  memcpy(out, data.get(), header.length);
  out[header.length] = 0;
  return header.length;
}

bool Store::save(const char* text, size_t length) {
  if (!text) { lastError = "Zu wenig Arbeitsspeicher"; return false; }
  if (!length || length >= MAX_SIZE) { lastError = "Einstellungen sind zu gross"; return false; }
  if (!usable()) { lastError = "Speicherchip ist kleiner als 4 MB"; return false; }
  Buffer data = makeBuffer(), check = makeBuffer();
  if (!data || !check) { lastError = "Zu wenig Arbeitsspeicher"; return false; }

  Header header;
  const int current = newest(header, check.get());
  header.sequence = current < 0 ? 1 : header.sequence + 1;
  header.magic = MAGIC;
  header.length = length;
  memcpy(data.get(), text, length);
  header.checksum = checksumOf(header, data.get());

  const int target = current == 0 ? 1 : 0;
  // Erst wenn der aeltere Sektor defekt ist, kommt der mit dem letzten Stand an die Reihe.
  return write(target, header, data.get(), check.get()) || write(target, header, data.get(), check.get()) ||
         write(1 - target, header, data.get(), check.get());
}

const char* Store::error() { return lastError; }
