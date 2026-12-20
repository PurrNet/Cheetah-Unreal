using UnrealBuildTool;

public class PurrNetEditor : ModuleRules
{
	public PurrNetEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Json", "Slate", "SlateCore" });
		PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "FileUtilities", "HTTP", "InputCore", "LevelEditor", "Projects", "Sockets", "ToolMenus", "UnrealEd" });
	}
}
