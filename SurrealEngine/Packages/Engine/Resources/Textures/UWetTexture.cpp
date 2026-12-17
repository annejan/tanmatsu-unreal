
#include "Precomp.h"
#include "UWetTexture.h"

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
			for (int y = 0; y < height; y++)
			{
				const WaterPixel* waterline = &WaterDepth[CurrentWaterDepth][y * width];
				const uint8_t* srcline = srcpixels + y * width;
				uint8_t* destline = pixels + y * width;
				for (int x = 0; x < width; x++)
				{
					// Use water as displacement

#ifdef SURREAL_BADGE
					float xgradient = (waterline[x + 1 < width ? x + 1 : 0].Pressure - waterline[x > 0 ? x - 1 : width - 1].Pressure) * 0.5f;
					int water = (int)(0.5f * xgradient * width);
#else
					int water = (int)(0.5f * waterline[x].XGradient * width);
#endif
					int srcx = clamp(x + water, 0, width - 1);
					destline[x] = srcline[srcx];
				}
			}
		}

		TextureModified = true;
	}
}
