#pragma once

// Keys and mouse for the badge build. The platform sets Poll; the engine calls it once in each tick, and Poll hands over
// what happened with the functions here.
namespace BadgeInput
{
	extern void (*Poll)();
	void Key(int key, bool down); // EInputKey
	void Type(char c);
	void Mouse(int dx, int dy);
	bool MenuOpen(); // The arrow keys then move the pointer, and Enter clicks
	int KeyByName(const char* name); // As in User.ini, or -1
}
