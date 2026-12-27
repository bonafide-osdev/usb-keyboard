//              ---- keyboard.h ----
// this source code (making up part of the USB keyboard driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef keyboard_h
#define keyboard_h

#include "sys/types.h"

// What a keyboard sends whenever something changes: all that's pressed now
#define KEYS 6
struct report {
	u8 modifiers;
	u8 pad;
	u8 keys[KEYS]; // (0: nothing)
};
#define MODIFIER_CTRL 0x11 // (left and right)
#define MODIFIER_SHIFT 0x22
#define MODIFIER_ALT 0x44
#define MODIFIER_SUPER 0x88

#define KEY_ERROR 3 // (up to this: too many are pressed for it to know which)
#define KEY_CAPS_LOCK 57
#define KEY_NUM_LOCK 83

// The lights (what it's sent)
#define LIGHT_NUM 1
#define LIGHT_CAPS 2

// What this key is on a US keyboard. 0 if it doesn't have a value. locks: LIGHT_*
u8 key_value(u8 key, bool shift, u8 locks);

#endif
