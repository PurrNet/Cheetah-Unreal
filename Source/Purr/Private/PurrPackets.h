#pragma once

#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "purr_unreal.h"

/**
 * The packets one player's machine sends others' outside the match (UPurrMatch::SendPacket): who hears each type here, C++ by
 * Subscribe and a Blueprint by its On Packet events, and what was last asked of the match's side.
 */
class FPurrPackets
{
public:
	explicit FPurrPackets(UPurrMatch& InOwner) : Owner(InOwner) {}

	/** The game is loaded: its types have numbers from now on, and it's told what is heard. */
	void Begin(purr_unreal_match* InMatch) { Match = InMatch; Run++; Told.Reset(); }
	void End() { Match = nullptr; }

	void Hear(const UScriptStruct& Struct, const TSharedRef<Purr::FPacketHearer>& Hearer);
	/** Method: none for each of the object's. */
	void Forget(const UScriptStruct& Struct, const UObject* Of, const ANSICHAR* Kind, const void* Method);
	/** Players: null for everyone else. */
	bool Send(const UScriptStruct& Struct, const void* Value, const TConstArrayView<FPlayerID>* Players);

	/** After each frame of the match's: hands each packet that came to who hears it. */
	void Frame();

private:
	enum class ESaid : uint8 { NoMatch, Nobody, Value, Count };
	struct FType
	{
		TWeakObjectPtr<const UScriptStruct> Struct;
		uint32 Number = 0;                // In the game that runs, 0 where it can't have one...
		int32 Run = 0;                    // ...which this one is
		const FProperty* First = nullptr; // A structure changed in the editor has other fields by the same name
		TArray<TSharedRef<Purr::FPacketHearer>> Hearers;
		bool bDrawn = false;              // A Blueprint that is here hears it
		bool bLeftOut = false;            // This machine hears as many types as it can without it, which was said
		double Said[int32(ESaid::Count)] = {};
	};
	struct FDrawn // An On Packet event of a Blueprint's
	{
		TWeakObjectPtr<UClass> Class;
		FName Function;
		const UScriptStruct* Struct;
		TWeakObjectPtr<UObject> Here; // One of the class's that hears it now
	};

	FType& TypeOf(const UScriptStruct& Struct);
	bool Numbered(FType& Type);
	void FindDrawn();
	bool IsHere(const UObject* Object) const;
	void Tell();
	void Hand(FType& Type, FPlayerID Sender, TConstArrayView<uint8> Bytes);
	static FString NameOf(const UScriptStruct& Struct);
	/** Once in a while, as code that sends each frame would fill the log. */
	static bool MaySay(FType& Type, ESaid What);

	UPurrMatch& Owner;
	purr_unreal_match* Match = nullptr;
	int32 Run = 0; // Which game this is, counted
	TArray<TUniquePtr<FType>> Types;
	TArray<FDrawn> Drawn;
	TOptional<TArray<uint32>> Told; // What this machine hears, as the match's side has it
};
