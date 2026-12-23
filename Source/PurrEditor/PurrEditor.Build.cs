using System.IO;
using UnrealBuildTool;

public class PurrEditor : ModuleRules
{
	public PurrEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "DeveloperSettings", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "AnimGraph", "AnimGraphRuntime", "ApplicationCore", "AssetRegistry", "BlueprintGraph", "DesktopPlatform", "DeveloperToolSettings", "DirectoryWatcher", "EnhancedInput", "GameProjectGeneration", "HTTP", "InputCore", "Json", "Landscape", "MessageLog", "PhysicsCore", "PlacementMode", "Projects", "PropertyEditor", "Purr", "PurrGraph", "SceneOutliner", "Slate", "SlateCore", "TargetPlatform", "ToolMenus", "UATHelper", "UnrealEd" });
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Native", "Include"));
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Source", "Purr", "Private"));
	}
}
