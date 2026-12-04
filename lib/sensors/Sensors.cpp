#include <esp_sleep.h>
#include "Sensors.h"

// Creazione degli oggetti globali per i sensori
RTC_DS3231 rtc;
Adafruit_BME280 bme;
bool bmeValid = false;
bool rtcValid = false;

void initSensors() {
    // 1. Inizializza BME280 (Indirizzo I2C tipico 0x76 o 0x77)
    // Passiamo &Wire per assicurarci che usi il bus I2C che abbiamo aperto nel main
    if (!bme.begin(0x76, &Wire)) {
        Serial.println("[SENSOR] Errore: Sensore BME280 non trovato. Controlla i cavi I2C!");
        bmeValid = false;
    } else {
        Serial.println("[SENSOR] BME280 inizializzato con successo.");
        bmeValid = true;
        // begin() lo lascia in modalità normale: misura senza sosta (~0.5 mA) anche
        // durante lo sleep. In forced misura solo quando richiesto, poi dorme (~0.1 µA).
        // Stessa sovracampionatura x16 di prima su temperatura e umidità; la pressione
        // non è mai letta, quindi non si misura.
        bme.setSampling(Adafruit_BME280::MODE_FORCED,
                        Adafruit_BME280::SAMPLING_X16,   // temperatura
                        Adafruit_BME280::SAMPLING_NONE,  // pressione
                        Adafruit_BME280::SAMPLING_X16,   // umidità
                        Adafruit_BME280::FILTER_OFF);
    }

    // 2. Inizializza RTC DS3231
    if (!rtc.begin(&Wire)) {
        Serial.println("[SENSOR] Errore: Modulo RTC DS3231 non trovato!");
        rtcValid = false;
    } else {
        Serial.println("[SENSOR] RTC DS3231 inizializzato con successo.");
        rtcValid = true;
        // Se l'orologio ha perso energia, impostiamo l'ora di compilazione del codice
        if (rtc.lostPower()) {
            Serial.println("[SENSOR] L'RTC ha perso l'alimentazione, imposto l'ora di default!");
            rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
        }
        
        // Disabilita l'onda quadra sul pin SQW/INT e lo trasforma nel pin di trigger degli allarmi
        rtc.writeSqwPinMode(DS3231_OFF);

        // Pulisce eventuali allarmi rimasti "appesi", ma solo al cold boot: dopo un
        // risveglio EXT0 dal deep sleep il flag dell'Allarme 2 serve a far suonare la sveglia
        if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) {
            rtc.clearAlarm(1);
            rtc.clearAlarm(2);
        }
    }
}

struct tm rtcLocalTime(time_t* utcOut) {
    time_t utc_epoch = rtc.now().unixtime();
    if (utcOut) *utcOut = utc_epoch;
    return *localtime(&utc_epoch);
}

// --- Gestione Allarmi RTC (DS3231) ---

void rtc_setupAlarm2(uint8_t hour, uint8_t minute) {
    rtc.disableAlarm(2);
    rtc.clearAlarm(2);
    DateTime alarmTime(2000, 1, 1, hour, minute, 0);
    rtc.setAlarm2(alarmTime, DS3231_A2_Hour);
}

bool rtc_isAlarm1Fired() {
    return rtc.alarmFired(1);
}

bool rtc_isAlarm2Fired() {
    return rtc.alarmFired(2);
}

void rtc_clearAlarm1() {
    rtc.clearAlarm(1);
}

void rtc_clearAlarm2() {
    rtc.clearAlarm(2);
}