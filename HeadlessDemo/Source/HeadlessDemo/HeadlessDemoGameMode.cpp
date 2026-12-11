#include "HeadlessDemoGameMode.h"
#include "GameFramework/DefaultPawn.h"

AHeadlessDemoGameMode::AHeadlessDemoGameMode()
{
	DefaultPawnClass = ADefaultPawn::StaticClass();
}
