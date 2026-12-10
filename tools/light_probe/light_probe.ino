constexpr uint8_t lightPin = A0;
constexpr uint32_t sampleIntervalMs = 25;
constexpr uint32_t captureMs = 3000;

bool plotting = true;
bool capturing = false;
uint32_t lastSampleAt = 0;
uint32_t captureStartedAt = 0;
uint16_t minReading = 1023;
uint16_t maxReading = 0;
uint16_t sampleCount = 0;
uint32_t sampleSum = 0;

void setup() {
  Serial.begin(9600);
}

void loop() {
  const uint32_t now = millis();
  if (Serial.available()) {
    const int key = Serial.read();
    if (key == 's' || key == 'S') {
      plotting = false;
      capturing = true;
      captureStartedAt = now;
      minReading = 1023;
      maxReading = 0;
      sampleCount = 0;
      sampleSum = 0;
      Serial.println(F("Sampling for 3 seconds. Keep the lamp and sensor still."));
    } else if (key == 'p' || key == 'P') {
      capturing = false;
      plotting = true;
    }
  }

  if (now - lastSampleAt < sampleIntervalMs) {
    return;
  }
  lastSampleAt = now;
  const uint16_t reading = analogRead(lightPin);

  if (plotting) {
    Serial.println(reading);
  } else if (capturing) {
    minReading = min(minReading, reading);
    maxReading = max(maxReading, reading);
    ++sampleCount;
    sampleSum += reading;
    if (now - captureStartedAt >= captureMs) {
      capturing = false;
      Serial.print(F("min="));
      Serial.print(minReading);
      Serial.print(F(" max="));
      Serial.print(maxReading);
      Serial.print(F(" mean="));
      Serial.print(sampleSum / float(sampleCount), 1);
      Serial.print(F(" samples="));
      Serial.println(sampleCount);
    }
  }
}
