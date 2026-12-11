using UnrealBuildTool;

public class UnrealHeadlessMCP : ModuleRules
{
	public UnrealHeadlessMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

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
			"AssetTools",
			"ImageWrapper",
			"Json",
			"JsonUtilities",
			"RHI",
			"Projects",
			"MeshDescription",
			"StaticMeshDescription"
		});
	}
}
