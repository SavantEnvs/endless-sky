// A saved game, as the game loads one from saves/ (`endless-sky -p` loads the most recent save the same
// way): PlayerInfo::Load (pilot, date, system/planet, reputations, ships with their Ship::Load and
// FinishLoading, cargo, planetary storage, missions, conditions, events, accounts, ...), then SavedGame,
// which the "Load Game" panel uses to show the save.
//
// Files::Init runs once, on a scratch resources dir (the credits.txt, data/, images/ and sounds/ it
// requires) and a scratch config dir. data/ holds one small file with the two definitions start-up
// relies on: the "Default" gamerules preset and the "Escort" government (GameData::FinishLoading points
// at both). Every input gets a fresh UniverseObjects, installed with GameData::SetUniverse and loaded
// from that data/ with UniverseObjects::Load, then GameData::FinishLoading, as at start-up. The load
// matters: PlayerInfo::Load reverts the universe to the state FinishLoading snapshotted. Each input
// also gets a fresh PilotProfile and PlayerInfo, so names the save defines or refers to do not survive
// into the next input. Every planet and system a save names is an undefined placeholder here, which
// is also how a save meets a planet that belongs to no system.
//
// State kept on purpose: SpriteSet's process-wide name -> Sprite map. Ships in a save name their
// sprites; each new name adds an empty, never-uploaded Sprite, and nothing in loading reads a sprite's
// contents, so an earlier input's names do not change a later input's result.
#include "../../source/Files.h"
#include "../../source/GameData.h"
#include "../../source/PilotProfile.h"
#include "../../source/PlayerInfo.h"
#include "../../source/SavedGame.h"
#include "../../source/TaskQueue.h"
#include "../../source/ConditionsStore.h"
#include "../../source/UniverseObjects.h"
#include "fuzz_common.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
	std::unique_ptr<UniverseObjects> universe;
	std::string root;
	TaskQueue *queue = nullptr;
	std::vector<std::filesystem::path> sources;

	const char BASE_DATA[] =
		"\"gamerules preset\" \"Default\"\n"
		"\tdescription \"Fuzzing base.\"\n"
		"government \"Escort\"\n"
		"\t\"display name\" \"Escort\"\n";
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
	root = fuzz::MakeTempDir();
	if(root.empty())
		abort();
	// Files::Init requires credits.txt and the data/, images/ and sounds/ dirs in the resources dir.
	std::filesystem::create_directories(root + "/resources/data");
	std::filesystem::create_directories(root + "/resources/images");
	std::filesystem::create_directories(root + "/resources/sounds");
	std::filesystem::create_directories(root + "/config");
	FILE *credits = fopen((root + "/resources/credits.txt").c_str(), "wb");
	if(!credits)
		abort();
	fclose(credits);
	FILE *base = fopen((root + "/resources/data/base.txt").c_str(), "wb");
	if(!base || fputs(BASE_DATA, base) < 0)
		abort();
	fclose(base);
	queue = new TaskQueue;
	sources = {root + "/resources"};
	std::string resources = root + "/resources";
	std::string config = root + "/config";
	const char *argv[] = {"endless-sky", "-r", resources.c_str(), "-c", config.c_str(), nullptr};
	Files::Init(argv);
	return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempFile temp{fuzz::WriteTemp(data, size, ".txt")};
	if(temp.path.empty())
		return 0;

	auto fresh = std::make_unique<UniverseObjects>();
	GameData::SetUniverse(*fresh);
	universe = std::move(fresh);

	try {
		{
			PlayerInfo nobody;
			ConditionsStore globalConditions;
			universe->Load(*queue, sources, nobody, &globalConditions).wait();
			queue->ProcessSyncTasks();
		}
		GameData::FinishLoading();

		// The pilot file (config/pilots/fuzz.txt) does not exist, as for a save with no pilot profile.
		auto pilot = std::make_shared<PilotProfile>();
		pilot->SetIdentifier("fuzz");
		PlayerInfo player;
		player.Load(temp.path, pilot);
		player.IsLoaded();

		SavedGame saved;
		saved.Load(temp.path);
	}
	catch(const std::runtime_error &) {
		// main() catches runtime_error around the game; anything else is a real crash.
	}
	return 0;
}
