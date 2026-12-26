// Pelagic, the web game. MIT Licensed - rarecube
// Everything a dolphin does not need is left out of the build, so the page has less to download.

using UnrealBuildTool;

public class PelagicTarget : TargetRules
{
	public PelagicTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		BuildEnvironment = TargetBuildEnvironment.Unique;
		ExtraModuleNames.Add("PelagicGame");

		bBuildAllModules = false;
		bAllowEnginePluginsEnabledByDefault = false;
		bUseAdaptiveUnityBuild = false;
		bWithServerCode = false;
		bCompileCEF3 = false;
		bCompileRecast = false;
		bCompileNavmeshSegmentLinks = false;
		bCompileNavmeshClusterLinks = false;
		bUseGameplayDebugger = false;
		bUseGameplayDebuggerCore = false;
		bCompileIoStoreOnDemand = false;
		DebugInfo = DebugInfoMode.None;
		GlobalDefinitions.Add("UE_WITH_CVAR_HELP_TEXT=0");
	}
}
