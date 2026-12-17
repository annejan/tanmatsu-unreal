// Headless platform: window, audio, video and settings for the badge build.
#include "Precomp.h"
#include "GameWindow.h"
#include "LauncherSettings.h"
#include "SoftRenderDevice.h"
#include "Audio/AudioDevice.h"
#include "Audio/AudioSource.h"
#include "Video/VideoPlayer.h"
#include "Packages/Engine/Resources/USound.h"
#include "Packages/Engine/Actors/Keypoint/UInterpolationPoint.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/UViewport.h"
#include "BadgeStats.h"
#include "Engine.h"


GameWindow::GameWindow(GameWindowHost* host, RenderAPI api) : Widget(nullptr, WidgetType::Window, api), windowHost(host) { device = RenderDevice::Create(this, api); }
std::unique_ptr<GameWindow> GameWindow::Create(GameWindowHost* host) { return std::make_unique<GameWindow>(host, RenderAPI::Unspecified); }
void GameWindow::ProcessEvents() { }
void GameWindow::RunLoop() { }
void GameWindow::ExitLoop() { }
bool GameWindow::GetKeyState(EInputKey) { return false; }
RenderDevice* GameWindow::GetRenderDevice() { return device.get(); }
int GameWindow::GetPixelWidth() { return PixelWidth; }
int GameWindow::GetPixelHeight() { return PixelHeight; }
void GameWindow::ToggleWindowFullscreen(Size) { }
std::string GameWindow::GetAvailableResolutions() const { return "400x240"; }
void GameWindow::SetResolution(const std::string&) { }
void GameWindow::OnPaint(Canvas*) { }
bool GameWindow::OnMouseDown(const Point&, InputKey) { return false; }
bool GameWindow::OnMouseDoubleclick(const Point&, InputKey) { return false; }
bool GameWindow::OnMouseUp(const Point&, InputKey) { return false; }
bool GameWindow::OnMouseWheel(const Point&, InputKey) { return false; }
void GameWindow::OnMouseMove(const Point&) { }
void GameWindow::OnRawMouseMove(int, int) { }
void GameWindow::OnKeyChar(std::string) { }
void GameWindow::OnKeyDown(InputKey) { }
void GameWindow::OnKeyUp(InputKey) { }
void GameWindow::OnGeometryChanged() { }
void GameWindow::OnClose() { }
void GameWindow::OnSetFocus() { }
void GameWindow::OnLostFocus() { }

LauncherSettings& LauncherSettings::Get() { static LauncherSettings s; return s; }
LauncherSettings::LauncherSettings() { }
void LauncherSettings::Save() { }

std::unique_ptr<VideoPlayer> VideoPlayer::Create(const std::string&) { return {}; }

// Counts down the length of each sound, so that scripts see channels end.
class SilentAudioDevice : public AudioDevice
{
public:
	SilentAudioDevice(int voices) : Busy(voices, false) { }
	void AddSound(USound*) override { }
	void RemoveSound(USound*) override { }
	bool IsPlaying(int) override { return false; }
	int GetTotalChannels() override { return (int)Busy.size(); }
	void PlaySound(int, USound*, vec3&, float, float, float) override { }
	void PlayMusic(std::unique_ptr<AudioSource>) override { }
	void UpdateSound(int, vec3&, float, float, float) override { }
	void StopSound(int) override { }
	void SetMusicVolume(float) override { }
	void Update() override { }
	std::vector<bool> Busy;
};
std::unique_ptr<AudioDevice> AudioDevice::Create(int, int voices, int, int) { return std::make_unique<SilentAudioDevice>(voices); }

// RIFF header only: rate, channels and length. The badge mixer reads samples itself.
class WavHeaderSource : public AudioSource
{
public:
	WavHeaderSource(const Array<uint8_t>& d)
	{
		auto u32 = [&](size_t p) { uint32_t v = 0; if (p + 4 <= d.size()) memcpy(&v, d.data() + p, 4); return v; };
		int bits = 8;
		for (size_t p = 12; p + 8 <= d.size();)
		{
			uint32_t id = u32(p), len = u32(p + 4);
			if (id == 0x20746d66) { channels = u32(p + 8) >> 16; rate = u32(p + 12); bits = u32(p + 20) >> 16; }
			if (id == 0x61746164) samples = len / std::max(1, bits / 8);
			p += 8 + (size_t)len + (len & 1);
		}
	}
	int GetFrequency() override { return rate; }
	int GetChannels() override { return channels; }
	int GetSamples() override { return samples; }
	void SeekToSample(uint64_t) override { }
	size_t ReadSamples(float*, size_t) override { return 0; }
	int rate = 22050, channels = 1, samples = 0;
};
std::unique_ptr<AudioSource> AudioSource::CreateWav(Array<uint8_t> d) { return std::make_unique<WavHeaderSource>(d); }
std::unique_ptr<AudioSource> AudioSource::CreateMp3(Array<uint8_t>) { return {}; }
std::unique_ptr<AudioSource> AudioSource::CreateFlac(Array<uint8_t>) { return {}; }
std::unique_ptr<AudioSource> AudioSource::CreateOgg(Array<uint8_t>, bool) { return {}; }
std::unique_ptr<AudioSource> AudioSource::CreateMod(Array<uint8_t>, bool, int) { return {}; }
std::unique_ptr<AudioSource> AudioSource::CreateResampler(int, std::unique_ptr<AudioSource> s) { return s; }
std::unique_ptr<AudioSource> AudioSource::TryCreateFromFile(const std::string&, bool) { return {}; }

bool BadgeFlybyDone()
{
	static int last = -1;
	UActor* player = engine->viewport ? engine->viewport->Actor() : nullptr;
	UInterpolationPoint* point = player && player->bInterpolating() ? UObject::TryCast<UInterpolationPoint>(player->Target()) : nullptr;
	if (!point) return false;
	const int before = last;
	last = point->Position();
	return last < before; // Back at the start
}
