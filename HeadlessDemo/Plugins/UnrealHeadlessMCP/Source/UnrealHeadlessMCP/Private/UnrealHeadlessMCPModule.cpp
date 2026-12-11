#include "UnrealHeadlessMCPModule.h"
#include "UnrealHeadlessMCPTools.h"

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "HAL/PlatformTime.h"

DEFINE_LOG_CATEGORY(LogUnrealHeadlessMCP);

double FUnrealHeadlessMCPModule::ModuleStartTimeSeconds = 0.0;

void FUnrealHeadlessMCPModule::StartupModule()
{
	ModuleStartTimeSeconds = FPlatformTime::Seconds();

	if (IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get())
	{
		RegisterTools();
		RefreshToolsHandle = McpModule->OnRefreshTools().AddRaw(this, &FUnrealHeadlessMCPModule::RegisterTools);
		GatherInstructionsHandle = McpModule->OnGatherInstructions().AddRaw(this, &FUnrealHeadlessMCPModule::HandleGatherInstructions);
	}
	else
	{
		UE_LOG(LogUnrealHeadlessMCP, Warning, TEXT("ModelContextProtocol module not loaded during UnrealHeadlessMCP startup."));
	}
}

void FUnrealHeadlessMCPModule::ShutdownModule()
{
	if (IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get())
	{
		if (RefreshToolsHandle.IsValid())
		{
			McpModule->OnRefreshTools().Remove(RefreshToolsHandle);
			RefreshToolsHandle.Reset();
		}
		if (GatherInstructionsHandle.IsValid())
		{
			McpModule->OnGatherInstructions().Remove(GatherInstructionsHandle);
			GatherInstructionsHandle.Reset();
		}
		UnregisterTools();
	}
	RegisteredTools.Reset();
}

double FUnrealHeadlessMCPModule::GetStartTimeSeconds()
{
	return ModuleStartTimeSeconds;
}

void FUnrealHeadlessMCPModule::RegisterTools()
{
	IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get();
	if (!McpModule)
	{
		return;
	}

	UnregisterTools();
	RegisteredTools = UE::UnrealHeadlessMCP::CreateHeadlessTools();

	int32 AddedCount = 0;
	for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools)
	{
		if (McpModule->AddTool(Tool))
		{
			++AddedCount;
		}
	}

	UE_LOG(LogUnrealHeadlessMCP, Display, TEXT("Registered %d UnrealHeadlessMCP tools."), AddedCount);
}

void FUnrealHeadlessMCPModule::UnregisterTools()
{
	if (IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get())
	{
		for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools)
		{
			McpModule->RemoveTool(Tool);
		}
	}
	RegisteredTools.Reset();
}

void FUnrealHeadlessMCPModule::HandleGatherInstructions(TArray<FString>& OutInstructions)
{
	OutInstructions.Add(FString::Printf(
		TEXT("%s\nHeadless MCP tools available: headless_status (runtime/RHI/RAM/fork info), headless_inspect_scene (export active world actors & lights as diffable JSON), headless_apply_scene (declarative JSON scene builder with primitives/meshes/lights/save), and headless_shutdown (gracefully exit daemon)."),
		ForkDisclosureText));
}

IMPLEMENT_MODULE(FUnrealHeadlessMCPModule, UnrealHeadlessMCP)
