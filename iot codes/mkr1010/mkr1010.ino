
// =====================================================
// ARDUINO MKR WIFI 1010
// HOSPITAL MONITORING SYSTEM
// BLYNK, LCD AND MEDICINE REMINDER
// =====================================================

// =====================================================
// 1. CREDENTIALS AND LIBRARIES
// =====================================================

#include "secrets.h"

#define BLYNK_PRINT Serial

#include <SPI.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFiNINA.h>
#include <BlynkSimpleWiFiNINA.h>

// =====================================================
// 2. BLYNK CONFIGURATION
// =====================================================

WidgetTerminal terminal(V10);
BlynkTimer timer;

// =====================================================
// 3. WIFI CONFIGURATION
// =====================================================

char ssid[] = SECRET_SSID;
char pass[] = SECRET_PASSWORD;

// =====================================================
// 4. PIN CONFIGURATION
// =====================================================

const byte BUZZER_PIN = 1;
const byte STOP_BUTTON_PIN = 2;
const byte REMINDER_LED_PIN = 3;

// =====================================================
// 5. LCD CONFIGURATION
// =====================================================

const byte LCD_ADDRESS = 0x27;
const byte LCD_COLUMNS = 16;
const byte LCD_ROWS = 2;

LiquidCrystal_I2C lcd(
  LCD_ADDRESS,
  LCD_COLUMNS,
  LCD_ROWS
);

// =====================================================
// 6. TIMING CONFIGURATION
// =====================================================

const unsigned long BUZZER_ON_MS = 300UL;
const unsigned long BUZZER_OFF_MS = 700UL;
const unsigned long BUTTON_DEBOUNCE_MS = 50UL;

const unsigned long SECONDS_PER_DAY = 86400UL;

// =====================================================
// 7. MEDICINE ARRAY
// =====================================================

const int MAX_MEDICINES = 10;

struct Medicine {

  String name;

  unsigned long reminderTime;

  unsigned long id;

  long lastTriggeredDay;
};

Medicine medicines[MAX_MEDICINES];

int medicineCount = 0;

unsigned long nextMedicineID = 1;

// =====================================================
// 8. SYSTEM FLAGS AND SENSOR VALUES
// =====================================================

bool medicineAlarmActive = false;
bool buzzerIsOn = false;

bool hasDhtData = false;
bool hasGasData = false;

bool clockIsSynced = false;

bool medicineNameReceived = false;
bool medicineTimeReceived = false;

float temperature = 0.0;
float humidity = 0.0;

int gasValue = 0;

// BLYNK OUTPUT STATES

int alarmLedState = -1;       // V11
int doorUnlockedState = -1;   // V13
int ldrLedState = -1;         // V14
int tiltSensorState = -1;     // V15

// =====================================================
// 9. MEDICINE AND SERIAL VARIABLES
// =====================================================

String pendingMedicineName = "";

unsigned long pendingReminderTime = 0;

int selectedDeleteNumber = 0;

String medicineStatus = "System ready.";

String dueMedicineName = "";

String unoInputLine = "";

// =====================================================
// 10. CLOCK AND BUTTON VARIABLES
// =====================================================

unsigned long syncedEpoch = 0;
unsigned long syncedAtMillis = 0;

int lastButtonReading = HIGH;
int stableButtonState = HIGH;

unsigned long lastButtonDebounceMillis = 0;
unsigned long lastBuzzerToggleMillis = 0;

byte lcdPage = 0;

unsigned long previousConnectionMillis = 0;

// =====================================================
// 11. FUNCTION DECLARATIONS
// =====================================================

unsigned long getLocalTime();

String formatTime(unsigned long seconds);

void lcdPrintLine(byte row, String message);

void startMedicineAlarm(String medicineName);
void stopMedicineAlarm();
void updateMedicineAlarm();

void updateLCD();

void medicineMessage(String message);
void updateMedicineList();

void addMedicine();
void deleteMedicine();
void clearAllMedicines();

bool parseReminderTime(
  String text,
  unsigned long &secondsOut
);

void sendNextReminder();
void checkReminders();
void synchroniseClock();

void handleReceivedClock(unsigned long receivedEpoch);

void readArduino();
void handleData(String data);

void sendSensorData();
void sendOutputStatesToBlynk(bool forceRefresh);

void checkConnection();

void setupAlarmHardware();
void setupLCD();
void setupUnoCommunication();
void setupBlynk();

// =====================================================
// 12. CLOCK FUNCTIONS
// =====================================================

unsigned long getLocalTime() {

  unsigned long elapsedSeconds =
    (millis() - syncedAtMillis) / 1000UL;

  return syncedEpoch + elapsedSeconds;
}

String formatTime(unsigned long seconds) {

  int hours = seconds / 3600UL;

  int minutes = (seconds % 3600UL) / 60UL;

  char buffer[6];

  snprintf(
    buffer,
    sizeof(buffer),
    "%02d:%02d",
    hours,
    minutes
  );

  return String(buffer);
}

// =====================================================
// 13. LCD FUNCTIONS
// =====================================================

void lcdPrintLine(byte row, String message) {

  if (message.length() > LCD_COLUMNS) {

    message = message.substring(0, LCD_COLUMNS);
  }

  lcd.setCursor(0, row);

  lcd.print(message);

  for (int i = message.length(); i < LCD_COLUMNS; i++) {

    lcd.print(' ');
  }
}

void updateLCD() {

  if (medicineAlarmActive) {

    lcdPrintLine(0, "MEDICINE DUE!");
    lcdPrintLine(1, dueMedicineName);

    return;
  }

  // PAGE 1: TEMPERATURE AND HUMIDITY

  if (lcdPage == 0) {

    if (hasDhtData) {

      lcdPrintLine(
        0,
        "Temp: " + String(temperature, 1) + " C"
      );

      lcdPrintLine(
        1,
        "Humidity: " + String(humidity, 1) + "%"
      );

    } else {

      lcdPrintLine(0, "Temperature");
      lcdPrintLine(1, "Waiting for data");
    }
  }

  // PAGE 2: GAS SENSOR

  else if (lcdPage == 1) {

    if (hasGasData) {

      lcdPrintLine(0, "Gas sensor level");
      lcdPrintLine(1, String(gasValue));

    } else {

      lcdPrintLine(0, "Gas sensor");
      lcdPrintLine(1, "Waiting for data");
    }
  }

  // PAGE 3: MEDICINE

  else {

    if (medicineCount > 0) {

      lcdPrintLine(0, "Medicine 1:");

      lcdPrintLine(
        1,
        medicines[0].name + " " +
        formatTime(medicines[0].reminderTime)
      );

    } else {

      lcdPrintLine(0, "Medicine Reminder");
      lcdPrintLine(1, "No meds saved");
    }
  }

  lcdPage = (lcdPage + 1) % 3;
}

// =====================================================
// 14. MEDICINE ALARM FUNCTIONS
// =====================================================

void startMedicineAlarm(String medicineName) {

  medicineAlarmActive = true;

  dueMedicineName = medicineName;

  digitalWrite(REMINDER_LED_PIN, HIGH);

  buzzerIsOn = false;

  lastBuzzerToggleMillis = millis() - BUZZER_OFF_MS;

  Serial.println("====================================");

  Serial.print("MEDICINE ALARM STARTED: ");
  Serial.println(medicineName);

  Serial.println("Reminder LED: ON");
  Serial.println("Press D2 button to acknowledge.");

  Serial.println("====================================");
}

void stopMedicineAlarm() {

  medicineAlarmActive = false;

  noTone(BUZZER_PIN);

  digitalWrite(REMINDER_LED_PIN, LOW);

  buzzerIsOn = false;

  Serial.println("Medicine reminder acknowledged.");
  Serial.println("Buzzer stopped.");

  lcdPrintLine(0, "Reminder stopped");
  lcdPrintLine(1, "Acknowledged");

  dueMedicineName = "";
}

void updateMedicineAlarm() {

  int buttonReading = digitalRead(STOP_BUTTON_PIN);

  if (buttonReading != lastButtonReading) {

    lastButtonDebounceMillis = millis();

    lastButtonReading = buttonReading;
  }

  if (millis() - lastButtonDebounceMillis >=
      BUTTON_DEBOUNCE_MS) {

    if (buttonReading != stableButtonState) {

      stableButtonState = buttonReading;

      if (stableButtonState == LOW &&
          medicineAlarmActive) {

        stopMedicineAlarm();
      }
    }
  }

  if (!medicineAlarmActive) {

    return;
  }

  unsigned long currentMillis = millis();

  if (buzzerIsOn &&
      currentMillis - lastBuzzerToggleMillis >=
      BUZZER_ON_MS) {

    noTone(BUZZER_PIN);

    buzzerIsOn = false;

    lastBuzzerToggleMillis = currentMillis;
  }

  else if (!buzzerIsOn &&
           currentMillis - lastBuzzerToggleMillis >=
           BUZZER_OFF_MS) {

    tone(BUZZER_PIN, 2000);

    buzzerIsOn = true;

    lastBuzzerToggleMillis = currentMillis;
  }
}

// =====================================================
// 15. MEDICINE TERMINAL
// =====================================================

void medicineMessage(String message) {

  medicineStatus = message;

  Serial.println(message);

  updateMedicineList();
}

void updateMedicineList() {

  Serial.println("SAVED MEDICINES:");

  if (Blynk.connected()) {

    terminal.clear();

    terminal.println("SAVED MEDICINES:");
  }

  if (medicineCount == 0) {

    Serial.println("No medicines saved.");

    if (Blynk.connected()) {

      terminal.println("No medicines saved.");
    }
  }

  for (int i = 0; i < medicineCount; i++) {

    String entry =
      String(i + 1) + ". " +
      medicines[i].name + " - " +
      formatTime(medicines[i].reminderTime);

    Serial.println(entry);

    if (Blynk.connected()) {

      terminal.println(entry);
    }
  }

  if (medicineStatus.length() > 0) {

    Serial.println("Status: " + medicineStatus);

    if (Blynk.connected()) {

      terminal.println("--------------------");

      terminal.println("Status: " + medicineStatus);
    }
  }

  if (Blynk.connected()) {

    terminal.flush();
  }
}

// =====================================================
// 16. SEND NEXT REMINDER TO UNO
// =====================================================

void sendNextReminder() {

  if (medicineCount == 0) {

    Serial1.println("NEXT||");

    return;
  }

  int nextMedicineIndex = 0;

  unsigned long shortestWait = 0xFFFFFFFFUL;

  unsigned long currentSeconds = 0;

  long currentDay = -1;

  if (clockIsSynced) {

    unsigned long currentEpoch = getLocalTime();

    currentSeconds = currentEpoch % SECONDS_PER_DAY;

    currentDay = currentEpoch / SECONDS_PER_DAY;
  }

  for (int i = 0; i < medicineCount; i++) {

    unsigned long waitTime;

    if (!clockIsSynced) {

      waitTime = medicines[i].reminderTime;
    }

    else if (
      medicines[i].lastTriggeredDay != currentDay &&
      medicines[i].reminderTime <= currentSeconds
    ) {

      waitTime = 0;
    }

    else if (
      medicines[i].reminderTime > currentSeconds
    ) {

      waitTime =
        medicines[i].reminderTime - currentSeconds;
    }

    else {

      waitTime =
        SECONDS_PER_DAY -
        currentSeconds +
        medicines[i].reminderTime;
    }

    if (waitTime < shortestWait) {

      shortestWait = waitTime;

      nextMedicineIndex = i;
    }
  }

  Serial1.print("NEXT|");

  Serial1.print(medicines[nextMedicineIndex].name);

  Serial1.print("|");

  Serial1.println(
    formatTime(medicines[nextMedicineIndex].reminderTime)
  );
}

// =====================================================
// 17. ADD MEDICINE
// =====================================================

void addMedicine() {

  if (!medicineNameReceived || !medicineTimeReceived) {

    medicineMessage(
      "Enter medicine name and reminder time first!"
    );

    return;
  }

  if (medicineCount >= MAX_MEDICINES) {

    medicineMessage("Medicine list is full!");

    return;
  }

  pendingMedicineName.trim();

  pendingMedicineName.replace('|', ' ');
  pendingMedicineName.replace('\n', ' ');
  pendingMedicineName.replace('\r', ' ');

  if (pendingMedicineName.length() == 0) {

    medicineMessage("Invalid medicine name!");

    return;
  }

  if (pendingMedicineName.length() > 20) {

    pendingMedicineName =
      pendingMedicineName.substring(0, 20);
  }

  medicines[medicineCount].name =
    pendingMedicineName;

  medicines[medicineCount].reminderTime =
    pendingReminderTime;

  medicines[medicineCount].id = nextMedicineID++;

  medicines[medicineCount].lastTriggeredDay = -1;

  if (clockIsSynced) {

    unsigned long currentEpoch = getLocalTime();

    unsigned long currentSeconds =
      currentEpoch % SECONDS_PER_DAY;

    long currentDay =
      currentEpoch / SECONDS_PER_DAY;

    if (pendingReminderTime < currentSeconds) {

      medicines[medicineCount].lastTriggeredDay =
        currentDay;

      Serial.println(
        "Reminder already passed today."
      );

      Serial.println(
        "It will trigger tomorrow."
      );
    }
  }

  medicineCount++;

  medicineStatus = "Added: " + pendingMedicineName;

  Serial.print("Medicine added: ");

  Serial.println(pendingMedicineName);

  pendingMedicineName = "";
  pendingReminderTime = 0;

  medicineNameReceived = false;
  medicineTimeReceived = false;

  if (Blynk.connected()) {

    Blynk.virtualWrite(V4, "");
    Blynk.virtualWrite(V5, "");
  }

  updateMedicineList();

  lcdPage = 2;

  updateLCD();

  sendNextReminder();
}

// =====================================================
// 18. DELETE MEDICINE
// =====================================================

void deleteMedicine() {

  int medicineIndex = selectedDeleteNumber - 1;

  if (medicineIndex < 0 ||
      medicineIndex >= medicineCount) {

    medicineMessage("Invalid medicine number!");

    return;
  }

  String deletedMedicineName =
    medicines[medicineIndex].name;

  unsigned long deletedMedicineID =
    medicines[medicineIndex].id;

  Serial1.print("REMOVE|");

  Serial1.println(deletedMedicineID);

  for (int i = medicineIndex;
       i < medicineCount - 1;
       i++) {

    medicines[i] = medicines[i + 1];
  }

  medicineCount--;

  selectedDeleteNumber = 0;

  Serial.print("Deleted medicine: ");

  Serial.println(deletedMedicineName);

  medicineMessage("Deleted: " + deletedMedicineName);

  lcdPage = 2;

  updateLCD();

  sendNextReminder();
}

// =====================================================
// 19. CLEAR ALL MEDICINES
// =====================================================

void clearAllMedicines() {

  medicineCount = 0;

  pendingMedicineName = "";
  pendingReminderTime = 0;

  medicineNameReceived = false;
  medicineTimeReceived = false;

  selectedDeleteNumber = 0;

  Serial1.println("CLEAR");

  medicineMessage("All medicines deleted.");

  lcdPage = 2;

  updateLCD();

  sendNextReminder();
}

// =====================================================
// 20. VALIDATE REMINDER TIME
// =====================================================

bool parseReminderTime(
  String timeText,
  unsigned long &secondsOut
) {

  timeText.trim();

  int colonPosition = timeText.indexOf(':');

  if (colonPosition < 1 || colonPosition > 2) {

    return false;
  }

  if (timeText.length() - colonPosition - 1 != 2) {

    return false;
  }

  if (timeText.indexOf(':', colonPosition + 1) >= 0) {

    return false;
  }

  String hourText =
    timeText.substring(0, colonPosition);

  String minuteText =
    timeText.substring(colonPosition + 1);

  for (unsigned int i = 0;
       i < hourText.length();
       i++) {

    if (!isDigit(hourText.charAt(i))) {

      return false;
    }
  }

  for (unsigned int i = 0;
       i < minuteText.length();
       i++) {

    if (!isDigit(minuteText.charAt(i))) {

      return false;
    }
  }

  int hours = hourText.toInt();

  int minutes = minuteText.toInt();

  if (hours < 0 || hours > 23) {

    return false;
  }

  if (minutes < 0 || minutes > 59) {

    return false;
  }

  secondsOut =
    (unsigned long)hours * 3600UL +
    (unsigned long)minutes * 60UL;

  return true;
}

// =====================================================
// 21. BLYNK MEDICINE INPUTS
// =====================================================

// V4 - MEDICINE NAME

BLYNK_WRITE(V4) {

  pendingMedicineName = param.asStr();

  pendingMedicineName.trim();

  medicineNameReceived =
    pendingMedicineName.length() > 0;

  Serial.print("Medicine name received: ");

  Serial.println(pendingMedicineName);
}

// V5 - REMINDER TIME

BLYNK_WRITE(V5) {

  String timeText = param.asStr();

  timeText.trim();

  Serial.print("Reminder time received: ");

  Serial.println(timeText);

  unsigned long parsedSeconds = 0;

  if (parseReminderTime(timeText, parsedSeconds)) {

    pendingReminderTime = parsedSeconds;

    medicineTimeReceived = true;

    Serial.print("Accepted reminder time: ");

    Serial.println(formatTime(pendingReminderTime));

  } else {

    pendingReminderTime = 0;

    medicineTimeReceived = false;

    Serial.println("Invalid time. Enter HH:MM.");
  }
}

// V6 - ADD MEDICINE

BLYNK_WRITE(V6) {

  if (param.asInt() == 1) {

    Serial.println("ADD MEDICINE BUTTON PRESSED");

    if (medicineNameReceived &&
        medicineTimeReceived) {

      addMedicine();

    } else {

      String missingInputs = "Missing:";

      if (!medicineNameReceived) {

        missingInputs += " medicine name";
      }

      if (!medicineTimeReceived) {

        missingInputs += " reminder time";
      }

      medicineMessage(missingInputs);
    }
  }
}

// V7 - SELECT MEDICINE NUMBER

BLYNK_WRITE(V7) {

  selectedDeleteNumber = param.asInt();

  Serial.print("Selected medicine number: ");

  Serial.println(selectedDeleteNumber);
}

// V8 - DELETE SELECTED MEDICINE

BLYNK_WRITE(V8) {

  if (param.asInt() == 1) {

    deleteMedicine();
  }
}

// V9 - CLEAR ALL MEDICINES

BLYNK_WRITE(V9) {

  if (param.asInt() == 1) {

    clearAllMedicines();
  }
}

// =====================================================
// 22. BLYNK CONNECTION
// =====================================================

BLYNK_CONNECTED() {

  Serial.println("Blynk Connected!");

  Blynk.sendInternal("rtc", "sync");

  Blynk.syncVirtual(V4, V5);

  sendOutputStatesToBlynk(true);

  updateMedicineList();
}

// =====================================================
// 23. CLOCK SYNCHRONISATION
// =====================================================

void handleReceivedClock(unsigned long receivedEpoch) {

  if (receivedEpoch == 0) {

    return;
  }

  bool firstClockSync = !clockIsSynced;

  syncedEpoch = receivedEpoch;

  syncedAtMillis = millis();

  clockIsSynced = true;

  if (firstClockSync) {

    unsigned long currentEpoch = getLocalTime();

    unsigned long currentSeconds =
      currentEpoch % SECONDS_PER_DAY;

    long currentDay =
      currentEpoch / SECONDS_PER_DAY;

    for (int i = 0; i < medicineCount; i++) {

      if (medicines[i].lastTriggeredDay == -1 &&
          medicines[i].reminderTime < currentSeconds) {

        medicines[i].lastTriggeredDay = currentDay;
      }
    }
  }

  Serial.println("Clock synchronised!");

  Serial.print("Local time: ");

  Serial.println(
    formatTime(getLocalTime() % SECONDS_PER_DAY)
  );

  sendNextReminder();
}

BLYNK_WRITE(InternalPinRTC) {

  unsigned long receivedEpoch = param.asLong();

  handleReceivedClock(receivedEpoch);
}

// =====================================================
// 24. CHECK MEDICINE REMINDERS
// =====================================================

void checkReminders() {

  if (!clockIsSynced) {

    return;
  }

  unsigned long currentEpoch = getLocalTime();

  unsigned long currentSeconds =
    currentEpoch % SECONDS_PER_DAY;

  long currentDay =
    currentEpoch / SECONDS_PER_DAY;

  bool reminderWasTriggered = false;

  for (int i = 0; i < medicineCount; i++) {

    bool medicineIsDue =
      currentSeconds >= medicines[i].reminderTime;

    bool notTriggeredToday =
      medicines[i].lastTriggeredDay != currentDay;

    if (medicineIsDue && notTriggeredToday) {

      medicines[i].lastTriggeredDay = currentDay;

      Serial.print("MEDICINE DUE: ");

      Serial.println(medicines[i].name);

      startMedicineAlarm(medicines[i].name);

      lcdPrintLine(0, "MEDICINE DUE!");

      lcdPrintLine(1, medicines[i].name);

      Serial1.print("DUE|");

      Serial1.print(medicines[i].id);

      Serial1.print("|");

      Serial1.println(medicines[i].name);

      reminderWasTriggered = true;
    }
  }

  if (reminderWasTriggered) {

    sendNextReminder();
  }
}

// =====================================================
// 25. CLOCK REQUEST
// =====================================================

void synchroniseClock() {

  if (Blynk.connected()) {

    Blynk.sendInternal("rtc", "sync");
  }
}

// =====================================================
// 26. RECEIVE DATA FROM UNO
// =====================================================

void handleData(String data) {

  data.trim();

  Serial.print("UNO: ");

  Serial.println(data);

  // TEMPERATURE AND HUMIDITY

  if (data.startsWith("Temperature: ")) {

    temperature = data.substring(13).toFloat();

    int humidityPosition =
      data.indexOf("Humidity: ");

    if (humidityPosition >= 0) {

      humidity =
        data.substring(humidityPosition + 10).toFloat();

      hasDhtData = true;
    }
  }

  // GAS SENSOR

  else if (data.startsWith("Gas Sensor: ")) {

    gasValue = data.substring(12).toInt();

    hasGasData = true;
  }

  // V11 - ALARM LED

  else if (data == "ALARM:0" ||
           data == "ALARM:1") {

    alarmLedState = data.endsWith("1") ? 1 : 0;
  }

  // V13 - DOOR STATUS

  else if (data == "DOOR_UNLOCKED:0" ||
           data == "DOOR_UNLOCKED:1") {

    doorUnlockedState = data.endsWith("1") ? 1 : 0;
  }

  // V14 - LDR LIGHT

  else if (data == "LIGHT:0" ||
           data == "LIGHT:1") {

    ldrLedState = data.endsWith("1") ? 1 : 0;
  }

  // V15 - TILT SENSOR

  else if (data == "TILT:0" ||
           data == "TILT:1") {

    tiltSensorState = data.endsWith("1") ? 1 : 0;

    if (tiltSensorState == 1) {

      Serial.println("Patient is on the bed.");

    } else {

      Serial.println("Patient is out of bed.");
    }
  }
}

// =====================================================
// 27. READ SERIAL DATA FROM UNO
// =====================================================

void readArduino() {

  static bool inputLineOverflow = false;

  while (Serial1.available()) {

    char receivedCharacter = Serial1.read();

    if (receivedCharacter == '\n') {

      if (!inputLineOverflow) {

        handleData(unoInputLine);
      }

      unoInputLine = "";

      inputLineOverflow = false;
    }

    else if (receivedCharacter != '\r') {

      if (unoInputLine.length() < 80 &&
          !inputLineOverflow) {

        unoInputLine += receivedCharacter;

      } else {

        inputLineOverflow = true;
      }
    }
  }
}

// =====================================================
// 28. SEND OUTPUT STATES TO BLYNK
// =====================================================

void sendOutputStatesToBlynk(bool forceRefresh) {

  static int previousAlarm = -1;
  static int previousReminder = -1;
  static int previousDoor = -1;
  static int previousLight = -1;
  static int previousTilt = -1;

  if (!Blynk.connected()) {

    return;
  }

  int reminderState = medicineAlarmActive ? 1 : 0;

  // V11 - ALARM LED

  if (alarmLedState >= 0 &&
      (forceRefresh ||
       alarmLedState != previousAlarm)) {

    Blynk.virtualWrite(V11, alarmLedState);

    previousAlarm = alarmLedState;
  }

  // V12 - MEDICINE REMINDER

  if (forceRefresh ||
      reminderState != previousReminder) {

    Blynk.virtualWrite(V12, reminderState);

    previousReminder = reminderState;
  }

  // V13 - DOOR STATUS

  if (doorUnlockedState >= 0 &&
      (forceRefresh ||
       doorUnlockedState != previousDoor)) {

    Blynk.virtualWrite(V13, doorUnlockedState);

    previousDoor = doorUnlockedState;
  }

  // V14 - LDR LIGHT

  if (ldrLedState >= 0 &&
      (forceRefresh ||
       ldrLedState != previousLight)) {

    Blynk.virtualWrite(V14, ldrLedState);

    previousLight = ldrLedState;
  }

  // V15 - TILT SENSOR

  if (tiltSensorState >= 0 &&
      (forceRefresh ||
       tiltSensorState != previousTilt)) {

    Blynk.virtualWrite(V15, tiltSensorState);

    previousTilt = tiltSensorState;

    Serial.print("Blynk V15 updated: ");

    Serial.println(tiltSensorState);
  }
}

// =====================================================
// 29. SEND SENSOR DATA TO BLYNK
// =====================================================

void sendSensorData() {

  Serial.println("------------------------");

  // V0 - TEMPERATURE
  // V1 - HUMIDITY

  if (hasDhtData) {

    Serial.print("Temperature: ");

    Serial.print(temperature);

    Serial.println(" C");

    Serial.print("Humidity: ");

    Serial.print(humidity);

    Serial.println(" %");

    if (Blynk.connected()) {

      Blynk.virtualWrite(V0, temperature);

      Blynk.virtualWrite(V1, humidity);
    }

  } else {

    Serial.println("Waiting for DHT22 data...");
  }

  // V2 - GAS SENSOR

  if (hasGasData) {

    Serial.print("Gas Sensor: ");

    Serial.println(gasValue);

    if (Blynk.connected()) {

      Blynk.virtualWrite(V2, gasValue);
    }

  } else {

    Serial.println("Waiting for gas sensor data...");
  }

  // PATIENT BED STATUS

  if (tiltSensorState == 1) {

    Serial.println("Patient Status: ON BED");

  } else if (tiltSensorState == 0) {

    Serial.println("Patient Status: OUT OF BED");

  } else {

    Serial.println("Waiting for tilt sensor data...");
  }

  sendOutputStatesToBlynk(false);

  Serial.print("Blynk: ");

  Serial.println(
    Blynk.connected() ? "Connected" : "Disconnected"
  );

  Serial.println("------------------------");
}

// =====================================================
// 30. WIFI AND BLYNK CONNECTION MANAGEMENT
// =====================================================

void checkConnection() {

  unsigned long currentMillis = millis();

  if (currentMillis - previousConnectionMillis < 10000UL) {

    return;
  }

  previousConnectionMillis = currentMillis;

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("Connecting to Wi-Fi...");

    WiFi.begin(ssid, pass);
  }

  else if (!Blynk.connected()) {

    Serial.println("Connecting to Blynk...");

    if (Blynk.connect(1000)) {

      Serial.println("Blynk Connected!");

    } else {

      Serial.println("Blynk Connection Failed!");
    }
  }
}

// =====================================================
// 31. HARDWARE INITIALISATION
// =====================================================

void setupAlarmHardware() {

  pinMode(REMINDER_LED_PIN, OUTPUT);

  digitalWrite(REMINDER_LED_PIN, LOW);

  pinMode(BUZZER_PIN, OUTPUT);

  noTone(BUZZER_PIN);

  pinMode(STOP_BUTTON_PIN, INPUT_PULLUP);

  Serial.println("Alarm hardware ready.");

  Serial.println("Buzzer: D1");
  Serial.println("Stop button: D2");
  Serial.println("Reminder LED: D3");
}

// =====================================================
// 32. LCD INITIALISATION
// =====================================================

void setupLCD() {

  Wire.begin();

  lcd.init();

  lcd.backlight();

  lcd.clear();

  lcdPrintLine(0, "System starting");

  lcdPrintLine(1, "Please wait...");

  Serial.println("I2C LCD initialised.");
}

// =====================================================
// 33. UNO COMMUNICATION INITIALISATION
// =====================================================

void setupUnoCommunication() {

  Serial1.begin(9600);

  Serial.println(
    "Communication with Arduino UNO started."
  );

  Serial.println("Baud rate: 9600");
}

// =====================================================
// 34. BLYNK INITIALISATION
// =====================================================

void setupBlynk() {

  Blynk.config(BLYNK_AUTH_TOKEN);

  timer.setInterval(1000L, sendSensorData);

  timer.setInterval(1000L, checkReminders);

  timer.setInterval(3000L, updateLCD);

  timer.setInterval(3600000L, synchroniseClock);
}

// =====================================================
// 35. SETUP
// =====================================================

void setup() {

  Serial.begin(115200);

  Serial.println();

  Serial.println("Starting MKR WiFi 1010 system...");

  setupAlarmHardware();

  setupLCD();

  setupUnoCommunication();

  setupBlynk();

  Serial.println("MKR system ready.");

  Serial.println("Waiting for Arduino UNO data...");

  Serial.println("Blynk sensor datastreams:");

  Serial.println("V0 = Temperature");
  Serial.println("V1 = Humidity");
  Serial.println("V2 = Gas Sensor");

  Serial.println("Blynk medicine datastreams:");

  Serial.println("V4 = Medicine name");
  Serial.println("V5 = Reminder time");
  Serial.println("V6 = Add medicine");
  Serial.println("V7 = Select medicine number");
  Serial.println("V8 = Delete medicine");
  Serial.println("V9 = Clear medicines");
  Serial.println("V10 = Medicine Terminal");

  Serial.println("Blynk output datastreams:");

  Serial.println("V11 = Alarm LED");
  Serial.println("V12 = Reminder LED");
  Serial.println("V13 = Door Status");
  Serial.println("V14 = LDR LED");
  Serial.println("V15 = Tilt Sensor / Patient Status");
}

// =====================================================
// 36. MAIN LOOP
// =====================================================

void loop() {

  // RECEIVE UNO DATA

  readArduino();

  // UPDATE MEDICINE ALARM

  updateMedicineAlarm();

  // RUN SCHEDULED FUNCTIONS

  timer.run();

  // CHECK WIFI AND BLYNK

  checkConnection();

  // MAINTAIN BLYNK CONNECTION

  if (Blynk.connected()) {

    Blynk.run();
  }

  // CHECK MEDICINE ALARM AGAIN

  updateMedicineAlarm();
}

// =====================================================
// END OF MKR WIFI 1010 HOSPITAL SYSTEM
// =====================================================
