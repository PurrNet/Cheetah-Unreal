using System.IO;
using System.Linq;
using UnrealBuildTool;

public class Purr : ModuleRules
{
	public Purr(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false; // Files here share names of their own, which Unreal joins where the plugin is committed to Git
		PublicDependencyModuleNames.AddRange(new[] { "AIModule", "Core", "CoreUObject", "DeveloperSettings", "Engine", "InputCore", "NavigationSystem", "PhysicsCore" });
		PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "EngineSettings", "EnhancedInput", "HTTP", "Json", "Projects", "Slate", "SlateCore", "Sockets" });

		// What is simulated C++ itself, which purr reads as a project's own (PurrBuild.cpp, --library)
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "Simulated"));

		// The match's side, built by the framework's own CMake (unreal/native) and loaded by hand (PurrModule.cpp)
		string Native = Path.Combine(PluginDirectory, "Native");
		PrivateIncludePaths.Add(Path.Combine(Native, "Include"));
		string Library = Target.Platform == UnrealTargetPlatform.Win64 ? "purr_unreal.dll"
			: Target.Platform == UnrealTargetPlatform.Mac ? "libpurr_unreal.dylib" : "libpurr_unreal.so";
		RuntimeDependencies.Add(Path.Combine(Native, Target.Platform.ToString(), Library));
		CheckShared(Target);
	}

	// A project's .purr files reach its C++ through headers purr writes of them, before each build once the editor has run
	// here (PurrShared.cpp). Without those, a checkout that lacks the headers only hears that Combat.purr.h isn't there
	static void CheckShared(ReadOnlyTargetRules Target)
	{
		string Project = Target.ProjectFile?.Directory.FullName;
		string Source = Project == null ? null : Path.Combine(Project, "Source");
		if (Source == null || !Directory.Exists(Source) || new[] { ".bat", ".sh" }.Any(End => File.Exists(Path.Combine(Project, "Intermediate", "PurrShared" + End))))
		{
			return;
		}
		string Shared = Directory.EnumerateFiles(Source, "*.purr", SearchOption.AllDirectories).FirstOrDefault(One => One.EndsWith(".purr"));
		if (Shared != null && !Directory.EnumerateFiles(Source, "*.purr.h", SearchOption.AllDirectories).Any())
		{
			throw new BuildException("{0} has no C++ header yet. Run: purr unreal --shared \"{1}\" and commit the .purr.h files it writes. The editor does it by itself once it has opened the project.", Shared, Project);
		}
	}
}
