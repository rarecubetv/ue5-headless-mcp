#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HeadlessDemoGameMode.generated.h"

/**
 * Lightweight playable GameMode for exploring AI-generated scenes immediately
 * with WASD + Q/E + mouse-look (ADefaultPawn).
 */
UCLASS()
class HEADLESSDEMO_API AHeadlessDemoGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHeadlessDemoGameMode();
};
