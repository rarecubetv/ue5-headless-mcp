#include "HeadlessFirstPersonCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

AHeadlessFirstPersonCharacter::AHeadlessFirstPersonCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Standard human-scale FPS collision capsule
	GetCapsuleComponent()->InitCapsuleSize(34.0f, 88.0f);

	// First-person eye-height camera
	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetCapsuleComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(0.0f, 0.0f, BaseEyeZ));
	FirstPersonCamera->bUsePawnControlRotation = true;
	FirstPersonCamera->FieldOfView = 82.0f;

	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = 480.0f;
		MoveComp->MaxFlySpeed = 960.0f;
		MoveComp->BrakingDecelerationWalking = 1800.0f;
		MoveComp->BrakingDecelerationFlying = 2400.0f;
		MoveComp->MaxStepHeight = 48.0f; // Easily climbs the 26cm stone pedestal steps
		MoveComp->SetWalkableFloorAngle(54.0f);
		MoveComp->JumpZVelocity = 480.0f;
		MoveComp->GravityScale = 1.15f;
		MoveComp->AirControl = 0.45f;
		MoveComp->bOrientRotationToMovement = false;
	}
}

void AHeadlessFirstPersonCharacter::BeginPlay()
{
	Super::BeginPlay();
	SetMouseCaptured(true);
}

void AHeadlessFirstPersonCharacter::SetMouseCaptured(bool bCapture)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}

	bCursorReleased = !bCapture;
	PC->bShowMouseCursor = !bCapture;
	if (bCapture)
	{
		FInputModeGameOnly Mode;
		PC->SetInputMode(Mode);
	}
	else
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
}

void AHeadlessFirstPersonCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	APlayerController* PC = Cast<APlayerController>(GetController());
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!PC || !MoveComp)
	{
		return;
	}

	// Toggle HUD overlay (H) for clean screenshots/capture
	if (PC->WasInputKeyJustPressed(EKeys::H))
	{
		bShowHud = !bShowHud;
	}

	// Toggle cursor capture cleanly (Tab releases mouse; clicking recaptures)
	if (PC->WasInputKeyJustPressed(EKeys::Tab))
	{
		SetMouseCaptured(bCursorReleased);
	}
	else if (bCursorReleased && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		SetMouseCaptured(true);
	}

	// Toggle Walk (physics + gravity + collision) vs Fly (free exploration) with F
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		bFlyMode = !bFlyMode;
		MoveComp->SetMovementMode(bFlyMode ? MOVE_Flying : MOVE_Falling);
		if (bFlyMode)
		{
			MoveComp->Velocity = FVector::ZeroVector;
		}
	}

	// Mouse-look when cursor is captured (or while holding right mouse button)
	if (!bCursorReleased || PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		float MouseX = 0.0f;
		float MouseY = 0.0f;
		PC->GetInputMouseDelta(MouseX, MouseY);
		if (!FMath::IsNearlyZero(MouseX) || !FMath::IsNearlyZero(MouseY))
		{
			const float Sensitivity = 0.85f;
			AddControllerYawInput(MouseX * Sensitivity);
			AddControllerPitchInput(-MouseY * Sensitivity);

			// Clamp vertical pitch cleanly
			FRotator CtrlRot = PC->GetControlRotation();
			CtrlRot.Pitch = FMath::ClampAngle(CtrlRot.Pitch, -82.0f, 82.0f);
			PC->SetControlRotation(CtrlRot);
		}
	}

	// Sprint speed scaling
	const bool bSprinting = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	MoveComp->MaxWalkSpeed = bSprinting ? 860.0f : 480.0f;
	MoveComp->MaxFlySpeed = bSprinting ? 1750.0f : 960.0f;

	// Movement axes (WASD + Arrow keys)
	float ForwardInput = 0.0f;
	if (PC->IsInputKeyDown(EKeys::W) || PC->IsInputKeyDown(EKeys::Up))   ForwardInput += 1.0f;
	if (PC->IsInputKeyDown(EKeys::S) || PC->IsInputKeyDown(EKeys::Down)) ForwardInput -= 1.0f;

	float RightInput = 0.0f;
	if (PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Right)) RightInput += 1.0f;
	if (PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::Left))  RightInput -= 1.0f;

	const FRotator ControlRot = PC->GetControlRotation();
	if (bFlyMode)
	{
		const FRotationMatrix RotMat(ControlRot);
		if (!FMath::IsNearlyZero(ForwardInput))
		{
			AddMovementInput(RotMat.GetUnitAxis(EAxis::X), ForwardInput);
		}
		if (!FMath::IsNearlyZero(RightInput))
		{
			AddMovementInput(RotMat.GetUnitAxis(EAxis::Y), RightInput);
		}
		float UpInput = 0.0f;
		if (PC->IsInputKeyDown(EKeys::E) || PC->IsInputKeyDown(EKeys::SpaceBar)) UpInput += 1.0f;
		if (PC->IsInputKeyDown(EKeys::Q) || PC->IsInputKeyDown(EKeys::C))        UpInput -= 1.0f;
		if (!FMath::IsNearlyZero(UpInput))
		{
			AddMovementInput(FVector::UpVector, UpInput);
		}
	}
	else
	{
		const FRotator YawRot(0.0f, ControlRot.Yaw, 0.0f);
		const FRotationMatrix YawMat(YawRot);
		if (!FMath::IsNearlyZero(ForwardInput))
		{
			AddMovementInput(YawMat.GetUnitAxis(EAxis::X), ForwardInput);
		}
		if (!FMath::IsNearlyZero(RightInput))
		{
			AddMovementInput(YawMat.GetUnitAxis(EAxis::Y), RightInput);
		}

		// Jump
		if (PC->WasInputKeyJustPressed(EKeys::SpaceBar))
		{
			Jump();
		}
		else if (PC->WasInputKeyJustReleased(EKeys::SpaceBar))
		{
			StopJumping();
		}
	}

	// Subtle sinusoidal walking head-bob for grounded tactile feel
	if (FirstPersonCamera)
	{
		const float HorizSpeed = GetVelocity().Size2D();
		if (!bFlyMode && MoveComp->IsMovingOnGround() && HorizSpeed > 25.0f)
		{
			const float BobFreq = bSprinting ? 13.0f : 9.2f;
			const float BobAmp = bSprinting ? 4.2f : 2.6f;
			WalkBobPhase += DeltaTime * BobFreq;
			const float TargetZ = BaseEyeZ + FMath::Sin(WalkBobPhase) * BobAmp;
			FVector CamLoc = FirstPersonCamera->GetRelativeLocation();
			CamLoc.Z = FMath::FInterpTo(CamLoc.Z, TargetZ, DeltaTime, 14.0f);
			FirstPersonCamera->SetRelativeLocation(CamLoc);
		}
		else
		{
			FVector CamLoc = FirstPersonCamera->GetRelativeLocation();
			CamLoc.Z = FMath::FInterpTo(CamLoc.Z, BaseEyeZ, DeltaTime, 10.0f);
			FirstPersonCamera->SetRelativeLocation(CamLoc);
		}
	}
}
