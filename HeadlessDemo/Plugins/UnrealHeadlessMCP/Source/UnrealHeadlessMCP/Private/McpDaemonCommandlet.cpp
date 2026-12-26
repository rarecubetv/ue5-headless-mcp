#include "McpDaemonCommandlet.h"
#include "UnrealHeadlessMCPModule.h"

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"

#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/Parse.h"
#include "RHI.h"

UMcpDaemonCommandlet::UMcpDaemonCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
	ShowErrorCount = false;
	// Exit with what Main() returns: by default the engine turns a 0 into 1 when anything logged an error,
	// and the slim editor always logs a few harmless ones about left-out content while it starts.
	UseCommandletResultAsExitCode = true;
}

int32 UMcpDaemonCommandlet::Main(const FString& Params)
{
	GIsRunning = true;

	const TCHAR* FullCmdLine = FCommandLine::Get();

	uint32 Port = UE::ModelContextProtocol::GetServerPortNumber();
	if (!FParse::Value(*Params, TEXT("Port="), Port))
	{
		FParse::Value(FullCmdLine, TEXT("Port="), Port);
	}

	FString UrlPath = UE::ModelContextProtocol::GetServerUrlPath();
	if (!FParse::Value(*Params, TEXT("UrlPath="), UrlPath))
	{
		FParse::Value(FullCmdLine, TEXT("UrlPath="), UrlPath);
	}
	if (UrlPath.IsEmpty())
	{
		UrlPath = TEXT("/mcp");
	}

	float TickHz = 20.0f;
	if (!FParse::Value(*Params, TEXT("TickHz="), TickHz))
	{
		FParse::Value(FullCmdLine, TEXT("TickHz="), TickHz);
	}
	TickHz = FMath::Clamp(TickHz, 2.0f, 120.0f);
	const float TickInterval = 1.0f / TickHz;

	// Load requested map or ensure a clean editable world exists for declarative scene tools.
	FString MapPath;
	if ((FParse::Value(*Params, TEXT("Map="), MapPath) || FParse::Value(FullCmdLine, TEXT("Map="), MapPath)) && !MapPath.IsEmpty())
	{
		UE_LOG(LogUnrealHeadlessMCP, Display, TEXT("Loading map: %s"), *MapPath);
		if (!FEditorFileUtils::LoadMap(MapPath, /*bLoadAsTemplate=*/false, /*bShowProgress=*/false))
		{
			UE_LOG(LogUnrealHeadlessMCP, Error, TEXT("Could not load map: %s"), *MapPath);
			return 1;
		}
	}
	else if (GEditor && !GEditor->GetEditorWorldContext().World())
	{
		GEditor->NewMap(/*bIsPartitionedWorld=*/false);
	}

	IModelContextProtocolModule* McpModule = IModelContextProtocolModule::Get();
	if (!McpModule)
	{
		UE_LOG(LogUnrealHeadlessMCP, Error, TEXT("ModelContextProtocol module is unavailable. Ensure ModelContextProtocol plugin is enabled."));
		return 1;
	}

	// Ensure the server is bound to the exact requested Port (restart if auto-started on a different port).
	FModelContextProtocolServer* Server = McpModule->GetServer();
	if (Server && Server->IsRunning() && Server->GetPort() != Port)
	{
		UE_LOG(LogUnrealHeadlessMCP, Display, TEXT("Restarting MCP server from port %u -> requested port %u..."), Server->GetPort(), Port);
		McpModule->StopServer();
		Server = nullptr;
	}
	if (!Server || !Server->IsRunning())
	{
		McpModule->StartServer(Port, UrlPath);
		Server = McpModule->GetServer();
	}

	if (!Server || !Server->IsRunning())
	{
		UE_LOG(LogUnrealHeadlessMCP, Error, TEXT("Failed to start MCP HTTP server on port %u (path %s)."), Port, *UrlPath);
		return 1;
	}

	// Refresh tools so all loaded plugins & toolsets are published before printing ready banner.
	McpModule->RefreshTools();

	const FString RhiName = GDynamicRHI ? FString(GDynamicRHI->GetName()) : TEXT("NullRHI");
	const FString EngineVer = FEngineVersion::Current().ToString();
	const FString ServerUrl = Server->GetUrl();
	const int32 ToolCount = McpModule->GetTools().Num();

	// Single clean startup banner (LogToConsole=true mirrors UE_LOG to stdout without duplicating).
	const FString Banner = FString::Printf(
		TEXT("\n================================================================================\n")
		TEXT("  ue5-headless-mcp Daemon (UE %s)\n")
		TEXT("  NOTICE: %s\n")
		TEXT("  MCP Endpoint : %s\n")
		TEXT("  RHI Mode     : %s\n")
		TEXT("  Tools Ready  : %d\n")
		TEXT("  Tick Rate    : %.0f Hz (idle-throttled)\n")
		TEXT("  Press Ctrl+C or call MCP tool `headless_shutdown` to stop.\n")
		TEXT("================================================================================\n"),
		*EngineVer,
		FUnrealHeadlessMCPModule::ForkDisclosureText,
		*ServerUrl,
		*RhiName,
		ToolCount,
		TickHz);

	UE_LOG(LogUnrealHeadlessMCP, Display, TEXT("%s"), *Banner);

	double LastTickTime = FPlatformTime::Seconds();
	while (!IsEngineExitRequested())
	{
		const double Now = FPlatformTime::Seconds();
		const float DeltaTime = FMath::Clamp(static_cast<float>(Now - LastTickTime), 0.001f, 0.25f);
		LastTickTime = Now;

		CommandletHelpers::TickEngine(nullptr, DeltaTime);

		const double Elapsed = FPlatformTime::Seconds() - Now;
		const double SleepSeconds = static_cast<double>(TickInterval) - Elapsed;
		if (SleepSeconds > 0.001)
		{
			FPlatformProcess::Sleep(static_cast<float>(SleepSeconds));
		}
	}

	UE_LOG(LogUnrealHeadlessMCP, Display, TEXT("ue5-headless-mcp daemon shutting down cleanly..."));
	McpModule->StopServer();
	GIsRunning = false;
	return 0;
}
