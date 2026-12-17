#pragma once
#include <atomic>
#include "UTexture.h"
class UFractalTexture { public: void RunSteps(int, float) { } std::atomic<int> Updates{ 0 }; };
