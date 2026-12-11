// Copyright Epic Games, Inc. All Rights Reserved.
// Independently maintained fork/project target built on Unreal Engine 5.9 under LICENSE.txt.

using UnrealBuildTool;
using System.Collections.Generic;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class HeadlessAIEditorTarget : TargetRules
{
	public HeadlessAIEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		BuildEnvironment = TargetBuildEnvironment.Unique;

		// Keep builds lean for 16 GB laptops & headless AI workers:
		// do NOT compile all 400+ default-on engine plugins or embedded Chromium (CEF3).
		bBuildAllModules = false;
		bAllowEnginePluginsEnabledByDefault = false;
		bCompileCEF3 = false;

		// Skip heavy debug symbol bloat on macOS (saves 30-60 GB disk & prevents 16 GB linker OOMs).
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			DebugInfo = DebugInfoMode.None;
		}

		// Explicitly enable only the core headless MCP + Python + Asset/Scene stack.
		EnablePlugins.AddRange(new string[]
		{
			"ModelContextProtocol",
			"ToolsetRegistry",
			"UnrealHeadlessMCP",
			"PythonScriptPlugin",
			"EditorScriptingUtilities",
			"ContentBrowserAssetDataSource",
			"ContentBrowserClassDataSource",
			"EngineAssetDefinitions",
			"AssetManagerEditor",
			"EditorToolset",
			"FileSystemToolset",
			"BlueprintToolsets",
			"GeometryToolset",
			"SceneCaptureToolset",
			"AutomationTestToolset",
			"PerfToolset",
		});

		ExtraModuleNames.AddRange(new string[] { "HeadlessDemo" });
	}
}
