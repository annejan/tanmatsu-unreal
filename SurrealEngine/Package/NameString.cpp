
#include "Precomp.h"
#include "NameString.h"

#ifndef SURREAL_BADGE
Array<std::string> NameString::Names;
std::unordered_map<std::string, int> NameString::CompareStringToIndex;
std::unordered_map<std::string, std::pair<int, int>> NameString::SpellStringToIndex;
#else
std::deque<std::string> NameString::Names;

// Each spelling is stored once. One open-addressing table, hashed without case: all spellings
// of a name are in one probe run, and the first of them is the compare index.
static std::vector<int> Table;         // index into Names, or -1
static std::vector<int> CompareIndexOf; // for each name

static inline uint8_t Upper(uint8_t c) { return c >= 'a' && c <= 'z' ? c - 32 : c == 0x60 ? 0x60 : c; }

static uint32_t HashNoCase(std::string_view s)
{
	uint32_t h = 2166136261u;
	for (char c : s) h = (h ^ Upper((uint8_t)c)) * 16777619u;
	return h ^ (h >> 15);
}

static bool EqualNoCase(std::string_view a, std::string_view b)
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); i++)
		if (Upper((uint8_t)a[i]) != Upper((uint8_t)b[i])) return false;
	return true;
}

void NameString::GetIndex(std::string_view value)
{
	if (Names.empty())
	{
		Table.assign(1024, -1);
		Names.push_back("None");
		CompareIndexOf.push_back(0);
		Table[HashNoCase("None") & 1023] = 0;
	}

	CompareIndex = 0;
	SpelledIndex = 0;
	if (value.empty())
		return;

	if (Names.size() * 4 > Table.size() * 3)
	{
		std::vector<int> old(Table.size() * 2, -1);
		old.swap(Table);
		for (int i = 0; i < (int)Names.size(); i++)
		{
			size_t slot = HashNoCase(Names[i]) & (Table.size() - 1);
			while (Table[slot] >= 0) slot = (slot + 1) & (Table.size() - 1);
			Table[slot] = i;
		}
	}

	int compare = -1;
	size_t slot = HashNoCase(value) & (Table.size() - 1);
	for (; Table[slot] >= 0; slot = (slot + 1) & (Table.size() - 1))
	{
		int i = Table[slot];
		if (Names[i] == value)
		{
			CompareIndex = CompareIndexOf[i];
			SpelledIndex = i;
			return;
		}
		if (compare < 0 && EqualNoCase(Names[i], value))
			compare = CompareIndexOf[i];
	}

	SpelledIndex = (int)Names.size();
	CompareIndex = compare >= 0 ? compare : SpelledIndex;
	Names.push_back(std::string(value));
	CompareIndexOf.push_back(CompareIndex);
	Table[slot] = SpelledIndex;
}
#endif
