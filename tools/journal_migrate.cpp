// journal_migrate: rewrites the journal of the 16 byte layout into the 19 byte one (tools/journal_migrate.h), entries and curves kept,
// settings not touched. Flash it ONCE, BEFORE the new machine firmware: pio run -e journal_migrate -t upload, then pio run -t upload.
// It runs at once; a second run does nothing. Keep a copy of the journal first (command j, tools/journal_viewer.html).
#include <Arduino.h>
#include "../src/settings/Journal.h"
#include "../src/settings/Flash.h"
#include "journal_migrate.h"

static bool done;
static uint16_t entries, curves;

void setup() {
  Serial.begin(115200);
  done = migrateJournal(entries, curves);
}

// Repeated: the USB serial of the R4 loses what is printed before a monitor has opened the port
void loop() {
  if (done) {
    Serial.print(F("JOURNAL MIGRATED: "));
    Serial.print(entries);
    Serial.print(F(" entries, "));
    Serial.print(curves);
    Serial.println(F(" curves"));
  } else {
    Serial.println(F("JOURNAL ALREADY MIGRATED: nothing written"));
  }
  delay(2000);
}
