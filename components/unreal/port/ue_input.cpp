// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Keys and mouse for Unreal on the Tanmatsu, from tanmatsu-halflife's hl_input.c.
//
// The BSP reports PC set 1 scancodes, with 0xe0 in a second byte for the grey
// keys; a USB keyboard sends the same events. The badge has F1 to F6 only, and
// no Page Up, Page Down, Home, End or Delete. With Fn held:
//   F1 to F6  F7 to F12       up, down     Page Up, Page Down
//   Backspace Delete          left, right  Home, End
// The three space bars are all Space. The power button leaves the game.
//
// The BSP's queue has 32 places and what does not fit is lost, and the engine
// does not look while it loads a map: a task keeps the events in a larger queue.
#include "Precomp.h"
#include "GameWindow.h"
#include "Input.h"
#include <atomic>
extern "C" {
#include "badge_hid_host.h"
}
#include "bsp/input.h"
#include "bsp/power.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "tpk_crashlog.h"
#include "tpk_sdlog.h"
#include "ue_port.h"

static const uint8_t Set1Keys[89] = {
	0, IK_Escape, IK_1, IK_2, IK_3, IK_4, IK_5, IK_6, IK_7, IK_8, IK_9, IK_0, IK_Minus, IK_Equals, IK_Backspace, IK_Tab,
	IK_Q, IK_W, IK_E, IK_R, IK_T, IK_Y, IK_U, IK_I, IK_O, IK_P, IK_LeftBracket, IK_RightBracket, IK_Enter, IK_Ctrl, IK_A, IK_S,
	IK_D, IK_F, IK_G, IK_H, IK_J, IK_K, IK_L, IK_Semicolon, IK_SingleQuote, IK_Tilde, IK_Shift, IK_Backslash, IK_Z, IK_X, IK_C, IK_V,
	IK_B, IK_N, IK_M, IK_Comma, IK_Period, IK_Slash, IK_Shift, IK_GreyStar, IK_Alt, IK_Space, IK_CapsLock, IK_F1, IK_F2, IK_F3, IK_F4, IK_F5,
	IK_F6, IK_F7, IK_F8, IK_F9, IK_F10, IK_NumLock, IK_ScrollLock, IK_NumPad7, IK_NumPad8, IK_NumPad9, IK_GreyMinus, IK_NumPad4, IK_NumPad5, IK_NumPad6, IK_GreyPlus, IK_NumPad1,
	IK_NumPad2, IK_NumPad3, IK_NumPad0, IK_NumPadPeriod, 0, 0, 0, IK_F11, IK_F12 };

static int GreyKey(uint32_t code)
{
	switch (code)
	{
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_UP: return IK_Up;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN: return IK_Down;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT: return IK_Left;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT: return IK_Right;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_HOME: return IK_Home;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_END: return IK_End;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_PGUP: return IK_PageUp;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_PGDN: return IK_PageDown;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_INSERT: return IK_Insert;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_DEL: return IK_Delete;
	case BSP_INPUT_SCANCODE_ESCAPED_RCTRL: return IK_Ctrl;
	case BSP_INPUT_SCANCODE_ESCAPED_RALT: return IK_Alt;
	case BSP_INPUT_SCANCODE_ESCAPED_KPENTER: return IK_Enter;
	case BSP_INPUT_SCANCODE_ESCAPED_GREY_KPSLASH: return IK_GreySlash;
	default: return 0;
	}
}

static int FnKey(int key)
{
	if (key >= IK_F1 && key <= IK_F6) return key + (IK_F7 - IK_F1);
	switch (key)
	{
	case IK_Up: return IK_PageUp;
	case IK_Down: return IK_PageDown;
	case IK_Left: return IK_Home;
	case IK_Right: return IK_End;
	case IK_Backspace: return IK_Delete;
	default: return key;
	}
}

static QueueHandle_t BspQueue, GameQueue;
static std::atomic<bool> EventsLost;
static bool FnHeld, UsbSpace;
static uint8_t Spaces;  // The badge's three space bars, one bit each
static uint8_t Sent[256]; // The key each held key was sent as, by scancode, with the grey keys from 128

static void DrainTask(void*)
{
	bsp_input_event_t event;
	for (;;)
	{
		if (xQueueReceive(BspQueue, &event, portMAX_DELAY) != pdTRUE || event.type == INPUT_EVENT_TYPE_NONE) continue;
		if (event.type == INPUT_EVENT_TYPE_ACTION)
		{
			// Here and not on the engine's task: it must also work while a map loads or the engine hangs
			if (event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && event.args_action.state) ue_leave("the power button");
			continue;
		}
		if (xQueueSend(GameQueue, &event, 0) != pdTRUE) EventsLost = true;
	}
}

static void ReleaseAll()
{
	for (uint8_t& key : Sent)
		if (key) { BadgeInput::Key(key, false); key = 0; }
	if (Spaces || UsbSpace) BadgeInput::Key(IK_Space, false);
	Spaces = 0;
	UsbSpace = FnHeld = false;
}

static void Scancode(uint32_t raw)
{
	const bool down = !(raw & BSP_INPUT_SCANCODE_RELEASE_MODIFIER);
	const uint32_t code = raw & ~(uint32_t)BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
	if (code == BSP_INPUT_SCANCODE_FN) { FnHeld = down; return; }
	if (code == BSP_INPUT_SCANCODE_SPACE)
	{
		// The badge's space bars come as navigation events first; a USB keyboard sends only the scancode
		if (down ? Spaces || UsbSpace : !UsbSpace) return;
		UsbSpace = down;
		BadgeInput::Key(IK_Space, down);
		return;
	}
	const bool grey = code >= 0xe000 && code <= 0xe0ff;
	int key = grey ? GreyKey(code) : code < sizeof(Set1Keys) ? Set1Keys[code] : 0;
	if (!key) return;
	uint8_t& sent = Sent[(grey ? 128 : 0) + (code & 127)];
	if (down && !sent)
	{
		sent = FnHeld ? FnKey(key) : key;
		BadgeInput::Key(sent, true);
		if (sent == IK_Backspace) BadgeInput::Type(8);
	}
	else if (!down && sent)
	{
		BadgeInput::Key(sent, false);
		sent = 0;
	}
}

static void Navigation(const bsp_input_event_args_navigation_t& nav)
{
	const int bit = nav.key == BSP_INPUT_NAVIGATION_KEY_SPACE_L ? 1 : nav.key == BSP_INPUT_NAVIGATION_KEY_SPACE_M ? 2 : nav.key == BSP_INPUT_NAVIGATION_KEY_SPACE_R ? 4 : 0;
	if (!bit) return; // The other keys also arrive as scancodes
	const bool before = Spaces || UsbSpace;
	Spaces = nav.state ? Spaces | bit : Spaces & ~bit;
	const bool now = Spaces || UsbSpace;
	if (now != before) BadgeInput::Key(IK_Space, now);
}

static void Mouse()
{
	static const uint8_t buttons[3] = { IK_LeftMouse, IK_RightMouse, IK_MiddleMouse };
	static bool known;
	static int lastX, lastY, lastScroll;
	badge_hid_state_t state;
	badge_hid_take_state(&state, true, false);
	if (!state.mouse_seen) return;
	if (known)
	{
		if (state.mouse_x != lastX || state.mouse_y != lastY) BadgeInput::Mouse(state.mouse_x - lastX, state.mouse_y - lastY);
		for (int s = state.mouse_scroll - lastScroll; s != 0; s += s > 0 ? -1 : 1)
		{
			BadgeInput::Key(s > 0 ? IK_MouseWheelUp : IK_MouseWheelDown, true);
			BadgeInput::Key(s > 0 ? IK_MouseWheelUp : IK_MouseWheelDown, false);
		}
	}
	known = true;
	lastX = state.mouse_x; lastY = state.mouse_y; lastScroll = state.mouse_scroll;
	for (int i = 0; i < 3; i++)
	{
		if (state.mouse_pressed & (1 << i)) BadgeInput::Key(buttons[i], true);
		if (state.mouse_released & (1 << i)) BadgeInput::Key(buttons[i], false);
	}
}

static void Poll()
{
	tpk_crashlog_progress();
	static unsigned events;
	if (EventsLost.exchange(false)) ReleaseAll();
	bsp_input_event_t event;
	while (xQueueReceive(GameQueue, &event, 0) == pdTRUE)
	{
		if (events++ == 0) tpk_sdlog_printf("UE first key event\n");
		if (event.type == INPUT_EVENT_TYPE_SCANCODE) Scancode(event.args_scancode.scancode);
		else if (event.type == INPUT_EVENT_TYPE_NAVIGATION) Navigation(event.args_navigation);
		else if (event.type == INPUT_EVENT_TYPE_KEYBOARD)
		{
			const bsp_input_event_args_keyboard_t& k = event.args_keyboard;
			const unsigned char c = (unsigned char)(k.utf8[0] && !k.utf8[1] ? k.utf8[0] : k.ascii);
			if (c >= 32 && c < 127) BadgeInput::Type((char)c);
		}
	}
	Mouse();
}

void ue_input_start(void)
{
	if (bsp_input_get_queue(&BspQueue) != ESP_OK || !BspQueue || !(GameQueue = xQueueCreate(128, sizeof(bsp_input_event_t))))
	{
		tpk_sdlog_printf("UE no input queue\n");
		return;
	}
	// The BSP's task that reads the keyboard has priority 0. The engine and the drawing leave it no time, and it reads
	// which keys are down, not what happened: a short press is over before it looks.
	const char name[] = "Tanmatsu coprocessor interrupt task";
	char shortName[configMAX_TASK_NAME_LEN];
	snprintf(shortName, sizeof(shortName), "%s", name);
	TaskHandle_t reader = xTaskGetHandle(shortName);
	if (reader) vTaskPrioritySet(reader, 7);
	tpk_sdlog_printf("UE keyboard task: %s\n", reader ? "found" : "NOT FOUND");
	xQueueReset(BspQueue); // The key that started the app in the launcher is not for the game
	xTaskCreatePinnedToCore(DrainTask, "ue-input", 3072, nullptr, 6, nullptr, 1);
	if (bsp_power_set_usb_host_boost_enabled(true) == ESP_OK && badge_hid_init(BspQueue) != ESP_OK)
	{
		tpk_sdlog_printf("UE no USB host\n");
		bsp_power_set_usb_host_boost_enabled(false);
	}
	BadgeInput::Poll = Poll;
}

void ue_input_stop(void)
{
	if (BadgeInput::Poll && badge_hid_deinit() == ESP_OK) bsp_power_set_usb_host_boost_enabled(false);
}
