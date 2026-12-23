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

	/** The Profiler window's Record button, as it was left. */
	UPROPERTY(Config)
	bool bRecordProfile = true;
};
