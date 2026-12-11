#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HeadlessDemoHUD.generated.h"

/**
 * Clean minimal Canvas HUD that displays:
 *  1) Live Metal/DX12 shader compilation progress overlay so the user never stares
 *     at an unexplained black screen during first-launch shader warming.
 *  2) Subtle center reticle and bottom-left controls pill (toggleable with H).
 */
UCLASS()
class HEADLESSDEMO_API AHeadlessDemoHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	int32 PeakShaderJobs = 0;
	double ShaderDoneTime = -1.0;
};
