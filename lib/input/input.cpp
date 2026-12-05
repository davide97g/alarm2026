#include "input.h"
#include "../logic/logic.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <driver/gpio.h>
#include <soc/gpio_struct.h>

static uint8_t _pinA;
static uint8_t _pinB;
static uint8_t _pinRtc;
static ButtonFsm fsm; // Logica short/long/combo/debounce (lib/logic, testata su host)
static InputGate gate; // Scarta i tasti premuti durante un refresh (solo task principale)

// Elemento della coda: evento + inizio pressione + istante in cui è scattato
struct QueuedEvent {
    InputEvent event;
    int64_t startUs;
    int64_t emitUs;
};

// Variabili RTOS
static QueueHandle_t appEventQueue = NULL;
static TaskHandle_t inputTaskHandle = NULL;

// ISR (Interrupt Service Routines)
void IRAM_ATTR btn_isr() {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    vTaskNotifyGiveFromISR(inputTaskHandle, &xHigherPriorityTaskWoken);
    if (xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
}

void IRAM_ATTR rtc_isr() {
    QueuedEvent evt = {INPUT_RTC_WAKEUP, 0, 0};
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xQueueSendFromISR(appEventQueue, &evt, &xHigherPriorityTaskWoken);
    if (xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
}

// Task RTOS in background
void input_task(void *pvParameters) {
    while (1) {
        // Se non stiamo tracciando alcuna pressione (tutto fermo), dormiamo in attesa dell'ISR
        if (fsm.idle()) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }

        bool rawA = (digitalRead(_pinA) == LOW);
        bool rawB = (digitalRead(_pinB) == LOW);
        int64_t now = esp_timer_get_time();
        InputEvent e = fsm.step(rawA, rawB, now);
        if (e != INPUT_NONE) {
            QueuedEvent evt = {e, fsm.eventStartUs, now};
            xQueueSend(appEventQueue, &evt, 0);
        }

        // Svegli (qualcuno sta premendo): polling a 50Hz, reattivo ma leggero sulla CPU
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void input_init(uint8_t pinA, uint8_t pinB, uint8_t pinRtc, unsigned long longPressMs) {
    _pinA = pinA;
    _pinB = pinB;
    _pinRtc = pinRtc;
    fsm.longPressUs = (int64_t)longPressMs * 1000;

    // I registri GPIO sopravvivono al reset software (panic, esp_restart): un tipo
    // di interrupt a livello rimasto da un Light Sleep, con l'INT del DS3231 a LOW,
    // fa girare l'ISR all'infinito e l'Interrupt WDT riavvia in loop. Si riparte puliti.
    const uint8_t pins[] = {_pinA, _pinB, _pinRtc};
    for (uint8_t pin : pins) {
        gpio_intr_disable((gpio_num_t)pin);
        gpio_wakeup_disable((gpio_num_t)pin);
        gpio_set_intr_type((gpio_num_t)pin, GPIO_INTR_DISABLE);
    }

    pinMode(_pinA, INPUT_PULLUP);
    pinMode(_pinB, INPUT_PULLUP);
    pinMode(pinRtc, INPUT_PULLUP);

    appEventQueue = xQueueCreate(10, sizeof(QueuedEvent));

    // Crea il task pinned al Core 1 (stesso loop di default Arduino) con priorità elevata
    xTaskCreatePinnedToCore(input_task, "InputTask", 2048, NULL, 5, &inputTaskHandle, 1);

    // Attacca gli interrupt (CHANGE per bottoni, FALLING per RTC)
    attachInterrupt(digitalPinToInterrupt(_pinA), btn_isr, CHANGE);
    attachInterrupt(digitalPinToInterrupt(_pinB), btn_isr, CHANGE);
    attachInterrupt(digitalPinToInterrupt(pinRtc), rtc_isr, FALLING);
}

// gpio_wakeup_enable() sovrascrive il tipo di interrupt del pin con il livello
// (LOW_LEVEL) e gpio_wakeup_disable() non lo ripristina: con l'INT dell'RTC
// tenuto LOW dall'Allarme 1 l'ISR rientra senza fine. Va chiamata dopo ogni Light Sleep.
void input_suspend_interrupts() {
    const uint8_t pins[] = {_pinA, _pinB, _pinRtc};
    for (uint8_t pin : pins) gpio_intr_disable((gpio_num_t)pin);
}

void input_restore_interrupts() {
    const uint8_t pins[] = {_pinA, _pinB, _pinRtc};
    for (uint8_t pin : pins) gpio_wakeup_disable((gpio_num_t)pin);
    gpio_set_intr_type((gpio_num_t)_pinA, GPIO_INTR_ANYEDGE);   // CHANGE
    gpio_set_intr_type((gpio_num_t)_pinB, GPIO_INTR_ANYEDGE);   // CHANGE
    gpio_set_intr_type((gpio_num_t)_pinRtc, GPIO_INTR_NEGEDGE); // FALLING
    // Stato rimasto dal livello durante lo sleep: niente evento fantasma
    for (uint8_t pin : pins) GPIO.status_w1tc = (1UL << pin);
    for (uint8_t pin : pins) gpio_intr_enable((gpio_num_t)pin);
}

InputEvent input_get_event(uint32_t timeout_ms) {
    QueuedEvent evt;
    TickType_t xTicksToWait = (timeout_ms == portMAX_DELAY) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);

    while (xQueueReceive(appEventQueue, &evt, xTicksToWait) == pdPASS) {
        if (gate.accept(evt.event, evt.startUs, evt.emitUs)) return evt.event;
        // Premuto mentre lo schermo si aggiornava: nessun feedback visto, si butta.
        // Si guarda subito se in coda c'è altro, senza riattendere.
        Serial.printf("[INPUT] Scartato evento %d: premuto durante il refresh\n", evt.event);
        xTicksToWait = 0;
    }
    return INPUT_NONE;
}

void input_ui_updated() {
    gate.uiUpdated(esp_timer_get_time());
}
