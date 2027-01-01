#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MatchAuthenticator.h"
#include "PurrSettings.generated.h"

/** Who runs this game's matches. */
UENUM()
enum class EPurrHostingMode : uint8
{
	/** The machine that opens a match runs it for everyone, and it ends when that machine leaves. */
	PlayerHosted,
	/** Every player's machine runs the match and PurrLay puts their inputs in order, so it goes on when whoever opened it leaves. */
	Consensus,
	/** A server you deploy runs the matches, and players join it. Open has nothing to open. */
	DedicatedServer,
	/** One player and no network. Start starts the match, and nobody can join it. */
	SinglePlayer,
};

/** How players' machines keep up with the match. */
UENUM()
enum class EPurrPrediction : uint8
{
	/** Little or no input delay: a client guesses the other players' inputs, and runs ticks again when a guess was wrong. */
	Rollback,
	/** Never guesses. Input is delayed until it reaches the host in time. */
	Delay,
	/** Predicts the Actors this player owns and those attached to them, and shows everything else from the host's confirmed ticks. */
	Owned,
};

/** How a player who joins a Consensus match under way gets its state. */
UENUM(BlueprintType)
enum class EPurrLateJoiners : uint8
{
	/** Their machine plays every tick since the start itself, so a cheater can't give them a false state. If that would take longer than Late Join Limit, they take a player's copy instead. */
	Checked,
	/** The same with no time limit: they never take a copy, however long the join takes. */
	AlwaysChecked,
	/** They take a player's copy right away, for the fastest joins. */
	NeverChecked,
};

/** The games that the start flags name. A game neither names is in no match until its own code calls UPurrMatch. */
UENUM(meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EPurrStartFlags : uint8
{
	None = 0 UMETA(Hidden),
	/** The editor, when you press Play. */
	Editor = 1,
	/** Another game of this project beside the editor: Play as Standalone Game, a further player with a process of its own, or the editor's program run with -game. */
	StandaloneGame = 2,
	/** A packaged game with a window. */
	ClientBuild = 4,
	/** A packaged game that draws nothing: a server's, or one run with -nullrhi. */
	ServerBuild = 8,
};

/** Project Settings > Plugins > PurrNet Cheetah. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PurrNet Cheetah"))
class PURR_API UPurrSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Ticks a second. Match::DeltaTime() is one tick. The next Play or package has it, and every machine in a match needs a build with the same. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "1", ClampMax = "1000", UIMin = "10", UIMax = "120"))
	int32 TickRate = 60;

	/** The most players in a match. Network traffic grows with the square of it. Players need builds with the same value to play together. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "1", ClampMax = "65536", UIMin = "1", UIMax = "64"))
	int32 MaxPlayers = 16;

	/** How many seconds a player can go silent before they're dropped from the match, and how long players wait for a silent host. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "2", ClampMax = "3600", UIMin = "2", UIMax = "60", Units = "s"))
	int32 Timeout = 5;

	/** How a player who joins a Consensus match under way gets its state. Each player's machine goes by its own. UPurrMatch::SetLateJoiners changes it for the next join. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (EditCondition = "HostingMode == EPurrHostingMode::Consensus"))
	EPurrLateJoiners LateJoiners = EPurrLateJoiners::Checked;

	/** With Late Joiners at Checked, how many seconds a joining player's machine may take to play the match from its start. If it would take longer, they take a player's copy of the match instead. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "1", ClampMax = "3600", UIMin = "5", UIMax = "120", Units = "s", EditCondition = "HostingMode == EPurrHostingMode::Consensus && LateJoiners == EPurrLateJoiners::Checked"))
	int32 LateJoinLimit = 20;

	/** When the host leaves, another player's machine takes the match over. It can only restore what that player could see, so leave it off in a game that hides state from players. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (EditCondition = "HostingMode == EPurrHostingMode::PlayerHosted"))
	bool bHostMigration = false;

	/** Giving an Actor an owner, or taking it away, does the same for the simulated Actors attached to it. Turn it off to give each one its own. */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	bool bPropagateOwnership = true;

	/** How far back Match::Rewind can look, for lag compensation. 0 keeps no history. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "0", UIMax = "1", Units = "s"))
	float MaxRewind = 0;

	/** How clients keep up with the match. Rollback predicts everything, Delay nothing, and Owned what the player owns. Every machine in a match needs a build with the same. */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	EPurrPrediction Prediction = EPurrPrediction::Rollback;

	/** How far from this player's Actors a client predicts. Actors farther away show their last confirmed state. 0 predicts everything. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "0", UIMax = "20000", Units = "cm", EditCondition = "Prediction == EPurrPrediction::Rollback"))
	float PredictionRange = 0;

	/** Players hear each other's inputs a little before the tick they're for, as they reach the host or the relay. Clients then guess less and other players look more up to date. Turn it off in a game where a changed client that sees an input a moment early would be unfair. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (EditCondition = "Prediction == EPurrPrediction::Rollback"))
	bool bEarlyInputs = true;

	/** How softly Actors move to their right place after a wrong prediction. 1 adapts to the player's ping, 2 takes twice as long, 0 jumps at once. Changes only what this machine shows. UPurrMatch::SetCorrectionSmoothing changes it while playing. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "0", UIMin = "0", UIMax = "4"))
	float CorrectionSmoothing = 1;

	/** Runs the simulation on its own thread, so a slow tick doesn't hold up the frame. What you see is one frame later, or more while ticks are slow. UPurrMatch::SetSeparateThread changes it while playing. */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	bool bSeparateThread = false;

	/** Keeps Unreal's own collision on simulated Actors, beside the match's. Off, many of them cost Unreal far less to move, and your own line traces, overlaps and clicks don't hit them: the match's still do. A component can turn its own back on from BeginPlay, as a ragdoll does. */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	bool bUnrealCollision = true;

	/** The public key of the purrnet.dev project this game's matches are counted for. Empty: rooms for testing alone, which a packaged game's Consensus matches can't open. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	FString ProjectKey;

	/** Who runs this game's matches. Consensus works without a Project Key while you play in the editor. A packaged game needs one, and its build registered with that project: Play and packaging register them with the account signed in to Tools > PurrNet > PurrNet Packages. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	EPurrHostingMode HostingMode = EPurrHostingMode::Consensus;

	/** Where a Consensus match runs, by the name PurrLay gives the region, such as france. Empty: the region that answers this player first. */
	UPROPERTY(Config, EditAnywhere, Category = "Online", meta = (EditCondition = "HostingMode == EPurrHostingMode::Consensus"))
	FString Region;

	/** The class that checks who may join a match. None: anyone who has the game. */
	UPROPERTY(Config, EditAnywhere, Category = "Online")
	TSoftClassPtr<UMatchAuthenticator> Authenticator;

	/** The games that start a level's match by themselves, as its server. With the client flags too, a game runs the match and plays in it. Without them it runs the match with no player of its own. A game neither names is in no match until your code calls UPurrMatch: clear them for a game whose menu opens its matches. */
	UPROPERTY(Config, EditAnywhere, Category = "Testing", meta = (Bitmask, BitmaskEnum = "/Script/Purr.EPurrStartFlags"))
	int32 StartServerFlags = int32(EPurrStartFlags::Editor) | int32(EPurrStartFlags::ServerBuild);

	/** The games that join that match by themselves. In Single Player and Consensus nobody hosts, so either flag starts it: with Consensus, whoever comes first opens your own test room and the others join it. */
	UPROPERTY(Config, EditAnywhere, Category = "Testing", meta = (Bitmask, BitmaskEnum = "/Script/Purr.EPurrStartFlags"))
	int32 StartClientFlags = int32(EPurrStartFlags::Editor) | int32(EPurrStartFlags::StandaloneGame) | int32(EPurrStartFlags::ClientBuild);

	/** Where the games that Start Client Flags name join the dedicated server. 127.0.0.1 is this computer, where Play runs it as Start Server Flags name the editor. */
	UPROPERTY(Config, EditAnywhere, Category = "Testing", meta = (EditCondition = "HostingMode == EPurrHostingMode::DedicatedServer"))
	FString ServerAddress = TEXT("127.0.0.1");

	/** The port that server listens on. */
	UPROPERTY(Config, EditAnywhere, Category = "Testing", meta = (ClampMin = "1", ClampMax = "65535", EditCondition = "HostingMode == EPurrHostingMode::DedicatedServer"))
	int32 ServerPort = 7777;

	/**
	 * Runs each tick of the match twice, and says in the Output Log where the two came out differently: what would desync
	 * another player's machine. For finding one, as it costs each tick twice. Shipping games never run it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Debug")
	bool bDesyncCheck = false;

	/** Sends PurrNet anonymous usage data, such as Cheetah's version and how many players a match has. Never names, room codes or anything a player types. Packaged games send it too. */
	UPROPERTY(Config, EditAnywhere, Category = "Privacy")
	bool bSendTelemetry = true;
};
