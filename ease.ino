#include <Wire.h>
#include <Adafruit_PN532.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// --- Pin Assignments ---
#define SDA_PIN     21    // I2C Data (PN532)
#define SCL_PIN     22    // I2C Clock (PN532)
#define PN532_IRQ   4     // Optional IRQ
#define PN532_RESET 2     // Optional Reset

#define ONE_WIRE_BUS 17   // DS18B20 Data Wire (Yellow) -> TX2 / GPIO 17

#define PIN_A       25    // AC Excitation Phase A (3.3V Drive Source)
#define PIN_B       26    // AC Excitation Phase B (Common Return)

// Volume Level ADC Sensing Pins
#define ADC_LOW     34    // Probe 1: 50% Volume
#define ADC_MED     35    // Probe 2: 75% Volume
#define ADC_HIGH    32    // Probe 3: 100% Volume

// LED Status Indicator Pins
#define LED_1       12    // Normal Mode LED (ON < 100%)
#define LED_2       13    // Full Tank Warning LED (Blinks at 100%)

// --- System Constants ---
const float V_CC = 3.3;        
const float R_REF = 1000.0;    // 1 kOhm pull-up resistor per probe
const float LIQUID_TOUCH_THRESHOLD = 350.0; // Resistance < 350 Ohms = Submerged

// Registered Cow / User Tag UID
const uint8_t AUTHORIZED_UID[] = {0xC7, 0x52, 0x02, 0x07};

// Initialize Modules
Adafruit_PN532 nfc(PN532_IRQ, PN532_RESET);
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensors(&oneWire);

// State Tracking Variables
bool isMonitoringActive = false;
String previousVolumeState = "UNSET";
int fullTankCount = 0;         // Tracks how many times the tank reached 100%

// Robust ADC sampling
int readAveragedADC(int pin) {
  long sum = 0;
  for (int i = 0; i < 15; i++) {
    sum += analogRead(pin);
    delayMicroseconds(10);
  }
  return sum / 15;
}

// Measure resistance of a single level probe using balanced AC pulses
float measureProbeResistance(int adcPin) {
  digitalWrite(PIN_A, HIGH);
  digitalWrite(PIN_B, LOW);
  delayMicroseconds(150);
  int rawADC = readAveragedADC(adcPin);
  delayMicroseconds(200);

  digitalWrite(PIN_A, LOW);
  digitalWrite(PIN_B, HIGH);
  delayMicroseconds(500);

  digitalWrite(PIN_A, LOW);
  digitalWrite(PIN_B, LOW);

  float vOut = (rawADC / 4095.0) * V_CC;
  if (vOut >= (V_CC - 0.001)) vOut = V_CC - 0.001;
  if (vOut <= 0.001) vOut = 0.001;

  return R_REF * (vOut / (V_CC - vOut));
}

// Read Temperature from DS18B20
float getMilkTemperature() {
  tempSensors.requestTemperatures();
  return tempSensors.getTempCByIndex(0);
}

// Checks volume, temperature, manages LEDs, and reports output
void checkAndReportMilkStatus(bool forcePrint = false) {
  float rLow  = measureProbeResistance(ADC_LOW);
  float rMed  = measureProbeResistance(ADC_MED);
  float rHigh = measureProbeResistance(ADC_HIGH);

  bool isLowTouched  = (rLow < LIQUID_TOUCH_THRESHOLD);
  bool isMedTouched  = (rMed < LIQUID_TOUCH_THRESHOLD);
  bool isHighTouched = (rHigh < LIQUID_TOUCH_THRESHOLD);

  String currentVolumeState = "EMPTY (0%)";
  int activeProbeCount = 0;
  float totalSubmergedResistance = 0.0;

  if (isLowTouched && isMedTouched && isHighTouched) {
    currentVolumeState = "100% FULL";
    activeProbeCount = 3;
    totalSubmergedResistance = (rLow + rMed + rHigh) / 3.0;
  } 
  else if (isLowTouched && isMedTouched) {
    currentVolumeState = "75% FULL";
    activeProbeCount = 2;
    totalSubmergedResistance = (rLow + rMed) / 2.0;
  } 
  else if (isLowTouched) {
    currentVolumeState = "50% FULL";
    activeProbeCount = 1;
    totalSubmergedResistance = rLow;
  } 
  else {
    currentVolumeState = "EMPTY (0%)";
  }

  // --- Print Only on State Change or Forced Scan ---
  if (currentVolumeState != previousVolumeState || forcePrint) {
    previousVolumeState = currentVolumeState;

    // Increment counter when reaching 100%
    if (currentVolumeState == "100% FULL") {
      fullTankCount++;
    }

    // Read Liquid Temperature
    float tempC = getMilkTemperature();

    Serial.println("==========================================");
    Serial.print("LIVE TANK VOLUME: "); Serial.println(currentVolumeState);
    Serial.print("FULL TANK COUNT:  "); Serial.print(fullTankCount); Serial.println(" time(s)");
    Serial.println("------------------------------------------");
    
    // Print Temperature Data
    if (tempC != DEVICE_DISCONNECTED_C) {
      Serial.print("MILK TEMP:        "); Serial.print(tempC, 1); Serial.print(" °C | ");
      Serial.print(DallasTemperature::toFahrenheit(tempC), 1); Serial.println(" °F");
    } else {
      Serial.println("MILK TEMP:        ⚠️ Sensor Disconnected");
    }

    Serial.println("------------------------------------------");
    Serial.print("Low Probe  [50%]:  "); Serial.print(rLow, 1);  Serial.println(" Ohms");
    Serial.print("Med Probe  [75%]:  "); Serial.print(rMed, 1);  Serial.println(" Ohms");
    Serial.print("High Probe [100%]: "); Serial.print(rHigh, 1); Serial.println(" Ohms");
    Serial.println("------------------------------------------");

    if (activeProbeCount > 0) {
      Serial.print("Average Submerged Resistance: ");
      Serial.print(totalSubmergedResistance, 1);
      Serial.println(" Ohms");

      Serial.print("MASTITIS ANALYSIS: ");
      if (totalSubmergedResistance < 60.0) {
        Serial.println("🚨 HIGH ION LEVEL - Mastitis Risk / Salt Spike");
      } 
      else if (totalSubmergedResistance >= 60.0 && totalSubmergedResistance <= 300.0) {
        Serial.println("✅ NORMAL MILK - Good Quality");
      } 
      else {
        Serial.println("⚠️ DILUTED / LOW ION WATERED MILK");
      }
    } else {
      Serial.println("MASTITIS ANALYSIS: ⚠️ Tank Empty - Awaiting Liquid");
    }
    Serial.println("==========================================\n");

    // --- 100% Full Sequence (LED 1 OFF, LED 2 Blinks for 10s) ---
    if (currentVolumeState == "100% FULL") {
      Serial.println("🔔 TANK 100% FULL! LED 2 blinking for 10 seconds...");
      
      digitalWrite(LED_1, LOW); // Turn OFF LED 1
      
      // Blink LED 2 for 10 seconds (20 toggles)
      for (int i = 0; i < 20; i++) {
        digitalWrite(LED_2, HIGH);
        delay(250);
        digitalWrite(LED_2, LOW);
        delay(250);
      }

      digitalWrite(LED_2, LOW);   // Ensure LED 2 is OFF
      digitalWrite(LED_1, HIGH);  // Resume LED 1
      
      Serial.println("🔄 Alert completed. Resuming monitoring with LED 1 ON.\n");
    } else {
      // Normal filling state (< 100%)
      digitalWrite(LED_1, HIGH);
      digitalWrite(LED_2, LOW);
    }
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000);

  // Pin Configurations
  pinMode(PIN_A, OUTPUT);
  pinMode(PIN_B, OUTPUT);
  pinMode(ADC_LOW, INPUT);
  pinMode(ADC_MED, INPUT);
  pinMode(ADC_HIGH, INPUT);

  pinMode(LED_1, OUTPUT);
  pinMode(LED_2, OUTPUT);

  digitalWrite(LED_1, LOW);
  digitalWrite(LED_2, LOW);
  
  analogSetAttenuation(ADC_11db);

  Serial.println("\n==============================================");
  Serial.println("  ESP32 Easy Milker: System Booted / Reset    ");
  Serial.println("==============================================");

  // Start DS18B20 Temperature Sensor
  tempSensors.begin();
  Serial.println("DS18B20 Temperature Sensor Initialized");

  // Start PN532 NFC
  Wire.begin(SDA_PIN, SCL_PIN);
  nfc.begin();

  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("❌ Could not find PN532 board. Check wiring!");
    while (1) { delay(10); }
  }

  nfc.SAMConfig();
  Serial.println("\nSystem Ready! Tap an authorized NFC tag to reset counter and start...\n");
}

void loop() {
  uint8_t success;
  uint8_t uid[] = { 0, 0, 0, 0, 0, 0, 0 };
  uint8_t uidLength;

  // Poll NFC reader
  success = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 100);

  if (success) {
    Serial.println("----------------------------------");
    Serial.print("Tag Scanned! UID: ");
    nfc.PrintHex(uid, uidLength);

    if (uidLength == 4 && memcmp(uid, AUTHORIZED_UID, 4) == 0) {
      isMonitoringActive = true;
      fullTankCount = 0;              // Reset full tank counter on card scan
      previousVolumeState = "UNSET";   // Reset state tracking
      
      digitalWrite(LED_1, HIGH);      // LED 1 ON
      digitalWrite(LED_2, LOW);
      
      Serial.println("Access Status: ✅ AUTHORIZED USER");
      Serial.println("🔄 FULL TANK COUNTER RESET TO 0. SENSING ACTIVE");
      Serial.println("----------------------------------\n");
      
      checkAndReportMilkStatus(true);
    } else {
      isMonitoringActive = false;
      previousVolumeState = "UNSET";
      digitalWrite(LED_1, LOW);
      digitalWrite(LED_2, LOW);
      Serial.println("Access Status: ❌ UNREGISTERED TAG - MONITORING STOPPED");
      Serial.println("----------------------------------\n");
    }

    delay(1000);
  }

  // Active monitoring loop
  if (isMonitoringActive) {
    checkAndReportMilkStatus(false);
    delay(500);
  }
}