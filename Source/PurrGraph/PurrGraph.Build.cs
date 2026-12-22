using System.IO;
using UnrealBuildTool;

/// <summary>The graph nodes a project's Blueprints hold. Apart from PurrEditor, so a game run without the editor loads them too.</summary>
public class PurrGraph : ModuleRules
{
	public PurrGraph(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "BlueprintGraph", "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[] { "GraphEditor", "KismetCompiler", "Purr", "SlateCore", "UnrealEd" });
		PrivateIncludePaths.Add(Path.Combine(PluginDirectory, "Source", "Purr", "Private"));
	}
}
