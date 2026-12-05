#ifndef INPUT_H
#define INPUT_H

#include <Arduino.h>

#include "input_events.h"

// Inizializza i pin assegnati ai pulsanti e all'RTC (avvia il task RTOS)
void input_init(uint8_t pinA, uint8_t pinB, uint8_t pinRtc, unsigned long longPressMs);

// Spegne gli interrupt dei pin prima del Light Sleep (il wakeup resta attivo)
void input_suspend_interrupts();

// Rimette gli interrupt dei pin come in input_init() dopo un Light Sleep
void input_restore_interrupts();

// Legge un evento in modo asincrono o bloccante
// timeout_ms: 0 = non bloccante, portMAX_DELAY = bloccante infinito, altrimenti attesa max in ms
InputEvent input_get_event(uint32_t timeout_ms);

// Da chiamare a fine refresh dovuto a un tasto: i tasti premuti fino a qui
// (durante il refresh, senza feedback a schermo) vengono scartati
void input_ui_updated();

#endif // INPUT_H