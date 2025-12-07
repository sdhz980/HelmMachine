#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ======================
// KONFIG PIN (EDIT DI SINI)
// ======================
const uint8_t PIN_SDA = 21;
const uint8_t PIN_SCL = 22;
const uint8_t PIN_RELAY_SOLENOID = 12;
const uint8_t PIN_RELAY_IGNITER  = 18;
const uint8_t PIN_RELAY_FAN      = 13;
const uint8_t PIN_RELAY_UV       = 14;

const uint8_t PIN_MQ6_DO         = 34;
const uint8_t PIN_TEMP_CTRL      = 35;

const uint8_t PIN_BTN_UP         = 32;
const uint8_t PIN_BTN_DOWN       = 33;
const uint8_t PIN_BTN_OK         = 25;
const uint8_t PIN_BTN_MENU       = 26;

const uint8_t PIN_BUZZER         = 27;

// Relay aktif level (ganti kalau relay aktif HIGH)
const uint8_t RELAY_ACTIVE       = LOW;
const uint8_t RELAY_INACTIVE     = HIGH;

// MQ6 active level (kamu mungkin perlu cek, modul seringkali DO = LOW saat leak)
const uint8_t GAS_LEAK_LEVEL     = LOW;

// Temp controller (HIGH = minta api nyala)
const uint8_t TEMP_CALL_LEVEL    = HIGH;

// LCD config
LiquidCrystal_I2C lcd(0x27, 20, 4);

// ======================
// STATE & VARIABEL
// ======================

enum MachineState {
    STATE_MENU,
    STATE_SET_TIME,
    STATE_IGNITION,
    STATE_HEATING,
    STATE_REST,
    STATE_DONE,
    STATE_ERROR_GAS
};

MachineState state = STATE_MENU;

unsigned long stateStartMs = 0;
unsigned long runStartMs   = 0;

// Durasi run (menit)
uint16_t runTimeMinutes = 50; // default 50 menit

// Tombol edge detect
bool lastUp = false;
bool lastDown = false;
bool lastOk = false;
bool lastMenu = false;

// LCD update throttle
unsigned long lastLcdUpdate = 0;
bool lcdDirty = true;

// ======================
// FUNGSI BANTU
// ======================

void setRelay(uint8_t pin, bool on) {
    digitalWrite(pin, on ? RELAY_ACTIVE : RELAY_INACTIVE);
}

void allOff() {
    setRelay(PIN_RELAY_SOLENOID, false);
    setRelay(PIN_RELAY_IGNITER,  false);
    setRelay(PIN_RELAY_FAN,      false);
    setRelay(PIN_RELAY_UV,       false);
    digitalWrite(PIN_BUZZER, LOW);
}

bool isButtonPressedEdge(uint8_t pin, bool &lastState) {
    bool nowPressed = (digitalRead(pin) == LOW); // INPUT_PULLUP, LOW = ditekan
    bool edge = nowPressed && !lastState;
    lastState = nowPressed;
    return edge;
}

bool gasLeakDetected() {
    return digitalRead(PIN_MQ6_DO) == GAS_LEAK_LEVEL;
}

bool tempAskingHeat() {
    return digitalRead(PIN_TEMP_CTRL) == TEMP_CALL_LEVEL;
}

bool isRunningState() {
    return state == STATE_IGNITION || state == STATE_HEATING || state == STATE_REST;
}

unsigned long runDurationMs() {
    return (unsigned long)runTimeMinutes * 60UL * 1000UL;
}

void enterState(MachineState newState) {
    state = newState;
    stateStartMs = millis();
    lcdDirty = true;
}

// ======================
// LCD DISPLAY
// ======================

void drawMenu() {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("Menu:");
    lcd.setCursor(0,1);
    lcd.print("> Start");
    lcd.setCursor(0,2);
    lcd.print("  Set Waktu");
    lcd.setCursor(0,3);
    lcd.print("Waktu: ");
    lcd.print(runTimeMinutes);
    lcd.print(" menit");
}

// indexMenu: 0 = Start, 1 = Set Waktu
uint8_t menuIndex = 0;

void updateMenuDisplay() {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("Menu:");

    lcd.setCursor(0,1);
    if (menuIndex == 0) lcd.print("> Start");
    else lcd.print("  Start");

    lcd.setCursor(0,2);
    if (menuIndex == 1) lcd.print("> Set Waktu");
    else lcd.print("  Set Waktu");

    lcd.setCursor(0,3);
    lcd.print("Waktu: ");
    lcd.print(runTimeMinutes);
    lcd.print(" menit");
}

void updateSetTimeDisplay() {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("Set Waktu");
    lcd.setCursor(0,1);
    lcd.print("Durasi: ");
    lcd.print(runTimeMinutes);
    lcd.print(" menit");
    lcd.setCursor(0,3);
    lcd.print("UP/DOWN, OK=Save");
}

void updateRunDisplay(const char* line1, const char* line2) {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print(line1);
    lcd.setCursor(0,1);
    lcd.print(line2);
    lcd.setCursor(0,2);
    lcd.print("Sisa: ");

    // hitung sisa waktu
    unsigned long elapsed = millis() - runStartMs;
    if (elapsed >= runDurationMs()) {
        lcd.print("0 min");
    } else {
        unsigned long remainMs = runDurationMs() - elapsed;
        uint16_t remainMin = remainMs / 60000UL;
        lcd.print(remainMin);
        lcd.print(" min");
    }
}

void updateDoneDisplay() {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("Selesai");
    lcd.setCursor(0,1);
    lcd.print("Tekan OK/MENU");
}

void updateErrorGasDisplay() {
    lcd.clear();
    lcd.setCursor(0,0);
    lcd.print("!!! GAS LEAK !!!");
    lcd.setCursor(0,1);
    lcd.print("Solenoid OFF");
    lcd.setCursor(0,2);
    lcd.print("Cek kebocoran");
    lcd.setCursor(0,3);
    lcd.print("OK=Reset");
}

void refreshLcdIfNeeded() {
    unsigned long now = millis();
    if (!lcdDirty && now - lastLcdUpdate < 300) return;
    lastLcdUpdate = now;
    lcdDirty = false;

    switch (state) {
        case STATE_MENU:
            updateMenuDisplay();
            break;
        case STATE_SET_TIME:
            updateSetTimeDisplay();
            break;
        case STATE_IGNITION:
            updateRunDisplay("IGNITION", "Sol+Ign ON");
            break;
        case STATE_HEATING:
            updateRunDisplay("HEATING", "Sol ON");
            break;
        case STATE_REST:
            updateRunDisplay("REST", "Sol OFF");
            break;
        case STATE_DONE:
            updateDoneDisplay();
            break;
        case STATE_ERROR_GAS:
            updateErrorGasDisplay();
            break;
    }
}

// ======================
// SETUP & LOOP
// ======================

void setup() {
    Serial.begin(115200);

    pinMode(PIN_RELAY_SOLENOID, OUTPUT);
    pinMode(PIN_RELAY_IGNITER,  OUTPUT);
    pinMode(PIN_RELAY_FAN,      OUTPUT);
    pinMode(PIN_RELAY_UV,       OUTPUT);
    pinMode(PIN_BUZZER,         OUTPUT);

    pinMode(PIN_MQ6_DO,   INPUT);
    pinMode(PIN_TEMP_CTRL, INPUT);

    pinMode(PIN_BTN_UP,    INPUT_PULLUP);
    pinMode(PIN_BTN_DOWN,  INPUT_PULLUP);
    pinMode(PIN_BTN_OK,    INPUT_PULLUP);
    pinMode(PIN_BTN_MENU,  INPUT_PULLUP);

    allOff();

    Wire.begin(); // pakai default SDA/SCL
    lcd.init();
    lcd.backlight();

    enterState(STATE_MENU);
}

void loop() {
    unsigned long now = millis();

    // Baca tombol
    bool upPressed   = isButtonPressedEdge(PIN_BTN_UP,   lastUp);
    bool downPressed = isButtonPressedEdge(PIN_BTN_DOWN, lastDown);
    bool okPressed   = isButtonPressedEdge(PIN_BTN_OK,   lastOk);
    bool menuPressed = isButtonPressedEdge(PIN_BTN_MENU, lastMenu);

    // Global: deteksi gas leak (kecuali kalau sudah di ERROR_GAS)
    if (state != STATE_ERROR_GAS && gasLeakDetected()) {
        Serial.println("ERROR GAS LEAK");
        // Safety
        setRelay(PIN_RELAY_SOLENOID, false);
        setRelay(PIN_RELAY_IGNITER,  false);
        setRelay(PIN_RELAY_UV,       false);
        setRelay(PIN_RELAY_FAN,      true); // fan ON untuk ventilasi
        digitalWrite(PIN_BUZZER, HIGH);
        enterState(STATE_ERROR_GAS);
    }

    // Global: tombol MENU sebagai STOP saat mesin jalan
    if (menuPressed && isRunningState()) {
        Serial.println("STOP oleh MENU");
        allOff();
        enterState(STATE_MENU);
    }

    // Cek habis waktu di state running
    if (isRunningState()) {
        unsigned long elapsed = now - runStartMs;
        if (elapsed >= runDurationMs()) {
            Serial.println("Durasi habis -> DONE");
            allOff();
            digitalWrite(PIN_BUZZER, HIGH);
            delay(200);
            digitalWrite(PIN_BUZZER, LOW);
            enterState(STATE_DONE);
        }
    }

    // State machine utama
    switch (state) {
        case STATE_MENU: {
            if (upPressed) {
                if (menuIndex > 0) menuIndex--;
                lcdDirty = true;
            }
            if (downPressed) {
                if (menuIndex < 1) menuIndex++;
                lcdDirty = true;
            }

            if (okPressed) {
                if (menuIndex == 0) {
                    // Start
                    Serial.println("Start program");
                    runStartMs = millis();

                    // Fan + UV ON
                    setRelay(PIN_RELAY_FAN, true);
                    setRelay(PIN_RELAY_UV,  true);

                    enterState(STATE_IGNITION);
                } else if (menuIndex == 1) {
                    // Set waktu
                    enterState(STATE_SET_TIME);
                }
            }
            break;
        }

        case STATE_SET_TIME: {
            if (upPressed) {
                if (runTimeMinutes < 240) runTimeMinutes++; // max 4 jam
                lcdDirty = true;
            }
            if (downPressed) {
                if (runTimeMinutes > 1) runTimeMinutes--;   // min 1 menit
                lcdDirty = true;
            }
            if (okPressed || menuPressed) {
                enterState(STATE_MENU);
            }
            break;
        }

        case STATE_IGNITION: {
            // Pastikan fan & UV ON saat ignition
            setRelay(PIN_RELAY_FAN, true);
            setRelay(PIN_RELAY_UV,  true);

            // Solenoid & igniter ON
            setRelay(PIN_RELAY_SOLENOID, true);
            setRelay(PIN_RELAY_IGNITER,  true);

            unsigned long elapsed = now - stateStartMs;
            if (elapsed >= 20000UL) { // 20 detik
                // Matikan igniter, lanjut HEATING
                setRelay(PIN_RELAY_IGNITER, false);
                enterState(STATE_HEATING);
            }
            break;
        }

        case STATE_HEATING: {
            // Fan & UV tetap ON
            setRelay(PIN_RELAY_FAN, true);
            setRelay(PIN_RELAY_UV,  true);
            setRelay(PIN_RELAY_SOLENOID, true);
            setRelay(PIN_RELAY_IGNITER,  false);

            // kalau temp cut off -> REST
            if (!tempAskingHeat()) {
                Serial.println("Temp controller CUT OFF -> REST");
                setRelay(PIN_RELAY_SOLENOID, false);
                enterState(STATE_REST);
            }
            break;
        }

        case STATE_REST: {
            // Fan & UV ON, solenoid & igniter OFF
            setRelay(PIN_RELAY_FAN, true);
            setRelay(PIN_RELAY_UV,  true);
            setRelay(PIN_RELAY_SOLENOID, false);
            setRelay(PIN_RELAY_IGNITER,  false);

            // kalau temp minta panas lagi dan waktu belum habis -> IGNITION ulang
            if (tempAskingHeat()) {
                unsigned long elapsed = now - runStartMs;
                if (elapsed < runDurationMs()) {
                    Serial.println("Temp minta heat lagi -> IGNITION ulang");
                    enterState(STATE_IGNITION);
                }
            }
            break;
        }

        case STATE_DONE: {
            // semua OFF sudah di-set saat masuk
            // Buzzer boleh kamu bikin blink kalau mau, sekarang cuma 1 beep
            if (okPressed || menuPressed) {
                allOff();
                enterState(STATE_MENU);
            }
            break;
        }

        case STATE_ERROR_GAS: {
            // Fan ON, lainnya OFF, buzzer sudah ON continuously
            setRelay(PIN_RELAY_SOLENOID, false);
            setRelay(PIN_RELAY_IGNITER,  false);
            setRelay(PIN_RELAY_UV,       false);
            setRelay(PIN_RELAY_FAN,      true);
            digitalWrite(PIN_BUZZER, HIGH);

            if (okPressed) {
                Serial.println("Error gas di-reset oleh user");
                allOff();
                enterState(STATE_MENU);
            }
            break;
        }
    }

    // Update LCD
    refreshLcdIfNeeded();

    // jangan delay besar
    delay(5);
}