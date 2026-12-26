#pragma once

#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogUnrealHeadlessMCP, Log, All);

class FUnrealHeadlessMCPModule : public IModuleInterface
{
public:
	static constexpr const TCHAR* ForkDisclosureText =
		TEXT("ue5-headless-mcp is an independently maintained build kit and MCP plugin for Unreal Engine 5.9, not affiliated with or endorsed by Epic Games. Unreal Engine is governed by the Unreal Engine EULA (LICENSE.txt).");

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static double GetStartTimeSeconds();

private:
	void RegisterTools();
	void UnregisterTools();
	void HandleGatherInstructions(TArray<FString>& OutInstructions);

	TArray<TSharedRef<struct IModelContextProtocolTool>> RegisteredTools;
	FDelegateHandle RefreshToolsHandle;
	FDelegateHandle GatherInstructionsHandle;
	static double ModuleStartTimeSeconds;
};
