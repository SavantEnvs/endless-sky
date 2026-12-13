// Shared helpers for the Endless Sky harnesses.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>

namespace fuzz {
	// Write the input to a fresh scratch file under $TMPDIR (default /tmp) whose name ends in `suffix`,
	// because the game's loaders dispatch on the file extension. Returns "" on failure.
	inline std::string WriteTemp(const uint8_t *data, size_t size, const std::string &suffix)
	{
		const char *dir = getenv("TMPDIR");
		std::string path = std::string(dir && *dir ? dir : "/tmp") + "/esfuzzXXXXXX" + suffix;
		int fd = mkstemps(path.data(), static_cast<int>(suffix.size()));
		if(fd < 0)
			return {};
		size_t done = 0;
		while(done < size)
		{
			ssize_t n = write(fd, data + done, size - done);
			if(n <= 0)
				break;
			done += static_cast<size_t>(n);
		}
		close(fd);
		if(done != size)
		{
			unlink(path.c_str());
			return {};
		}
		return path;
	}

	// A fresh scratch directory under $TMPDIR (default /tmp). Returns "" on failure.
	inline std::string MakeTempDir()
	{
		const char *dir = getenv("TMPDIR");
		std::string path = std::string(dir && *dir ? dir : "/tmp") + "/esfuzzXXXXXX";
		return mkdtemp(path.data()) ? path : std::string();
	}

	// Removes a scratch directory and everything in it when the input is done.
	struct TempDir {
		std::string path;
		~TempDir() { std::error_code ec; if(!path.empty()) std::filesystem::remove_all(path, ec); }
	};

	// Removes the scratch file when the input is done.
	struct TempFile {
		std::string path;
		~TempFile() { if(!path.empty()) unlink(path.c_str()); }
	};
}
