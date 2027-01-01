#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "purr_unreal.h"

PURR_API DECLARE_LOG_CATEGORY_EXTERN(LogPurr, Log, All);

class FPurrModule : public IModuleInterface
{
public:
	// The match's functions, loaded the first time they're asked for. Null, and OutWhy says what to do, where they
	// can't be. The library stays loaded for the process's life, as the match's threads may outlive a game
	PURR_API static const purr_unreal_api* Native(FString& OutWhy);
	// The editor's: logs an error the game's code met, by the node of the Blueprint or the line of the C++ it is of
	PURR_API static TFunction<void(const FString& Text, const FString& File, int32 Line)> SayAt;
};
