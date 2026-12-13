// Endless Sky's text data format (game data, plugins, saves all use it): DataFile's tokenizer
// (indentation, quotes, backticks, comments, BOM), DataNode's number/bool/condition parsing, and a
// DataWriter round trip whose output is parsed again.
#include "DataFile.h"
#include "DataNode.h"
#include "DataWriter.h"

#include <cstdint>
#include <sstream>
#include <string>

namespace {
	size_t Walk(const DataNode &node, int depth)
	{
		size_t sum = 0;
		for(int i = 0; i < node.Size(); ++i)
		{
			const std::string &token = node.Token(i);
			sum += token.size();
			if(node.IsNumber(i))
				sum += node.Value(i) > 0.;
			if(node.IsBool(i))
				sum += node.BoolValue(i);
			sum += DataNode::IsConditionName(token);
		}
		if(depth < 64)
			for(const DataNode &child : node)
				sum += Walk(child, depth + 1);
		return sum;
	}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	std::istringstream in(std::string(reinterpret_cast<const char *>(data), size));
	DataFile file(in);

	DataWriter writer;
	size_t sum = 0;
	for(const DataNode &node : file)
	{
		sum += Walk(node, 0);
		writer.Write(node);
	}

	std::istringstream again(writer.SaveToString());
	DataFile reparsed(again);
	for(const DataNode &node : reparsed)
		sum += Walk(node, 0);
	return sum == static_cast<size_t>(-1);
}
