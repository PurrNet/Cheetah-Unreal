#pragma once

#include "CoreMinimal.h"

/** Consensus rooms take the builds registered with their purrnet.dev project: the editor registers what it plays and packages (notes/unreal/consensus.md). */
class FPurrConsensus
{
public:
	/**
	 * Registers a build, by its simulation's ID, with the account signed in to Tools > PurrNet > PurrNet Packages, or with
	 * Publisher, a project's token for a build machine, which says for which Platform. Then takes why it couldn't be, empty
	 * for nothing, on the game thread, perhaps before this returns.
	 */
	static void Register(const FString& Project, const FString& Build, int32 Players, const FString& Platform, const FString& Publisher, TFunction<void(const FString& Why)> Then);

	/** Registers the match purr built in Built for a packaged game on System (Windows, Linux, Mac). Waits. Empty, or why it couldn't be. */
	static FString RegisterPackaged(const FString& Project, const FString& Built, const FString& System);

	/** A project with nothing simulated yet, and no Hosting Mode saved, starts with Consensus. */
	static void StartNew();
};
