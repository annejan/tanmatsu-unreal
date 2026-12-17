
#include "Precomp.h"
#include "UFractalTexture.h"
#ifdef SURREAL_BADGE
#include "Engine.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Render/RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#endif

void UFractalTexture::Load(ObjectStream* stream)
{
	UTexture::Load(stream);

	UsedFormat = TextureFormat::P8;
	UsedMipmaps.resize(1);

	int width = GetInt("UClamp");
	int height = GetInt("VClamp");

	UnrealMipmap& mipmap = UsedMipmaps.front();
	mipmap.Width = width;
	mipmap.Height = height;
	mipmap.Data.resize((size_t)mipmap.Width * mipmap.Height);
	uint8_t* pixels = (uint8_t*)mipmap.Data.data();
	memset(pixels, 0, (size_t)width * height);
}

void UFractalTexture::Save(PackageStreamWriter* stream)
{
	UTexture::Save(stream);
}

#ifdef SURREAL_BADGE
void UFractalTexture::Update(float elapsed)
{
	// Fire has to burn for a while before it is seen
	int steps = Primed ? 0 : PrimeCount();
	PrimeCurrent() = PrimeCount();
	Primed = true;

	const float step = 1.0f / (MaxFrameRate() > 0.0f ? MaxFrameRate() : 25.0f);
	Accumulator() += elapsed;
	if (Accumulator() > step) // At most one step a frame, as in UTexture
	{
		steps++;
		Accumulator() = std::min(Accumulator() - step, step);
	}
	if (steps)
		engine->render->Device->UpdateTexture(this, steps, engine->LevelInfo->TimeSeconds());
}

void UFractalTexture::RunSteps(int steps, float time)
{
	StepTime = time;
	for (int i = 0; i < steps; i++)
	{
		TextureModified = false;
		UpdateFrame();
	}
	Updates--;
}
#endif
