#pragma once
#include <string>

// What a player does, from a file, for tests without hands. One thing on each line, in any order; the number is a frame:
//   <frame> down|up|tap <key>     a tap holds the key for 2 frames
//   <frame> mouse <dx> <dy>
//   <frame> type <text>
//   <frame> lift <number>         stands on that mover of the level and sets it off
//   <frame> shot <name>           saves the picture as <prefix><name>.ppm
//   <frame> exit -                through the first exit to a level the script has not been in
//   <frame> exec <command>        a console command, such as god
//   <frame> quit -
namespace BadgeScript
{
	extern void (*Log)(const char* line);
	bool Load(const char* file, const std::string& picturePrefix);
	void Run(int frame);
	void AfterFrame(); // When the picture is complete
	void ShowPlayer(); // Where the player is, to the log
}
