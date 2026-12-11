// Copyright (c) 2026 ue5-headless-mcp Contributors. Licensed under the MIT License.
// Standalone Game target for packaging HeadlessDemo on Desktop or UE 5.9 Web (Wasm/WebGPU).

using UnrealBuildTool;
using System.Collections.Generic;

public class HeadlessDemoTarget : TargetRules
{
	public HeadlessDemoTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		ExtraModuleNames.AddRange(new string[] { "HeadlessDemo" });
	}
}
