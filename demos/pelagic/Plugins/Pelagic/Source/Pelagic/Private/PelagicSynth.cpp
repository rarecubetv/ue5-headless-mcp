#include "PelagicSynth.h"

namespace
{
	/** Four chords a mood, two bars each: root and five notes, in semitones from A1 */
	constexpr int32 Chords[5][4][6] = {
		{ { 5, 24, 29, 31, 36, 40 }, { 1, 25, 29, 32, 36, 41 }, { 8, 24, 27, 32, 36, 39 }, { 3, 22, 27, 31, 34, 39 } },
		{ { 0, 24, 28, 31, 35, 40 }, { 5, 24, 29, 33, 36, 40 }, { 2, 26, 30, 33, 36, 42 }, { 7, 23, 26, 31, 35, 38 } },
		{ { 3, 22, 27, 30, 34, 37 }, { 11, 23, 27, 30, 35, 39 }, { 6, 22, 25, 30, 34, 37 }, { 1, 25, 29, 32, 35, 37 } },
		{ { 5, 24, 29, 32, 36, 39 }, { 10, 25, 29, 34, 37, 41 }, { 3, 22, 27, 31, 34, 41 }, { 8, 24, 27, 32, 34, 39 } },
		{ { 5, 24, 29, 32, 34, 41 }, { 1, 24, 29, 32, 36, 39 }, { 10, 25, 29, 32, 34, 37 }, { 0, 24, 28, 31, 34, 37 } }
	};
	constexpr int32 Run[16] = { 0, 2, 4, 1, 3, 4, 2, 0, 4, 1, 3, 2, 4, 3, 1, 2 };
	float Note(int32 Semitone) { return 55.f * FMath::Pow(2.f, Semitone / 12.f); }
	/** A saw with its corner rounded, so it doesn't fizz */
	float Saw(float& Phase, float Dt)
	{
		Phase += Dt;
		if (Phase >= 1.f) Phase -= 1.f;
		float S = 2.f * Phase - 1.f;
		if (Phase < Dt) { const float T = Phase / Dt; S -= T + T - T * T - 1.f; }
		else if (Phase > 1.f - Dt) { const float T = (Phase - 1.f) / Dt; S -= T * T + T + T + 1.f; }
		return S;
	}
	float Bend(float X) { return X / (1.f + FMath::Abs(X) * 0.45f); }
}

bool UPelagicSynth::Init(int32& SampleRate)
{
	NumChannels = 2;
	Rate = SampleRate;
	for (TArray<float>& E : Echo) E.SetNumZeroed(FMath::CeilToInt32(Rate * 60.0 / Bpm * 0.75));
	const int32 Sizes[] = { 1687, 2053, 2389, 2777 };
	for (int32 I = 0; I < 4; I++) Hall[I].SetNumZeroed(int32(Sizes[I] * Rate / 48000.0 * 1.6));
	return true;
}

void UPelagicSynth::Bell(float Hz, float Level, float Seconds, float Pan, float Index, float Ratio)
{
	FNote& N = Bells[NextBell++ % UE_ARRAY_COUNT(Bells)];
	N = { Hz, 0, 0, Level, FMath::Exp(-4.6f / float(Seconds * Rate)), Pan, Index, Ratio };
}

void UPelagicSynth::Hear(const FAsk& A)
{
	const int32 M = FMath::Clamp(Mood.load(), 0, 4);
	const int32* Chord = Chords[M][(Step < 0 ? 0 : Step / 32) & 3];
	auto Burst = [&](float Level, float Seconds, float Tone, float Rise)
	{
		Bursts[NextBurst++ % UE_ARRAY_COUNT(Bursts)] = { Level, FMath::Exp(-4.6f / float(Seconds * Rate)), Tone, 0, 0, A.Pan, Rise };
	};
	switch (A.Sound)
	{
	case EPelagicSound::Splash:
		Burst(0.55f * A.Size, 0.55f + A.Size * 0.5f, 0.10f + 0.10f * (1 - A.Size), 0);
		Burst(0.30f * A.Size, 1.3f, 0.34f, 0);
		break;
	case EPelagicSound::Breach:
		Burst(0.36f * A.Size, 0.8f, 0.42f, 0);
		break;
	case EPelagicSound::Ring:
		// The next note of the chord that is playing, higher as the chain grows
		Bell(Note(Chord[1 + int32(A.Size * 14.9f) % 5] + 12 + 12 * FMath::Min(int32(A.Size * 3), 2)), 0.30f, 1.6f, A.Pan, 1.1f, 2.0f);
		Bell(Note(Chord[1 + int32(A.Size * 14.9f + 2) % 5] + 24), 0.14f, 2.2f, -A.Pan, 0.7f, 4.0f);
		break;
	case EPelagicSound::Whistle:
	{
		const float Up = Noise() * 0.5f + 0.5f;
		Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { 0, 0.32f + Up * 0.5f, 3400.f + Up * 1800.f, 7200.f + Noise() * 2600.f, 0, 0.055f * A.Size, A.Pan };
		break;
	}
	case EPelagicSound::Click:
		Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { 0, 0.42f, -24.f, -70.f, 0, 0.16f * A.Size, A.Pan };
		break;
	case EPelagicSound::Miss: Bell(Note(Chord[0] + 24), 0.16f, 0.5f, 0, 0.4f, 1.0f); break;
	case EPelagicSound::Tick: Bell(Note(Chord[1] + 24), 0.09f, 0.10f, 0, 2.0f, 5.0f); break;
	case EPelagicSound::Open:
		Burst(0.4f, 1.6f, 0.06f, 0.00001f);
		for (int32 I = 1; I < 6; I++) Bell(Note(Chord[I] + 12), 0.13f, 2.2f, (I - 3) * 0.3f, 1.4f, 2.0f);
		break;
	case EPelagicSound::Bite:
		// A snap, and the knock of it
		Burst(0.50f * A.Size + 0.2f, 0.07f, 0.62f, 0);
		Burst(0.34f, 0.16f, 0.22f, 0);
		ThudAt = 0;
		ThudSize = 0.30f + A.Size * 0.25f;
		Bell(Note(Chord[1 + int32(A.Size * 9) % 5] + 24), 0.10f, 0.5f, A.Pan, 0.8f, 2.0f);
		break;
	case EPelagicSound::Hit:
		ThudAt = 0;
		ThudSize = 1;
		Burst(0.85f * A.Size, 0.40f, 0.16f, 0);
		Burst(0.45f, 0.10f, 0.70f, 0);
		for (int32 I = 0; I < 3; I++) Bell(Note(Chord[0] + 12 + I * 7), 0.16f, 0.9f, 0, 3.2f, 1.41f);
		break;
	case EPelagicSound::Orca:
		// Two throats at once, a long way down from a dolphin's
		Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { 0, 0.9f, 620.f + Noise() * 80, 1180.f + Noise() * 200, 0, 0.13f * A.Size, A.Pan };
		Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { 0, 1.1f, 470.f, 330.f, 0, 0.17f * A.Size, A.Pan };
		Burst(0.30f * A.Size, 1.2f, 0.045f, 0);
		break;
	case EPelagicSound::Hurt:
		ThudAt = 0;
		ThudSize = 1.15f;
		Burst(0.8f, 0.55f, 0.09f, 0);
		Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { 0, 0.4f, 6200.f, 2600.f, 0, 0.07f, 0 };
		break;
	case EPelagicSound::Dash: Burst(0.55f, 0.36f, 0.08f, 0.00005f); break;
	case EPelagicSound::Lock: Bell(Note(Chord[2] + 36), 0.05f, 0.06f, 0, 1.0f, 2.0f); break;
	case EPelagicSound::Call:
		for (int32 I = 0; I < 4; I++) Calls[NextCall++ % UE_ARRAY_COUNT(Calls)] = { -0.0001f - I * 0.09f, 0.34f, 3600.f + I * 500.f, 8200.f + Noise() * 1200.f, 0, 0.06f, I * 0.5f - 0.75f };
		break;
	case EPelagicSound::Found:
		for (int32 I = 0; I < 6; I++) Bell(Note(Chord[I] + (I ? 24 : 12)), 0.12f, 3.6f, (I - 3) * 0.28f, 0.9f, 2.0f);
		Burst(0.25f, 2.2f, 0.05f, 0);
		break;
	case EPelagicSound::Slow: Burst(0.42f, 0.9f, 0.20f, -0.000006f); break;
	case EPelagicSound::Quick: Burst(0.36f, 0.45f, 0.03f, 0.00003f); break;
	case EPelagicSound::Win:
		for (int32 I = 1; I < 6; I++) Bell(Note(Chord[I] + 24), 0.12f, 3.0f, (I - 3) * 0.3f, 0.8f, 2.0f);
		break;
	}
}

/** Sixteen of these to a bar */
void UPelagicSynth::OnStep(int64 At)
{
	const int32 M = FMath::Clamp(Mood.load(), 0, 4), S = At & 15, Bar = int32(At >> 4);
	const int32* Chord = Chords[M][(Bar >> 1) & 3];
	const float E = Band;
	for (int32 I = 0; I < 5; I++) PadHz[I] = Note(Chord[I + 1]);
	PadHz[5] = Note(Chord[0] + 12);
	// The run of bells: sparse and slow to begin with, every step at full tilt
	const bool bOn = E > 0.7f || (E > 0.35f ? S % 2 == 0 : S % 4 == 0 && (Bar & 1) == 0);
	if (bOn) Bell(Note(Chord[1 + Run[(S + Bar * 3) & 15]] + (S % 8 == 4 ? 24 : 12)), 0.052f + 0.035f * (S % 4 == 0), M == 2 ? 0.28f : 0.7f, FMath::Sin(At * 0.9f) * 0.7f, M == 2 ? 2.4f : 1.2f, M == 4 ? 3.5f : 2.0f);
	// Bass: long notes, then a syncopated line
	if (S == 0 || (E > 0.45f && (S == 6 || S == 11)) || (E > 0.8f && S == 14))
	{
		BassHz = Note(Chord[0] + (S == 11 ? 12 : 0));
		BassLevel = 1;
	}
	else if (Fear > 0.35f && S % 2 == 0)
	{
		BassHz = Note(Chord[0] + (S % 8 == 6 ? 1 : 0));
		BassLevel = 0.8f;
	}
	// Hunted: four to the floor, whatever the rest are doing
	if (Fear > 0.35f && S % 4 == 0) KickAt = 0;
	if (E > 0.30f && (S == 0 || S == 10 || (S == 7 && E > 0.75f && (Bar & 1)))) KickAt = 0;
	if (E > 0.48f && (S == 4 || S == 12)) SnareAt = 0;
	if (E > 0.38f && (S % 2 == 0 || (E > 0.8f && Noise() > 0.1f))) HatAt = S % 4 == 2 ? -0.04f : 0.f;
	// A dolphin answers the end of a phrase
	if (S == 12 && (Bar & 7) == 7) Hear({ EPelagicSound::Whistle, 0.6f, Noise() * 0.6f });
}

int32 UPelagicSynth::OnGenerateAudio(float* Out, int32 NumSamples)
{
	FAsk Ask;
	while (Asked.Dequeue(Ask)) Hear(Ask);
	const float Real = float(1.0 / Rate), MusicTo = bHush ? Music * 0.35f : Music.load(), Fx = Effects;
	const double StepsPerSample = Bpm / 60.0 * 4.0 / Rate;
	const float To = bHush ? 1.f : Tape.load();
	for (int32 I = 0; I + 1 < NumSamples; I += 2)
	{
		// The whole band is on one tape, so slowing it bends every note
		Drag += (To - Drag) * Real * 7.f;
		const float Dt = Real * Drag;
		Clock += StepsPerSample * Drag;
		Fear += (Danger.load() - Fear) * Real * 1.6f;
		if (int64(Clock) != Step) OnStep(Step = int64(Clock));
		// Everything the player moves glides
		Wet += ((bHush ? 1.f : Under.load()) - Wet) * Real * 9.f;
		Loud += (MusicTo - Loud) * Real * 6.f;
		Band += (Energy.load() - Band) * Real * 0.7f;

		// Drums
		KickAt += Dt;
		SnareAt += Dt;
		HatAt += Dt;
		const float Kick = KickAt < 0.5f ? FMath::Sin(UE_TWO_PI * (46.f * KickAt + 5.2f * (1.f - FMath::Exp(-KickAt * 34.f)))) * FMath::Exp(-KickAt * 8.f) : 0.f;
		const float White = Noise();
		const float Snare = SnareAt < 0.4f ? (White * FMath::Exp(-SnareAt * 17.f) * 0.55f + FMath::Sin(UE_TWO_PI * 186.f * SnareAt) * FMath::Exp(-SnareAt * 24.f) * 0.5f) : 0.f;
		const float Hiss = White - HatLast;
		HatLast = White;
		const float Hat = HatAt < 0.2f ? Hiss * FMath::Exp(-FMath::Max(HatAt, 0.f) * (HatAt < 0 ? 0.f : 46.f)) * 0.16f : 0.f;
		Duck = FMath::Min(Duck + Dt * 3.4f, KickAt < 0.02f ? 0.42f : 1.f);

		// Pad: six notes, each two saws a hair apart, through a slow filter
		float L = 0, R = 0;
		for (int32 N = 0; N < 6; N++)
		{
			L += Saw(PadPhase[N * 2], PadHz[N] * 1.0031f * Dt);
			R += Saw(PadPhase[N * 2 + 1], PadHz[N] * 0.9968f * Dt);
		}
		const float Open = 0.018f + 0.034f * Band + 0.014f * FMath::Sin(float(Clock) * 0.049f);
		PadLow[0] += (L - PadLow[0]) * Open; PadLow[1] += (PadLow[0] - PadLow[1]) * Open;
		PadLow[2] += (R - PadLow[2]) * Open; PadLow[3] += (PadLow[2] - PadLow[3]) * Open;
		const float Pump = 0.55f + 0.45f * Duck;
		L = PadLow[1] * 0.15f * Pump;
		R = PadLow[3] * 0.15f * Pump;

		BassPhase += BassHz * Dt;
		if (BassPhase >= 1.f) BassPhase -= 1.f;
		BassLevel *= 1.f - Dt * 2.1f;
		const float Bs = FMath::Sin(UE_TWO_PI * BassPhase);
		const float Bass = Bend((Bs + 0.28f * FMath::Sin(UE_TWO_PI * BassPhase * 2.f)) * BassLevel * 1.4f) * 0.34f * Duck;

		float BellL = 0, BellR = 0;
		for (FNote& N : Bells)
		{
			if (N.Level < 0.0004f) continue;
			N.Phase += N.Hz * Dt;
			N.Mod += N.Hz * N.Ratio * Dt;
			if (N.Phase >= 1.f) N.Phase -= 1.f;
			N.Mod -= FMath::FloorToFloat(N.Mod);
			N.Level *= N.Fall;
			N.Index *= 1.f - Dt * 3.f;
			const float V = FMath::Sin(UE_TWO_PI * N.Phase + FMath::Sin(UE_TWO_PI * N.Mod) * N.Index) * N.Level;
			BellL += V * (1.f - N.Pan * 0.7f);
			BellR += V * (1.f + N.Pan * 0.7f);
		}

		// An echo three sixteenths behind, swapping sides
		float& Le = Echo[0][EchoAt];
		float& Re = Echo[1][EchoAt];
		const float EchoL = Le, EchoR = Re;
		Le = BellL + EchoR * 0.46f;
		Re = BellR + EchoL * 0.46f;
		EchoAt = (EchoAt + 1) % Echo[0].Num();

		L += Bass + Kick * 0.52f + Snare * 0.24f + Hat * 0.7f + BellL + EchoL * 0.5f;
		R += Bass + Kick * 0.52f + Snare * 0.24f + Hat * 1.0f + BellR + EchoR * 0.5f;
		// Under the hunt, two low notes that nearly agree
		if (Fear > 0.01f)
		{
			DronePhase[0] += 41.2f * Dt;
			DronePhase[1] += 43.7f * Dt;
			for (float& P : DronePhase) if (P >= 1.f) P -= 1.f;
			const float Low = (FMath::Sin(UE_TWO_PI * DronePhase[0]) + FMath::Sin(UE_TWO_PI * DronePhase[1])) * 0.15f * Fear;
			L += Low;
			R += Low;
		}
		L *= Loud;
		R *= Loud;

		// Splashes and voices
		float Fl = 0, Fr = 0;
		ThudAt += Dt;
		if (ThudAt < 0.6f)
		{
			const float Thud = FMath::Sin(UE_TWO_PI * (38.f * ThudAt + 3.4f * (1.f - FMath::Exp(-ThudAt * 26.f)))) * FMath::Exp(-ThudAt * 7.5f) * ThudSize * 0.75f;
			Fl += Thud;
			Fr += Thud;
		}
		for (FBurst& B : Bursts)
		{
			if (B.Level < 0.0004f) continue;
			B.Level *= B.Fall;
			B.Tone = FMath::Clamp(B.Tone + B.Rise, 0.008f, 0.6f);
			B.Low += B.Tone * B.Band;
			B.Band += B.Tone * (White - B.Low - B.Band * 0.8f);
			const float V = (B.Low + B.Band * 0.5f) * B.Level;
			Fl += V * (1.f - B.Pan * 0.6f);
			Fr += V * (1.f + B.Pan * 0.6f);
		}
		for (FCall& C : Calls)
		{
			if (C.At <= -1) continue;
			// Below nothing, it is waiting its turn
			C.At += Dt;
			if (C.At < 0) continue;
			const float T = C.At / C.Long;
			if (T >= 1.f) { C.At = -1; continue; }
			const float Shape = FMath::Sin(T * UE_PI);
			float V;
			if (C.From > 0)
			{
				C.Phase += (FMath::Lerp(C.From, C.To, T * T) + FMath::Sin(C.At * 60.f) * 260.f) * Dt;
				V = FMath::Sin(UE_TWO_PI * C.Phase) * Shape;
			}
			else
			{
				// Clicks: a creak that speeds up
				const float Was = C.Phase;
				C.Phase += -FMath::Lerp(C.From, C.To, T) * Dt;
				V = FMath::FloorToInt32(Was) != FMath::FloorToInt32(C.Phase) ? 5.f : White * FMath::Exp(-FMath::Frac(C.Phase) * 26.f) * 0.8f;
				V *= Shape;
			}
			Fl += V * C.Level * (1.f - C.Pan * 0.7f);
			Fr += V * C.Level * (1.f + C.Pan * 0.7f);
		}
		L += Fl * Fx;
		R += Fr * Fx;

		// Under water the top goes and the room gets bigger
		const float Cut = FMath::Lerp(0.92f, 0.115f, Wet);
		Shut[0] += (L - Shut[0]) * Cut; Shut[1] += (Shut[0] - Shut[1]) * Cut;
		Shut[2] += (R - Shut[2]) * Cut; Shut[3] += (Shut[2] - Shut[3]) * Cut;
		L = Shut[1] + (BellL + EchoL * 0.4f) * Loud * Wet * 0.30f;
		R = Shut[3] + (BellR + EchoR * 0.4f) * Loud * Wet * 0.30f;
		float Tap[4], Sum = 0;
		for (int32 H = 0; H < 4; H++) Sum += Tap[H] = Hall[H][HallAt[H]];
		for (int32 H = 0; H < 4; H++)
		{
			const float In = (H & 1 ? R : L) * 0.32f + (Tap[H] - Sum * 0.5f) * (0.80f + 0.08f * Wet);
			HallLow[H] += (In - HallLow[H]) * 0.42f;
			Hall[H][HallAt[H]] = HallLow[H];
			HallAt[H] = (HallAt[H] + 1) % Hall[H].Num();
		}
		const float Room = 0.34f + 0.26f * Wet;
		Out[I] = Bend((L + (Tap[0] - Tap[2]) * Room) * 0.95f);
		Out[I + 1] = Bend((R + (Tap[1] - Tap[3]) * Room) * 0.95f);
	}
	Beats = Clock * 0.25;
	return NumSamples;
}
