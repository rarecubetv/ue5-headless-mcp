#include "HeadlessDemoHUD.h"
#include "HeadlessFirstPersonCharacter.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "ShaderCompiler.h"

void AHeadlessDemoHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas || !GEngine)
	{
		return;
	}

	const float ScreenW = Canvas->SizeX;
	const float ScreenH = Canvas->SizeY;

	// Query active shader compilation jobs (available in Development/Editor builds)
	const int32 RemainingShaders = GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : 0;
	if (RemainingShaders > 0)
	{
		PeakShaderJobs = FMath::Max(PeakShaderJobs, RemainingShaders);
		ShaderDoneTime = -1.0;

		const float CardW = FMath::Min(540.0f, ScreenW - 60.0f);
		const float CardH = 112.0f;
		const float CardX = (ScreenW - CardW) * 0.5f;
		const float CardY = (ScreenH - CardH) * 0.5f;

		// Translucent obsidian panel
		FCanvasTileItem BgTile(FVector2D(CardX, CardY), FVector2D(CardW, CardH), FLinearColor(0.025f, 0.032f, 0.055f, 0.88f));
		BgTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(BgTile);

		// Electric cyan top accent stripe
		FCanvasTileItem AccentTile(FVector2D(CardX, CardY), FVector2D(CardW, 3.0f), FLinearColor(0.18f, 0.72f, 1.0f, 0.98f));
		AccentTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(AccentTile);

		UFont* TitleFont = GEngine->GetMediumFont();
		UFont* BodyFont = GEngine->GetSmallFont();

		const FString Title = FString::Printf(TEXT("COMPILING SHADERS (%d REMAINING)"), RemainingShaders);
		DrawText(Title, FLinearColor(0.92f, 0.96f, 1.0f, 1.0f), CardX + 20.0f, CardY + 18.0f, TitleFont, 1.0f, false);

		const FString Sub = TEXT("Screen may appear dark until shaders finish. Cached to DDC for instant future launches.");
		DrawText(Sub, FLinearColor(0.68f, 0.76f, 0.88f, 0.95f), CardX + 20.0f, CardY + 46.0f, BodyFont, 0.95f, false);

		// Progress bar track & fill
		const float BarX = CardX + 20.0f;
		const float BarY = CardY + 78.0f;
		const float BarW = CardW - 40.0f;
		const float BarH = 12.0f;
		const float Progress = (PeakShaderJobs > 0)
			? FMath::Clamp(1.0f - (static_cast<float>(RemainingShaders) / static_cast<float>(PeakShaderJobs)), 0.04f, 0.98f)
			: 0.1f;

		FCanvasTileItem TrackTile(FVector2D(BarX, BarY), FVector2D(BarW, BarH), FLinearColor(0.12f, 0.16f, 0.24f, 0.95f));
		TrackTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(TrackTile);

		FCanvasTileItem FillTile(FVector2D(BarX, BarY), FVector2D(BarW * Progress, BarH), FLinearColor(0.20f, 0.76f, 1.0f, 0.98f));
		FillTile.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(FillTile);
		return;
	}
	else if (PeakShaderJobs > 0)
	{
		const double Now = FPlatformTime::Seconds();
		if (ShaderDoneTime < 0.0)
		{
			ShaderDoneTime = Now;
		}
		if ((Now - ShaderDoneTime) < 2.2)
		{
			const float ToastW = 300.0f;
			const float ToastH = 34.0f;
			const float ToastX = (ScreenW - ToastW) * 0.5f;
			const float ToastY = 24.0f;
			FCanvasTileItem BgTile(FVector2D(ToastX, ToastY), FVector2D(ToastW, ToastH), FLinearColor(0.03f, 0.06f, 0.09f, 0.82f));
			BgTile.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(BgTile);
			DrawText(TEXT("Shaders ready — cached to DDC"), FLinearColor(0.35f, 0.90f, 1.0f, 1.0f), ToastX + 42.0f, ToastY + 9.0f, GEngine->GetSmallFont(), 1.0f, false);
		}
	}

	const AHeadlessFirstPersonCharacter* FpsChar = Cast<AHeadlessFirstPersonCharacter>(GetOwningPawn());
	if (FpsChar && !FpsChar->IsHudVisible())
	{
		return;
	}

	const bool bFly = FpsChar ? FpsChar->IsFlyMode() : false;
	const bool bCursorFree = FpsChar ? FpsChar->IsCursorReleased() : false;

	// Subtle center reticle dot
	if (!bCursorFree)
	{
		const float DotSize = 3.0f;
		FCanvasTileItem Dot(
			FVector2D((ScreenW - DotSize) * 0.5f, (ScreenH - DotSize) * 0.5f),
			FVector2D(DotSize, DotSize),
			FLinearColor(0.85f, 0.94f, 1.0f, 0.45f));
		Dot.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Dot);
	}

	// Minimal translucent bottom-left controls pill
	const FString ModeLabel = bFly ? TEXT("[FLY] ") : TEXT("[WALK]");
	const FString Controls = bFly
		? TEXT("WASD Move · Q/E Down/Up · Shift Fast · F Walk Mode · Tab Cursor · H Hide HUD")
		: TEXT("WASD Move · Shift Sprint · Space Jump · F Fly Mode · Tab Cursor · H Hide HUD");

	const float PillX = 18.0f;
	const float PillH = 30.0f;
	const float PillY = ScreenH - PillH - 18.0f;
	const float PillW = FMath::Min(640.0f, ScreenW - 36.0f);

	FCanvasTileItem PillBg(FVector2D(PillX, PillY), FVector2D(PillW, PillH), FLinearColor(0.02f, 0.025f, 0.045f, 0.68f));
	PillBg.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(PillBg);

	UFont* SmallFont = GEngine->GetSmallFont();
	const FLinearColor ModeColor = bFly ? FLinearColor(0.28f, 0.82f, 1.0f, 1.0f) : FLinearColor(0.95f, 0.68f, 0.48f, 1.0f);
	DrawText(ModeLabel, ModeColor, PillX + 12.0f, PillY + 7.0f, SmallFont, 0.98f, false);
	DrawText(Controls, FLinearColor(0.84f, 0.88f, 0.94f, 0.90f), PillX + 74.0f, PillY + 7.0f, SmallFont, 0.95f, false);
}
