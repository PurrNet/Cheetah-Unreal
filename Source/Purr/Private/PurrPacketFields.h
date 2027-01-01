#pragma once

#include "CoreMinimal.h"

class UPurrMatch;

/**
 * A packet's struct as bytes and back (PurrPackets.h): its UPROPERTYs one after another, each in as few bytes as it needs. One
 * that is Transient or NotReplicated isn't sent, and an editor's own isn't in a packaged game.
 */
class PURR_API FPurrPacketFields
{
public:
	/** What its fields are and are called, which with the struct's name says which type of packet it is. Empty: Why, for one no packet holds. */
	static FString ShapeOf(const UScriptStruct& Struct, FString& Why);

	/** The struct's bytes, at the end of To. False: Why, for a value no packet holds. */
	static bool Write(const UPurrMatch& Match, const UScriptStruct& Struct, const void* From, TArray<uint8>& To, FString& Why);

	/** ...and back. False for bytes Write never made: they're another player's, and nothing in them is believed. */
	static bool Read(const UPurrMatch& Match, const UScriptStruct& Struct, void* To, TConstArrayView<uint8> From);
};
