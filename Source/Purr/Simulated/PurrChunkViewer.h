#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "PurrChunkViewer.generated.h"

/**
 * Keeps the chunks of an endless world around this Actor loaded for the player who owns it, and shows that player what
 * is in them: ON(ChunkLoading) fills one and ON(ChunkUnloading) empties it. Chunks::SetSize says how big they are.
 */
UCLASS(ClassGroup = (Purr), meta = (BlueprintSpawnableComponent))
class PURR_API UPurrChunkViewerComponent : public USimulatedComponent
{
	GENERATED_BODY()

public:
	/** How many chunks each way from the one it's in: 2, 2, 1 is 5 by 5 of them, 3 high. 0 on Z follows one layer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chunks", meta = (ClampMin = 0, ClampMax = 32))
	FIntVector Radius = FIntVector(2, 2, 1);
	/** Which of the worlds apart it's in: it sees its own dimension's chunks alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chunks")
	int32 Dimension = 0;
	/** Whose eyes it is, for an Actor nobody owns or one that's another player's. None is the Actor's owner, from tick to tick. */
	UPROPERTY(BlueprintReadWrite, Category = "Chunks")
	FPlayerID Player;
};
