using System.IO;
using UnrealBuildTool;

public class PurrEditor : ModuleRules
{
	public PurrEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "DeveloperSettings", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "AnimGraph", "AnimGraphRuntime", "ApplicationCore", "AssetRegistry", "BlueprintGraph", "DesktopPlatform", "DirectoryWatcher", "EnhancedInput", "HTTP", "InputCore", "Json", "Landscape", "PhysicsCore", "Projects", "Purr", "PurrGraph", "Slate", "SlateCore", "TargetPlatform", "ToolMenus", "UnrealEd" });
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Native", "Include"));
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Source", "Purr", "Private"));
	}
}
