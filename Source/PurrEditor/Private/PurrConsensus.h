#pragma once

#include "CoreMinimal.h"

/** purrnet.dev wants the file it plays a build's Consensus matches again with: whose, and up to how many bytes. */
struct FPurrReplayOffer
{
	FString Project, Build, Platform, Key, Token; // No Token where it wants none
	int64 Limit = 0;
};

/** Consensus rooms take the builds registered with their purrnet.dev project: the editor registers what it plays and packages (notes/unreal/consensus.md). */
class FPurrConsensus
{
public:
	/**
	 * Registers a build, by its simulation's ID, with the account signed in to Tools > PurrNet > PurrNet Packages, or with
	 * Publisher, a project's token for a build machine, which says for which Platform. Then takes why it couldn't be, empty
	 * for nothing, on the game thread, perhaps before this returns. A packaged game's gives Offer, filled before then.
	 */
	static void Register(const FString& Project, const FString& Build, int32 Players, const FString& Platform, const FString& Publisher, TFunction<void(const FString& Why)> Then, TSharedPtr<FPurrReplayOffer> Offer = nullptr);

	/** Registers the match purr built in Built for a packaged game on System (Windows, Linux, Mac). Waits. Empty, or why it couldn't be. */
	static FString RegisterPackaged(const FString& Project, const FString& Built, const FString& System, FPurrReplayOffer& Offer);

	/** Builds the replay file an Offer asked for from the match's Source, with purr, and sends it. Waits. Empty, or why it isn't there. */
	static FString SendReplay(const FPurrReplayOffer& Offer, const FString& Source, const FString& File);
};
