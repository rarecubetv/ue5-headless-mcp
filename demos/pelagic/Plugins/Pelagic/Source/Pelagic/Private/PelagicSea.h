// The sea, for the CPU: the same swell the shaders draw (Shaders/Pelagic.ush), so things float on what you see.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"

namespace Pelagic
{
	struct FWave { double Angle, Length, Height, Lean; };
	inline constexpr FWave Waves[] = {
		{ 0.17, 62.0, 0.62, 0.70 }, { -0.44, 41.0, 0.46, 0.70 }, { 0.84, 29.0, 0.34, 0.65 }, { -0.91, 19.0, 0.22, 0.60 },
		{ 1.40, 13.0, 0.15, 0.55 }, { -0.14, 8.7, 0.090, 0.5 }, { 0.58, 5.9, 0.055, 0.45 }, { -1.22, 3.7, 0.030, 0.4 }
	};

	inline double Ease(double Rate, double Dt) { return 1 - FMath::Exp(-Rate * Dt); }
	inline FVector Way(double Yaw, double Pitch) { return FVector(FMath::Cos(Yaw) * FMath::Cos(Pitch), FMath::Sin(Yaw) * FMath::Cos(Pitch), FMath::Sin(Pitch)); }
	inline double Wrap(double A) { return FMath::UnwindRadians(A); }

	/** Height of the sea over a point, in metres. Crests lean, so step back to the water that ended up here. */
	inline double SeaLevel(FVector2D P, double Time, double Swell)
	{
		FVector2D From = P;
		double Z = 0;
		for (int32 Pass = 0; Pass < 3; Pass++)
		{
			FVector2D Lean = FVector2D::ZeroVector;
			Z = 0;
			int32 I = 0;
			for (const FWave& W : Waves)
			{
				const FVector2D D(FMath::Cos(W.Angle), FMath::Sin(W.Angle));
				const double K = UE_DOUBLE_TWO_PI / W.Length, A = W.Height * Swell;
				const double At = K * (D | From) - FMath::Sqrt(9.81 * K) * Time + 1.7 * I++;
				Lean += D * (W.Lean * A * FMath::Cos(At));
				Z += A * FMath::Sin(At);
			}
			From = P - Lean;
		}
		return Z;
	}
}
