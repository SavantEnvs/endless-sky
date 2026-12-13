// Game data definitions, as the game loads every `data/*.txt` of its resources and of each plugin
// (`endless-sky -p` and normal start-up): UniverseObjects::Load walks <source>/data and hands each file
// to UniverseObjects::LoadFile, which dispatches the root nodes (ship, outfit, mission, system, planet,
// fleet, government, event, phrase, news, interface, test, gamerules, ...) to their loaders, then
// FinishLoading. CheckReferences then reports what the definitions name but never define.
//
// The input is the one file of a plugin-like source dir. Every input gets a fresh UniverseObjects
// (installed with GameData::SetUniverse, as main() does) and a fresh PlayerInfo and ConditionsStore, so
// no definition survives into the next input.
//
// State kept on purpose: the TaskQueue (a worker-thread pool; every task finishes before the input
// returns) and SpriteSet's process-wide name -> Sprite map. Definitions that name a sprite add an
// empty, never-uploaded Sprite for that name; nothing in loading reads a sprite's contents, so an
// earlier input's names do not change a later input's result. That map only grows by the distinct
// sprite names the fuzzer invents.
#include "../../source/GameData.h"
#include "../../source/PlayerInfo.h"
#include "../../source/TaskQueue.h"
#include "../../source/UniverseObjects.h"
#include "../../source/ConditionsStore.h"
#include "fuzz_common.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
	std::unique_ptr<UniverseObjects> universe;
	TaskQueue *queue = nullptr;
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	queue = new TaskQueue;
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempDir dir{fuzz::MakeTempDir()};
	if(dir.path.empty())
		return 0;
	std::error_code ec;
	std::filesystem::create_directory(dir.path + "/data", ec);
	if(ec)
		return 0;
	// UniverseObjects::LoadFile only reads files ending in ".txt".
	fuzz::TempFile file{dir.path + "/data/fuzz.txt"};
	{
		FILE *f = fopen(file.path.c_str(), "wb");
		if(!f)
			return 0;
		size_t written = fwrite(data, 1, size, f);
		fclose(f);
		if(written != size)
			return 0;
	}

	auto fresh = std::make_unique<UniverseObjects>();
	GameData::SetUniverse(*fresh);
	universe = std::move(fresh);

	try {
		PlayerInfo player;
		ConditionsStore conditions;
		std::vector<std::filesystem::path> sources = {dir.path};
		universe->Load(*queue, sources, player, &conditions).wait();
		queue->ProcessSyncTasks();
		universe->CheckReferences();
	}
	catch(const std::runtime_error &) {
		// main() catches runtime_error around the game; anything else is a real crash.
	}
	return 0;
}
