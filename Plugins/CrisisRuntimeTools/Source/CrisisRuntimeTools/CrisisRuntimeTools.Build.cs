using UnrealBuildTool;

public class CrisisRuntimeTools : ModuleRules
{
	public CrisisRuntimeTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" , "Niagara", "NavigationSystem", "AIModule", "UMG", "SlateCore", "Slate" });
	}
}
