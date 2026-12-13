// A sound effect as the game loads one from sounds/ or a plugin: Sound::Load's RIFF/WAV header and
// chunk parser, then the WavSupplier that hands the decoded samples to the mixer.
#include "../../source/audio/Sound.h"
#include "../../source/audio/supplier/WavSupplier.h"
#include "fuzz_common.h"

#include <cstdint>
#include <stdexcept>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempFile temp{fuzz::WriteTemp(data, size, ".wav")};
	if(temp.path.empty())
		return 0;
	try {
		Sound sound;
		if(!sound.Load(temp.path, "fuzz"))
			return 0;
		WavSupplier supplier(sound, false, false);
		size_t total = 0;
		for(int i = 0; i < 4 && supplier.AvailableChunks(); ++i)
			total += supplier.NextDataChunk().size();
		return total == static_cast<size_t>(-1);
	}
	catch(const std::runtime_error &) {
	}
	return 0;
}
