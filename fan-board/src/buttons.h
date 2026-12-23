#pragma once
#include <Arduino.h>

#include "press.h"

/// The fan's buttons on the board's pins. A timer of the chip's own ends every press, so the main program
/// can hang without one sticking; if everything hangs, the watchdog restarts the chip, which releases them.
namespace buttons {

constexpr uint8_t kLight = 2;  // the red light: lit while a button is held

void begin();  // first thing at start: everything released
board::Answer press(uint32_t number, board::Button b);
void set(const board::Timing& t);
uint32_t lastDone();
bool busy();

// For the bench, over serial.
const char* pressNamed(const char* name);
void selfTest(Print& to);                // presses each button and times it at the pins
void freezeTest(Print& to, bool hard);   // freezes the board in the middle of a press (hard: interrupts off)

}  // namespace buttons
