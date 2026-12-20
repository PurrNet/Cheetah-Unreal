using UnrealBuildTool;

public class PurrArena : ModuleRules
{
	public PurrArena(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new[] { "ApplicationCore", "Core", "CoreUObject", "Engine", "InputCore", "Purr", "Slate", "SlateCore" });
	}
}
