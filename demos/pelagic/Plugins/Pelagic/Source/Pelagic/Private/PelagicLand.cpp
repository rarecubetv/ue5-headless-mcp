#include "PelagicLand.h"
#include "PelagicShapes.h"

namespace Pelagic
{
	static double Raw(double X, double Y)
	{
		auto L = [X, Y](double F, double Off) { return double(Lump(FVector3f(X * F + Off, Y * F - Off, Off * 0.37))) - 0.5; };
		double H = -25 + L(0.0062, 3.3) * 20 + L(0.019, 17.1) * 6;
		for (const FPlace& P : Places)
		{
			const double D = FMath::Sqrt(FMath::Square(X - P.X) + FMath::Square(Y - P.Y)) / P.Wide;
			H = FMath::Lerp(H, P.Depth + L(0.031, 9.7) * 5, FMath::SmoothStep(0.0, 1.0, 1.65 - D));
		}
		// The shelf ends, and the ocean starts
		const double Off = FMath::SmoothStep(510.0, 606.0, FMath::Sqrt(X * X + Y * Y) + L(0.011, 5.9) * 70);
		H = FMath::Lerp(H, -92 + L(0.009, 7.7) * 16, Off);
		return H + L(0.058, 41.3) * 1.7;
	}

	UTexture2D* FLand::Build(UObject* Outer)
	{
		Level.SetNumUninitialized(N * N);
		constexpr double Step = Wide / N;
		for (int32 Y = 0; Y < N; Y++) for (int32 X = 0; X < N; X++) Level[Y * N + X] = float(Raw((X + 0.5) * Step - Wide / 2, (Y + 0.5) * Step - Wide / 2));
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(N * N);
		const FPlace& Weed = Places[int32(EPlace::Kelp)];
		for (int32 Y = 0; Y < N; Y++) for (int32 X = 0; X < N; X++)
		{
			auto H = [&](int32 Dx, int32 Dy) { return Level[FMath::Clamp(Y + Dy, 0, N - 1) * N + FMath::Clamp(X + Dx, 0, N - 1)]; };
			const double Px = (X + 0.5) * Step - Wide / 2, Py = (Y + 0.5) * Step - Wide / 2;
			// Slope is kept beside height: worked out from the height it would jump at every texel, and every jump would be a crease
			const double Forest = FMath::Exp(-FMath::Square(FMath::Sqrt(FMath::Square(Px - Weed.X) + FMath::Square(Py - Weed.Y)) / 68));
			const double Patch = FMath::SmoothStep(0.60, 0.74, double(Lump(FVector3f(Px * 0.021 + 90, Py * 0.021, 4))));
			Pixels[Y * N + X] = FLinearColor((H(1, 0) - H(-1, 0)) / (2 * Step), (H(0, 1) - H(0, -1)) / (2 * Step), H(0, 0), FMath::Clamp(Forest * 1.3 + Patch * 0.34, 0.0, 1.0));
		}

		auto Spin = [this] { return FQuat(FVector::UpVector, Dice.FRand() * UE_DOUBLE_TWO_PI); };
		auto Round = [this](const FVector2D& Mid, double Out) { const double A = Dice.FRand() * UE_DOUBLE_TWO_PI, R = FMath::Sqrt(Dice.FRand()) * Out; return Mid + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R; };
		auto Of = [](EPlace P) { return FVector2D(Places[int32(P)].X, Places[int32(P)].Y); };

		Reef(Of(EPlace::Home), 50, 105, 1.0f);
		Reef(Of(EPlace::Gardens), 78, 250, 1.5f);
		Reef(Of(EPlace::Edge), 48, 70, 1.3f);
		// Heads of coral standing about on the sand between
		for (int32 I = 0; I < 84; I++) Reef(Round(FVector2D::ZeroVector, 520), 7, 6, 0.9f);

		// The arches: three in a line, each a little round from the last
		for (int32 I = 0; I < 4; I++)
		{
			const FVector2D P = Of(EPlace::Arches) + FVector2D(-30 + I * 21, FMath::Sin(I * 1.7) * 9);
			const double S = 9.5 + 2.2 * FMath::Sin(I * 2.3);
			const FQuat Q(FVector::UpVector, 0.35 * FMath::Sin(I * 1.3));
			Stand(EProp::Arch, P, FVector(S), Q, Dice.FRand(), 1.6);
			for (int32 K = 0; K <= 9; K++)
			{
				const double A = UE_DOUBLE_PI * K / 9;
				Block(FVector(P, At(P) - 1.6) + Q.RotateVector(FVector(0, FMath::Cos(A), FMath::Sin(A)) * S), S * 0.235);
			}
		}
		Reef(Of(EPlace::Arches), 40, 60, 1.2f);

		// The wreck, on her side in the sand, with her masts across the bottom
		{
			const FVector2D P = Of(EPlace::Wreck);
			const FQuat Q = FQuat(FVector::UpVector, 0.7) * FQuat(FVector::ForwardVector, 0.42) * FQuat(FVector::RightVector, -0.07);
			Stand(EProp::Hull, P, FVector(1.35), Q, 0.4f, -1.4);
			for (int32 K = -4; K <= 4; K++) Block(FVector(P, At(P) + 2.4) + Q.RotateVector(FVector(K * 3.9, 0, 0)), 3.5 - FMath::Abs(K) * 0.42);
			Stand(EProp::Mast, P + FVector2D(3, 6), FVector(1.3), FQuat(FVector::UpVector, 0.5) * FQuat(FVector::ForwardVector, 0.95), 0.4f, 0.4);
			Stand(EProp::Mast, P + FVector2D(-9, -5), FVector(1.05), FQuat(FVector::UpVector, 0.9) * FQuat(FVector::ForwardVector, 0.62), 0.4f, 0.4);
			Reef(P, 30, 46, 1.0f);
		}

		// Rocks among the weed
		for (int32 I = 0; I < 22; I++)
		{
			const FVector2D P = Round(Of(EPlace::Kelp), 58);
			const double S = 1.6 + Dice.FRand() * 3.4;
			Stand(EProp::Rock, P, FVector(S, S * 1.2, S * 0.9), Spin(), Dice.FRand(), S * 0.35);
			Block(FVector(P, At(P)), S * 0.86);
		}

		// The drowned steps: two rows of columns, some of them down
		{
			const FVector2D Mid = Of(EPlace::Steps);
			for (int32 I = 0; I < 18; I++)
			{
				const FVector2D P = Mid + FVector2D((I / 2 - 4) * 8.4, (I & 1 ? 7.2 : -7.2)).GetRotated(24);
				const bool bDown = Dice.FRand() < 0.28f;
				const double S = 1.45 + Dice.FRand() * 0.25, Tall = bDown ? 1 : 0.55 + 0.45 * Dice.FRand();
				const FQuat Q = bDown ? Spin() * FQuat(FVector::RightVector, UE_DOUBLE_HALF_PI * 0.96) : FQuat(FVector::ForwardVector, Dice.FRandRange(-0.05, 0.05)) * Spin();
				Stand(EProp::Column, P, FVector(S, S, S * (bDown ? 0.8 : Tall)), Q, Dice.FRand(), bDown ? -0.6 : 0.3);
				if (!bDown) for (int32 K = 0; K < 6; K++) Block(FVector(P, At(P) + (0.6 + K * 1.35) * S * Tall), 0.95 * S);
			}
			for (int32 I = 0; I < 5; I++) Stand(EProp::Rock, Mid + FVector2D(-46 - I * 3.0, 0).GetRotated(24), FVector(2.4, 13 - I * 1.4, 1.1), FQuat(FVector::UpVector, 24 * UE_DOUBLE_PI / 180), 0.2f, 0.5 - I * 0.7);
			Reef(Mid, 44, 40, 0.9f);
		}

		// The needles
		for (int32 I = 0; I < 13; I++)
		{
			const FVector2D P = Of(EPlace::Needles) + FVector2D(FMath::Cos(I * 2.4), FMath::Sin(I * 2.4)) * (9 + I * 4.1);
			const double W = 3.4 + Dice.FRand() * 2.6, T = 11 + Dice.FRand() * 11;
			Stand(EProp::Rock, P, FVector(W, W * 1.1, T), Spin(), Dice.FRand(), 0);
			for (double Z = 0; Z < T; Z += W * 0.5) Block(FVector(P, At(P) + Z), W * 1.06 * FMath::Sqrt(1 - FMath::Square(Z / T)) + 0.3);
		}
		Reef(Of(EPlace::Needles), 48, 46, 1.1f);

		// What is left of a whale
		{
			const FVector2D Mid = Of(EPlace::Whalefall);
			const double Yaw = 0.5;
			for (int32 I = 0; I < 13; I++)
			{
				const FVector2D P = Mid + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * ((I - 6) * 2.7);
				const double S = 5.4 * FMath::Sqrt(1 - FMath::Square((I - 5.5) / 8.4));
				for (int32 Side = 0; Side < 2; Side++) Stand(EProp::Rib, P, FVector(S), FQuat(FVector::UpVector, Yaw + Side * UE_DOUBLE_PI) * FQuat(FVector::ForwardVector, Dice.FRandRange(-0.06, 0.06)), 0.1f, 0.5);
				Stand(EProp::Brain, P, FVector(0.95, 0.8, 0.8), FQuat(FVector::UpVector, Yaw), -1, 0.1);
			}
			const FVector2D Head = Mid + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * 22;
			Stand(EProp::Brain, Head, FVector(4.6, 2.4, 2.5), FQuat(FVector::UpVector, Yaw), -1, 0.6);
			Block(FVector(Head, At(Head) + 0.6), 2.5);
			for (int32 I = 0; I < 40; I++) { const double S = 0.8 + Dice.FRand(); Stand(EProp::Tubes, Round(Mid, 34), FVector(S), Spin(), 2 + Dice.FRand(), 0.1); }
		}

		// Sponges with lights in them, down where it is dark
		for (int32 I = 0; I < 130; I++) { const double S = 1.1 + Dice.FRand() * Dice.FRand() * 3.6; Stand(EProp::Tubes, Round(Of(EPlace::Lanterns), 56), FVector(S, S, S * 1.25), Spin(), 2 + Dice.FRand(), 0.15); }
		for (int32 I = 0; I < 12; I++)
		{
			const FVector2D P = Round(Of(EPlace::Lanterns), 54);
			const double S = 2.4 + Dice.FRand() * 4;
			Stand(EProp::Rock, P, FVector(S, S, S * 1.5), Spin(), Dice.FRand(), S * 0.3);
			Block(FVector(P, At(P) + S * 0.3), S * 0.95);
		}
		for (int32 I = 0; I < 40; I++) { const double S = 2 + Dice.FRand() * 2.6; Stand(EProp::Fan, Round(Of(EPlace::Edge), 52), FVector(S), Spin(), Dice.FRand(), 0.1); }

		// Where each pearl lies: across, along, and how far off the bottom
		static const FVector Hid[PlaceCount] = { { 15, -21, 1.8 }, { 24, -30, 1.9 }, { -9, 8.9, 3.4 }, { 11, -10, 1.8 }, { -4, 7, 2.4 }, { 0, 0, 3 }, { 0, 0, 2.6 }, { -4, -2.2, 2.4 }, { 17, 11, 2 }, { 6, -14, 2 } };
		for (int32 I = 0; I < PlaceCount; I++)
		{
			const FVector2D P = Of(EPlace(I)) + FVector2D(Hid[I]);
			Pearls[I] = FVector(P, At(P) + Hid[I].Z);
			Clear(Pearls[I], 1.3);
		}

		// Rocks shade the sand they stand on, or they look laid on top of it. Kept as weed below nought, since nothing grows there either.
		for (const FVector4f& S : Solid)
		{
			if (S.Z - S.W * 0.6 > At(FVector2D(S.X, S.Y))) continue;
			const double R = S.W * 1.7 + Step;
			const int32 X0 = FMath::FloorToInt32((S.X - R) / Step) + N / 2, Y0 = FMath::FloorToInt32((S.Y - R) / Step) + N / 2, Many = FMath::CeilToInt32(R * 2 / Step) + 1;
			for (int32 Y = FMath::Max(Y0, 0); Y < FMath::Min(Y0 + Many, N); Y++) for (int32 X = FMath::Max(X0, 0); X < FMath::Min(X0 + Many, N); X++)
			{
				const double Off = FMath::Sqrt(FMath::Square((X + 0.5) * Step - Wide / 2 - S.X) + FMath::Square((Y + 0.5) * Step - Wide / 2 - S.Y));
				const float Shade = float(1 - FMath::SmoothStep(S.W * 0.7, R, Off));
				float& W = Pixels[Y * N + X].A;
				if (Shade > 0.02f) W = FMath::Min(W, FMath::Max(W, 0.f) * (1 - Shade) - Shade);
			}
		}
		return Texture(Outer, MoveTemp(Pixels), N, true);
	}

	void FLand::Stand(EProp Kind, const FVector2D& P, const FVector& Size, const FQuat& Turn, float Tint, double Sink)
	{
		Props[int32(Kind)].Add({ FTransform(Turn, FVector(P, At(P) - Sink) * 100, Size), Tint });
	}

	/** Rocks with coral on and round them */
	void FLand::Reef(const FVector2D& Mid, double Out, int32 Count, float Big)
	{
		const float Family = Dice.FRand();
		for (int32 I = 0; I < Count; I++)
		{
			const double A = Dice.FRand() * UE_DOUBLE_TWO_PI, R = FMath::Pow(Dice.FRand(), 0.62f) * Out;
			const FVector2D P = Mid + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
			if (P.Size() > Shelf - 20) continue;
			const FQuat Q(FVector::UpVector, Dice.FRand() * UE_DOUBLE_TWO_PI);
			const double S = Big * (0.9 + Dice.FRand() * 1.5);
			const float Tint = FMath::Frac(Family + Dice.FRand() * 0.85f), Pick = Dice.FRand();
			if (Pick < 0.17f)
			{
				const double W = S * (1.1 + Dice.FRand() * 1.2);
				Stand(EProp::Rock, P, FVector(W, W * (0.8 + Dice.FRand() * 0.5), W * (0.6 + Dice.FRand() * 0.5)), Q, Tint, W * 0.2);
				if (W > 1.6) Block(FVector(P, At(P) - W * 0.1), W * 0.8);
				// Coral wants something hard to hold on to, so most of it grows round the rocks
				const int32 Heads = 5 + int32(W * 2.2);
				for (int32 K = 0; K < Heads; K++)
				{
					const double B = Dice.FRand() * UE_DOUBLE_TWO_PI, Up = Dice.FRand(), C = Big * (0.55 + Dice.FRand() * 0.9);
					const FVector2D O = P + FVector2D(FMath::Cos(B), FMath::Sin(B)) * W * (Up < 0.3 ? 0.42 : 0.86 + Dice.FRand() * 0.35);
					const float Of = Dice.FRand(), Own = FMath::Frac(Family + Dice.FRand());
					const EProp Kind = Of < 0.40f ? EProp::Branch : Of < 0.56f ? EProp::Table : Of < 0.70f ? EProp::Brain : Of < 0.86f ? EProp::Tubes : EProp::Fan;
					Stand(Kind, O, FVector(C * (Kind == EProp::Branch || Kind == EProp::Fan ? 1.2 : 0.9)), FQuat(FVector::UpVector, B) * FQuat(FVector::RightVector, Up < 0.3 ? 0.15 : 0.32), Own, Up < 0.3 ? 0.1 - W * 0.5 : 0.12);
				}
			}
			else if (Pick < 0.46f) Stand(EProp::Branch, P, FVector(S * 1.25), Q, Tint, 0.12);
			else if (Pick < 0.64f) Stand(EProp::Table, P, FVector(S * 1.5, S * 1.5, S * 1.15), Q * FQuat(FVector::ForwardVector, Dice.FRandRange(-0.14, 0.14)), Tint, 0.1);
			else if (Pick < 0.76f) Stand(EProp::Brain, P, FVector(S * 0.95), Q, Tint, 0.15);
			else if (Pick < 0.89f) Stand(EProp::Tubes, P, FVector(S * 0.95), Q, Tint, 0.1);
			else Stand(EProp::Fan, P, FVector(S * 1.35), Q, Tint, 0.1);
		}
	}

	void FLand::Block(const FVector& P, double Size)
	{
		const int32 I = Solid.Add(FVector4f(P.X, P.Y, P.Z, Size));
		const int32 X0 = FMath::FloorToInt32((P.X - Size - 6) / Cell) + Cells / 2, X1 = FMath::FloorToInt32((P.X + Size + 6) / Cell) + Cells / 2;
		const int32 Y0 = FMath::FloorToInt32((P.Y - Size - 6) / Cell) + Cells / 2, Y1 = FMath::FloorToInt32((P.Y + Size + 6) / Cell) + Cells / 2;
		for (int32 Y = FMath::Max(Y0, 0); Y <= FMath::Min(Y1, Cells - 1); Y++) for (int32 X = FMath::Max(X0, 0); X <= FMath::Min(X1, Cells - 1); X++) Held[Y * Cells + X].Add(I);
	}

	double FLand::At(const FVector2D& P) const
	{
		const double X = FMath::Clamp((P.X / Wide + 0.5) * N - 0.5, 0.0, N - 1.001), Y = FMath::Clamp((P.Y / Wide + 0.5) * N - 0.5, 0.0, N - 1.001);
		const int32 Ix = FMath::FloorToInt32(X), Iy = FMath::FloorToInt32(Y), K = Iy * N + Ix;
		return FMath::Lerp(FMath::Lerp(Level[K], Level[K + 1], X - Ix), FMath::Lerp(Level[K + N], Level[K + N + 1], X - Ix), Y - Iy);
	}

	FVector FLand::Clear(FVector& P, double Room) const
	{
		FVector Pushed = FVector::ZeroVector;
		const int32 X = FMath::FloorToInt32(P.X / Cell) + Cells / 2, Y = FMath::FloorToInt32(P.Y / Cell) + Cells / 2;
		if (X < 0 || Y < 0 || X >= Cells || Y >= Cells) return Pushed;
		for (const int32 I : Held[Y * Cells + X])
		{
			const FVector4f& S = Solid[I];
			const FVector To = P - FVector(S.X, S.Y, S.Z);
			const double D = To.Size(), In = S.W + Room - D;
			if (In <= 0 || D < 0.01) continue;
			P += To / D * In;
			Pushed += To / D * In;
		}
		return Pushed;
	}
}
