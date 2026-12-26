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

	/** The sea bed under a point: PlFloor in Shaders/Pelagic.ush, read from the same noise */
	inline double FloorLevel(FVector2D P, const TArray<uint8>& Soft)
	{
		auto At = [&Soft](double U, double V)
		{
			const double X = U * 256 - 0.5, Y = V * 256 - 0.5, Fx = X - FMath::FloorToDouble(X), Fy = Y - FMath::FloorToDouble(Y);
			const int64 Ix = FMath::FloorToInt64(X), Iy = FMath::FloorToInt64(Y);
			auto S = [&](int64 Dx, int64 Dy) { return Soft[((Iy + Dy) & 255) * 256 + ((Ix + Dx) & 255)] / 255.0; };
			return FMath::Lerp(FMath::Lerp(S(0, 0), S(1, 0), Fx), FMath::Lerp(S(0, 1), S(1, 1), Fx), Fy);
		};
		if (Soft.Num() != 65536) return -27;
		const double Big = At(P.X * 0.0021, P.Y * 0.0021), Mid = At(P.X * 0.0105 + 0.3, P.Y * 0.0105 + 0.3);
		const double Ridge = 1 - FMath::Abs(At(P.X * 0.0043 + 0.61, P.Y * 0.0043 + 0.61) * 2 - 1);
		return -27 + (Big - 0.5) * 15 + (Mid - 0.5) * 4 + FMath::Pow(FMath::Clamp(Ridge, 0.0, 1.0), 7.0) * 7;
	}
}
