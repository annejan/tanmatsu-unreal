
#include "Precomp.h"
#include "SHA1Sum.h"
#include "TinySHA1/TinySHA1.hpp"

std::string SHA1Sum::of_file(const fs::path& filepath)
{
	// Check if the file exists
	if (File::try_open_existing(filepath.string()))
	{
		// Such file exists, let's try to take SHA1Sum of it
#ifdef SURREAL_BADGE
		// In pieces: the file can be larger than the badge's memory
		auto file = File::open_existing(filepath.string());
		Array<uint8_t> bytes;
		bytes.resize(16 * 1024);

		sha1::SHA1 s;
		for (int64_t left = file->size(); left > 0;)
		{
			size_t n = (size_t)std::min<int64_t>(left, (int64_t)bytes.size());
			file->read(bytes.data(), n);
			s.processBytes(bytes.data(), n);
			left -= n;
		}
#else
		auto bytes = File::read_all_bytes(filepath.string());

		sha1::SHA1 s;
		s.processBytes(bytes.data(), bytes.size());
#endif
		uint32_t digest[5];
		s.getDigest(digest);

		char temp[41];
		snprintf(temp, 41, "%08x%08x%08x%08x%08x", digest[0], digest[1], digest[2], digest[3], digest[4]);

		return std::string{temp};
	}

	return "";
}
