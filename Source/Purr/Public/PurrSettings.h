#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MatchAuthenticator.h"
#include "PurrSettings.generated.h"

/** Project Settings > Plugins > PurrNet. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PurrNet Cheetah"))
class PURR_API UPurrSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** The public key of the purrnet.dev project this game's matches are counted for. Empty: PurrLay's shared test relay, which isn't for production. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	FString ProjectKey;

	/** The class that checks who may join a match. None: anyone who has the game. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	TSoftClassPtr<UMatchAuthenticator> Authenticator;

	/**
	 * Runs each tick of the match twice, and says in the Output Log where the two came out differently: what would desync
	 * another player's machine. For finding one, as it costs each tick twice. Shipping games never run it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Debug")
	bool bDesyncCheck = false;
};
