// MIT Licensed - rarecube
using UnrealBuildTool;

/** Only here because Unreal's packager asks for one. The level and materials are made with the headless MCP editor. */
public class PelagicEditorTarget : TargetRules
{
	public PelagicEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PelagicGame");
	}
}
