#pragma once

#include "CoreMinimal.h"

/**
 * Consensus rooms take the builds registered with their purrnet.dev project: the editor registers what it plays and
 * packages, by purr register, which every engine's builds are registered by (notes/unreal/consensus.md).
 */
class FPurrConsensus
{
public:
	/**
	 * Registers what plays, by its simulation's ID, with the account signed in to Tools > PurrNet > PurrNet Packages. Then
	 * takes why it couldn't be, empty for nothing, on the game thread, perhaps before this returns.
	 */
	static void Register(const FString& Project, const FString& Build, int32 Players, TFunction<void(const FString& Why)> Then);

	/**
	 * Registers the match purr built in Built from Source for a packaged game on System (Windows, Linux, Mac), and sends the
	 * file it's watched with. Waits. Empty, or why not: bRegistered says whether only that file is missing.
	 */
	static FString RegisterPackaged(const FString& Project, const FString& Built, const FString& Source, const FString& System, bool& bRegistered);
};
