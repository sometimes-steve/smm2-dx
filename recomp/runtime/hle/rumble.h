// Controller rumble (dx-19): the game's vibration requests, played on the players' controllers (runtime/hle/rumble.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

// One request from the game (any thread). handle: a vibration device handle as hid_vibration_handles makes them
// (runtime/hle/input.c); value: {low band amplitude, low frequency, high band amplitude, high frequency}.
void rumble_send(uint32_t handle, const float value[4]);
// Main thread, every turn of the event loop: the controllers' motors follow the requests.
void rumble_update(void);

// Settings > Controls > Test Rumble: half a second on player 1's controller (none: the next player's).
enum { RUMBLE_TEST_STARTED, RUMBLE_TEST_NO_CONTROLLER, RUMBLE_TEST_UNSUPPORTED };
int rumble_test(void);
