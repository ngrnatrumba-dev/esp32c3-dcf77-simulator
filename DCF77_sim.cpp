/*
  DCF77 AM Simulator for ESP32-C3 SuperMini
  Version: 2.6 (English Edition)
  Core: ESP32 by Espressif Systems 3.x
  
  Features:
  - Strict input validation (prevents invalid dates/times).
  - Custom frame injection ('frame=' command) for receiver stress testing.
  - Clean, aligned serial log with a bit-position ruler.
  - Visual feedback via the integrated LED (blinks during 100/200ms pulses).
  
  Generates a 77.500 kHz AM modulated signal on GPIO4.
  Short-range inductive coupling (ferrite coil).
*/

#include <Arduino.h>

// ============================================================================
// 1. HARDWARE CONFIGURATION
// ============================================================================
#define DCF_PIN          4      // GPIO for LEDC output
#define LED_PIN          8      // GPIO for integrated ESP32-C3 SuperMini LED (Active Low)
#define FREQ_HZ          77500  // DCF77 carrier frequency
#define PWM_RESOLUTION   8      // 8 bit (0-255)
#define DUTY_NORMALE     128    // 50% duty cycle (normal carrier)
#define DUTY_RIDOTTO     16     // ~6.25% duty cycle (reduction)

// ============================================================================
// 2. DATA STRUCTURES AND STATE
// ============================================================================
struct TimeData {
  uint8_t sec, min, hour, day, dow, month;
  uint16_t year;
};

static TimeData currentTime;
static TimeData targetTime;

static uint8_t frame[60];
static uint8_t customFrame[60];
static bool customFrameActive = false;

static unsigned long lastSecondMs = 0;
static uint8_t currentSecond = 0;

static bool logEnabled = true;
static bool isRunning = true;

// ============================================================================
// 3. TIME AND DCF77 SUPPORT FUNCTIONS
// ============================================================================
bool isLeapYear(uint16_t year) {
  return (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
}

uint8_t daysInMonth(uint8_t m, uint16_t y) {
  static const uint8_t d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  if (m == 2 && isLeapYear(y)) return 29;
  return d[m - 1];
}

uint8_t calculateDOW(uint16_t y, uint8_t m, uint8_t d) {
  if (m < 3) { m += 12; y--; }
  uint8_t k = y % 100;
  uint8_t j = y / 100;
  uint8_t h = (d + (13 * (m + 1)) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
  return (h + 5) % 7 + 1; // 1=Mon, 7=Sun
}

void advanceTime() {
  currentTime.sec = 0;
  currentTime.min++;
  if (currentTime.min >= 60) {
    currentTime.min = 0;
    currentTime.hour++;
    if (currentTime.hour >= 24) {
      currentTime.hour = 0;
      currentTime.day++;
      if (currentTime.day > daysInMonth(currentTime.month, currentTime.year)) {
        currentTime.day = 1;
        currentTime.month++;
        if (currentTime.month > 12) {
          currentTime.month = 1;
          currentTime.year++;
        }
      }
      currentTime.dow = calculateDOW(currentTime.year, currentTime.month, currentTime.day);
    }
  }
}

bool isCEST(uint16_t y, uint8_t m, uint8_t d) {
  if (m < 3 || m > 10) return false;
  if (m > 3 && m < 10) return true;
  uint8_t lastSunMar = 31 - ((5 * y / 4 + 4) % 7); 
  uint8_t lastSunOct = 31 - ((5 * y / 4 + 1) % 7);
  if (m == 3) return d >= lastSunMar;
  if (m == 10) return d < lastSunOct;
  return false;
}

int countBits(int start, int end) {
  int count = 0;
  for (int i = start; i <= end; i++) count += frame[i];
  return count;
}

void buildFrame() {
  targetTime = currentTime;
  targetTime.min++;
  if (targetTime.min >= 60) {
    targetTime.min = 0;
    targetTime.hour++;
    if (targetTime.hour >= 24) {
      targetTime.hour = 0;
      targetTime.day++;
      if (targetTime.day > daysInMonth(targetTime.month, targetTime.year)) {
        targetTime.day = 1;
        targetTime.month++;
        if (targetTime.month > 12) {
          targetTime.month = 1;
          targetTime.year++;
        }
      }
      targetTime.dow = calculateDOW(targetTime.year, targetTime.month, targetTime.day);
    }
  }

  memset(frame, 0, sizeof(frame));
  frame[0] = 0;
  for (int i = 1; i <= 15; i++) frame[i] = 0;

  bool cest = isCEST(targetTime.year, targetTime.month, targetTime.day);
  frame[16] = 0;
  frame[17] = cest ? 0 : 1;
  frame[18] = cest ? 1 : 0;
  frame[19] = 0;
  frame[20] = 1;

  int m_units = targetTime.min % 10;
  int m_tens = targetTime.min / 10;
  for (int i = 0; i < 4; i++) frame[21 + i] = (m_units >> i) & 1;
  for (int i = 0; i < 3; i++) frame[25 + i] = (m_tens >> i) & 1;
  frame[28] = (countBits(21, 27) % 2 != 0) ? 1 : 0;

  int h_units = targetTime.hour % 10;
  int h_tens = targetTime.hour / 10;
  for (int i = 0; i < 4; i++) frame[29 + i] = (h_units >> i) & 1;
  for (int i = 0; i < 2; i++) frame[33 + i] = (h_tens >> i) & 1;
  frame[35] = (countBits(29, 34) % 2 != 0) ? 1 : 0;

  int d_units = targetTime.day % 10;
  int d_tens = targetTime.day / 10;
  for (int i = 0; i < 4; i++) frame[36 + i] = (d_units >> i) & 1;
  for (int i = 0; i < 2; i++) frame[40 + i] = (d_tens >> i) & 1;

  int dow = targetTime.dow;
  for (int i = 0; i < 3; i++) frame[42 + i] = (dow >> i) & 1;

  int mo_units = targetTime.month % 10;
  int mo_tens = targetTime.month / 10;
  for (int i = 0; i < 4; i++) frame[45 + i] = (mo_units >> i) & 1;
  frame[49] = (mo_tens >> 0) & 1;

  int y_units = (targetTime.year % 100) % 10;
  int y_tens = (targetTime.year % 100) / 10;
  for (int i = 0; i < 4; i++) frame[50 + i] = (y_units >> i) & 1;
  for (int i = 0; i < 4; i++) frame[54 + i] = (y_tens >> i) & 1;

  frame[58] = (countBits(36, 57) % 2 != 0) ? 1 : 0;
}

void printFrame() {
  if (!logEnabled) return;
  
  const char* dowStr[] = {"", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  bool cest = isCEST(targetTime.year, targetTime.month, targetTime.day);

  // Line 1: Description
  if (customFrameActive) {
    Serial.println("🔁 CUSTOM FRAME:");
  } else {
    Serial.printf("📡 FRAME: %04d-%02d-%02d %s %02d:%02d (%s)\n", 
                  targetTime.year, targetTime.month, targetTime.day, 
                  dowStr[targetTime.dow], targetTime.hour, targetTime.min,
                  cest ? "CEST" : "CET");
  }

  // Line 2: The 60 bits (compact, no spaces)
  Serial.print("   | ");
  for (int i = 0; i < 60; i++) {
    Serial.print(frame[i]);
  }
  Serial.println();

  // Line 3: Tens ruler
  Serial.print("   | ");
  for (int i = 0; i < 60; i++) {
    Serial.print((char)('0' + (i / 10)));
  }
  Serial.println();

  // Line 4: Units ruler
  Serial.print("   | ");
  for (int i = 0; i < 60; i++) {
    Serial.print((char)('0' + (i % 10)));
  }
  Serial.println();
}

// ============================================================================
// 4. SERIAL COMMAND PARSER
// ============================================================================
bool parseAndValidateDateTime(String timeStr, TimeData &outTime) {
  if (timeStr.length() != 16) return false;
  if (timeStr[2] != '-' || timeStr[5] != '-' || timeStr[10] != ',' || timeStr[13] != ':') return false;

  int d = timeStr.substring(0, 2).toInt();
  int m = timeStr.substring(3, 5).toInt();
  int y = timeStr.substring(6, 10).toInt();
  int h = timeStr.substring(11, 13).toInt();
  int min = timeStr.substring(14, 16).toInt();

  if (d < 1 || d > 31) return false;
  if (m < 1 || m > 12) return false;
  if (y < 2000 || y > 2099) return false;
  if (h < 0 || h > 23) return false;
  if (min < 0 || min > 59) return false;
  if (d > daysInMonth(m, y)) return false;

  outTime.day = d;
  outTime.month = m;
  outTime.year = y;
  outTime.hour = h;
  outTime.min = min;
  outTime.sec = 0;
  outTime.dow = calculateDOW(y, m, d);
  return true;
}

void processCommand(String cmd) {
  cmd.trim();
  if (cmd.length() == 0) return;

  // --- SET_TIME ---
  if (cmd.startsWith("set_time")) {
    if (cmd.indexOf("=") > 0) {
      String timeStr = cmd.substring(cmd.indexOf("=") + 1);
      TimeData newTime;
      if (parseAndValidateDateTime(timeStr, newTime)) {
        currentTime = newTime;
        customFrameActive = false;
        isRunning = true;
        
        currentSecond = 0;
        lastSecondMs = millis();
        buildFrame();
        printFrame();
        Serial.printf("✅ Time set: %02d-%02d-%04d %02d:%02d\n", 
                      currentTime.day, currentTime.month, currentTime.year, 
                      currentTime.hour, currentTime.min);
      } else {
        Serial.println("❌ Invalid format. Use: DD-MM-YYYY,HH:MM (e.g., 20-12-2026,14:30)");
      }
    } else {
      // Show status
      const char* dowStr[] = {"", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
      Serial.printf("⏱️ Status: %s %02d/%02d/%04d %02d:%02d:%02d | Custom: %s | TX: %s\n",
                    dowStr[currentTime.dow], currentTime.day, currentTime.month, currentTime.year,
                    currentTime.hour, currentTime.min, currentTime.sec,
                    customFrameActive ? "ACTIVE" : "OFF",
                    isRunning ? "ON" : "PAUSED");
    }
  }
  // --- CUSTOM FRAME ---
  else if (cmd.startsWith("frame=")) {
    String bits = cmd.substring(6);
    bits.trim();
    
    // Remove spaces and invisible characters
    String cleanBits = "";
    for (int i = 0; i < bits.length(); i++) {
      if (bits[i] == '0' || bits[i] == '1') {
        cleanBits += bits[i];
      }
    }
    
    if (cleanBits.length() != 59) {
      Serial.printf("❌ Invalid length: %d bits. Frame must be exactly 59 bits (only 0 and 1).\n", cleanBits.length());
      return;
    }
    
    memset(customFrame, 0, sizeof(customFrame));
    for (int i = 0; i < 59; i++) {
      customFrame[i] = cleanBits[i] - '0';
    }
    customFrameActive = true;
    currentSecond = 0;
    lastSecondMs = millis();
    memcpy(frame, customFrame, sizeof(frame));
    printFrame();
    Serial.println("✅ Custom frame activated in loop.");
  }
  // --- STOP / START ---
  else if (cmd == "stop") {
    isRunning = false;
    ledcWrite(DCF_PIN, 0);
    digitalWrite(LED_PIN, HIGH); // OFF (Active Low)
    Serial.println("⏸️ Transmission PAUSED (carrier OFF).");
  }
  else if (cmd == "start") {
    isRunning = true;
    lastSecondMs = millis();
    Serial.println("▶️ Transmission resumed.");
  }
  // --- LOG ---
  else if (cmd == "log=on") {
    logEnabled = true;
    Serial.println("✅ Log enabled.");
  }
  else if (cmd == "log=off") {
    logEnabled = false;
    Serial.println("✅ Log disabled.");
  }
  // --- HELP ---
  else if (cmd == "help") {
    Serial.println("═══════════════════════════════════════");
    Serial.println("  DCF77 Simulator v2.6 - Commands");
    Serial.println("═══════════════════════════════════════");
    Serial.println("set_time=DD-MM-YYYY,HH:MM    Set date/time (disables custom frame)");
    Serial.println("status                       Show current state");
    Serial.println("frame=<59 bits>              Loop custom frame (spaces ignored)");
    Serial.println("stop                         Pause transmission (carrier OFF)");
    Serial.println("start                        Resume transmission");
    Serial.println("log=on|off                   Print frame log (default: on)");
    Serial.println("help                         Show this help");
    Serial.println("═══════════════════════════════════════");
  }
  else {
    Serial.println("❌ Unknown command. Type 'help'.");
  }
}

// ============================================================================
// 5. SETUP AND LOOP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n═══════════════════════════════════════");
  Serial.println("  DCF77 Simulator v2.6 - ESP32-C3");
  Serial.println("  Type 'help' for commands");
  Serial.println("═══════════════════════════════════════");

  ledcAttach(DCF_PIN, FREQ_HZ, PWM_RESOLUTION);
  ledcWrite(DCF_PIN, 0);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // OFF at startup (Active Low)

  currentTime = {0, 0, 12, 20, 7, 12, 2026};
  currentTime.dow = calculateDOW(2026, 12, 20);
  currentSecond = 0;
  lastSecondMs = millis();
  buildFrame();
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    processCommand(cmd);
  }

  unsigned long now = millis();

  if (isRunning && now - lastSecondMs >= 1000) {
    lastSecondMs = now;
    currentSecond++;
    
    if (currentSecond >= 60) {
      currentSecond = 0;
      
      if (!customFrameActive) {
        advanceTime();
        buildFrame();
      } else {
        memcpy(frame, customFrame, sizeof(frame));
      }
      printFrame();
    }
  }

  if (!isRunning) {
    ledcWrite(DCF_PIN, 0);
    digitalWrite(LED_PIN, HIGH);
  } else {
    unsigned long secElapsed = now - lastSecondMs;
    bool isImpulse = false;

    if (currentSecond < 59) {
      unsigned long dropDuration = (frame[currentSecond] == 1) ? 200 : 100;
      if (secElapsed < dropDuration) {
        ledcWrite(DCF_PIN, DUTY_RIDOTTO);
        isImpulse = true;
      } else {
        ledcWrite(DCF_PIN, DUTY_NORMALE);
      }
    } else {
      ledcWrite(DCF_PIN, DUTY_NORMALE);
    }
    digitalWrite(LED_PIN, isImpulse ? LOW : HIGH);
  }
}
