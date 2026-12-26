// The whole demo: the sea, the pod, the rings and the camera.
// MIT Licensed - rarecube
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "PelagicMoods.h"
#include "PelagicWire.h"
#include "PelagicShow.generated.h"

class UCameraComponent;
class UDirectionalLightComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UPelagicSynth;
class UStaticMeshComponent;
class UTexture2D;
namespace Pelagic { struct FShape; }

UCLASS()
class APelagicGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APelagicGameMode();
	virtual void StartPlay() override;
};

/** Everything here is in metres and seconds. It turns into centimetres on the way to the engine. */
UCLASS()
class APelagicShow : public AActor
{
	GENERATED_BODY()

public:
	APelagicShow();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;

private:
	/** Where a dolphin is and what its body is doing */
	struct FBody
	{
		FVector P = FVector::ZeroVector;
		FQuat Q = FQuat::Identity;
		float Phase = 0, Beat = 0.3f, Turn = 0, Dive = 0;
	};
	struct FRing
	{
		FVector P, Face;
		float Size = 2.3f, Hue = 0;
		double Taken = -1;
		bool bAir = false, bDone = false;
	};

	UStaticMeshComponent* Still(const Pelagic::FShape& Shape, const TCHAR* Material, float Reach);
	UInstancedStaticMeshComponent* Many(const Pelagic::FShape& Shape, const TCHAR* Material, int32 Floats, float Reach);
	UMaterialInstanceDynamic* Dress(const TCHAR* Material);

	double Sea(const FVector& P) const;
	void Restart(bool bRun);
	void Swim(float Dt);
	void Fly(float Dt);
	void Steer(float Dt, float& X, float& Y, bool& bKick);
	void LayRings();
	void TakeRings(const FVector& From);
	void Follow();
	void Look(float Dt);
	void Paint(float Dt);
	void Splash(const FVector& At, const FVector& Going, float Size);
	void Sparks(const FVector& At, const FVector& Going, int32 Count, float Speed);
	void Bubbles(const FVector& At, const FVector& Going, int32 Count);
	void Drop(const FVector& From, const FVector& Speed, float Size, float Kind);
	void Ripple(const FVector& At, float Size);
	void Pay(float Points);
	int32 Times() const { return 1 + FMath::Min(Chain / 8, 4); }

	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<UPelagicSynth> Synth;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> Palette;
	UPROPERTY() TObjectPtr<UTexture2D> Ripples;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Around;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Pod;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Far;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rings;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Strewn;

	TArray<uint8> Soft;
	FRandomStream Dice { 59 };

	// Time and music
	double Now = 0, Beat = 0, Left = 0, MoodAt = 0;
	int32 Mood = 0, Was = 4, Picked = 0;
	float Blend = 1, Energy = 0.3f, Pulse = 0;
	bool bRun = false;

	// The lead
	FBody Lead;
	FVector V = FVector(9, 0, 0);
	double Yaw = 0, Pitch = 0;
	float Speed = 9.5f, Flip = 0, Spin = 0, Bank = 0, Apex = 0, Kicked = 9, Stun = 0;
	bool bAir = false;
	float Kicks = 0, Runs = 0, Reveals = 0, Sounds = 0;
	double RevealAt = -9;
	float RevealWas = 0;

	// The course
	TArray<FRing> Course;
	FVector Pen = FVector::ZeroVector;
	double PenYaw = 0;
	int32 Phrase = 0, Hue = 0;

	// The score
	double Score = 0;
	int32 Chain = 0, Best = 0, Taken = 0, PodSize = 3;

	// The pod swims where the lead was
	static constexpr int32 Trail = 512, MostPod = 12;
	FBody Path[Trail];
	int64 PathAt = 0;
	double PathTime = 0;
	bool bWet[MostPod] = {};

	// The camera
	FVector Eye = FVector(-8, 0, -2), Aim = FVector::ZeroVector;
	float Zoom = 78, Shake = 0, Lean = 0, Beside = 0;
	int32 Shot = 0;
	/** The highest of the pod, and the middle of it */
	double High = 0;
	FVector Middle = FVector::ZeroVector;
	bool bPosing = false, bSnap = false;
	double ShotUntil = 0, Landed = 0;

	static constexpr int32 MostDrops = 2200;
	int32 NextDrop = 0, NextRipple = 0;
	FVector4 Ripple8[8];

	// How the frame rate is doing
	float Slow = 0, Fps = 60, Scale = 100, ScaleHold = 4, Fits = 100, Easy = 0, Raised = 99;
};
