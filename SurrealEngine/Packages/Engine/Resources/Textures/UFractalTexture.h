#pragma once

#include "UTexture.h"
#ifdef SURREAL_BADGE
#include <atomic>
#endif

class UFractalTexture : public UTexture
{
public:
	using UTexture::UTexture;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

#ifdef SURREAL_BADGE
	// The second core makes the pixels, in the order of the drawing, or the engine when it has to wait anyway
	void Update(float elapsed) override;
	void RunSteps(int steps, float time);
	bool TextureModified = false; // Of the second core, in place of the one in UTexture
	float StepTime = 0.0f;
	std::atomic<int> Updates{ 0 }; // Asked for and not done
#endif

	uint8_t& AuxPhase() { return Value<uint8_t>(PropOffsets_FractalTexture.AuxPhase); }
	uint8_t& DrawPhase() { return Value<uint8_t>(PropOffsets_FractalTexture.DrawPhase); }
	int& GlobalPhase() { return Value<int>(PropOffsets_FractalTexture.GlobalPhase); }
	int& LightOutput() { return Value<int>(PropOffsets_FractalTexture.LightOutput); }
	int& SoundOutput() { return Value<int>(PropOffsets_FractalTexture.SoundOutput); }
	int& UMask() { return Value<int>(PropOffsets_FractalTexture.UMask); }
	int& VMask() { return Value<int>(PropOffsets_FractalTexture.VMask); }
};
