using UnrealBuildTool;

public class Pelagic : ModuleRules
{
	public Pelagic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[] { "InputCore", "RenderCore", "RHI", "AudioMixer", "SignalProcessing" });
	}
}
