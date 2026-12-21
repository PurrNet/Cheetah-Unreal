using System.IO;
using UnrealBuildTool;

public class Purr : ModuleRules
{
	public Purr(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "DeveloperSettings", "Engine", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "EnhancedInput", "Projects", "Slate", "SlateCore" });

		// What is simulated C++ itself, which purr reads as a project's own (PurrBuild.cpp, --library)
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Simulated"));

		// The match's side, built by the framework's own CMake (unreal/native) and loaded by hand (PurrModule.cpp)
		string Native = Path.Combine(PluginDirectory, "Native");
		PrivateIncludePaths.Add(Path.Combine(Native, "Include"));
		string Library = Target.Platform == UnrealTargetPlatform.Win64 ? "purr_unreal.dll"
			: Target.Platform == UnrealTargetPlatform.Mac ? "libpurr_unreal.dylib" : "libpurr_unreal.so";
		RuntimeDependencies.Add(Path.Combine(Native, Target.Platform.ToString(), Library));
	}
}
