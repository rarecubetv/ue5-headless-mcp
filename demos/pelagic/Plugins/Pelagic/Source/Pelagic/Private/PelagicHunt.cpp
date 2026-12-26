// Everything alive besides the lead: the schools, the herd, and the orcas that hunt them.
// MIT Licensed - rarecube
#include "PelagicShow.h"
#include "PelagicSea.h"
#include "PelagicShapes.h"

using namespace Pelagic;

namespace
{
	/** What each kind of fish is worth: 0 silver, 1 gold, 2 the big fast ones, 3 the ones with lights */
	struct FCatch { float Size, Points, Rush, Pace, Shy; };
	constexpr FCatch Catch[] = { { 2.3f, 50, 0.030f, 7.5f, 7 }, { 3.2f, 90, 0.045f, 6.5f, 7 }, { 6.0f, 400, 0.16f, 14.5f, 20 }, { 2.4f, 70, 0.040f, 5.f, 6 } };
	/** Where an orca can be struck, on a body as long as a dolphin's: behind the eye, the belly, by the tail. The old one has two more. */
	const FVector Marks[] = { FVector(0.70, 0.31, 0.0), FVector(0.10, 0, -0.34), FVector(-0.98, 0, 0.14), FVector(-0.06, 0, 0.50), FVector(1.32, 0, -0.06) };
	/** When they come, in seconds, and how many */
	constexpr float WaveAt[] = { 62, 150, 238, 336 };
	constexpr int32 WaveOf[] = { 1, 2, 2, 3 };
	double Big(bool bOld) { return bOld ? 3.1 : 2.5; }
}

void APelagicShow::Act(float Points, float Gain)
{
	if (!bRun) return;
	Chain++;
	ChainLeft = 1;
	Best = FMath::Max(Best, Chain);
	Score += Points * Times();
	Rush = FMath::Min(Rush + Gain, 1.f);
}

void APelagicShow::Ping(const FVector& At, float Size, float HueOf)
{
	Pings[NextPing++ % UE_ARRAY_COUNT(Pings)] = { At, Now, Size, HueOf };
}

// ---------------------------------------------------------------- fish

void APelagicShow::Stock()
{
	auto Add = [this](double X, double Y, int32 Kind, int32 Num, float Range)
	{
		FSchool S;
		// High enough in the water to be in the way of anybody going past
		const double Floor = Land.At(FVector2D(X, Y)) + 4.5;
		S.Home = S.Mid = FVector(X, Y, FMath::Min(Kind == 3 ? Floor + 2 : FMath::Max(Floor, -Dice.FRandRange(6.0, 11.0)), -4.5));
		S.Range = Range;
		S.Kind = Kind;
		S.First = Fish.Num();
		S.Num = Num;
		S.Turn = Dice.FRand() * UE_TWO_PI;
		const FVector Room = Kind == 2 ? FVector(9, 7, 3) : FVector(6.0, 4.0, 2.8);
		for (int32 I = 0; I < Num; I++)
		{
			FFish F;
			F.Seat = Dice.GetUnitVector() * FMath::Pow(Dice.FRand(), 0.4f) * Room;
			F.P = S.Home + F.Seat;
			F.Seed = Dice.FRand();
			F.School = Shoals.Num();
			Fish.Add(F);
		}
		Shoals.Add(S);
	};
	auto At = [&Add](EPlace P, double Dx, double Dy, int32 Kind, int32 Num, float Range) { Add(Places[int32(P)].X + Dx, Places[int32(P)].Y + Dy, Kind, Num, Range); };
	At(EPlace::Home, 34, 12, 1, 26, 14);
	At(EPlace::Home, -20, -36, 0, 34, 20);
	At(EPlace::Gardens, 6, 10, 1, 30, 26);
	At(EPlace::Gardens, -34, 30, 0, 36, 24);
	At(EPlace::Arches, 0, 0, 0, 36, 18);
	At(EPlace::Wreck, 0, 4, 1, 26, 14);
	At(EPlace::Kelp, 0, 0, 0, 36, 24);
	At(EPlace::Steps, 0, 0, 1, 24, 18);
	At(EPlace::Needles, 0, 0, 2, 6, 34);
	At(EPlace::Whalefall, 0, 0, 3, 30, 14);
	At(EPlace::Lanterns, 0, 0, 3, 36, 26);
	At(EPlace::Edge, 0, 0, 2, 7, 40);
	// And between them, so there is always something on the way
	for (int32 I = 0; I < PlaceCount; I++)
	{
		const FPlace &A = Places[Tour[I]], &B = Places[Tour[(I + 1) % PlaceCount]];
		Add(FMath::Lerp(A.X, B.X, 0.42) + Dice.FRandRange(-24, 24), FMath::Lerp(A.Y, B.Y, 0.42) + Dice.FRandRange(-24, 24), I % 3 == 2 ? 2 : I & 1, I % 3 == 2 ? 5 : 26, I % 3 == 2 ? 40 : 24);
	}
	Add(110, 200, 0, 34, 34);
	Add(-70, 70, 1, 26, 26);
	Add(-120, -20, 0, 34, 30);
	Add(180, -60, 2, 6, 44);
}

void APelagicShow::Schools(float Dt)
{
	for (FSchool& S : Shoals)
	{
		const FCatch& C = Catch[S.Kind];
		S.Turn += Dt * (S.Kind == 2 ? 0.26f : 0.13f);
		const FVector Before = S.Mid;
		S.Mid = S.Home + FVector(FMath::Cos(S.Turn) * S.Range, FMath::Sin(S.Turn * 0.83) * S.Range * 0.8, FMath::Sin(S.Turn * 1.7) * 2.2);
		S.Mid.Z = FMath::Clamp(S.Mid.Z, FMath::Min(Land.At(FVector2D(S.Mid)) + 3.5, -4.0), -3.2);
		S.Go = (S.Mid - Before) / FMath::Max(Dt, 0.001f);
		S.bNear = FVector::DistSquared2D(S.Mid, Lead.P) < 150 * 150;
		if (!S.bNear) continue;
		const FQuat Turned(FVector::UpVector, FMath::Atan2(S.Go.Y, S.Go.X));
		const float Room = C.Shy * (Speed > 16 ? 1.25f : 1.f);
		for (int32 I = S.First; I < S.First + S.Num; I++)
		{
			FFish& F = Fish[I];
			if (Now < F.Back) { F.Size = 0; continue; }
			const FVector Seat = S.Mid + Turned.RotateVector(F.Seat) + FVector(FMath::Sin(Now * 0.9 + F.Seed * 40), FMath::Sin(Now * 0.7 + F.Seed * 70), FMath::Sin(Now * 1.1 + F.Seed * 90)) * 0.6;
			if (F.Size <= 0 || FVector::DistSquared(F.P, Seat) > 2500) { F.P = Seat; F.V = S.Go; F.Size = 0.01f; }
			F.Size += (C.Size * (0.8f + 0.4f * F.Seed) - F.Size) * float(Ease(2, Dt));
			FVector Want = S.Go + (Seat - F.P) * 1.1;
			// Out of the way of anything with teeth, and each its own way out
			auto Flee = [&](const FVector& From, float Reach, float Hard)
			{
				const FVector To = F.P - From;
				const double D = To.Size();
				if (D < Reach && D > 0.01) Want += (To / D + FVector(FMath::Sin(F.Seed * 77 + Now * 2), FMath::Cos(F.Seed * 57 + Now * 2.3), 0.4 * FMath::Sin(F.Seed * 31)) * 0.55) * ((Reach - D) / Reach * Hard);
			};
			Flee(Lead.P, Room, S.Kind == 2 ? 20 : 15);
			for (const FWhale& W : Orcas) Flee(W.B.P, 13, 18);
			Want = Want.GetClampedToMaxSize(C.Pace);
			F.V += (Want - F.V) * Ease(S.Kind == 2 ? 2.6 : 4.5, Dt);
			F.P += F.V * Dt;
			F.P.Z = FMath::Clamp(F.P.Z, Land.At(FVector2D(F.P)) + 0.5, -0.8);
			const double Fast = F.V.Size();
			if (Fast > 0.2)
			{
				F.Yaw += float(Wrap(FMath::Atan2(F.V.Y, F.V.X) - F.Yaw) * Ease(7, Dt));
				F.Pitch += (float(FMath::Clamp(FMath::Atan2(F.V.Z, F.V.Size2D()), -0.8, 0.8)) - F.Pitch) * float(Ease(6, Dt));
			}
			F.Phase = FMath::Fmod(F.Phase + Dt * (5.f + float(Fast) * (S.Kind == 2 ? 1.1f : 2.2f)), UE_TWO_PI * 64);
		}
	}
}

void APelagicShow::Bite(int32 I, bool bLead)
{
	FFish& F = Fish[I];
	const int32 Kind = Shoals[F.School].Kind;
	const FCatch& C = Catch[Kind];
	F.Back = Now + 34 + Dice.FRand() * 14;
	F.Size = 0;
	Eaten++;
	Act(C.Points, bLead ? C.Rush : C.Rush * 0.4f);
	// Scales, and a gulp of air
	Sparks(F.P, V * 0.6, bLead ? (Kind == 2 ? 60 : 22) : 8, Kind == 2 ? 6 : 3.4f, Kind == 1 ? 2.10f : Kind == 3 ? 2.5f : 3.f);
	Bubbles(F.P, V * 0.5, bLead ? 9 : 4);
	Ping(F.P, Kind == 2 ? 1.5f : 0.7f, Kind == 1 ? 0.10f : 0.52f);
	Synth->Play(EPelagicSound::Bite, Kind == 2 ? 1.f : FMath::Min(0.3f + Chain * 0.02f, 0.8f) * (bLead ? 1.f : 0.5f));
	if (++Fed >= 5 && Health < 5) { Fed = 0; Health++; }
	if (!bLead) return;
	// The world stops for as long as it takes to notice
	Stop = Kind == 2 ? 0.075f : 0.035f;
	Shake = FMath::Max(Shake, Kind == 2 ? 0.55f : 0.20f);
	Punch = Kind == 2 ? 9 : 4;
	Lead.Dive = -0.5f;
	Speed = FMath::Max(Speed, 17.f);
	if (Kind == 2) Twirl = UE_TWO_PI;
	Kicked = 0.2f;
	FWire::Tell(ENews::Eat, float(Kind));
}

// ---------------------------------------------------------------- lining up and going in

void APelagicShow::Aimed()
{
	const FLock Had = Lock;
	Lock = {};
	if (Dash.Kind) { Lock = Dash; return; }
	if (!Playing() || bAir || Stun > 0.3f || Awake < CineUntil) return;
	// Where the player is leaning, not only where the dolphin has got to
	const FVector D = Way(Yaw + WantX * 0.42, FMath::Clamp(Pitch + WantY * 0.42, -1.4, 1.4));
	const double Reach = Pace < 0.6f ? 36 : 25;
	double Least = 1e9;
	for (int32 I = 0; I < Orcas.Num(); I++)
	{
		const FWhale& W = Orcas[I];
		// One blow for each approach: while it is reeling there is nothing to hit
		if (W.Doing == EDoing::Leave || W.Doing == EDoing::Reel) continue;
		for (int32 K = 0; K < SpotsOn(W); K++)
		{
			if (W.Struck >> K & 1) continue;
			const FVector To = SpotAt(W, K) - Lead.P;
			const double Far = To.Size(), C = (To | D) / FMath::Max(Far, 0.01);
			if (Far > Reach + 8 || C < 0.70) continue;
			const FLock This { 1, I, K };
			const double S = Far * 0.022 + (1 - C) * 3.2 - 0.9 - (This == Had ? 0.35 : 0);
			if (S < Least) { Least = S; Lock = This; }
		}
	}
	for (const FSchool& School : Shoals)
	{
		if (!School.bNear) continue;
		for (int32 I = School.First; I < School.First + School.Num; I++)
		{
			const FFish& F = Fish[I];
			if (F.Size < 0.5f) continue;
			const FVector To = F.P - Lead.P;
			const double Far = To.Size(), C = (To | D) / FMath::Max(Far, 0.01);
			if (Far > Reach || C < 0.80) continue;
			const FLock This { 2, I, 0 };
			const double S = Far * 0.030 + (1 - C) * 4.5 - (This == Had ? 0.30 : 0) - (School.Kind == 2 ? 0.15 : 0);
			if (S < Least) { Least = S; Lock = This; }
		}
	}
	for (int32 I = 0; I < PlaceCount; I++)
	{
		if (Pearls >> I & 1) continue;
		const FVector To = Land.Pearls[I] - Lead.P;
		const double Off = To.Size(), C = (To | D) / FMath::Max(Off, 0.01);
		if (Off > Reach || C < 0.60) continue;
		const double S = Off * 0.02 + (1 - C) * 2.4 - 0.3;
		if (S < Least) { Least = S; Lock = { 3, I, 0 }; }
	}
	if (Lock.Kind && !(Lock == Had) && Awake - Locked > 0.14)
	{
		Locked = float(Awake);
		Synth->Play(EPelagicSound::Lock);
	}
}

/** Straight at it, faster than anything can swim */
void APelagicShow::DashAt(float Dt)
{
	DashFor += Dt;
	const bool bWhale = Dash.Kind == 1;
	const bool bThere = bWhale ? Orcas.IsValidIndex(Dash.At) && Orcas[Dash.At].Doing != EDoing::Leave : Dash.Kind == 3 ? !(Pearls >> Dash.At & 1) : Fish[Dash.At].Size > 0.3f;
	if (!bThere || DashFor > 1.25f) { Dash = {}; return; }
	const FVector Goal = bWhale ? SpotAt(Orcas[Dash.At], Dash.Spot) : Dash.Kind == 3 ? Land.Pearls[Dash.At] : Fish[Dash.At].P + Fish[Dash.At].V * 0.06;
	const FVector To = Goal - Lead.P;
	const double Far = To.Size();
	Yaw = Wrap(Yaw + Wrap(FMath::Atan2(To.Y, To.X) - Yaw) * Ease(17, Dt));
	Pitch += (FMath::Atan2(To.Z, To.Size2D()) - Pitch) * Ease(17, Dt);
	Speed = FMath::Max(Speed, 27.f);
	if (Far > (bWhale ? 1.5 : 1.25) + Speed * Dt) return;
	const FLock Got = Dash;
	Dash = {};
	if (bWhale) Strike(Got.At, Got.Spot, true);
	else if (Got.Kind == 2) Bite(Got.At, true);
}

FVector APelagicShow::SpotAt(const FWhale& W, int32 Spot) const
{
	FVector M = Marks[Spot];
	// It has two sides, and the near one is the one to hit
	if (((Lead.P - W.B.P) | W.B.Q.GetRightVector()) < 0) M.Y = -M.Y;
	return W.B.P + W.B.Q.RotateVector(M * Big(W.bOld));
}

void APelagicShow::Strike(int32 I, int32 Spot, bool bLead)
{
	FWhale& W = Orcas[I];
	const FVector At = SpotAt(W, Spot);
	W.Struck |= 1 << Spot;
	W.Flash = 0.11f;
	const int32 ToGo = SpotsOn(W) - FMath::CountBits(W.Struck);
	Sparks(At, W.B.Q.GetForwardVector() * 4, bLead ? 70 : 26, 9, 3);
	Sparks(At, FVector::ZeroVector, bLead ? 34 : 12, 6, 2.04f);
	Bubbles(At, FVector::ZeroVector, bLead ? 46 : 18);
	Ping(At, bLead ? 2.4f : 1.3f, 0.03f);
	Ping(At, bLead ? 1.2f : 0.7f, 0.12f);
	Synth->Play(EPelagicSound::Hit, bLead ? 1.f : 0.6f);
	Act(bLead ? 300 : 150, bLead ? 0.14f : 0.05f);
	if (bLead)
	{
		// Off it and away, rolling
		Stop = 0.095f;
		Shake = 1.1f;
		Punch = 13;
		Twirl = UE_TWO_PI;
		Speed = 15;
		Pitch = FMath::Clamp(Pitch * -0.4 + 0.35, -0.8, 0.8);
		SafeUntil = Now + 1.1;
		Kicked = 0.2f;
	}
	if (ToGo)
	{
		W.Doing = EDoing::Reel;
		W.For = 0;
		FWire::Tell(ENews::Strike, float(ToGo));
		return;
	}
	W.Doing = EDoing::Leave;
	W.For = 0;
	Beaten++;
	Health = FMath::Min(Health + 1, 5);
	PodSize = FMath::Min(PodSize + 1, int32(MostPod));
	Act(W.bOld ? 5000 : 1500, 0.4f);
	Synth->Play(EPelagicSound::Orca, 1.f);
	Synth->Play(EPelagicSound::Win);
	int32 Still = 0;
	for (const FWhale& O : Orcas) Still += O.Doing != EDoing::Leave;
	FWire::Tell(ENews::Beaten, float(Still));
	if (bLead || !Still)
	{
		// The one you remember: cut to the side of it and hang there
		CineAt = At;
		CineWho = I;
		CineTurn = Yaw + (Dice.FRand() < 0.5f ? 1.35 : -1.35);
		CineUntil = Awake + 1.9;
		bSnap = true;
		SafeUntil = Now + 2.5;
	}
}

void APelagicShow::Hurt(FWhale& W)
{
	Health--;
	Chain = 0;
	ChainLeft = 0;
	Dash = {};
	SafeUntil = Now + 2.6;
	Stop = 0.07f;
	Free = 0.55f;
	Shake = 1.5f;
	Punch = -10;
	Stun = 0.7f;
	Speed = 8;
	Twirl = -UE_TWO_PI;
	Yaw = Wrap(W.Yaw + W.Side * 0.7);
	Sparks(Lead.P, V * 0.2, 26, 5, 2.01f);
	Bubbles(Lead.P, V * 0.2, 60);
	Ping(Lead.P, 2, 0.0f);
	Synth->Play(EPelagicSound::Hurt);
	FWire::Tell(ENews::Hurt, float(Health));
	if (PodSize > 3) { PodSize--; FWire::Tell(ENews::Lost, float(PodSize)); }
	if (Health > 0) return;
	bRun = false;
	FWire::Tell(ENews::Over, -1);
}

// ---------------------------------------------------------------- the orcas

void APelagicShow::Arrive()
{
	const float T = float(RunSeconds - Left);
	constexpr int32 Most = UE_ARRAY_COUNT(WaveAt);
	if (Wave < Most && T > WaveAt[Wave] && !Orcas.Num())
	{
		for (int32 I = 0; I < WaveOf[Wave]; I++)
		{
			FWhale W;
			const double A = Yaw + UE_DOUBLE_PI + (I - (WaveOf[Wave] - 1) * 0.5) * 0.7;
			W.B.P = Lead.P + FVector(FMath::Cos(A), FMath::Sin(A), 0) * (78 + I * 9);
			W.B.P.Z = -9;
			W.Yaw = Wrap(A + UE_DOUBLE_PI);
			W.Side = I & 1 ? -1 : 1;
			W.bOld = Wave == Most - 1 && I == 0;
			Orcas.Add(W);
		}
		FoesFor = 0;
		FWire::Tell(ENews::Foes, float(WaveOf[Wave]));
		Synth->Play(EPelagicSound::Orca, 1.f, -0.5f);
		Wave++;
	}
}

void APelagicShow::Whales(float Dt)
{
	int32 Busy = 0;
	FoesFor += Dt;
	for (const FWhale& W : Orcas) Busy += W.Doing == EDoing::Wind || W.Doing == EDoing::Charge;
	for (int32 I = Orcas.Num() - 1; I >= 0; I--)
	{
		FWhale& W = Orcas[I];
		const FVector To = Lead.P - W.B.P;
		const double Far = To.Size();
		FVector Want = To;
		double Fast = 13, Turn = 1.5;
		W.For += Dt;
		// By the clock on the wall, or in slow time it would hang there bleached
		W.Flash = FMath::Max(W.Flash - Dt / FMath::Max(Pace, 0.05f), 0.f);
		auto Do = [&W](EDoing What) { W.Doing = What; W.For = 0; };
		// They don't follow for ever, and nobody is hunted out of the game
		if (W.Doing != EDoing::Leave && (!bRun || FoesFor > 80)) Do(EDoing::Leave);
		switch (W.Doing)
		{
		case EDoing::Come:
			Fast = FMath::Max(24.0, Speed * 1.35);
			if (Far < 32) { Do(EDoing::Circle); Synth->Play(EPelagicSound::Orca, 0.8f, W.Side * 0.6f); }
			break;
		case EDoing::Circle:
		{
			// Round and round, just out of reach, while it makes up its mind
			const double A = FMath::Atan2(-To.Y, -To.X) + W.Side * 0.85;
			Want = Lead.P + V * 0.7 + FVector(FMath::Cos(A), FMath::Sin(A), 0) * 17 + FVector(0, 0, FMath::Sin(Now * 0.5 + I * 2) * 2.5) - W.B.P;
			Fast = FMath::Clamp(Speed * 0.9 + (Want.Size() - 8) * 0.6, 8.0, 24.0);
			Turn = 1.9;
			// Bolder every time they come, and the last lot come two at once
			if (W.For > 2.5f - Wave * 0.35f + I * 0.7f && Busy < (Wave > 3 ? 2 : 1) && !bAir && Awake > CineUntil && Now > SafeUntil && Far < 38)
			{
				Do(EDoing::Wind);
				Busy++;
				FWire::Tell(ENews::Charge, float(I));
				Synth->Play(EPelagicSound::Orca, 1.f, float(FMath::Clamp((-To | FVector(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0)) / 14, -1.0, 1.0)));
			}
			break;
		}
		case EDoing::Wind:
			// It turns on you and gathers itself: that is the warning
			Fast = 6;
			Turn = 3.8;
			if (W.For > 0.85f) { Do(EDoing::Charge); Synth->Play(EPelagicSound::Dash); Bubbles(W.B.P, FVector::ZeroVector, 24); }
			break;
		case EDoing::Charge:
			Want = To + V * FMath::Clamp(Far / 26, 0.0, 0.55);
			// Running in a straight line is no way out. Turning is: it can't.
			Fast = FMath::Max(25.0, Speed * 1.5);
			Turn = 1.05;
			W.Speed = FMath::Max(W.Speed, FMath::Max(17.f, Speed * 1.15f));
			if (Far < 1.05 * Big(W.bOld) && !(Dash.Kind == 1 && Dash.At == I))
			{
				if (Now > SafeUntil && !bAir) Hurt(W);
				Do(EDoing::Past);
			}
			else if ((To | Way(W.Yaw, W.Pitch)) < 0 && W.For > 0.15f)
			{
				if (Far < 7.5 && Now > SafeUntil)
				{
					// Near enough to feel it go by
					Free = 0.8f;
					Shake = FMath::Max(Shake, 0.5f);
					Act(200, 0.18f);
					FWire::Tell(ENews::Close, float(Far));
				}
				Do(EDoing::Past);
			}
			else if (W.For > 2.6f) Do(EDoing::Past);
			break;
		case EDoing::Past:
			// Spent, and wide open
			Want = Way(W.Yaw, W.Pitch * 0.5);
			Fast = 6.5;
			if (W.For > 2.6f) { W.Side = -W.Side; Do(EDoing::Circle); }
			break;
		case EDoing::Reel:
			Want = Way(W.Yaw + W.Side * 0.4, -0.12);
			Fast = 15;
			// And then it is angry
			if (W.For > 1.3f) { Do(EDoing::Circle); W.For = 1.4f; }
			break;
		case EDoing::Leave:
			Want = FVector(-To.X, -To.Y, 0).GetSafeNormal() * 10 - FVector(0, 0, 1.2);
			Fast = 19;
			Turn = 2.2;
			if (Far > 95 || W.For > 14)
			{
				Orcas.RemoveAt(I);
				Dash = {};
				Lock = {};
				continue;
			}
			break;
		}
		const double Ey = Wrap(FMath::Atan2(Want.Y, Want.X) - W.Yaw), Ep = FMath::Atan2(Want.Z, Want.Size2D()) - W.Pitch, Yawed = FMath::Clamp(Ey * 3, -Turn, Turn);
		W.Yaw = Wrap(W.Yaw + Yawed * Dt);
		W.Pitch = FMath::Clamp(W.Pitch + FMath::Clamp(Ep * 2.4, -1.2, 1.2) * Dt, -0.9, 0.9);
		W.Speed += float((Fast - W.Speed) * Ease(W.Doing == EDoing::Charge ? 4 : 1.9, Dt));
		const FVector D = Way(W.Yaw, W.Pitch);
		W.B.P += D * W.Speed * Dt;
		for (int32 K = 0; K < Orcas.Num(); K++) if (K != I)
		{
			const FVector Off = W.B.P - Orcas[K].B.P;
			const double Gap = Off.Size();
			if (Gap < 8 && Gap > 0.1) W.B.P += Off / Gap * (8 - Gap) * Ease(2, Dt);
		}
		Land.Clear(W.B.P, 1.4);
		W.B.P.Z = FMath::Clamp(W.B.P.Z, Land.At(FVector2D(W.B.P)) + 2.4, -1.9);
		W.Roll += (float(Yawed) * 0.42f + (W.Doing == EDoing::Reel ? W.Side * 1.5f * FMath::Exp(-W.For * 1.2f) : 0.f) - W.Roll) * float(Ease(5, Dt));
		W.B.Q = FQuat(FRotationMatrix::MakeFromX(D)) * FQuat(FVector::ForwardVector, W.Roll);
		W.B.Phase += Dt * (1.8f + W.Speed * 0.24f);
		W.B.Beat += (0.16f + W.Speed * 0.017f - W.B.Beat) * float(Ease(4, Dt));
		W.B.Turn += (-float(Yawed) * 0.28f - W.B.Turn) * float(Ease(4, Dt));
	}
}

// ---------------------------------------------------------------- the herd

void APelagicShow::Call()
{
	if (Rest > 0 || PodSize < 2) return;
	int32 Whale = Lock.Kind == 1 ? Lock.At : INDEX_NONE;
	double Least = 70 * 70;
	if (Whale < 0) for (int32 I = 0; I < Orcas.Num(); I++)
	{
		const double D = FVector::DistSquared(Orcas[I].B.P, Lead.P);
		if (Orcas[I].Doing != EDoing::Leave && D < Least) { Least = D; Whale = I; }
	}
	// Nothing to fight, so they fish
	TArray<int32> Near;
	if (Whale < 0) for (const FSchool& S : Shoals) if (S.bNear) for (int32 I = S.First; I < S.First + S.Num; I++) if (Fish[I].Size > 0.5f && FVector::DistSquared(Fish[I].P, Lead.P) < 45 * 45) Near.Add(I);
	if (Whale < 0 && !Near.Num()) return;
	Rest = 1;
	bStruck = false;
	for (int32 I = 1; I < FMath::Min(PodSize, int32(MostPod)); I++)
	{
		FMate& M = Mates[I];
		M.After = Whale >= 0 ? 1 : 2;
		M.At = Whale >= 0 ? Whale : Near[Dice.RandHelper(Near.Num())];
		M.Wait = I * 0.13f;
	}
	Synth->Play(EPelagicSound::Call);
	FWire::Tell(ENews::Call, Whale >= 0 ? 1 : 2);
}

void APelagicShow::Herd(float Dt)
{
	const int32 Shown = FMath::Min(PodSize, int32(MostPod));
	for (int32 I = Shown; I < MostPod; I++) Mates[I].bIn = false;
	for (int32 I = 1; I < Shown; I++)
	{
		FMate& M = Mates[I];
		// A place beside the lead, some of them ahead where they can be seen, and a little different every time you look
		static constexpr double Behind[] = { 0, -1.8, -3.4, 1.6, -0.6, 3.6, -5.2, 5.2, 2.4, -2.6, 7.0, 4.2 };
		const double Late = (Behind[I % 12] + 1.1 * FMath::Sin(Now * 0.31 + I * 1.3)) / FMath::Max(double(Speed), 6.0);
		const int64 K = FMath::Max<int64>(PathAt - FMath::RoundToInt64(FMath::Max(Late, 0.0) * 60), 1);
		const FBody& Then = Path[K & (Trail - 1)];
		const FVector Going = PathV[K & (Trail - 1)], Side = FVector(-Going.Y, Going.X, 0).GetSafeNormal();
		const double Out = (I & 1 ? 1 : -1) * (3.1 + (I / 2) * 1.15 + 0.8 * FMath::Sin(Now * 0.43 + I * 2.1));
		const FVector Place = Then.P + Going * FMath::Max(-Late, 0.0) + Side * Out + FVector(0, 0, FMath::Sin(Now * 0.57 + I * 1.7) * 1.1 - 0.5);
		if (!M.bIn || FVector::DistSquared(M.B.P, Place) > 3600)
		{
			M = {};
			M.bIn = true;
			M.B.P = Place - Going.GetSafeNormal() * 9;
			M.V = Going;
			M.B.Phase = I * 1.9f;
		}
		FVector Want = Going + (Place - M.B.P) * 1.5;
		double Rate = 3.6;
		if (M.After)
		{
			const bool bThere = M.After == 1 ? Orcas.IsValidIndex(M.At) && Orcas[M.At].Doing != EDoing::Leave : Fish[M.At].Size > 0.3f;
			if (!bThere) M.After = 0;
			else if ((M.Wait -= Dt) < 0)
			{
				// The first of its marks still to be struck
				int32 Spot = 0;
				if (M.After == 1) for (int32 S = SpotsOn(Orcas[M.At]) - 1; S >= 0; S--) if (!(Orcas[M.At].Struck >> S & 1)) Spot = S;
				const FVector To = (M.After == 1 ? SpotAt(Orcas[M.At], Spot) : Fish[M.At].P) - M.B.P;
				Want = To.GetSafeNormal() * 27;
				Rate = 11;
				if (To.SizeSquared() < 3.2 || M.Wait < -3)
				{
					if (M.Wait > -3)
					{
						if (M.After == 2) Bite(M.At, false);
						// One call is one mark, however many of them get there. The rest are for show.
						else if (Rest > 0 && !bStruck) { bStruck = true; Strike(M.At, Spot, false); }
						else { Sparks(M.B.P, FVector::ZeroVector, 10, 5, 3); Bubbles(M.B.P, FVector::ZeroVector, 10); Ping(M.B.P, 0.8f, 0.12f); Synth->Play(EPelagicSound::Hit, 0.22f); }
					}
					M.V = M.V * -0.35 + FVector(0, 0, 4);
					M.After = 0;
				}
			}
		}
		if (M.bAir)
		{
			M.V.Z -= 8.2 * Dt;
			if (M.B.P.Z < Sea(M.B.P) && M.V.Z < 0)
			{
				M.bAir = false;
				if (FVector::DistSquared(M.B.P, Eye) < 4900) Splash(M.B.P, M.V, 0.42f);
			}
		}
		else
		{
			// Room to swim: never through each other, nor the lead
			for (int32 J = 0; J < Shown; J++) if (J != I)
			{
				const FVector Off = M.B.P - (J ? Mates[J].B.P : Lead.P);
				const double Gap = Off.Size();
				if (Gap < 2.2 && Gap > 0.05) Want += Off / Gap * (2.2 - Gap) * 7;
			}
			M.V += (Want.GetClampedToMaxSize(28) - M.V) * Ease(Rate, Dt);
			if (M.B.P.Z > Sea(M.B.P) + 0.1)
			{
				if (M.V.Z > 2)
				{
					// Out, on a leap of its own
					M.bAir = true;
					M.V.Z = FMath::Max(M.V.Z, Going.Z) * (0.86 + 0.26 * Dice.FRand());
					M.Roll = Dice.FRand() < 0.3f ? (Dice.FRand() < 0.5f ? UE_TWO_PI : -UE_TWO_PI) : 0.f;
					if (FVector::DistSquared(M.B.P, Eye) < 4900) Splash(M.B.P, M.V, 0.36f);
				}
				else M.V.Z = FMath::Min(M.V.Z, -0.5);
			}
			Land.Clear(M.B.P, 0.8);
			M.B.P.Z = FMath::Max(M.B.P.Z, Land.At(FVector2D(M.B.P)) + 0.9);
		}
		M.B.P += M.V * Dt;
		const double Fast = M.V.Size();
		if (Fast < 0.3) continue;
		const FVector D = M.V / Fast, Nose = M.B.Q.GetForwardVector();
		const float Yawed = float((Nose ^ D).Z);
		M.Roll *= 1 - float(Ease(1.8, Dt));
		const FQuat Goal = FQuat(FRotationMatrix::MakeFromX(D)) * FQuat(FVector::ForwardVector, FMath::Clamp(Yawed * 5.f, -0.9f, 0.9f) + M.Roll);
		M.B.Q = FQuat::Slerp(M.B.Q, Goal, Ease(9, Dt)).GetNormalized();
		M.B.Phase += Dt * (4.6f + float(Fast) * 0.36f + 0.5f * FMath::Sin(I * 3.f));
		M.B.Beat += ((M.bAir ? 0.16f : 0.30f + float(Fast) * 0.017f) - M.B.Beat) * float(Ease(5, Dt));
		M.B.Turn += (FMath::Clamp(-Yawed * 3.f, -0.6f, 0.6f) - M.B.Turn) * float(Ease(5, Dt));
		M.B.Dive += (FMath::Clamp(float((Nose ^ D) | M.B.Q.GetRightVector()) * 2.5f, -0.5f, 0.5f) - M.B.Dive) * float(Ease(5, Dt));
	}
}
