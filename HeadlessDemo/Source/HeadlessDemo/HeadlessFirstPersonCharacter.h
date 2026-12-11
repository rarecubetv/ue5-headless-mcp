#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HeadlessFirstPersonCharacter.generated.h"

class UCameraComponent;

/**
 * Playable First-Person Character rig with real capsule collision, gravity,
 * stair climbing, sprint, jump, mouse-look, subtle head-bob, and an optional
 * Walk / Fly mode toggle (F) with zero required DefaultInput.ini bindings.
 */
UCLASS()
class HEADLESSDEMO_API AHeadlessFirstPersonCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHeadlessFirstPersonCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	bool IsFlyMode() const { return bFlyMode; }
	bool IsHudVisible() const { return bShowHud; }
	bool IsCursorReleased() const { return bCursorReleased; }

private:
	void SetMouseCaptured(bool bCapture);

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	bool bFlyMode = false;
	bool bShowHud = true;
	bool bCursorReleased = false;
	float WalkBobPhase = 0.0f;
	float BaseEyeZ = 64.0f;
};
