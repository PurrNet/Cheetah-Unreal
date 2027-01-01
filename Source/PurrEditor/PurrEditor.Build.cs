using System.IO;
using UnrealBuildTool;

public class PurrEditor : ModuleRules
{
	public PurrEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false; // Files here share names of their own, which Unreal joins where the plugin is committed to Git
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "DeveloperSettings", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "AIModule", "AnimGraph", "AnimGraphRuntime", "ApplicationCore", "AssetRegistry", "BlueprintGraph", "Chaos", "DesktopPlatform", "DeveloperToolSettings", "DirectoryWatcher", "EnhancedInput", "GameProjectGeneration", "InputCore", "Json", "Landscape", "MessageLog", "NavigationSystem", "Navmesh", "PhysicsCore", "PlacementMode", "Projects", "PropertyEditor", "Purr", "PurrGraph", "SceneOutliner", "Slate", "SlateCore", "TargetPlatform", "ToolMenus", "UATHelper", "UnrealEd" });
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Native", "Include"));
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Source", "Purr", "Private"));
	}
}
