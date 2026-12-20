using UnrealBuildTool;

public class PurrArenaTarget : TargetRules
{
	public PurrArenaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PurrArena");
	}
}
