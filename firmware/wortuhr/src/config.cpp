#include "config.h"
#include "animation.h"
#include "json_writer.h"
#include "layout.h"
#include "special.h"
#include "store.h"
#include "timezone.h"

#include <ArduinoJson.h>
#include <FS.h>
#include <memory>

// Hier lagen die Einstellungen bis Version 2026.12.25.2. Die Dateien werden nur noch gelesen,
// solange in store.h nichts gespeichert ist, damit beim Update alles erhalten bleibt.
static const char* const PATH = "/wordclock_config.json";
static const char* const NEW_PATH = "/wordclock_config.new";

namespace Config {
  Rgb foreground = {255, 255, 255};
  Rgb background = {0, 0, 0};
  int powerSupply = 500;
  float brightness = 0.5;
  bool animated = false;
  int animation = ANIMATION_FADE;
  bool ledCheck = false;

  String timezone = TZ_CENTRAL_EUROPE;
  String ntpServer = "de.pool.ntp.org";

  bool nightActive = false;
  int nightStart = 22 * 60;
  int nightEnd = 6 * 60;
  float nightBrightness = 0;

  int language = 0;
  bool rotated = false;
  bool mirrored = false;
  int minuteMode = MINUTES_NEAREST;
  bool threeQuarter = false;

  String name = "wortuhr";
}

static int minutesOfDay(int hour, int minute, int fallback) {
  if (hour < 0 || hour > 23 || minute < 0 || minute > 59) return fallback;
  return hour * 60 + minute;
}

String Config::cleanName(const String& input) {
  String out;
  for (size_t i = 0; i < input.length() && out.length() < 30; i++) {
    const char c = tolower(input[i]);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out += c;
    } else if ((c == '-' || c == ' ' || c == '_') && out.length() && !out.endsWith("-")) {
      out += '-';
    }
  }
  while (out.endsWith("-")) out.remove(out.length() - 1);
  return out;
}

static bool read(const char* path, JsonDocument& doc) {
  File file = SPIFFS.open(path, "r");
  if (!file) return false;
  const DeserializationError error = deserializeJson(doc, file);
  file.close();
  return !error;
}

static bool readStore(JsonDocument& doc) {
  std::unique_ptr<char[]> text(new (std::nothrow) char[Store::MAX_SIZE]);
  if (!text || !Store::load(text.get())) return false;
  return !deserializeJson(doc, static_cast<const char*>(text.get()));
}

void Config::load() {
  DynamicJsonDocument doc(2048);
  // Ist die neue Datei vollstaendig, wurde sie nur nicht mehr umbenannt.
  if (!readStore(doc) && !read(NEW_PATH, doc) && !read(PATH, doc)) {
    Serial.println(F("Keine lesbare Konfiguration, nutze Standardwerte."));
    return;
  }

  foreground = {doc["color_fg_r"] | foreground.r, doc["color_fg_g"] | foreground.g, doc["color_fg_b"] | foreground.b};
  background = {doc["color_bg_r"] | background.r, doc["color_bg_g"] | background.g, doc["color_bg_b"] | background.b};
  powerSupply = doc["power_supply"] | powerSupply;
  brightness = constrain(doc["brightness"] | brightness, 0.0f, 1.0f);
  animation = constrain(doc["animation"] | animation, int(ANIMATION_FADE), int(ANIMATION_RANDOM));
  animated = doc["animated"] | animated;
  ledCheck = doc["healthcheck"] | ledCheck;

  if (isTimezone(doc["tz"])) {
    timezone = doc["tz"].as<const char*>();
  } else {
    bool automatic = doc["tz_auto"] | true;
    const int seconds = doc["timezone"] | 3600;
    // Die alte Firmware speicherte "Automatik aus", ignorierte es aber beim Neustart. Ohne diese
    // Korrektur bliebe die Uhr auf der letzten festen Zeitzone und verpasste die Zeitumstellung.
    const bool fromOldFirmware = !doc.containsKey("minute_mode");
    if (fromOldFirmware && (seconds == 3600 || seconds == 7200)) automatic = true;
    if (!automatic) {
      char rule[MAX_TIMEZONE + 1];
      fixedTimezone(seconds, rule, sizeof(rule));
      timezone = rule;
    }
  }
  ntpServer = doc["ntp"] | ntpServer.c_str();

  nightActive = doc["dnd_active"] | nightActive;
  nightStart = minutesOfDay(doc["dnd_start_hour"] | -1, doc["dnd_start_minute"] | -1, nightStart);
  nightEnd = minutesOfDay(doc["dnd_end_hour"] | -1, doc["dnd_end_minute"] | -1, nightEnd);

  nightBrightness = constrain(doc["night_brightness"] | nightBrightness, 0.0f, 1.0f);

  const String storedName = cleanName(doc["name"] | "");
  if (storedName.length()) name = storedName;
  language = languageById(doc["language"] | DEFAULT_LANGUAGE);
  // Version 2026.12.25 speicherte die Drehung in Vierteln.
  rotated = doc["rotated"] | ((doc["rotation"] | 0) == 2);
  mirrored = doc["mirrored"] | mirrored;
  minuteMode = constrain(doc["minute_mode"] | minuteMode, int(MINUTES_NEAREST), int(MINUTES_DOWN));
  threeQuarter = doc["three_quarter"] | threeQuarter;
  Special::read(doc);
}

// Nimmt die Ausgabe von JsonWriter auf.
class TextBuffer : public Print {
 public:
  explicit TextBuffer(char* text) : text(text) {}
  size_t length = 0;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t size) override {
    if (length + size >= Store::MAX_SIZE) return 0;
    memcpy(text + length, data, size);
    length += size;
    return size;
  }

 private:
  char* text;
};

bool Config::save() {
  std::unique_ptr<char[]> text(new (std::nothrow) char[Store::MAX_SIZE]);
  if (!text) return Store::save(nullptr, 0);
  TextBuffer out(text.get());

  JsonWriter json(out);
  json.beginObject();
  json.add("color_fg_r", foreground.r);
  json.add("color_fg_g", foreground.g);
  json.add("color_fg_b", foreground.b);
  json.add("color_bg_r", background.r);
  json.add("color_bg_g", background.g);
  json.add("color_bg_b", background.b);
  json.add("power_supply", powerSupply);
  json.add("brightness", brightness);
  json.add("animation", animation);
  json.add("animated", animated);
  json.add("healthcheck", ledCheck);
  json.add("tz", Config::timezone);
  json.add("ntp", ntpServer);
  json.add("dnd_active", nightActive);
  json.add("dnd_start_hour", nightStart / 60);
  json.add("dnd_start_minute", nightStart % 60);
  json.add("dnd_end_hour", nightEnd / 60);
  json.add("dnd_end_minute", nightEnd % 60);
  json.add("night_brightness", nightBrightness);
  json.add("name", name);
  json.add("language", languageId(language));
  json.add("rotated", rotated);
  json.add("mirrored", mirrored);
  json.add("minute_mode", minuteMode);
  json.add("three_quarter", threeQuarter);
  Special::write(json);
  json.endObject();
  return Store::save(text.get(), json.finish() ? out.length : 0);
}
