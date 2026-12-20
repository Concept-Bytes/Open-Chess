#include "Arduino.h"

HostSerial Serial;

static unsigned long hostNow = 0;

unsigned long millis() { return hostNow; }
void hostSetMillis(unsigned long now) { hostNow = now; }
void hostAdvanceMillis(unsigned long delta) { hostNow += delta; }
