#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "PurrEditorSettings.generated.h"

/** Editor Preferences > Plugins > PurrNet Cheetah: this machine's own, in no one else's project. */
UCLASS(Config = EditorPerProjectUserSettings, meta = (DisplayName = "PurrNet Cheetah"))
class PURREDITOR_API UPurrEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetContainerName() const override { return TEXT("Editor"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** The purr that builds the game. Empty: the one the plugin downloads. */
	UPROPERTY(Config, EditAnywhere, Category = "Build")
	FFilePath PurrPath;

	/** How much of a match the Time Travel window can go back through. 0 keeps none of it. */
	UPROPERTY(Config, EditAnywhere, Category = "Time Travel", meta = (ClampMin = 0, ClampMax = 120, Units = "s"))
	float KeepSeconds = 10;

	/** The next Play goes on with the match from where the last one was stopped, with the code as it is now. It starts afresh, and says why, where the level changed since or others could join that match. */
	UPROPERTY(Config, EditAnywhere, Category = "Play", meta = (DisplayName = "Resume the match in the next Play"))
	bool bResumeMatch = false;

	/** The next Play starts the match from its start, once. */
	UFUNCTION(CallInEditor, Category = "Play")
	void DiscardSavedMatch();

	/** Say in a simulated Actor's Details what the match takes of each of its components. The Outliner's mark is a column, which its header hides. */
	UPROPERTY(Config, EditAnywhere, Category = "Hints", meta = (DisplayName = "Hint in Details"))
	bool bHintInDetails = true;

	/** The Profiler window's Record button, as it was left. */
	UPROPERTY(Config)
	bool bRecordProfile = true;
};
