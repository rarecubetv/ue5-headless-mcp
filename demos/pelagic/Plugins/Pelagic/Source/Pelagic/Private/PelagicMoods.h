// The five parts of the show: a sky, a sun and a sea for each.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"

namespace Pelagic
{
	struct FMood
	{
		/** Where the sun is: around, and up */
		float Around, Up, SunSize;
		FLinearColor Sun, Zenith, Horizon, Deep, Shallow, Absorb;
		float Night, Neon, Swell, Rays;
	};
	inline const FMood Moods[] = {
		// First light
		{ 0.55f, 0.16f, 0.0016f, { 3.20f, 1.55f, 0.72f }, { 0.10f, 0.20f, 0.44f }, { 0.95f, 0.46f, 0.34f }, { 0.004f, 0.040f, 0.085f }, { 0.10f, 0.42f, 0.50f }, { 0.105f, 0.029f, 0.021f }, 0.f, 0.f, 0.75f, 1.2f },
		// High noon over a reef
		{ -0.70f, 0.98f, 0.0011f, { 2.55f, 2.35f, 2.00f }, { 0.035f, 0.17f, 0.52f }, { 0.36f, 0.62f, 0.86f }, { 0.002f, 0.060f, 0.150f }, { 0.075f, 0.52f, 0.72f }, { 0.095f, 0.019f, 0.012f }, 0.f, 0.f, 1.0f, 1.7f },
		// 1984
		{ 0.10f, 0.13f, 0.0105f, { 1.90f, 0.42f, 0.85f }, { 0.022f, 0.008f, 0.110f }, { 0.36f, 0.032f, 0.25f }, { 0.012f, 0.004f, 0.060f }, { 0.20f, 0.045f, 0.46f }, { 0.042f, 0.048f, 0.021f }, 0.30f, 1.f, 0.55f, 0.8f },
		// Down where the light gives out
		{ 1.30f, 0.60f, 0.0009f, { 0.52f, 0.82f, 1.20f }, { 0.004f, 0.010f, 0.030f }, { 0.012f, 0.034f, 0.066f }, { 0.0008f, 0.0060f, 0.0180f }, { 0.012f, 0.090f, 0.150f }, { 0.080f, 0.031f, 0.022f }, 0.85f, 0.f, 0.85f, 0.7f },
		// Moonrise
		{ -0.20f, 0.42f, 0.0030f, { 0.98f, 1.10f, 1.34f }, { 0.006f, 0.014f, 0.050f }, { 0.050f, 0.090f, 0.190f }, { 0.0015f, 0.0140f, 0.0400f }, { 0.030f, 0.190f, 0.290f }, { 0.085f, 0.027f, 0.018f }, 1.f, 0.f, 1.25f, 1.1f },
	};
	inline constexpr int32 MoodCount = UE_ARRAY_COUNT(Moods);
}
