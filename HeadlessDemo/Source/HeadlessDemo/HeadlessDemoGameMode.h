#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HeadlessDemoGameMode.generated.h"

/**
 * Playable First-Person GameMode for exploring AI-generated scenes immediately
 * with real collision, gravity, stair climbing, jump, sprint, Walk/Fly toggle,
 * and a live shader-compilation progress HUD.
 */
UCLASS()
class HEADLESSDEMO_API AHeadlessDemoGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHeadlessDemoGameMode();
};
