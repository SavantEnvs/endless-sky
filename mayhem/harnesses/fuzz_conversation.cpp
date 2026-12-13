// A mission conversation, as the game's `--talk` mode reads one from stdin (main.cpp
// LoadConversation): DataFile, Conversation::Load (labels, choices, branches, ConditionSet /
// ConditionAssignments expressions, GameAction), Validate, Instantiate with text substitutions,
// then a walk over every node the way the conversation panel reads it.
#include "ConditionsStore.h"
#include "Conversation.h"
#include "DataFile.h"
#include "DataNode.h"
#include "GameData.h"
#include "UniverseObjects.h"

#include <cstdint>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
	// main() keeps the game data in one universe for the process. Here every input gets a fresh one:
	// Conversation::Load passes `action` nodes to GameAction::Load, which looks outfits, events,
	// systems, planets and messages up by name and inserts a placeholder for each new name. Kept
	// across inputs, those would pile up and later inputs would see earlier inputs' names.
	std::unique_ptr<UniverseObjects> universe;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	// Install the new universe before destroying the previous one, so GameData never points at
	// a freed object.
	auto fresh = std::make_unique<UniverseObjects>();
	GameData::SetUniverse(*fresh);
	universe = std::move(fresh);

	std::istringstream in(std::string(reinterpret_cast<const char *>(data), size));
	try {
		DataFile file(in);
		ConditionsStore conditions;
		for(const DataNode &node : file)
		{
			if(node.Size() < 1 || node.Token(0) != "conversation")
				continue;
			Conversation conversation;
			conversation.Load(node, &conditions);
			conversation.Validate();
			std::map<std::string, std::string> subs = {
				{"<first>", "[First]"}, {"<last>", "[Last]"}, {"<ship>", "[Ship]"},
				{"<planet>", "[Planet]"}, {"<system>", "[Star]"}, {"<date>", "[Day Mon Year]"},
				{"<cargo>", "[N tons of Commodity]"}, {"<tons>", "[N tons]"},
			};
			Conversation instance = conversation.Instantiate(subs, 1, 1);
			instance.IsValidIntro();
			for(int i = 0; instance.NodeIsValid(i) && i < 10000; ++i)
			{
				if(instance.IsBranch(i) || instance.IsAction(i))
				{
					instance.StepToNextNode(i);
					continue;
				}
				int choices = instance.Choices(i);
				for(int e = 0; e < choices && instance.ElementIsValid(i, e); ++e)
				{
					instance.Text(i, e);
					instance.ShouldDisplayNode(i, e);
					instance.NextNodeForChoice(i, e);
				}
			}
		}
	}
	catch(const std::runtime_error &) {
		// main() catches runtime_error around the game; anything else is a real crash.
	}
	return 0;
}
