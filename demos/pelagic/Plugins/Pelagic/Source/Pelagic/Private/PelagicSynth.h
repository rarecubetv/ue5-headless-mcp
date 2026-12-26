// The soundtrack and every sound, worked out a sample at a time. It also keeps the time the show runs to.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Containers/SpscQueue.h"
#include <atomic>
#include "PelagicSynth.generated.h"

/** What can be asked for. Size is 0 to 1; Pan is -1 to 1. */
enum class EPelagicSound : uint8 { Splash, Breach, Ring, Whistle, Click, Miss, Tick, Open, Win, Bite, Hit, Orca, Hurt, Dash, Lock, Call, Found, Slow, Quick };

UCLASS()
class UPelagicSynth : public USynthComponent
{
	GENERATED_BODY()

public:
	static constexpr double Bpm = 116.0;

	void Play(EPelagicSound Sound, float Size = 1.f, float Pan = 0.f) { Asked.Enqueue(FAsk { Sound, Size, Pan }); }

	std::atomic<float> Music { 0.8f }, Effects { 0.9f };
	/** 1 with the listener under water, 0 above */
	std::atomic<float> Under { 1.f };
	/** How much of the band is playing, 0 to 1 */
	std::atomic<float> Energy { 0.4f };
	std::atomic<int32> Mood { 0 };
	/** How fast the tape runs: 1 is as written. Slow time drags it down. */
	std::atomic<float> Tape { 1.f };
	/** 0 to 1: something is hunting you */
	std::atomic<float> Danger { 0.f };
	std::atomic<bool> bHush { false };
	/** Beats since the start, from the sound card's side of things. Stays 0 until sound runs. */
	std::atomic<double> Beats { 0 };

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	struct FAsk { EPelagicSound Sound; float Size, Pan; };
	struct FNote { float Hz = 0, Phase = 0, Mod = 0, Level = 0, Fall = 0, Pan = 0, Index = 0, Ratio = 2; };
	struct FBurst { float Level = 0, Fall = 0, Tone = 0, Low = 0, Band = 0, Pan = 0, Rise = 0; };
	struct FCall { float At = -1, Long = 0, From = 0, To = 0, Phase = 0, Level = 0, Pan = 0; };

	TSpscQueue<FAsk> Asked;
	double Rate = 48000, Clock = 0;
	int64 Step = -1;
	FNote Bells[14];
	int32 NextBell = 0;
	FBurst Bursts[6];
	int32 NextBurst = 0;
	FCall Calls[4];
	int32 NextCall = 0;
	float PadPhase[12] = {}, PadHz[6] = {}, PadLow[4] = {}, BassPhase = 0, BassHz = 55, BassLevel = 0;
	float KickAt = 9, SnareAt = 9, HatAt = 9, HatLast = 0, Duck = 1, Shut[4] = {}, Wet = 1, Loud = 0, Band = 0, Drag = 1, Fear = 0, DronePhase[2] = {}, ThudAt = 9, ThudSize = 0;
	TArray<float> Echo[2], Hall[4];
	int32 EchoAt = 0, HallAt[4] = {};
	float HallLow[4] = {};
	uint32 Dice = 22222;

	float Noise() { Dice = Dice * 196314165u + 907633515u; return float(int32(Dice)) * 4.6566e-10f; }
	void Bell(float Hz, float Level, float Seconds, float Pan, float Index = 1.6f, float Ratio = 3.01f);
	void Hear(const FAsk& Ask);
	void OnStep(int64 At);
};
