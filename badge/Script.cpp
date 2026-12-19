#include "Precomp.h"
#include "Script.h"
#include "Engine.h"
#include "GameWindow.h"
#include "Input.h"
#include "SoftRenderDevice.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Info/UPlayerReplicationInfo.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Actors/NavigationPoint/UTeleporter.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/UViewport.h"
#include "VM/ScriptCall.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

void (*BadgeScript::Log)(const char* line);

struct Step { int Frame; std::string What, Key; int X, Y; };
static std::vector<Step> Steps;
static size_t Next;
static std::string Prefix, Shot;

template<typename... Args> static void Print(const char* format, Args... args)
{
	char line[240];
	snprintf(line, sizeof(line), format, args...);
	if (BadgeScript::Log) BadgeScript::Log(line);
}

bool BadgeScript::Load(const char* file, const std::string& picturePrefix)
{
	Prefix = picturePrefix;
	FILE* f = fopen(file, "r");
	if (!f) return false;
	char line[200], what[16], key[64], more[64];
	int frame;
	while (fgets(line, sizeof(line), f))
	{
		more[0] = 0;
		int rest = 0;
		if (sscanf(line, "%d %15s %n%63s %63s", &frame, what, &rest, key, more) < 3) continue;
		if (!strcmp(what, "exec")) { line[strcspn(line, "\r\n")] = 0; Steps.push_back({ frame, what, line + rest, 0, 0 }); continue; }
		if (!strcmp(what, "tap")) { Steps.push_back({ frame, "down", key, 0, 0 }); Steps.push_back({ frame + 2, "up", key, 0, 0 }); }
		else Steps.push_back({ frame, what, key, atoi(key), atoi(more) });
	}
	fclose(f);
	std::stable_sort(Steps.begin(), Steps.end(), [](const Step& a, const Step& b) { return a.Frame < b.Frame; });
	return true;
}

void BadgeScript::ShowPlayer()
{
	UPlayerPawn* p = engine->viewport ? engine->viewport->Actor() : nullptr;
	if (!p) return;
	Print("PLAYER %s map %s at %.0f %.0f %.0f yaw %d health %d weapon %s menu %d", p->Class->Name.ToString().c_str(), engine->LevelInfo->URL.Map.c_str(),
		p->Location().x, p->Location().y, p->Location().z, p->Rotation().Yaw, p->Health(), p->Weapon() ? p->Weapon()->Class->Name.ToString().c_str() : "-", (int)p->bShowMenu());
}

static void Lift(int number)
{
	std::vector<UMover*> movers;
	for (UActor* a : engine->Level->Actors) if (UMover* m = UObject::TryCast<UMover>(a)) movers.push_back(m);
	UPlayerPawn* player = engine->viewport->Actor();
	if ((size_t)number >= movers.size() || !player) { Print("LIFT %d: there are %d", number, (int)movers.size()); return; }
	UMover* m = movers[number];
	bool moved = player->SetLocation(m->Location() + vec3(0.0f, 0.0f, 60.0f));
	Print("LIFT %d of %d %s at %.0f %.0f %.0f moved %d", number, (int)movers.size(), m->Name.ToString().c_str(), m->Location().x, m->Location().y, m->Location().z, (int)moved);
	CallEvent(m, "Trigger", { ExpressionValue::ObjectValue(player), ExpressionValue::ObjectValue(player) });
}

// Ends a match, with the player as the winner: what comes after it (a ladder's next step) takes too long to play for
static void Win()
{
	UPlayerPawn* player = engine->viewport->Actor();
	if (!player || !player->PlayerReplicationInfo()) return;
	player->PlayerReplicationInfo()->Score() = 100.0f;
	CallEvent(engine->GameInfo, "EndGame", { ExpressionValue::StringValue("fraglimit") });
	Print("WIN");
}

// Through the first exit to a level where the player has not been
static void Exit()
{
	static std::set<std::string> visited;
	auto plain = [](std::string map) {
		map = map.substr(map.find_last_of("/\\") + 1);
		map = map.substr(0, map.find_first_of(".#?"));
		for (char& c : map) c = (char)tolower(c);
		return map;
	};
	visited.insert(plain(engine->LevelInfo->URL.Map));
	UPlayerPawn* player = engine->viewport->Actor();
	for (UActor* a : engine->Level->Actors)
	{
		UTeleporter* t = UObject::TryCast<UTeleporter>(a);
		if (!t || !player) continue;
		const std::string url = t->URL();
		const size_t end = url.find_first_of("#/");
		if (end == std::string::npos || end == 0 || visited.count(plain(url.substr(0, end)))) continue;
		bool moved = player->SetLocation(t->Location());
		Print("EXIT %s (%s) to %s moved %d touch %d game %s", t->Name.ToString().c_str(), t->Class->Name.ToString().c_str(), url.c_str(), (int)moved,
			(int)t->IsEventEnabled(NameString("Touch")), engine->GameInfo ? engine->GameInfo->Class->Name.ToString().c_str() : "-");
		t->bEnabled() = true;
		CallEvent(t, "Touch", { ExpressionValue::ObjectValue(player) });
		return;
	}
	Print("EXIT none to a new level");
}

void BadgeScript::AfterFrame()
{
	if (Shot.empty()) return;
	static_cast<SoftRenderDevice*>(engine->window->GetRenderDevice())->SavePPM((Prefix + Shot + ".ppm").c_str());
	Shot.clear();
}

void BadgeScript::Run(int frame)
{
	for (; Next < Steps.size() && Steps[Next].Frame <= frame; Next++)
	{
		const Step& s = Steps[Next];
		if (s.What == "lift") Lift(s.X);
		else if (s.What == "exit") Exit();
		else if (s.What == "exec")
		{
			uint32_t bits = 0;
			BitfieldBool result; result.Ptr = &bits; result.Mask = 1;
			engine->ConsoleCommand(engine->viewport->Actor(), s.Key, result);
			Print("EXEC %s found %d", s.Key.c_str(), (int)(bits != 0));
		}
		else if (s.What == "shot") Shot = s.Key;
		else if (s.What == "quit") engine->quit = true;
		else if (s.What == "win") Win();
		else if (s.What == "mouse") BadgeInput::Mouse(s.X, s.Y);
		else if (s.What == "type") for (char c : s.Key) BadgeInput::Type(c);
		else if (const int key = BadgeInput::KeyByName(s.Key.c_str()); key < 0) Print("KEYS: no key %s", s.Key.c_str());
		else BadgeInput::Key(key, s.What == "down");
	}
}
