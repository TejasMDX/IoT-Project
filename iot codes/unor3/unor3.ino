// =====================================================
// ARDUINO UNO - HOSPITAL MONITORING SYSTEM
// SENSOR, SAFETY, LIGHTING AND DOOR CONTROL
// BLYNK V11, V13, V14 AND V15
// =====================================================

#include <DHT.h>
#include <Servo.h>
#include <Keypad.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

// =====================================================
// PIN CONFIGURATION
// =====================================================

#define GAS_SENSOR_PIN A2
#define BUZZER_PIN 12
#define ALARM_LED_PIN 4

#define DHT_PIN 13
#define DHT_TYPE DHT22

#define LIGHT_LED_PIN 7
#define LDR_PIN A3

#define TILT_SENSOR_PIN 3
#define SERVO_MOTOR_PIN 10

#define DOOR_BUTTON_PIN A4
#define LIGHT_MODE_BUTTON_PIN A5

// =====================================================
// SERIAL COMMUNICATION WITH MKR WIFI 1010
// =====================================================

#if defined(__AVR_ATmega2560__) || defined(__AVR_ATmega1280__)
  HardwareSerial &communicationSerial = Serial1;
#else
  HardwareSerial &communicationSerial = Serial;
#endif

const unsigned long LINK_BAUD = 9600;

char commandLine[16];
byte commandLength = 0;
bool commandOverflow = false;

// =====================================================
// SENSOR THRESHOLDS
// =====================================================

const int GAS_THRESHOLD = 300;
const int LDR_THRESHOLD = 500;

const float FIRE_TEMP_THRESHOLD = 100.0;
const float FIRE_RESET_THRESHOLD = 45.0;

// =====================================================
// SERVO AND PASSWORD CONFIGURATION
// =====================================================

const int LOCKED_ANGLE = 90;
const int UNLOCKED_ANGLE = 0;

const char CORRECT_PASSWORD[] = "2024";
const byte PASSWORD_LENGTH = 4;

char enteredPassword[PASSWORD_LENGTH + 1];
byte passwordLength = 0;

// =====================================================
// DOOR BUTTON CONFIGURATION
// =====================================================

bool lastDoorButtonReading = HIGH;
bool stableDoorButtonState = HIGH;

unsigned long lastDoorDebounceMillis = 0;

const unsigned long DOOR_BUTTON_DEBOUNCE_MS = 50;

// =====================================================
// LIGHT BUTTON CONFIGURATION
// =====================================================

bool manualLightMode = false;

bool lastLightButtonReading = HIGH;
bool stableLightButtonState = HIGH;

unsigned long lastLightButtonDebounceMillis = 0;

const unsigned long LIGHT_BUTTON_DEBOUNCE_MS = 50;

// =====================================================
// OBJECT INITIALISATION
// =====================================================

DHT dht22(DHT_PIN, DHT_TYPE);
Servo doorServo;

// =====================================================
// SYSTEM FLAGS
// =====================================================

// Gas and fire detection
bool isGasDetected = false;
bool isFireDetected = false;
bool isAlarmActive = false;
bool wasAlarmActive = false;
bool isBuzzerOn = false;

// Lighting system
bool isBright = true;
bool isLightLedOn = false;
bool wakeLightEnabled = false;

// Tilt sensor and patient status
bool isTilted = false;
bool wasTilted = false;
bool isFirstTiltReading = true;

// Door and password
bool isDoorLocked = true;
bool isPasswordCorrect = false;

// =====================================================
// SENSOR VALUES
// =====================================================

int gasSensorValue = 0;
int ldrReading = 0;

float temperatureCelsius = 0.0;
float humidity = 0.0;

// =====================================================
// TIMING VARIABLES
// =====================================================

unsigned long lastGasReadMillis = 0;
unsigned long lastBuzzerToggleMillis = 0;
unsigned long lastDHTReadMillis = 0;

const unsigned long GAS_READ_INTERVAL_MS = 200;
const unsigned long BUZZER_TOGGLE_INTERVAL_MS = 500;
const unsigned long DHT_READ_INTERVAL_MS = 2500;

// =====================================================
// KEYPAD CONFIGURATION
// =====================================================

const byte ROWS = 4;
const byte COLS = 4;

char keys[ROWS][COLS] = {
  {'D', 'C', 'B', 'A'},
  {'#', '9', '6', '3'},
  {'0', '8', '5', '2'},
  {'*', '7', '4', '1'}
};

byte rowPins[ROWS] = {5, 6, 8, 9};
byte colPins[COLS] = {11, 2, A0, A1};

Keypad keypad = Keypad(
  makeKeymap(keys),
  rowPins,
  colPins,
  ROWS,
  COLS
);

// =====================================================
// FUNCTION DECLARATIONS
// =====================================================

void initialiseDHTSensor();
void updateDHTSensor();
void sendDHTDataToMKR();

void updateGasSensor();
void sendGasDataToMKR();
void updateAlarm();
void updateAlarmLED();
void unlockDoorForEmergency();
void updateSafetySystems();

void readLDRSensor();
void updateLighting();
void readLightButton();

void readTiltSensor();
void updateWakeLightState();

void readDoorButton();

void handleMKRCommand(const char* cmd);
void readMKRCommands();
void sendOutputStatesToMKR();
void waitWhileCheckingSafety(unsigned long duration);

void readKeypad();
void handleKeyPress(char key);
void storePasswordDigit(char key);
void verifyPassword();
void clearPassword();

void toggleDoorLock();
void unlockDoor();
void lockDoor();

void playSuccessBeep();
void playErrorBeep();

// =====================================================
// SETUP
// =====================================================

void setup() {

  pinMode(GAS_SENSOR_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(ALARM_LED_PIN, OUTPUT);

  pinMode(LIGHT_LED_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);

  pinMode(TILT_SENSOR_PIN, INPUT_PULLUP);

  pinMode(DOOR_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LIGHT_MODE_BUTTON_PIN, INPUT_PULLUP);

  digitalWrite(LIGHT_LED_PIN, LOW);
  digitalWrite(ALARM_LED_PIN, LOW);

  noTone(BUZZER_PIN);

  communicationSerial.begin(LINK_BAUD);

  initialiseDHTSensor();

  doorServo.attach(SERVO_MOTOR_PIN);
  doorServo.write(LOCKED_ANGLE);
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {

  // Check gas and fire conditions.
  updateSafetySystems();

  // Receive commands from MKR.
  readMKRCommands();

  // Check physical buttons.
  readDoorButton();
  readLightButton();

  // Read tilt sensor and patient status.
  readTiltSensor();
  updateWakeLightState();

  // Control lighting.
  readLDRSensor();
  updateLighting();

  // Check keypad input.
  readKeypad();

  // Send V11, V13, V14 and V15 states.
  sendOutputStatesToMKR();
}

// =====================================================
// SERIAL COMMUNICATION FUNCTIONS
// =====================================================

void handleMKRCommand(const char* cmd) {

  if (strcmp(cmd, "DOOR:LOCK") == 0) {

    if (isAlarmActive || isGasDetected || isFireDetected) {

      unlockDoorForEmergency();

    } else {

      lockDoor();
    }
  }

  else if (strcmp(cmd, "DOOR:UNLOCK") == 0) {

    unlockDoor();
  }
}

void readMKRCommands() {

  while (communicationSerial.available()) {

    char c = communicationSerial.read();

    if (c == '\n') {

      if (!commandOverflow) {

        commandLine[commandLength] = '\0';

        char* cmd = commandLine;

        while (isspace((unsigned char)*cmd)) {
          cmd++;
        }

        char* end = cmd + strlen(cmd);

        while (end > cmd &&
               isspace((unsigned char)*(end - 1))) {

          end--;
        }

        *end = '\0';

        if (*cmd != '\0') {

          handleMKRCommand(cmd);
        }
      }

      commandLength = 0;
      commandOverflow = false;
    }

    else if (c != '\r') {

      if (commandLength < sizeof(commandLine) - 1) {

        commandLine[commandLength] = c;
        commandLength++;

      } else {

        commandOverflow = true;
      }
    }
  }
}

// =====================================================
// SEND OUTPUT STATES TO MKR WIFI 1010
// UPDATED WITH V15 TILT SENSOR
// =====================================================

void sendOutputStatesToMKR() {

  static bool firstUpdate = true;

  static bool previousAlarmState = false;
  static bool previousDoorState = false;
  static bool previousLightState = false;
  static bool previousTiltState = false;

  static unsigned long lastStateSendMillis = 0;

  const unsigned long STATE_SEND_INTERVAL_MS = 2000;

  unsigned long currentMillis = millis();

  bool periodicUpdate =
    (currentMillis - lastStateSendMillis >=
     STATE_SEND_INTERVAL_MS);

  bool forceUpdate = firstUpdate || periodicUpdate;

  bool doorUnlocked = !isDoorLocked;

  // ---------------------------------------------------
  // V11 - Alarm LED
  // ---------------------------------------------------

  if (forceUpdate ||
      isAlarmActive != previousAlarmState) {

    communicationSerial.print("ALARM:");
    communicationSerial.println(isAlarmActive ? 1 : 0);

    previousAlarmState = isAlarmActive;
  }

  // ---------------------------------------------------
  // V13 - Door status
  // ---------------------------------------------------

  if (forceUpdate ||
      doorUnlocked != previousDoorState) {

    communicationSerial.print("DOOR_UNLOCKED:");
    communicationSerial.println(doorUnlocked ? 1 : 0);

    previousDoorState = doorUnlocked;
  }

  // ---------------------------------------------------
  // V14 - LDR LED
  // ---------------------------------------------------

  if (forceUpdate ||
      isLightLedOn != previousLightState) {

    communicationSerial.print("LIGHT:");
    communicationSerial.println(isLightLedOn ? 1 : 0);

    previousLightState = isLightLedOn;
  }

  // ---------------------------------------------------
  // V15 - TILT SENSOR / PATIENT ON BED
  // NEW ADDITION
  // ---------------------------------------------------

  if (forceUpdate ||
      isTilted != previousTiltState) {

    communicationSerial.print("TILT:");
    communicationSerial.println(isTilted ? 1 : 0);

    previousTiltState = isTilted;
  }

  // Refresh all states every 2 seconds.

  if (forceUpdate) {

    lastStateSendMillis = currentMillis;
  }

  firstUpdate = false;
}

// =====================================================
// CHECK SAFETY DURING BUZZER FEEDBACK
// =====================================================

void waitWhileCheckingSafety(unsigned long duration) {

  unsigned long startMillis = millis();

  while (millis() - startMillis < duration) {

    readMKRCommands();
    updateSafetySystems();
  }
}

// =====================================================
// DHT22 TEMPERATURE AND HUMIDITY
// =====================================================

void initialiseDHTSensor() {

  dht22.begin();
}

void updateDHTSensor() {

  unsigned long currentMillis = millis();

  if (currentMillis - lastDHTReadMillis >=
      DHT_READ_INTERVAL_MS) {

    lastDHTReadMillis = currentMillis;

    humidity = dht22.readHumidity();
    temperatureCelsius = dht22.readTemperature();

    if (isnan(humidity) || isnan(temperatureCelsius)) {

      return;
    }

    sendDHTDataToMKR();

    if (!isFireDetected &&
        temperatureCelsius >= FIRE_TEMP_THRESHOLD) {

      isFireDetected = true;
    }

    else if (isFireDetected &&
             temperatureCelsius <= FIRE_RESET_THRESHOLD) {

      isFireDetected = false;
    }
  }
}

void sendDHTDataToMKR() {

  communicationSerial.print("Temperature: ");
  communicationSerial.print(temperatureCelsius);

  communicationSerial.print(" C | Humidity: ");
  communicationSerial.print(humidity);

  communicationSerial.println(" %");
}

// =====================================================
// GAS DETECTION
// =====================================================

void updateGasSensor() {

  unsigned long currentMillis = millis();

  if (currentMillis - lastGasReadMillis >=
      GAS_READ_INTERVAL_MS) {

    lastGasReadMillis = currentMillis;

    gasSensorValue = analogRead(GAS_SENSOR_PIN);

    sendGasDataToMKR();

    isGasDetected = (gasSensorValue > GAS_THRESHOLD);
  }
}

void sendGasDataToMKR() {

  communicationSerial.print("Gas Sensor: ");
  communicationSerial.println(gasSensorValue);
}

// =====================================================
// ALARM CONTROL
// =====================================================

void updateAlarm() {

  unsigned long currentMillis = millis();

  isAlarmActive = isGasDetected || isFireDetected;

  if (isAlarmActive) {

    if (!wasAlarmActive) {

      tone(BUZZER_PIN, 8000);

      isBuzzerOn = true;
      lastBuzzerToggleMillis = currentMillis;
    }

    else if (currentMillis - lastBuzzerToggleMillis >=
             BUZZER_TOGGLE_INTERVAL_MS) {

      lastBuzzerToggleMillis = currentMillis;

      isBuzzerOn = !isBuzzerOn;

      if (isBuzzerOn) {

        tone(BUZZER_PIN, 8000);

      } else {

        noTone(BUZZER_PIN);
      }
    }
  }

  else if (wasAlarmActive) {

    noTone(BUZZER_PIN);

    isBuzzerOn = false;
  }

  wasAlarmActive = isAlarmActive;
}

// =====================================================
// ALARM LED
// =====================================================

void updateAlarmLED() {

  digitalWrite(
    ALARM_LED_PIN,
    isAlarmActive ? HIGH : LOW
  );
}

// =====================================================
// EMERGENCY DOOR UNLOCKING
// =====================================================

void unlockDoorForEmergency() {

  if (isGasDetected || isFireDetected) {

    if (isDoorLocked) {

      doorServo.write(UNLOCKED_ANGLE);

      isDoorLocked = false;
    }
  }
}

// =====================================================
// SAFETY SYSTEMS
// =====================================================

void updateSafetySystems() {

  updateGasSensor();
  updateDHTSensor();

  updateAlarm();
  updateAlarmLED();

  unlockDoorForEmergency();
}

// =====================================================
// LDR LIGHTING SYSTEM
// =====================================================

void readLDRSensor() {

  ldrReading = analogRead(LDR_PIN);

  if (ldrReading > LDR_THRESHOLD) {

    isBright = false;

  } else {

    isBright = true;
  }
}

void updateLighting() {

  if (manualLightMode) {

    isLightLedOn = true;

  } else {

    if (wakeLightEnabled && !isBright) {

      isLightLedOn = true;

    } else {

      isLightLedOn = false;
    }
  }

  digitalWrite(LIGHT_LED_PIN, isLightLedOn);
}

// =====================================================
// MANUAL / AUTOMATIC LIGHT BUTTON
// =====================================================

void readLightButton() {

  bool reading = digitalRead(LIGHT_MODE_BUTTON_PIN);

  if (reading != lastLightButtonReading) {

    lastLightButtonDebounceMillis = millis();

    lastLightButtonReading = reading;
  }

  if (millis() - lastLightButtonDebounceMillis >=
      LIGHT_BUTTON_DEBOUNCE_MS) {

    if (reading != stableLightButtonState) {

      stableLightButtonState = reading;

      if (stableLightButtonState == LOW) {

        manualLightMode = !manualLightMode;
      }
    }
  }
}

// =====================================================
// TILT SENSOR AND PATIENT BED STATUS
// =====================================================

void readTiltSensor() {

  int sensorState = digitalRead(TILT_SENSOR_PIN);

  // LOW = Tilt sensor activated = Patient on bed.
  // HIGH = Tilt sensor deactivated = Patient out of bed.

  isTilted = (sensorState == LOW);
}

// =====================================================
// AUTOMATIC WAKE-UP LIGHTING
// =====================================================

void updateWakeLightState() {

  if (isFirstTiltReading) {

    wasTilted = isTilted;

    isFirstTiltReading = false;

    return;
  }

  if (isTilted != wasTilted) {

    // Patient leaves the bed.
    if (wasTilted && !isTilted) {

      wakeLightEnabled = true;
    }

    // Patient returns to the bed.
    else if (!wasTilted && isTilted) {

      wakeLightEnabled = false;
    }

    wasTilted = isTilted;
  }
}

// =====================================================
// PHYSICAL DOOR BUTTON
// =====================================================

void readDoorButton() {

  bool reading = digitalRead(DOOR_BUTTON_PIN);

  if (reading != lastDoorButtonReading) {

    lastDoorDebounceMillis = millis();

    lastDoorButtonReading = reading;
  }

  if (millis() - lastDoorDebounceMillis >=
      DOOR_BUTTON_DEBOUNCE_MS) {

    if (reading != stableDoorButtonState) {

      stableDoorButtonState = reading;

      if (stableDoorButtonState == LOW) {

        if (isAlarmActive || isGasDetected ||
            isFireDetected) {

          unlockDoorForEmergency();

        } else {

          toggleDoorLock();
        }
      }
    }
  }
}

// =====================================================
// KEYPAD AND PASSWORD SYSTEM
// =====================================================

void readKeypad() {

  char key = keypad.getKey();

  if (key != NO_KEY) {

    handleKeyPress(key);
  }
}

void handleKeyPress(char key) {

  if (isAlarmActive || isGasDetected || isFireDetected) {

    return;
  }

  if (key == '#') {

    clearPassword();
  }

  else if (key == '*') {

    verifyPassword();
  }

  else if (key >= '0' && key <= '9') {

    storePasswordDigit(key);
  }
}

void storePasswordDigit(char key) {

  if (passwordLength < PASSWORD_LENGTH) {

    enteredPassword[passwordLength] = key;

    passwordLength++;

    enteredPassword[passwordLength] = '\0';
  }
}

void verifyPassword() {

  isPasswordCorrect = false;

  if (passwordLength == PASSWORD_LENGTH &&
      strcmp(enteredPassword, CORRECT_PASSWORD) == 0) {

    isPasswordCorrect = true;
  }

  if (isPasswordCorrect) {

    playSuccessBeep();

    toggleDoorLock();

  } else {

    playErrorBeep();
  }

  clearPassword();
}

// =====================================================
// SERVO MOTOR AND DOOR CONTROL
// =====================================================

void toggleDoorLock() {

  if (isAlarmActive || isGasDetected || isFireDetected) {

    unlockDoorForEmergency();

    return;
  }

  if (isDoorLocked) {

    unlockDoor();

  } else {

    lockDoor();
  }
}

void unlockDoor() {

  doorServo.write(UNLOCKED_ANGLE);

  isDoorLocked = false;
}

void lockDoor() {

  if (isAlarmActive || isGasDetected || isFireDetected) {

    unlockDoorForEmergency();

    return;
  }

  doorServo.write(LOCKED_ANGLE);

  isDoorLocked = true;
}

// =====================================================
// PASSWORD BUZZER FEEDBACK
// =====================================================

void playSuccessBeep() {

  if (isAlarmActive || isGasDetected || isFireDetected) {

    return;
  }

  tone(BUZZER_PIN, 1000, 300);

  waitWhileCheckingSafety(350);
}

void playErrorBeep() {

  if (isAlarmActive || isGasDetected || isFireDetected) {

    return;
  }

  for (int i = 0; i < 3; i++) {

    if (isAlarmActive || isGasDetected || isFireDetected) {

      return;
    }

    tone(BUZZER_PIN, 1000, 200);

    waitWhileCheckingSafety(300);
  }
}

// =====================================================
// PASSWORD RESET
// =====================================================

void clearPassword() {

  passwordLength = 0;

  enteredPassword[0] = '\0';

  isPasswordCorrect = false;
}

// =====================================================
// END OF ARDUINO UNO CODE
// =====================================================