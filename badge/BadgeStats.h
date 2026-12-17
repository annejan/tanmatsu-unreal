#pragma once
long long BadgeInstructions();
void BadgeHeap(const char* where);
bool BadgeFrame(long long tick, long long draw); // false: stop the game
bool BadgeKeepSettings(); // Write the settings at the end
void BadgeCamera(); // Test: looks around from the path nodes of the level (BADGE_TOUR=1)
bool BadgeFlybyDone(); // The player's camera has gone once round the level's own flight path (the intro, Unreal.unr)
