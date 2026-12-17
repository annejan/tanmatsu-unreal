
#include "Precomp.h"
#include "UWetTexture.h"
#ifdef SURREAL_BADGE
#include "../../../../../badge/SimdWater.h"
#endif

void UWetTexture::UpdateFrame()
{
	if (!TextureModified)
	{
		UpdateWater();

		UnrealMipmap& mipmap = UsedMipmaps.front();

		UTexture* tex = SourceTexture();
		if (tex && !tex->UsedMipmaps.empty() && tex->UsedMipmaps.front().Width == mipmap.Width && tex->UsedMipmaps.front().Height == mipmap.Height)
		{
			int width = mipmap.Width;
			int height = mipmap.Height;
			uint8_t* pixels = (uint8_t*)mipmap.Data.data();
			const uint8_t* srcpixels = (const uint8_t*)tex->UsedMipmaps.front().Pixels();
#ifdef SURREAL_BADGE
			for (int y = 0; y < height; y++)
			{
				const int16_t* line = &Pressure[(size_t)y * width];
				const uint8_t* srcline = srcpixels + y * width;
				uint8_t* destline = pixels + y * width;
				for (int x = 0; x < width; x++)
				{
					// Half the slope in widths, as below. Towards 0, as an int from a float.
					const int slope = (line[x + 1 < width ? x + 1 : 0] - line[x > 0 ? x - 1 : width - 1]) * width;
					destline[x] = srcline[clamp(x + slope / (4 * SimdWater::One), 0, width - 1)];
				}
			}
#else
			for (int y = 0; y < height; y++)
			{
				const WaterPixel* waterline = &WaterDepth[CurrentWaterDepth][y * width];
				const uint8_t* srcline = srcpixels + y * width;
				uint8_t* destline = pixels + y * width;
				for (int x = 0; x < width; x++)
				{
					// Use water as displacement

					int water = (int)(0.5f * waterline[x].XGradient * width);
					int srcx = clamp(x + water, 0, width - 1);
					destline[x] = srcline[srcx];
				}
			}
#endif
		}

		TextureModified = true;
	}
}
