//              ---- keys.c ----
// this source code (making up part of the USB keyboard driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// USB's numbers for keys, and what they are on a US keyboard

#include "ctype.h"
#include "console/console.h"

#include "keyboard.h"

#define FIRST 4
static const char lower[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1B\b\t -=[]\\\\;'`,./";
static const char upper[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1B\b\t _+{}||:\"~<>?";
_Static_assert(sizeof(lower) - 1 == KEY_CAPS_LOCK - FIRST && sizeof(upper) == sizeof(lower), "/ is before caps lock");

#define F1 58
#define F12 69
#define INSERT 73
static const u8 others[] = {
	CONSOLE_KEY_INSERT, CONSOLE_KEY_HOME, CONSOLE_KEY_PAGE_UP, CONSOLE_KEY_DELETE, CONSOLE_KEY_END, CONSOLE_KEY_PAGE_DOWN,
	CONSOLE_KEY_RIGHT, CONSOLE_KEY_LEFT, CONSOLE_KEY_DOWN, CONSOLE_KEY_UP
};

// The number pad: these are always the same, and then from 1 it depends on num lock
#define KEYPAD 84
#define KEYPAD_ONE 89
static const char keypad[] = "/*-+\n1234567890.";
static const u8 keypad_keys[] = { // (without num lock)
	CONSOLE_KEY_END, CONSOLE_KEY_DOWN, CONSOLE_KEY_PAGE_DOWN, CONSOLE_KEY_LEFT, 0, CONSOLE_KEY_RIGHT, CONSOLE_KEY_HOME,
	CONSOLE_KEY_UP, CONSOLE_KEY_PAGE_UP, CONSOLE_KEY_INSERT, CONSOLE_KEY_DELETE
};
#define OTHER_BACKSLASH 100 // (between shift and z, on some)

u8 key_value(u8 key, bool shift, u8 locks){
	if(key >= FIRST && key < KEY_CAPS_LOCK){
		const char l = lower[key - FIRST];
		if(isalpha((unsigned char)l) && (locks & LIGHT_CAPS)){ // (caps lock is only for letters)
			shift = !shift;
		}
		return shift ? upper[key - FIRST] : l;
	}
	if(key >= F1 && key <= F12){
		return CONSOLE_KEY_F1 + key - F1;
	}
	if(key >= INSERT && key < INSERT + sizeof(others)){
		return others[key - INSERT];
	}
	if(key >= KEYPAD && key < KEYPAD + sizeof(keypad) - 1){
		const bool digits = (((locks & LIGHT_NUM) != 0) != shift);
		return (key < KEYPAD_ONE || digits) ? (u8)keypad[key - KEYPAD] : keypad_keys[key - KEYPAD_ONE];
	}
	if(key == OTHER_BACKSLASH){
		return shift ? '|' : '\\';
	}
	return 0;
}
