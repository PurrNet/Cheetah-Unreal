using UnrealBuildTool;

public class PurrArenaEditorTarget : TargetRules
{
	public PurrArenaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("PurrArena");
	}
}
