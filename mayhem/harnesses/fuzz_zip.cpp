// A zipped plugin (plugins/<name>.zip): ZipFile's minizip glue (top-level-directory detection,
// file name buffers, path translation), listing files and directories, reading each file, and
// parsing any text file in it with DataFile as the plugin loader would.
#include "../../source/DataFile.h"
#include "../../source/DataNode.h"
#include "../../source/ZipFile.h"
#include "fuzz_common.h"

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempFile temp{fuzz::WriteTemp(data, size, ".zip")};
	if(temp.path.empty())
		return 0;
	try {
		ZipFile zip(temp.path);
		std::filesystem::path root(temp.path);
		for(const auto &dir : zip.ListFiles(root, true, true))
			zip.Exists(dir);
		int count = 0;
		for(const auto &file : zip.ListFiles(root, true, false))
		{
			if(++count > 64)
				break;
			if(!zip.Exists(file))
				continue;
			std::string contents = zip.ReadFile(file);
			if(file.extension() == ".txt")
			{
				std::istringstream in(contents);
				DataFile parsed(in);
				for(const DataNode &node : parsed)
					node.Size();
			}
		}
	}
	catch(const std::runtime_error &) {
		// ZipFile throws runtime_error for archives minizip cannot open.
	}
	return 0;
}
