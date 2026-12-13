// A sprite image as the game loads one (ImageSet::Load): ImageBuffer::Read dispatches on the file
// extension to the PNG / JPEG / AVIF decoder (FUZZ_IMAGE_EXT, set at compile time), then
// Mask::Create traces the collision outline of each frame, and the mask is queried the way the
// engine does for collisions.
#include "../../source/Angle.h"
#include "../../source/Point.h"
#include "../../source/image/ImageBuffer.h"
#include "../../source/image/ImageFileData.h"
#include "../../source/image/Mask.h"
#include "fuzz_common.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef FUZZ_IMAGE_EXT
#define FUZZ_IMAGE_EXT ".png"
#endif

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	fuzz::TempFile temp{fuzz::WriteTemp(data, size, FUZZ_IMAGE_EXT)};
	if(temp.path.empty())
		return 0;
	try {
		ImageFileData file(temp.path);
		ImageBuffer buffer;
		buffer.Clear(1);
		if(!buffer.Read(file, 0, true))
			return 0;
		buffer.Clear(1);
		int loaded = buffer.Read(file, 0);
		if(loaded <= 0)
			return 0;
		int frames = buffer.Frames();
		for(int i = 0; i < frames && i < 64; ++i)
		{
			Mask mask;
			mask.Create(buffer, i, "fuzz");
			if(!mask.IsLoaded())
				continue;
			Angle facing(37.);
			mask.Contains(Point(1., 2.), facing);
			mask.Collide(Point(-500., -3.), Point(1000., 7.), facing);
			mask.Range(Point(10., 10.), facing);
			mask.WithinRing(Point(), facing, 1., 50.);
			Mask scaled = mask * Point(.5, .5);
			scaled.Radius();
		}
	}
	catch(const std::runtime_error &) {
	}
	return 0;
}
