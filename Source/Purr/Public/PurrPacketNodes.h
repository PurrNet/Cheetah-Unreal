#pragma once

#include "CoreMinimal.h"
#include "Engine/DynamicBlueprintBinding.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Simulated.h"
#include "PurrPacketNodes.generated.h"

// UPurrMatch's SendPacket and Subscribe as Blueprint nodes: Send Packet, and an On Packet event for each type (PurrGraph's
// K2Node_PacketEvent.h), which any Blueprint that lives in a game may have.

/** An On Packet event of a Blueprint's: what it hears, and the function it was compiled to. */
USTRUCT()
struct FPurrPacketHandler
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UScriptStruct> Packet;

	UPROPERTY()
	FName Function;
};

/** Those of one Blueprint, which its class keeps in a packaged game too. */
UCLASS()
class PURR_API UPurrPacketHandlers : public UDynamicBlueprintBinding
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FPurrPacketHandler> Handlers;
};

/** Packets between the players' machines, outside the match, as nodes. */
UCLASS()
class PURR_API UPurrPacketNodes : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Sends a packet from this machine to every other player's, outside the match: for a voice chat, a cursor, typing. Wire a structure
	 * made in the editor, or a C++ struct that derives from FMatchPacket. Their On Packet event for that structure gets it. It may be lost, and
	 * nothing in the match may hang on it. At most 512 bytes, and 60 a second of each type. False where it wasn't sent, and the
	 * Output Log says why.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Packets", meta = (CustomStructureParam = "Packet", WorldContext = "WorldContextObject", Keywords = "purr cheetah voice chat unreliable network message rpc"))
	static bool SendPacket(const UObject* WorldContextObject, const int32& Packet) { checkNoEntry(); return false; }
	DECLARE_FUNCTION(execSendPacket);

	/** Sends a packet to one player's machine alone, as Send Packet does to everyone else's. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Packets", meta = (CustomStructureParam = "Packet", WorldContext = "WorldContextObject", Keywords = "purr cheetah voice chat unreliable network message rpc whisper"))
	static bool SendPacketToPlayer(const UObject* WorldContextObject, const int32& Packet, FPlayerID Player) { checkNoEntry(); return false; }
	DECLARE_FUNCTION(execSendPacketToPlayer);

	/** Sends a packet to these players' machines, as Send Packet does to everyone else's: a team's voice chat. An empty array is nobody. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Packets", meta = (CustomStructureParam = "Packet", WorldContext = "WorldContextObject", Keywords = "purr cheetah voice chat unreliable network message rpc team"))
	static bool SendPacketToPlayers(const UObject* WorldContextObject, const int32& Packet, const TArray<FPlayerID>& Players) { checkNoEntry(); return false; }
	DECLARE_FUNCTION(execSendPacketToPlayers);
};
