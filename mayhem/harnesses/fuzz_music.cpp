// A music track, as the game plays one from sounds/ or a plugin (Music.cpp): an Mp3Supplier (libmad) or
// FlacSupplier (libFLAC++) on Files::Open of the file, not looping. The supplier decodes on its own
// thread into a buffer of a few chunks; the harness drains every chunk until the decoder reports the
// end (MaxChunks() == 0), the same calls the mixer makes, then destroys the supplier, which joins the
// decoder thread. Nothing is kept between inputs.
//
// FlacSupplier's decoder thread can also end without marking the supplier done (libFLAC stops in an
// error state without reading to the end); the game then plays silence, it does not hang. So the drain
// loop also stops once the decoder thread itself has exited and no chunk is left. The harness finds that
// thread as the task id in /proc/self/task that the supplier's constructor added, and waits until that
// id is gone. It never compares thread counts: the previous input's decoder thread can still be listed
// for a moment after its join, and a count would then fall back to the baseline while the new thread
// had not yet entered Decode(), destroying the supplier under it ("pure virtual method called").
// A thread that has left /proc/self/task has returned from Decode(), and if the new thread finished
// before the second listing, it has returned from Decode() too. If /proc/self/task can't be read, the
// loop only stops on MaxChunks() == 0.
#include "../../source/Files.h"
#include "fuzz_common.h"

#if defined(FUZZ_MUSIC_FLAC)
#include "../../source/audio/supplier/FlacSupplier.h"
using Supplier = FlacSupplier;
#define FUZZ_MUSIC_EXT ".flac"
#else
#include "../../source/audio/supplier/Mp3Supplier.h"
using Supplier = Mp3Supplier;
#define FUZZ_MUSIC_EXT ".mp3"
#endif

#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <set>
#include <string>
#include <sys/stat.h>
#include <thread>

namespace {
	// The task ids of this process's threads. False if the directory could not be read to the end.
	bool TaskIds(std::set<std::string> &ids)
	{
		std::error_code ec;
		std::filesystem::directory_iterator it("/proc/self/task", ec);
		for( ; !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
			ids.insert(it->path().filename().string());
		return !ec;
	}

	// True only once every one of these threads has exited (its /proc/self/task entry is gone).
	bool AllExited(const std::set<std::string> &ids)
	{
		for(const std::string &id : ids)
		{
			struct stat st;
			if(!stat(("/proc/self/task/" + id).c_str(), &st) || errno != ENOENT)
				return false;
		}
		return true;
	}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempFile temp{fuzz::WriteTemp(data, size, FUZZ_MUSIC_EXT)};
	if(temp.path.empty())
		return 0;
	try {
		auto stream = Files::Open(temp.path);
		if(!stream)
			return 0;
		std::set<std::string> before;
		const bool listedBefore = TaskIds(before);
		Supplier supplier(stream, false);
		// The decoder thread: the task ids the constructor added (none if it already finished).
		std::set<std::string> after, decoder;
		const bool canWatch = listedBefore && TaskIds(after);
		for(const std::string &id : after)
			if(!before.count(id))
				decoder.insert(id);
		// Not looping, so the decoder stops at the end of the input: MaxChunks() then drops to 0 once
		// the buffered chunks are taken.
		size_t total = 0;
		while(supplier.MaxChunks())
		{
			if(supplier.AvailableChunks())
				total += supplier.NextDataChunk().size();
			else if(canWatch && AllExited(decoder) && !supplier.AvailableChunks())
				break;
			else
				std::this_thread::yield();
		}
		return total == static_cast<size_t>(-1);
	}
	catch(const std::runtime_error &) {
	}
	return 0;
}
