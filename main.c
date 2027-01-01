//              ---- main.c ----
// this source code (making up part of the USB keyboard driver)
// is copyright 2026-2027 Scott Parlane
// SPDX-License-Identifier: GPL-3.0-only

// USB keyboards. It asks them to do what every one can, so that the BIOS can use them

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "devmgr/devmgr.h"
#include "console/console.h"
#include "con/keys.h"
#include "usb/usb.h"

#define BOOT_KEYBOARD DEVMGR_CLASS(USB_CLASS_HID, 1, 1)
#define SET_REPORT 0x09
#define SET_IDLE 0x0A
#define SET_PROTOCOL 0x0B
#define TO_KEYBOARD (USB_CLASS | USB_TO_INTERFACE)
#define REPORT_LIGHTS 0x200
#define LIGHT_NUM 1
#define LIGHT_CAPS 2

// What a keyboard sends whenever something changes: all that's pressed now
#define KEYS 6
struct report {
	u8 modifiers; // (a bit for each, from KEY_LEFT_CTRL)
	u8 pad;
	u8 keys[KEYS]; // (0: nothing)
};
#define KEY_ERROR 3 // (up to this: too many are pressed for it to know which)

// (tags)
#define TAG_KEYS 1
#define TAG_LIGHTS 2

// A key that's held is pressed again and again. (USB keyboards don't do that themselves)
#define REPEAT_FIRST 50 // (in 100ths of a second)
#define REPEAT_NEXT 4

// Any of the packets that devmgr, the console or the bus sends
union packet {
	devmgr_packet header; // (they all start with the same)
	devmgr_driver_find_device found;
	devmgr_device_connect device;
	devmgr_driver_engine_connect engine;
	console_ident ident;
	struct {
		usb_answer answer;
		struct report report;
	} usb;
};

struct keyboard {
	struct keyboard *next;
	u32 number; // what the console calls it. One that's plugged in gets the first that's free, so if it's back, it's
	            // still for the same screen
	u32 id; // devmgr's (0: there isn't one with this number now)
	usb_device usb; // (its cap's 0 until we can talk to it)
	u32 console; // the console's id for it (0: it doesn't want its keys yet)
	u8 endpoint;
	struct report last;
	u8 locks; // LIGHT_*
	bool lights_wrong, lights_busy;
	u8 held; // the last that was pressed (0: it's been let go)
	u64 again; // when to press that again
};

static struct keyboard *keyboards = NULL;
static cap_id engine = { 0 }; // the console's

static u64 now(void){
	u64 time = 0;
	get_time(&time);
	return time;
}

// ---- The console ----
static void tell_console(const struct keyboard *k){
	console_ident ci = {
		.header = { CONSOLE_IDENT_INPUT, sizeof(ci) - sizeof(console_packet) },
		.drivid = k->number,
	};
	if(engine.id != 0 && !ipc_reply(engine, &ci, sizeof(ci), NULL, 0)){
		printf("USB-KEYBOARD: couldn't talk to the console\n");
	}
}

static void engine_connected(cap_id cap){
	engine = cap;
	for(const struct keyboard *k = keyboards; k != NULL; k = k->next){
		tell_console(k);
	}
}

static void got_ident(const console_ident *ident){
	for(struct keyboard *k = keyboards; k != NULL; k = k->next){
		if(k->number == ident->drivid){
			k->console = ident->conid;
		}
	}
}

static u32 keymasks(const struct keyboard *k){
	u32 masks = ((k->locks & LIGHT_NUM) ? CONSOLE_KP_NUM_LOCK : 0) | ((k->locks & LIGHT_CAPS) ? CONSOLE_KP_CAPS_LOCK : 0);
	for(int i = 0; i < 8; i++){
		masks |= (k->last.modifiers & (1 << i)) ? con_key_mask(KEY_LEFT_CTRL + i) : 0;
	}
	return masks;
}

static void send_key(const struct keyboard *k, u8 key, u8 state){
	const u32 masks = keymasks(k);
	const console_keypress ck = {
		.header = { CONSOLE_KEYPRESS, sizeof(ck) - sizeof(console_packet) },
		.id = k->console,
		.keymasks = masks,
		.value = (state != CONSOLE_KEY_RELEASED) ? con_key_value(key, masks) : 0,
		.key = key,
		.state = state,
	};
	if(k->console != 0 && !ipc_reply(engine, (void *)&ck, sizeof(ck), NULL, 0)){
		printf("USB-KEYBOARD: couldn't talk to the console\n");
	}
}

// ---- Keys ----
static void set_lights(struct keyboard *k){
	if(k->lights_busy){
		k->lights_wrong = true;
		return;
	}
	k->lights_wrong = false;
	k->lights_busy = usb_start_control(&k->usb, TAG_LIGHTS, TO_KEYBOARD, SET_REPORT, REPORT_LIGHTS, k->usb.about.number, &k->locks, 1);
}

static bool has_key(const struct report *r, u8 key){
	return memchr(r->keys, key, KEYS) != NULL;
}

static void pressed(struct keyboard *k, u8 key){
	if(key == KEY_CAPS_LOCK || key == KEY_NUM_LOCK){
		k->locks ^= (key == KEY_CAPS_LOCK) ? LIGHT_CAPS : LIGHT_NUM;
		set_lights(k);
		send_key(k, key, CONSOLE_KEY_PRESSED);
		return;
	}
	send_key(k, key, CONSOLE_KEY_PRESSED);
	k->held = key;
	k->again = now() + REPEAT_FIRST;
}

static void got_report(struct keyboard *k, const struct report *r){
	const struct report before = k->last;
	if(r->keys[0] != 0 && r->keys[0] <= KEY_ERROR){
		return;
	}
	k->last = *r;
	if(k->held != 0 && !has_key(r, k->held)){
		k->held = 0;
	}
	for(int i = 0; i < 8; i++){
		const u8 bit = 1 << i;
		if((r->modifiers ^ before.modifiers) & bit){
			send_key(k, KEY_LEFT_CTRL + i, (r->modifiers & bit) ? CONSOLE_KEY_PRESSED : CONSOLE_KEY_RELEASED);
		}
	}
	for(int i = 0; i < KEYS; i++){
		if(before.keys[i] > KEY_ERROR && !has_key(r, before.keys[i])){
			send_key(k, before.keys[i], CONSOLE_KEY_RELEASED);
		}
	}
	for(int i = 0; i < KEYS; i++){
		if(r->keys[i] > KEY_ERROR && !has_key(&before, r->keys[i])){
			pressed(k, r->keys[i]);
		}
	}
}

// Press what's held again. Returns if anything is
static bool repeat(void){
	bool any = false;
	for(struct keyboard *k = keyboards; k != NULL; k = k->next){
		if(k->held != 0 && now() >= k->again){
			send_key(k, k->held, CONSOLE_KEY_AGAIN);
			k->again = now() + REPEAT_NEXT;
		}
		any = any || k->held != 0;
	}
	return any;
}

// ---- Finding them ----
static struct keyboard *find(u32 id){
	struct keyboard *k = keyboards;
	while(k != NULL && k->id != id){
		k = k->next;
	}
	return k;
}

static void ask_to_connect(const struct keyboard *k){
	if(!devmgr_dev_connect(k->id)){
		printf("USB-KEYBOARD: couldn't talk to devmgr\n");
	}
}

static void keyboard_found(u32 id){
	struct keyboard *k = find(0);
	if(k == NULL){
		struct keyboard **last = &keyboards;
		u32 number = 1;
		for(; *last != NULL; last = &(*last)->next){
			number++;
		}
		if((k = calloc(1, sizeof(struct keyboard))) == NULL){
			printf("USB-KEYBOARD: no memory\n");
			return;
		}
		k->number = number;
		*last = k;
		tell_console(k);
	}
	k->id = id;
	ask_to_connect(k);
}

static void listen(struct keyboard *k){
	if(!usb_start_read(&k->usb, TAG_KEYS, k->endpoint, sizeof(struct report))){
		printf("USB-KEYBOARD: couldn't ask keyboard %u for its keys\n", (unsigned)k->number);
	}
}

static void not_there(struct keyboard *k){
	usb_close(&k->usb);
	got_report(k, &(struct report){ 0 }); // (so nothing's held for ever)
	k->held = 0;
	k->lights_busy = false;
}

static void connected(u32 id, cap_id cap){
	struct keyboard *k = find(id);
	if(id == 0 || k == NULL){
		cap_destroy(cap);
		return;
	}
	not_there(k);
	if(!usb_open(&k->usb, id, cap)){
		not_there(k); // (we'll hear if it's gone)
		return;
	}
	const u8 number = k->usb.about.number;
	k->endpoint = usb_find_endpoint(&k->usb, usb_interrupt, USB_IN);
	if(k->endpoint == 0 || usb_control_transfer(&k->usb, TO_KEYBOARD, SET_PROTOCOL, 0, number, NULL, NULL) != usb_ok){
		printf("USB-KEYBOARD: can't use keyboard %u\n", (unsigned)k->number);
		return;
	}
	usb_control_transfer(&k->usb, TO_KEYBOARD, SET_IDLE, 0, number, NULL, NULL); // (only say when something changes. Not all can)
	printf("USB-KEYBOARD: keyboard %u is ready\n", (unsigned)k->number);
	set_lights(k);
	listen(k);
}

static void unplugged(u32 id){
	struct keyboard *k = find(id);
	if(id != 0 && k != NULL){
		printf("USB-KEYBOARD: keyboard %u is gone\n", (unsigned)k->number);
		not_there(k);
		k->id = 0;
	}
}

// ---- Messages ----
static void got_answer(struct keyboard *k, const union packet *p, size_t size){
	const usb_answer *answer = &p->usb.answer;
	if(answer->status == usb_gone){
		return; // (devmgr will say)
	}
	if(answer->tag == TAG_LIGHTS){
		k->lights_busy = false;
		if(answer->status == usb_busy){ // (the device's other driver was asking it something)
			thread_sleep(10);
			k->lights_wrong = true;
		}
		if(k->lights_wrong){
			set_lights(k);
		}
	}else if(answer->tag == TAG_KEYS){
		if(answer->status == usb_ok && size == sizeof(p->usb)){
			got_report(k, &p->usb.report);
		}else if(answer->status != usb_ok){
			thread_sleep(100); // (if it's always like this, that's enough)
		}
		listen(k);
	}
}

static void handle_message(cap_id from, const union packet *p, size_t size, cap_id cap){
	const u32 type = p->header.type;
	if(from.id == devmgr_get_cap().id){
		if(size == sizeof(p->found) && type == DEVMGR_DRIVER_FIND_DEVICE){
			keyboard_found(p->found.Did);
		}else if(size == sizeof(p->device) && type == DEVMGR_DEVICE_CONNECT && cap.id != 0){
			connected(p->device.Did, cap);
		}else if(size == sizeof(p->device) && type == DEVMGR_DEVICE_GONE){
			unplugged(p->device.Did);
		}else if(size == sizeof(p->engine) && type == DEVMGR_DRIVER_ENGINE_CONNECT){
			engine_connected(p->engine.cap);
		}else{
			printf("USB-KEYBOARD: not handling 0x%x atm\n", (unsigned)type);
		}
		return;
	}
	if(from.id == engine.id && size == sizeof(p->ident) && type == CONSOLE_IDENT_INPUT){
		got_ident(&p->ident);
		return;
	}
	for(struct keyboard *k = keyboards; k != NULL; k = k->next){
		if(k->usb.cap.id == from.id && size >= sizeof(p->usb.answer) && type == USB_TRANSFER){
			got_answer(k, p, size);
			return;
		}
	}
}

// The bus's driver has ended, or it's been unplugged
static void cap_gone(cap_id cap){
	for(struct keyboard *k = keyboards; k != NULL; k = k->next){
		if(k->usb.cap.id == cap.id){
			not_there(k);
			ask_to_connect(k);
			return;
		}
	}
}

int main(void){
	if(!devmgr_driv_init("USB-Keyboard", "TEXT", "UI") || !devmgr_driv_find_class("USB", BOOT_KEYBOARD, DEVMGR_CLASS_ALL)){
		printf("USB-KEYBOARD: FAILURE telling devmgr about us\n");
		return 1;
	}
	printf("USB-KEYBOARD: started\n");
	while(1){
		static union packet p;
		cap_id from = { CAP_ALL }, cap = { 0 };
		const bool waiting = repeat();
		const size_t size = ipc_recv(&from, &p, sizeof(p), &cap, 1, !waiting);
		if(size >= sizeof(p.header)){
			handle_message(from, &p, size, cap);
		}else if(size == 0 && from.id != CAP_ALL){
			cap_gone(from);
		}else{
			thread_sleep(10);
		}
	}
}
