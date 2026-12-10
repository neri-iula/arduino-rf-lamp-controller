#include <Arduino.h>
#include <EEPROM.h>
#include <Keypad.h>
#include <RCSwitch.h>
#include <Wire.h>
#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <util/atomic.h>

#define NO_LED_RECEIVE_FEEDBACK_CODE
#define EXCLUDE_UNIVERSAL_PROTOCOLS
#if defined(__AVR_ATmega2560__)
#define IR_USE_AVR_TIMER5
#endif
#include <IRremote.hpp>

constexpr uint8_t rxPin = 2;
constexpr uint8_t powerSwitchPin = 4;
constexpr uint8_t listeningLed = 6;
constexpr uint8_t sendingLed = 7;
constexpr uint8_t errorLed = 8;
constexpr uint8_t txPin = 10;
constexpr uint8_t irPin = 11;
constexpr uint8_t guardLed = 13;
constexpr uint8_t photoPin = A0;
constexpr uint8_t slotCount = 10;
constexpr uint8_t maxSteps = 20;
constexpr uint8_t normalFrames = 3;
constexpr uint16_t saturation = 1020;
constexpr uint32_t teachWindowMs = 10000;
constexpr uint32_t measureMs = 3000;
constexpr uint32_t settleMs = 300;
constexpr uint32_t calibrationSampleMs = 25;
constexpr uint32_t guardSampleMs = 15;
constexpr uint8_t confirmSamples = 3;
constexpr uint32_t minimumQuietMs = 1000;
constexpr uint32_t maxBurstUs = 3000000UL;
constexpr uint32_t maxSequenceUs = 7000000UL;
constexpr uint16_t minStepGapMs = 65;
constexpr uint16_t maxStepGapMs = 250;

// ELEGOO starter-kit remote, using IRremote's LSB-first NEC command bytes.
constexpr uint16_t elegooIrAddress = 0x00;
constexpr uint8_t elegooPauseCommand = 0x40;
constexpr uint8_t elegooPowerCommand = 0x45;
constexpr uint8_t elegooDigitCommands[slotCount] = {
  0x16, 0x0C, 0x18, 0x5E, 0x08, 0x1C, 0x5A, 0x42, 0x52, 0x4A
};

char keys[4][4] = {
  {'1','2','3','A'}, {'4','5','6','B'}, {'7','8','9','C'}, {'*','0','#','D'}
};
byte rowPins[4] = {22, 24, 26, 28};
byte columnPins[4] = {30, 32, 34, 36};
Keypad keypad(makeKeymap(keys), rowPins, columnPins, 4, 4);
RCSwitch radio;

// Preserve the original AVR EEPROM layout for the cockpit power record and presets.
struct __attribute__((packed)) Preset {
  uint32_t code;
  uint16_t pulseUs;
  uint16_t bits;
  uint16_t protocol;
};
struct __attribute__((packed)) StoredPreset {
  Preset preset;
  uint32_t check;
};
struct __attribute__((packed)) Step {
  Preset rf;
  uint8_t frames;
  uint8_t gapMs;
};
struct __attribute__((packed)) Sequence {
  uint8_t count;
  uint16_t lightAverage;
  uint16_t tolerance;
  Step steps[maxSteps];
  uint32_t check;
};
struct ProtocolTiming {
  uint8_t longestPulse;
  uint8_t syncUnits;
  uint8_t zeroUnits;
  uint8_t oneUnits;
};
// rc-switch 2.6.4 protocol timings, in multiples of the learned pulse length.
constexpr ProtocolTiming timings[] = {
  {31,32,4,4}, {10,11,3,3}, {71,101,15,15}, {6,7,4,4}, {14,20,3,3}, {23,24,3,3},
  {62,64,7,7}, {130,133,23,19}, {130,137,23,19}, {18,19,4,4}, {36,37,3,3}, {36,37,3,3}
};
enum class Teach : uint8_t { Idle, Radio, Power, Settle, MeasurePreset, MeasureOff };
enum class Guard : uint8_t { Waiting, Watching, Playing, Checking, Fault };
enum class ReplaySource : uint8_t { Optical, Keypad, Infrared };
enum class ClockStatus : uint8_t { Ready, Unreachable, Unset, InvalidDate };
enum class FaultEvent : uint8_t {
  CorrectionFailed, ReplayBelowCutoff, ReplaySaturated, CheckBelowCutoff, CheckSaturated,
  OffCalibrationTooBright, PresetLightUnusable, SequenceContainsPower, SequenceTooLong,
  PresetRfTimeout, PowerRfTimeout, IrPowerCodeMissing, SwitchPowerCodeMissing, Count
};
enum class LogView : uint8_t { Idle, Collecting, Printing };

struct ClockDate {
  uint16_t year;
  uint8_t month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
};

// EEPROM journal format v1. A slot is readable only after its last byte is committed.
struct __attribute__((packed)) ErrorRecord {
  uint32_t number;
  uint32_t timestamp;
  uint16_t reading;
  uint16_t lower;
  uint16_t upper;
  uint8_t event;
  uint8_t slot;
  uint8_t flags;
  uint16_t checksum;
  uint8_t commit;
};

// Explicit declarations for the Arduino IDE's preprocessing step.
bool valid(const Preset &preset);
uint32_t checkValue(const Preset &preset);
bool sameCode(const Preset &a, const Preset &b);
uint32_t frameUs(const Preset &preset);
uint32_t sequenceCheck(const Sequence &sequence);
bool validSequence(const Sequence &sequence);
bool receiveCode(Preset &received);
void printReceivedCode(const Preset &received);
bool addStep(const Preset &received, uint32_t now);
uint32_t sendCode(const Preset &preset, uint8_t frames);
void startReplay(uint32_t now, uint16_t reading, ReplaySource source);
void recallSlot(uint8_t slot, uint32_t now, ReplaySource source);
bool validClockDate(const ClockDate &date);
uint32_t clockSeconds(const ClockDate &date);
ClockDate clockDate(uint32_t seconds);
bool parseClockDate(const char *input, ClockDate &date);
ClockStatus readClock(uint32_t &seconds);
bool setClock(const ClockDate &date);
uint16_t recordChecksum(const ErrorRecord &record);
bool validErrorRecord(const ErrorRecord &record);
PGM_P faultName(FaultEvent event);
void recordFault(FaultEvent event, uint8_t slot, uint16_t reading, uint16_t lower, uint16_t upper);
void recordGuardFault(FaultEvent event, uint16_t reading);
void formatLogRecord(const ErrorRecord &record);
void formatLogDetails(const ErrorRecord &record);

constexpr int powerAddress = slotCount * sizeof(StoredPreset);
constexpr int configAddress = powerAddress + sizeof(StoredPreset);
constexpr int markerAddress = configAddress + 1;
constexpr int litAddress = markerAddress + sizeof(uint32_t);
constexpr int sequenceAddress = litAddress + 2 * sizeof(uint16_t);
constexpr int storageEnd = sequenceAddress + slotCount * sizeof(Sequence);
constexpr uint32_t bankVersion = 0x53514631UL;
constexpr uint8_t rtcAddress = 0x68;
constexpr uint8_t rtcStatusRegister = 0x0F;
constexpr uint8_t rtcOscillatorStopped = 0x80;
constexpr uint32_t secondsPerDay = 86400UL;
constexpr uint32_t clockSpan = 36525UL * secondsPerDay;  // 2000-2099 inclusive.
constexpr int logAddress = 3072;
constexpr int eepromEnd = 4096;
constexpr uint8_t logCapacity = (eepromEnd - logAddress) / sizeof(ErrorRecord);
constexpr uint8_t logQueueCapacity = 8;
constexpr uint8_t noLogSlot = slotCount;
constexpr uint16_t noLogReading = UINT16_MAX;
constexpr uint8_t logCommit = 0xA7;
constexpr uint8_t logUtc = 0x01;
constexpr uint8_t logFirstInRun = 0x02;
constexpr uint32_t logRepeatSeconds = 60;
static_assert(sizeof(ErrorRecord) == 20 && offsetof(ErrorRecord, commit) == 19, "Unexpected log record format");
static_assert(sizeof(StoredPreset) == 14 && sizeof(Sequence) == 249, "Unexpected preset record format");
static_assert(storageEnd <= logAddress && logCapacity > 0, "EEPROM journal overlaps the sequence bank");

Preset powerCode{};
Sequence active{};
Sequence draft{};
uint8_t selected = 0;     // Internal index zero is keypad digit 1.
bool powerTarget = false;
bool paused = false;
uint16_t litMinimum = 0;  // 0 means the lamp-off limit has not been measured.
Teach teach = Teach::Idle;
Guard guard = Guard::Waiting;
uint32_t phaseAt = 0;
uint32_t lastCaptureAt = 0;
uint32_t lastSampleAt = 0;
uint32_t lightSum = 0;
uint16_t lightSamples = 0;
uint16_t lightMin = 1023;
uint16_t lightMax = 0;
uint32_t lastRfAt = 0;
uint32_t replayTimeUs = 0;
uint32_t replayStartedAt = 0;
uint32_t mismatchStartedAt = 0;
uint32_t quietStartedAt = 0;
uint32_t quietMs = 0;
uint32_t warningAt = 0;
uint32_t guardSince = 0;
bool warned = false;
bool hasSent = false;
bool switchStable = false;
bool switchRaw = false;
uint32_t switchChangedAt = 0;
uint8_t stepIndex = 0;
uint8_t attempts = 0;
uint8_t matching = 0;
uint8_t differing = 0;
uint8_t darkSamples = 0;
bool sensorLit = false;
bool outsideLogged = false;
char serialInput[32]{};
uint8_t serialLength = 0;
bool serialOverflow = false;
uint32_t uptimeSeconds = 0;
uint32_t uptimeTick = 0;
bool firstFaultThisRun = true;
uint32_t lastFaultSecond[uint8_t(FaultEvent::Count)][slotCount + 1]{};
ErrorRecord logQueue[logQueueCapacity]{};
uint8_t logQueueHead = 0;
uint8_t logQueueSize = 0;
uint16_t logDropped = 0;
uint8_t logWriteSlot = 0;
uint8_t logWritePhase = 0;
uint32_t logNextNumber = 1;
LogView logView = LogView::Idle;
ErrorRecord logSnapshot[logCapacity]{};
uint8_t logScanOffset = 0;
uint8_t logSnapshotSize = 0;
uint8_t logPrintIndex = 0;
uint8_t logLimit = logCapacity;
char logLine[64]{};
uint8_t logLineLength = 0;
bool logPrintDetails = false;

bool valid(const Preset &preset) {
  return preset.code && preset.bits >= 4 && preset.bits <= 32 &&
         (preset.bits == 32 || preset.code < (1UL << preset.bits)) &&
         preset.protocol && preset.protocol <= sizeof(timings) / sizeof(timings[0]) &&
         preset.pulseUs >= 50 && preset.pulseUs <= 1000 &&
         uint32_t(preset.pulseUs) * timings[preset.protocol - 1].longestPulse <= 16000UL;
}

uint32_t checkValue(const Preset &preset) {
  return 0x4C414D50UL ^ preset.code ^ (uint32_t(preset.pulseUs) << 16) ^
         (uint32_t(preset.bits) << 8) ^ preset.protocol;
}

bool sameCode(const Preset &a, const Preset &b) {
  return a.code == b.code && a.bits == b.bits && a.protocol == b.protocol;
}

uint32_t frameUs(const Preset &preset) {
  const ProtocolTiming &timing = timings[preset.protocol - 1];
  uint16_t units = timing.syncUnits;
  for (uint8_t bit = 0; bit < preset.bits; ++bit) {
    units += (preset.code & (1UL << bit)) ? timing.oneUnits : timing.zeroUnits;
  }
  return uint32_t(units) * preset.pulseUs;
}

uint32_t sequenceCheck(const Sequence &sequence) {
  uint32_t hash = (0x4C533231UL ^ sequence.count) * 16777619UL;
  hash = (hash ^ sequence.lightAverage ^ (uint32_t(sequence.tolerance) << 16)) * 16777619UL;
  for (uint8_t i = 0; i < sequence.count; ++i) {
    const Step &step = sequence.steps[i];
    hash = (hash ^ checkValue(step.rf)) * 16777619UL;
    hash = (hash ^ step.frames ^ (uint16_t(step.gapMs) << 8)) * 16777619UL;
  }
  return hash;
}

bool validSequence(const Sequence &sequence) {
  if (!sequence.count || sequence.count > maxSteps) {
    return false;
  }
  uint32_t totalUs = 0;
  for (uint8_t i = 0; i < sequence.count; ++i) {
    const Step &step = sequence.steps[i];
    if (!valid(step.rf) || sameCode(step.rf, powerCode) || step.frames < normalFrames ||
        step.gapMs > maxStepGapMs) {
      return false;
    }
    const uint32_t burstUs = frameUs(step.rf) * step.frames;
    if (burstUs > maxBurstUs) {
      return false;
    }
    totalUs += burstUs;
  }
  return totalUs <= maxSequenceUs;
}

char slotDigit(uint8_t slot) { return slot == 9 ? '0' : '1' + slot; }
uint8_t slotIndex(char key) { return key == '0' ? 9 : key - '1'; }

// DS3231 timekeeping. EEPROM timestamps use seconds since 2000-01-01 UTC.
uint8_t monthDays(uint16_t year, uint8_t month) {
  constexpr uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return days[month - 1] + (month == 2 && year % 4 == 0);
}

bool validClockDate(const ClockDate &date) {
  return date.year >= 2000 && date.year <= 2099 && date.month >= 1 && date.month <= 12 &&
         date.day >= 1 && date.day <= monthDays(date.year, date.month) &&
         date.hour < 24 && date.minute < 60 && date.second < 60;
}

uint32_t clockSeconds(const ClockDate &date) {
  uint16_t days = date.day - 1;
  for (uint16_t year = 2000; year < date.year; ++year) {
    days += 365 + (year % 4 == 0);
  }
  for (uint8_t month = 1; month < date.month; ++month) {
    days += monthDays(date.year, month);
  }
  return uint32_t(days) * secondsPerDay + date.hour * 3600UL + date.minute * 60UL + date.second;
}

ClockDate clockDate(uint32_t seconds) {
  ClockDate date{2000, 1, 1, 0, 0, 0};
  uint16_t days = seconds / secondsPerDay;
  while (days >= 365 + (date.year % 4 == 0)) {
    days -= 365 + (date.year % 4 == 0);
    ++date.year;
  }
  while (days >= monthDays(date.year, date.month)) {
    days -= monthDays(date.year, date.month);
    ++date.month;
  }
  date.day = days + 1;
  date.hour = seconds % secondsPerDay / 3600UL;
  date.minute = seconds % 3600UL / 60UL;
  date.second = seconds % 60UL;
  return date;
}

bool parseClockDate(const char *input, ClockDate &date) {
  if (strlen(input) != 20) {
    return false;
  }
  constexpr char pattern[] = "####-##-##T##:##:##Z";
  for (uint8_t i = 0; i < 20; ++i) {
    if (pattern[i] == '#' ? (input[i] < '0' || input[i] > '9') : input[i] != pattern[i]) {
      return false;
    }
  }
  date.year = uint16_t((input[0] - '0') * 1000 + (input[1] - '0') * 100 +
                       (input[2] - '0') * 10 + (input[3] - '0'));
  date.month = (input[5] - '0') * 10 + (input[6] - '0');
  date.day = (input[8] - '0') * 10 + (input[9] - '0');
  date.hour = (input[11] - '0') * 10 + (input[12] - '0');
  date.minute = (input[14] - '0') * 10 + (input[15] - '0');
  date.second = (input[17] - '0') * 10 + (input[18] - '0');
  return validClockDate(date);
}

void formatUtc(char *output, size_t size, uint32_t seconds) {
  const ClockDate date = clockDate(seconds);
  snprintf_P(output, size, PSTR("%04u-%02u-%02uT%02u:%02u:%02uZ"),
             unsigned(date.year), unsigned(date.month), unsigned(date.day),
             unsigned(date.hour), unsigned(date.minute), unsigned(date.second));
}

bool readClockRegisters(uint8_t first, uint8_t *registers, uint8_t count) {
  Wire.beginTransmission(rtcAddress);
  Wire.write(first);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(rtcAddress, count) != count) {
    return false;
  }
  for (uint8_t i = 0; i < count; ++i) {
    registers[i] = Wire.read();
  }
  return true;
}

bool writeClockRegisters(uint8_t first, const uint8_t *registers, uint8_t count) {
  Wire.beginTransmission(rtcAddress);
  Wire.write(first);
  Wire.write(registers, count);
  return Wire.endTransmission() == 0;
}

uint8_t decodeBcd(uint8_t value) {
  if ((value & 0x0F) > 9 || (value >> 4) > 9) {
    return UINT8_MAX;
  }
  return (value >> 4) * 10 + (value & 0x0F);
}

uint8_t encodeBcd(uint8_t value) {
  return ((value / 10) << 4) | (value % 10);
}

ClockStatus readClock(uint32_t &seconds) {
  uint8_t registers[rtcStatusRegister + 1];
  if (!readClockRegisters(0, registers, sizeof(registers))) {
    return ClockStatus::Unreachable;
  }
  if (registers[rtcStatusRegister] & rtcOscillatorStopped) {
    return ClockStatus::Unset;
  }
  const uint8_t year = decodeBcd(registers[6]);
  uint8_t hour = decodeBcd(registers[2] & 0x3F);
  if (registers[2] & 0x40) {
    const uint8_t hour12 = decodeBcd(registers[2] & 0x1F);
    if (hour12 < 1 || hour12 > 12) {
      return ClockStatus::InvalidDate;
    }
    hour = hour12 % 12 + ((registers[2] & 0x20) ? 12 : 0);
  }
  const ClockDate date{uint16_t(2000 + year), decodeBcd(registers[5] & 0x1F),
                      decodeBcd(registers[4] & 0x3F), hour,
                      decodeBcd(registers[1]), decodeBcd(registers[0])};
  if ((registers[5] & 0xE0) || (registers[4] & 0xC0) || (registers[2] & 0x80) || !validClockDate(date)) {
    return ClockStatus::InvalidDate;
  }
  seconds = clockSeconds(date);
  return ClockStatus::Ready;
}

bool setClock(const ClockDate &date) {
  const uint32_t seconds = clockSeconds(date);
  uint8_t controlStatus[2];
  if (!readClockRegisters(rtcStatusRegister - 1, controlStatus, sizeof(controlStatus))) {
    return false;
  }
  const uint8_t registers[] = {
    encodeBcd(date.second), encodeBcd(date.minute), encodeBcd(date.hour),
    uint8_t((seconds / secondsPerDay + 6) % 7 + 1), encodeBcd(date.day),
    encodeBcd(date.month), encodeBcd(date.year - 2000)
  };
  if (!writeClockRegisters(0, registers, sizeof(registers))) {
    return false;
  }
  controlStatus[0] &= 0x7F;  // Keep the oscillator enabled on backup power.
  controlStatus[1] &= ~rtcOscillatorStopped;
  if (!writeClockRegisters(rtcStatusRegister - 1, controlStatus, sizeof(controlStatus))) {
    return false;
  }
  uint32_t verified;
  return readClock(verified) == ClockStatus::Ready && verified - seconds <= 1;
}

// EEPROM journal. Use the record numbers to find the newest entry after a restart.
void updateUptime(uint32_t now) {
  const uint32_t elapsed = now - uptimeTick;
  if (elapsed >= 1000) {
    const uint32_t seconds = elapsed / 1000;
    uptimeSeconds += seconds;
    uptimeTick += seconds * 1000;
  }
}

int logSlotAddress(uint8_t slot) {
  return logAddress + slot * sizeof(ErrorRecord);
}

uint16_t recordChecksum(const ErrorRecord &record) {
  uint16_t crc = 0xFFFF;
  const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
  for (uint8_t i = 0; i < offsetof(ErrorRecord, checksum); ++i) {
    crc ^= uint16_t(bytes[i]) << 8;
    for (uint8_t bit = 0; bit < 8; ++bit) {
      crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
    }
  }
  return crc;
}

bool validErrorRecord(const ErrorRecord &record) {
  return record.commit == logCommit && record.event < uint8_t(FaultEvent::Count) &&
         record.slot <= noLogSlot && !(record.flags & ~(logUtc | logFirstInRun)) &&
         (!(record.flags & logUtc) || record.timestamp < clockSpan) &&
         record.checksum == recordChecksum(record);
}

void initializeErrorLog() {
  logWriteSlot = 0;
  logNextNumber = 1;
  bool found = false;
  uint32_t newest = 0;
  for (uint8_t i = 0; i < logCapacity; ++i) {
    ErrorRecord record;
    EEPROM.get(logSlotAddress(i), record);
    if (validErrorRecord(record) &&
        (!found || (record.number != newest && uint32_t(record.number - newest) < 0x80000000UL))) {
      found = true;
      newest = record.number;
      logWriteSlot = (i + 1) % logCapacity;
    }
  }
  if (found) {
    logNextNumber = newest + 1;
  }
}

void recordFault(FaultEvent event, uint8_t slot, uint16_t reading = noLogReading,
                 uint16_t lower = noLogReading, uint16_t upper = noLogReading) {
  updateUptime(millis());
  uint32_t &last = lastFaultSecond[uint8_t(event)][slot];
  const uint32_t now = uptimeSeconds + 1;  // Zero is reserved for an unseen fault.
  if (last && now - last < logRepeatSeconds) {
    return;
  }
  if (logQueueSize == logQueueCapacity) {
    if (logDropped < UINT16_MAX) {
      ++logDropped;
    }
    return;
  }
  uint32_t timestamp = uptimeSeconds;
  uint8_t flags = firstFaultThisRun ? logFirstInRun : 0;
  if (readClock(timestamp) == ClockStatus::Ready) {
    flags |= logUtc;
  }
  ErrorRecord record{logNextNumber++, timestamp, reading, lower, upper,
                     uint8_t(event), slot, flags, 0, logCommit};
  record.checksum = recordChecksum(record);
  logQueue[(logQueueHead + logQueueSize) % logQueueCapacity] = record;
  ++logQueueSize;
  firstFaultThisRun = false;
  last = now;
}

void recordGuardFault(FaultEvent event, uint16_t reading) {
  recordFault(event, selected, reading, active.lightAverage - active.tolerance,
              active.lightAverage + active.tolerance);
}

void serviceLogWrite() {
  if (!logQueueSize || !eeprom_is_ready()) {
    return;
  }
  const int address = logSlotAddress(logWriteSlot);
  constexpr uint8_t commitOffset = offsetof(ErrorRecord, commit);
  const auto *bytes = reinterpret_cast<const uint8_t *>(&logQueue[logQueueHead]);
  if (logWritePhase == 0) {
    EEPROM.update(address + commitOffset, 0);
  } else if (logWritePhase <= sizeof(ErrorRecord)) {
    EEPROM.update(address + logWritePhase - 1, bytes[logWritePhase - 1]);
  } else {
    // The commit write has completed. Reuse the next slot on the next append.
    logWriteSlot = (logWriteSlot + 1) % logCapacity;
    logQueueHead = (logQueueHead + 1) % logQueueCapacity;
    --logQueueSize;
    logWritePhase = 0;
    return;
  }
  ++logWritePhase;
}

PGM_P faultName(FaultEvent event) {
  // Keep each label at 20 characters or fewer so a heading fits the Mega's UART buffer.
  switch (event) {
    case FaultEvent::CorrectionFailed: return PSTR("correction failed");
    case FaultEvent::ReplayBelowCutoff: return PSTR("replay below cutoff");
    case FaultEvent::ReplaySaturated: return PSTR("replay saturated");
    case FaultEvent::CheckBelowCutoff: return PSTR("check below cutoff");
    case FaultEvent::CheckSaturated: return PSTR("check saturated");
    case FaultEvent::OffCalibrationTooBright: return PSTR("off cal too bright");
    case FaultEvent::PresetLightUnusable: return PSTR("preset light invalid");
    case FaultEvent::SequenceContainsPower: return PSTR("power in preset");
    case FaultEvent::SequenceTooLong: return PSTR("RF sequence too long");
    case FaultEvent::PresetRfTimeout: return PSTR("preset learn no RF");
    case FaultEvent::PowerRfTimeout: return PSTR("power learn no RF");
    case FaultEvent::IrPowerCodeMissing: return PSTR("IR power missing");
    case FaultEvent::SwitchPowerCodeMissing: return PSTR("switch power missing");
    default: return PSTR("unknown fault");
  }
}

void formatLogRecord(const ErrorRecord &record) {
  char time[25];
  if (record.flags & logUtc) {
    formatUtc(time, sizeof(time), record.timestamp);
  } else {
    snprintf_P(time, sizeof(time), PSTR("+%02lu:%02u:%02u"),
               (unsigned long)(record.timestamp / 3600), unsigned(record.timestamp % 3600 / 60),
               unsigned(record.timestamp % 60));
  }
  snprintf_P(logLine, sizeof(logLine), PSTR("#%lu %s%s slot=%c %S\r\n"),
             (unsigned long)record.number, time, record.flags & logFirstInRun ? "*" : "",
             record.slot == noLogSlot ? '-' : slotDigit(record.slot), faultName(FaultEvent(record.event)));
}

void formatLogDetails(const ErrorRecord &record) {
  const bool calibration = record.event == uint8_t(FaultEvent::PresetLightUnusable) ||
                           record.event == uint8_t(FaultEvent::OffCalibrationTooBright);
  snprintf_P(logLine, sizeof(logLine), PSTR("  #%lu A0=%u %S=%u-%u\r\n"),
             (unsigned long)record.number, unsigned(record.reading),
             calibration ? PSTR("observed") : PSTR("target"), unsigned(record.lower), unsigned(record.upper));
}

void requestLog(uint8_t limit) {
  if (logView != LogView::Idle) {
    Serial.println(F("Log read already in progress."));
    return;
  }
  logLimit = limit;
  logScanOffset = logSnapshotSize = 0;
  logView = LogView::Collecting;
}

void serviceErrorLog(uint32_t now) {
  updateUptime(now);
  if (teach != Teach::Idle || guard == Guard::Playing) {
    return;
  }
  // Finish queued entries before taking the snapshot, then pause writes until it is complete.
  if (logView == LogView::Collecting && (logScanOffset || !logQueueSize)) {
    if (!eeprom_is_ready()) {
      return;
    }
    ErrorRecord record;
    EEPROM.get(logSlotAddress((logWriteSlot + logScanOffset) % logCapacity), record);
    if (validErrorRecord(record)) {
      logSnapshot[logSnapshotSize++] = record;
    }
    if (++logScanOffset == logCapacity) {
      const uint8_t shown = min(logSnapshotSize, logLimit);
      logPrintIndex = logSnapshotSize - shown;
      snprintf_P(logLine, sizeof(logLine), PSTR("Log: %u of %u saved. Queue drops: %u. *=new run.\r\n"),
                 unsigned(shown), unsigned(logSnapshotSize), unsigned(logDropped));
      logLineLength = strlen(logLine);
      logPrintDetails = false;
      logView = LogView::Printing;
    }
    return;
  }

  serviceLogWrite();
  if (logView != LogView::Printing || !Serial.availableForWrite()) {
    return;
  }
  if (!logLineLength) {
    if (logPrintIndex == logSnapshotSize) {
      logView = LogView::Idle;
      return;
    }
    const ErrorRecord &record = logSnapshot[logPrintIndex];
    if (logPrintDetails) {
      formatLogDetails(record);
      logPrintDetails = false;
      ++logPrintIndex;
    } else {
      formatLogRecord(record);
      logPrintDetails = record.lower != noLogReading && record.upper != noLogReading;
      if (!logPrintDetails) {
        ++logPrintIndex;
      }
    }
    logLineLength = strlen(logLine);
  }
  // Only enqueue whole lines, so live diagnostics can appear between them.
  if (Serial.availableForWrite() >= logLineLength) {
    Serial.write(reinterpret_cast<const uint8_t *>(logLine), logLineLength);
    logLineLength = 0;
  }
}

void printClock() {
  uint32_t seconds;
  switch (readClock(seconds)) {
    case ClockStatus::Ready: {
      char time[21];
      formatUtc(time, sizeof(time), seconds);
      Serial.println(time);
      break;
    }
    case ClockStatus::Unreachable:
      Serial.println(F("Clock unavailable. New errors use uptime."));
      break;
    case ClockStatus::Unset:
    case ClockStatus::InvalidDate:
      Serial.println(F("Clock time is invalid. Use TIME SET YYYY-MM-DDTHH:MM:SSZ."));
      break;
  }
}

void initializeBank() {
  uint32_t marker = 0;
  EEPROM.get(markerAddress, marker);
  if (marker == bankVersion) {
    return;
  }
  // Invalidate the version until the one-time reset completes. Skip the power record.
  for (int i = 0; i < powerAddress; ++i) {
    EEPROM.update(i, 0xFF);
  }
  for (int i = configAddress; i < storageEnd; ++i) {
    if (i < markerAddress || i >= markerAddress + int(sizeof(marker))) {
      EEPROM.update(i, 0xFF);
    }
  }
  EEPROM.put(markerAddress, bankVersion);
  Serial.println(F("New sequence bank ready. Old numbered presets and light limits cleared."));
}

void loadActive() {
  EEPROM.get(sequenceAddress + selected * sizeof(Sequence), active);
  if (!validSequence(active) || active.check != sequenceCheck(active) ||
      active.lightAverage >= saturation || active.lightAverage <= active.tolerance ||
      active.lightAverage + active.tolerance >= saturation || active.tolerance < 8) {
    active = {};
  }
}

void savePanel() {
  EEPROM.update(configAddress, selected | (paused ? 0x80 : 0));
}

void setLitMinimum(uint16_t value) {
  litMinimum = value;
  const uint16_t check = ~value;
  EEPROM.put(litAddress, value);
  EEPROM.put(litAddress + sizeof(value), check);
}

void warn(const __FlashStringHelper *message) {
  warningAt = millis();
  warned = true;
  Serial.println(message);
}

uint32_t sendCode(const Preset &preset, uint8_t frames) {
  radio.setProtocol(preset.protocol);
  radio.setPulseLength(preset.pulseUs);
  radio.setRepeatTransmit(frames);
  digitalWrite(sendingLed, HIGH);
  // Keep the 50 us IR sampling interrupt out of rc-switch's timed pulses.
  IrReceiver.stopTimer();
  const uint32_t before = micros();
  radio.send(preset.code, preset.bits);
  const uint32_t elapsed = micros() - before;
  lastRfAt = millis();
  IrReceiver.restartTimer();
  hasSent = true;
  return elapsed;
}

void accountRf(uint32_t durationUs) {
  if (!durationUs) {
    return;
  }
  const uint32_t elapsed = lastRfAt - quietStartedAt;
  const uint32_t remaining = elapsed < quietMs ? quietMs - elapsed : 0;
  // Treat the full send duration as occupied time and leave a conservative gap.
  const uint32_t calculated = ((durationUs + 999UL) / 1000UL) * 12UL;
  quietMs = max(remaining, max(minimumQuietMs, calculated));
  quietStartedAt = lastRfAt;
}

void accountReplay() {
  accountRf(replayTimeUs);
  replayTimeUs = 0;
}

void resetGuard(bool watch, uint32_t now) {
  if (guard == Guard::Playing) {
    accountReplay();
  }
  guard = watch ? Guard::Watching : Guard::Waiting;
  guardSince = now;
  matching = differing = darkSamples = attempts = 0;
  sensorLit = false;
}

bool receiveCode(Preset &received) {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (radio.available()) {
      received = {radio.getReceivedValue(), radio.getReceivedDelay(),
                  radio.getReceivedBitlength(), radio.getReceivedProtocol()};
      radio.resetAvailable();
    }
  }
  return valid(received);
}

void printReceivedCode(const Preset &received) {
  Serial.print(F("RF 0x"));
  Serial.print(received.code, HEX);
  Serial.print(' ');
  Serial.print(received.bits);
  Serial.print(F("b p"));
  Serial.print(received.protocol);
}

bool addStep(const Preset &received, uint32_t now) {
  const uint32_t elapsed = now - lastCaptureAt;
  const uint32_t frameMs = (frameUs(received) + 999UL) / 1000UL;
  if (draft.count) {
    Step &previous = draft.steps[draft.count - 1];
    // The decoder reports repeated frames in groups. Nearby identical reports are one hold.
    if (sameCode(previous.rf, received) && elapsed <= 2 * frameMs + 30) {
      const uint32_t addedFrames = max(1UL, (elapsed + frameMs / 2) / frameMs);
      if (previous.frames + addedFrames > 255) {
        return false;
      }
      previous.frames += addedFrames;
      lastCaptureAt = now;
      return validSequence(draft);
    }
  }
  if (draft.count == maxSteps) {
    return false;
  }
  uint8_t gap = 0;
  if (draft.count) {
    const uint32_t estimatedGap = elapsed > 2 * frameMs ? elapsed - 2 * frameMs : 0;
    gap = constrain(estimatedGap, minStepGapMs, maxStepGapMs);
  }
  draft.steps[draft.count++] = {received, normalFrames, gap};
  lastCaptureAt = now;
  return validSequence(draft);
}

void endRfListening() {
  radio.disableReceive();
  IrReceiver.restartTimer();
}

void stopTeaching(uint32_t now) {
  if (teach == Teach::Radio || teach == Teach::Power) {
    endRfListening();
  }
  teach = Teach::Idle;
  resetGuard(false, now);
}

void startMeasurement(uint32_t now, bool off) {
  phaseAt = now;
  lastSampleAt = now;
  lightSum = lightSamples = lightMax = 0;
  lightMin = 1023;
  teach = off ? Teach::MeasureOff : Teach::MeasurePreset;
}

void finishMeasurement(uint32_t now) {
  const bool off = teach == Teach::MeasureOff;
  const uint16_t mean = (lightSum + lightSamples / 2) / lightSamples;
  Serial.print(F("Light min/mean/max: "));
  Serial.print(lightMin);
  Serial.print('/');
  Serial.print(mean);
  Serial.print('/');
  Serial.println(lightMax);
  stopTeaching(now);
  if (off) {
    if (lightMax >= saturation - 12) {
      recordFault(FaultEvent::OffCalibrationTooBright, noLogSlot, lightMax, lightMin, lightMax);
      warn(F("Off reading too bright. Shield or reposition the sensor and try D again."));
    } else {
      setLitMinimum(max(litMinimum, uint16_t(lightMax + 12)));
      Serial.print(F("Lit minimum saved: "));
      Serial.println(litMinimum);
    }
    return;
  }

  const uint16_t variation = max(mean - lightMin, lightMax - mean);
  const uint16_t tolerance = max(8U, unsigned(variation + 4));
  if (lightMax >= saturation || mean <= tolerance || mean + tolerance >= saturation ||
      (litMinimum && mean - tolerance < litMinimum)) {
    recordFault(FaultEvent::PresetLightUnusable, selected, mean, lightMin, lightMax);
    warn(F("Light level unsuitable for guarding. Old sequence kept."));
    return;
  }
  draft.lightAverage = mean;
  draft.tolerance = tolerance;
  draft.check = sequenceCheck(draft);
  EEPROM.put(sequenceAddress + selected * sizeof(Sequence), draft);
  active = draft;
  paused = false;
  savePanel();
  resetGuard(false, now);
  Serial.print(F("Saved sequence in slot "));
  Serial.print(slotDigit(selected));
  Serial.print(F(", bursts: "));
  Serial.println(active.count);
  Serial.print(F("Light band: "));
  Serial.print(active.lightAverage - active.tolerance);
  Serial.print('-');
  Serial.println(active.lightAverage + active.tolerance);
  if (!litMinimum) {
    Serial.println(F("Guard awaits the lamp-off measurement. Turn the lamp off and press D."));
  }
}

void updateTeaching(uint32_t now) {
  if (teach == Teach::Radio || teach == Teach::Power) {
    Preset received{};
    if (now - phaseAt < teachWindowMs && receiveCode(received)) {
      if (teach == Teach::Power) {
        stopTeaching(now);
        printReceivedCode(received);
        Serial.println(F(" -> power"));
        powerCode = received;
        EEPROM.put(powerAddress, StoredPreset{received, checkValue(received)});
        loadActive();
        Serial.println(F("Cockpit power command saved."));
        return;
      }
      const uint8_t previousCount = draft.count;
      if (!addStep(received, now)) {
        stopTeaching(now);
        const FaultEvent event = sameCode(received, powerCode) ?
                                 FaultEvent::SequenceContainsPower : FaultEvent::SequenceTooLong;
        recordFault(event, selected);
        printReceivedCode(received);
        Serial.println(F(" -> rejected"));
        warn(F("Power command or sequence too long. Old sequence kept."));
        return;
      }
      printReceivedCode(received);
      Serial.print(draft.count == previousCount ? F(" -> hold, step ") : F(" -> step "));
      Serial.print(draft.count);
      Serial.print(F(", frames "));
      Serial.println(draft.steps[draft.count - 1].frames);
    }
    if (now - phaseAt >= teachWindowMs) {
      endRfListening();
      if (teach == Teach::Power || !draft.count) {
        const bool power = teach == Teach::Power;
        teach = Teach::Idle;
        recordFault(power ? FaultEvent::PowerRfTimeout : FaultEvent::PresetRfTimeout,
                    power ? noLogSlot : selected);
        warn(F("No supported RF command heard. Old sequence kept."));
      } else {
        teach = Teach::Settle;
        phaseAt = now;
        Serial.println(F("RF recording finished. Keep the final lamp setting steady."));
      }
    }
  } else if (teach == Teach::Settle && now - phaseAt >= settleMs) {
    startMeasurement(now, false);
  } else if ((teach == Teach::MeasurePreset || teach == Teach::MeasureOff) &&
             now - lastSampleAt >= calibrationSampleMs) {
    lastSampleAt = now;
    const uint16_t reading = analogRead(photoPin);
    lightMin = min(lightMin, reading);
    lightMax = max(lightMax, reading);
    lightSum += reading;
    ++lightSamples;
    if (now - phaseAt >= measureMs) {
      finishMeasurement(now);
    }
  }
}

bool readableLight(uint16_t reading) {
  return litMinimum && reading >= litMinimum && reading < saturation;
}

bool canGuard() {
  return litMinimum && active.lightAverage - active.tolerance >= litMinimum;
}

void printSlotLight(uint16_t reading) {
  Serial.print(F(" slot "));
  Serial.print(slotDigit(selected));
  Serial.print(F(": A0="));
  Serial.print(reading);
  Serial.print(F(" target="));
  Serial.print(active.lightAverage - active.tolerance);
  Serial.print('-');
  Serial.print(active.lightAverage + active.tolerance);
}

void logCheck(uint16_t reading, const __FlashStringHelper *result) {
  Serial.print(F("Check"));
  printSlotLight(reading);
  Serial.print(F(" -> "));
  Serial.println(result);
}

void startReplay(uint32_t now, uint16_t reading, ReplaySource source) {
  guard = Guard::Playing;
  stepIndex = 0;
  replayTimeUs = 0;
  replayStartedAt = now;
  ++attempts;
  if (source == ReplaySource::Optical) {
    Serial.print(attempts == 1 ? F("Auto") : F("Retry"));
  } else {
    Serial.print(source == ReplaySource::Infrared ? F("IR Recall") : F("Recall"));
  }
  printSlotLight(reading);
  if (source == ReplaySource::Optical) {
    Serial.print(F(" wait="));
    Serial.print(now - mismatchStartedAt);
    Serial.print(F(" ms"));
  }
  Serial.println('.');
}

void updateGuard(uint32_t now) {
  if (teach != Teach::Idle || !active.count) {
    sensorLit = false;
    return;
  }
  if (guard == Guard::Playing) {
    const Step &step = active.steps[stepIndex];
    if (stepIndex && now - lastRfAt < step.gapMs) {
      return;
    }
    const uint16_t reading = analogRead(photoPin);
    if (!readableLight(reading)) {
      resetGuard(false, now);
      recordGuardFault(reading >= saturation ? FaultEvent::ReplaySaturated : FaultEvent::ReplayBelowCutoff, reading);
      Serial.print(F("Stopped"));
      printSlotLight(reading);
      Serial.println('.');
      warn(F("Light unreadable. Stopped sequence."));
      return;
    }
    replayTimeUs += sendCode(step.rf, step.frames);
    if (++stepIndex == active.count) {
      accountReplay();
      guard = Guard::Checking;
      guardSince = lastRfAt;
      matching = differing = 0;
      outsideLogged = false;
      Serial.print(F("Replay sent in "));
      Serial.print(lastRfAt - replayStartedAt);
      Serial.println(F(" ms."));
    }
    return;
  }
  if (guard != Guard::Checking && (paused || !canGuard() || guard == Guard::Fault)) {
    sensorLit = false;
    return;
  }
  if (now - guardSince < settleMs || now - lastSampleAt < guardSampleMs) {
    return;
  }
  lastSampleAt = now;
  const uint16_t reading = analogRead(photoPin);
  if (!readableLight(reading)) {
    sensorLit = false;
    matching = differing = 0;
    if (++darkSamples >= confirmSamples) {
      if (guard == Guard::Checking) {
        recordGuardFault(reading >= saturation ? FaultEvent::CheckSaturated : FaultEvent::CheckBelowCutoff, reading);
        logCheck(reading, reading < litMinimum ? F("below lamp-off cutoff") : F("near saturation"));
      }
      resetGuard(false, now);
    }
    return;
  }
  darkSamples = 0;
  const bool inBand = abs(int(reading) - int(active.lightAverage)) <= int(active.tolerance);
  if (inBand) {
    differing = 0;
    if (matching < confirmSamples && ++matching == confirmSamples) {
      if (guard == Guard::Checking) {
        logCheck(reading, F("in band"));
      }
      sensorLit = !paused && canGuard();
      attempts = 0;
      guard = sensorLit ? Guard::Watching : Guard::Waiting;
    }
    return;
  }
  matching = 0;
  if (guard == Guard::Waiting) {
    return;
  }
  sensorLit = true;
  if (differing < confirmSamples) {
    if (!differing) {
      mismatchStartedAt = now;
    }
    ++differing;
  }
  if (differing == confirmSamples) {
    if (guard == Guard::Checking && !outsideLogged) {
      logCheck(reading, F("outside band"));
      outsideLogged = true;
    }
    if (paused || !canGuard()) {
      resetGuard(false, now);
      return;
    }
    if (attempts >= 2) {
      guard = Guard::Fault;
      recordGuardFault(FaultEvent::CorrectionFailed, reading);
      warn(F("Two corrections failed. Select the digit again after checking the lamp."));
    } else if (now - quietStartedAt >= quietMs) {
      startReplay(now, reading, ReplaySource::Optical);
    }
  }
}

void recallSlot(uint8_t slot, uint32_t now, ReplaySource source) {
  resetGuard(false, now);
  selected = slot;
  powerTarget = false;
  loadActive();
  savePanel();
  if (!active.count) {
    warn(F("Empty slot. Press B to teach a sequence."));
    return;
  }
  const uint16_t reading = analogRead(photoPin);
  if (readableLight(reading)) {
    startReplay(now, reading, source);
  } else {
    Serial.print(F("Selected"));
    printSlotLight(reading);
    Serial.println(F(" -> recall skipped: lamp light unreadable"));
  }
}

void togglePause(uint32_t now) {
  paused = !paused;
  resetGuard(!paused, now);
  savePanel();
  Serial.println(paused ? F("Optical replay paused.") : F("Optical replay enabled."));
}

void toggleLampPower(uint32_t now, bool infrared) {
  stopTeaching(now);
  if (valid(powerCode)) {
    accountRf(sendCode(powerCode, normalFrames));
    guardSince = lastRfAt;
  } else {
    recordFault(infrared ? FaultEvent::IrPowerCodeMissing : FaultEvent::SwitchPowerCodeMissing, noLogSlot);
    warn(F("No power command saved. Press A, then B, to learn it."));
  }
}

void updateIr(uint32_t now) {
  if (teach == Teach::Radio || teach == Teach::Power || !IrReceiver.decode()) {
    return;
  }
  const auto &data = IrReceiver.decodedIRData;
  const auto protocol = data.protocol;
  const uint16_t address = data.address;
  const uint16_t command = data.command;
  const uint8_t flags = data.flags;
  IrReceiver.resume();

  constexpr uint8_t ignoredFlags = IRDATA_FLAGS_IS_REPEAT | IRDATA_FLAGS_IS_AUTO_REPEAT |
                                   IRDATA_FLAGS_WAS_OVERFLOW | IRDATA_FLAGS_PARITY_FAILED;
  if (teach != Teach::Idle || protocol == UNKNOWN || (flags & ignoredFlags)) {
    return;
  }
  if ((protocol == NEC || protocol == NEC2) && address == elegooIrAddress) {
    if (command == elegooPowerCommand) {
      Serial.println(F("IR lamp power toggle."));
      toggleLampPower(now, true);
      return;
    }
    if (command == elegooPauseCommand) {
      Serial.println(F("IR pause toggle."));
      togglePause(now);
      return;
    }
    for (uint8_t digit = 0; digit < slotCount; ++digit) {
      if (command == elegooDigitCommands[digit]) {
        recallSlot(slotIndex('0' + digit), now, ReplaySource::Infrared);
        return;
      }
    }
  }
  Serial.print(F("IR p"));
  Serial.print(uint8_t(protocol));
  Serial.print(F(" address=0x"));
  Serial.print(address, HEX);
  Serial.print(F(" command=0x"));
  Serial.print(command, HEX);
  Serial.println(F(" -> no action"));
}

void handleKey(char key, uint32_t now) {
  if (key == '#') {
    stopTeaching(now);
    return;
  }
  if (teach != Teach::Idle) {
    return;
  }
  if (key >= '0' && key <= '9') {
    recallSlot(slotIndex(key), now, ReplaySource::Keypad);
  } else if (key == 'A') {
    powerTarget = true;
    Serial.println(F("Press B, then tap power on the original remote."));
  } else if (key == 'B') {
    resetGuard(false, now);
    draft = {};
    phaseAt = now;
    teach = powerTarget ? Teach::Power : Teach::Radio;
    IrReceiver.stopTimer();
    radio.enableReceive(digitalPinToInterrupt(rxPin));
    Serial.println(powerTarget ? F("Power learn: tap the remote power button.")
                              : F("Recording for 10 seconds. Start with a preset, then adjust it."));
  } else if (key == 'D') {
    resetGuard(false, now);
    startMeasurement(now, true);
    Serial.println(F("Measuring lamp-off light for three seconds."));
  } else if (key == '*') {
    togglePause(now);
  }
}

void handleSerial(uint32_t now) {
  if (!Serial.available()) {
    return;
  }
  const char ch = Serial.read();
  if (ch != '\n' && ch != '\r') {
    if (serialLength + 1U < sizeof(serialInput)) {
      serialInput[serialLength++] = ch;
    } else {
      serialOverflow = true;
    }
    return;
  }
  serialInput[serialLength] = '\0';
  if (!serialOverflow && strcmp(serialInput, "LOG") == 0) {
    requestLog(logCapacity);
  } else if (!serialOverflow && strncmp(serialInput, "LOG ", 4) == 0) {
    const char *limit = serialInput + 4;
    char *end;
    const unsigned long count = strtoul(limit, &end, 10);
    if (*limit >= '0' && *limit <= '9' && !*end && count >= 1 && count <= logCapacity) {
      requestLog(count);
    } else {
      Serial.print(F("Use LOG or LOG 1 through LOG "));
      Serial.println(logCapacity);
    }
  } else if (!serialOverflow && (strcmp(serialInput, "TIME") == 0 || strncmp(serialInput, "TIME SET ", 9) == 0)) {
    if (teach != Teach::Idle || guard == Guard::Playing) {
      Serial.println(F("Wait until recording or replay finishes before using TIME."));
    } else if (serialLength == 4) {
      printClock();
    } else {
      ClockDate date{};
      if (!parseClockDate(serialInput + 9, date)) {
        Serial.println(F("Use TIME SET YYYY-MM-DDTHH:MM:SSZ in UTC (years 2000-2099)."));
      } else if (!setClock(date)) {
        Serial.println(F("Could not verify the clock setting. Check the DS3231 wiring and try again."));
      } else {
        Serial.print(F("Clock set. UTC: "));
        printClock();
      }
    }
  } else if (!serialOverflow && serialLength == 1 && serialInput[0] == '?') {
    Serial.print(F("Lit minimum (0 = unset): "));
    Serial.println(litMinimum);
    Serial.print(F("Current light: "));
    Serial.println(analogRead(photoPin));
    Serial.print(F("Selected digit: "));
    Serial.println(slotDigit(selected));
    if (active.count) {
      Serial.print(F("Stored light average: "));
      Serial.println(active.lightAverage);
      Serial.print(F("Tolerance: "));
      Serial.println(active.tolerance);
    }
  } else if (!serialOverflow && serialLength > 2 && serialInput[0] == 'L' &&
             serialInput[1] == ' ' && teach == Teach::Idle) {
    char *end;
    const long value = strtol(serialInput + 2, &end, 10);
    if (!*end && value > 0 && value < saturation) {
      resetGuard(false, now);
      setLitMinimum(value);
      Serial.println(F("Lit minimum saved."));
    } else {
      warn(F("Use L followed by an integer between 1 and 1019."));
    }
  } else if (serialLength) {
    Serial.println(F("Commands: ?, L <cutoff>, LOG [count], TIME, TIME SET YYYY-MM-DDTHH:MM:SSZ."));
  }
  serialLength = 0;
  serialOverflow = false;
}

void updatePower(uint32_t now) {
  const bool reading = digitalRead(powerSwitchPin) == LOW;
  if (reading != switchRaw) {
    switchRaw = reading;
    switchChangedAt = now;
  }
  if (reading == switchStable || now - switchChangedAt < 30) {
    return;
  }
  switchStable = reading;
  toggleLampPower(now, false);
}

void showLeds(uint32_t now) {
  const bool measuring = teach == Teach::Settle || teach == Teach::MeasurePreset || teach == Teach::MeasureOff;
  digitalWrite(listeningLed, teach == Teach::Radio || teach == Teach::Power ||
                             (measuring && (now / 180) % 2 == 0));
  digitalWrite(guardLed, teach == Teach::Idle && !paused && sensorLit && guard != Guard::Fault);
  digitalWrite(sendingLed, guard == Guard::Playing || (hasSent && now - lastRfAt < 180));
  if (warned && now - warningAt >= 900) {
    warned = false;
  }
  digitalWrite(errorLed, warned || guard == Guard::Fault);
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  Wire.setWireTimeout(2500, true);
  pinMode(rxPin, INPUT);
  pinMode(photoPin, INPUT);
  pinMode(powerSwitchPin, INPUT_PULLUP);
  pinMode(listeningLed, OUTPUT);
  pinMode(sendingLed, OUTPUT);
  pinMode(errorLed, OUTPUT);
  pinMode(guardLed, OUTPUT);
  digitalWrite(txPin, LOW);
  radio.enableTransmit(txPin);
  IrReceiver.begin(irPin);
  // Clear the old preset bank once. Leave the separate cockpit power record in place.
  initializeBank();
  initializeErrorLog();
  StoredPreset power{};
  EEPROM.get(powerAddress, power);
  if (valid(power.preset) && power.check == checkValue(power.preset)) {
    powerCode = power.preset;
  }
  uint16_t savedLimit;
  uint16_t savedCheck;
  EEPROM.get(litAddress, savedLimit);
  EEPROM.get(litAddress + sizeof(savedLimit), savedCheck);
  if (savedLimit < saturation && uint16_t(~savedLimit) == savedCheck) {
    litMinimum = savedLimit;
  }
  const uint8_t panel = EEPROM.read(configAddress);
  if ((panel & 0x7F) < slotCount) {
    selected = panel & 0x7F;
    paused = panel & 0x80;
  }
  loadActive();
  switchStable = switchRaw = digitalRead(powerSwitchPin) == LOW;
  resetGuard(false, millis());
  Serial.println(F("Keypad or IR digit recalls; B records RF; # cancels; D measures lamp-off; * pauses. A then B learns power."));
  Serial.println(F("For saved errors use LOG [count]. For the optional DS3231 clock use TIME."));
}

void loop() {
  updatePower(millis());
  handleKey(keypad.getKey(), millis());
  handleSerial(millis());
  updateTeaching(millis());
  updateIr(millis());
  updateGuard(millis());
  showLeds(millis());
  serviceErrorLog(millis());
}
