#include "HeadlessDemoGameMode.h"
#include "HeadlessDemoHUD.h"
#include "HeadlessFirstPersonCharacter.h"

AHeadlessDemoGameMode::AHeadlessDemoGameMode()
{
	DefaultPawnClass = AHeadlessFirstPersonCharacter::StaticClass();
	HUDClass = AHeadlessDemoHUD::StaticClass();
}
