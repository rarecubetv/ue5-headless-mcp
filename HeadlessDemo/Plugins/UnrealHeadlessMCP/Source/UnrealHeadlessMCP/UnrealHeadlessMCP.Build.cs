using UnrealBuildTool;

public class UnrealHeadlessMCP : ModuleRules
{
	public UnrealHeadlessMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ModelContextProtocol"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd",
			"Json",
			"JsonUtilities",
			"RHI",
			"Projects",
			"MeshDescription",
			"StaticMeshDescription"
		});
	}
}
