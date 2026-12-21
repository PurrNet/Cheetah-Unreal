#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MatchAuthenticator.h"
#include "PurrSettings.generated.h"

/** Who runs the matches this game opens to others. */
UENUM()
enum class EPurrHostingMode : uint8
{
	/** The machine that opens a match runs it for everyone, and it ends when that machine leaves. */
	PlayerHosted,
	/** Every player's machine runs the match and PurrLay puts their inputs in order, so it goes on when whoever opened it leaves. */
	Consensus,
};

/** Project Settings > Plugins > PurrNet Cheetah. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PurrNet Cheetah"))
class PURR_API UPurrSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** The public key of the purrnet.dev project this game's matches are counted for. Empty: PurrLay's shared test relay, which isn't for production. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	FString ProjectKey;

	/** Who runs the matches this game opens. Consensus needs a Project Key, and takes the builds registered with that project: Play and packaging register them with the account signed in to Tools > PurrNet > PurrNet Packages. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	EPurrHostingMode HostingMode = EPurrHostingMode::PlayerHosted;

	/** Where a Consensus match runs, by the name PurrLay gives the region, such as france. Empty: the region that answers this player first. */
	UPROPERTY(Config, EditAnywhere, Category = "Online", meta = (EditCondition = "HostingMode == EPurrHostingMode::Consensus"))
	FString Region;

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
