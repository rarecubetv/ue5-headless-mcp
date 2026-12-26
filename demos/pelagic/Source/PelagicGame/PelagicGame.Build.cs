using UnrealBuildTool;

public class PelagicGame : ModuleRules
{
	public PelagicGame(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "Pelagic" });
	}
}
