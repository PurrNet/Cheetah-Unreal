#pragma once

#include "CoreMinimal.h"
#include "PurrSaid.h"
#include "UObject/StrongObjectPtr.h"

class UCurveBase;

/** A level's simulated Actors as the match has them. */
struct FPurrLevelText
{
	FString Purr;                       // Starts its match, with the classes it spawns as prefabs
	TArray<FString> Lines;              // For game.fields, after what `purr unreal` wrote: what the plugin's own side of the match reads
	TSet<FString> Needs;                // The plugin's own components they have
	TMap<FString, TArray<uint8>> Files; // Beside the Purr, which names them
	TArray<FPurrSaid> Errors;           // Of the project's code or the level, with warnings
	bool bGood = true;                  // Else it was said why not
};

/** The project's simulated C++ and a level's simulated Actors, built into the match that Play runs (notes/unreal/play.md). */
class PURREDITOR_API FPurrBuild
{
public:
	/** Whether the project or the level has anything simulated. */
	static bool IsWanted(const UWorld* Level);

	/** Builds the match for a level. False where it couldn't, which the Output Log then says. Waits, with its progress shown. */
	static bool Build(UWorld* Level);
	/** How the match Play runs is built: words for purr, each after a space. */
	static FString PlayWords();

	/** Builds it into Built, from the Purr written into Source and Graphs. How: more words for purr, each after a space. Server: builds that program, and no match to play. */
	static bool Build(UWorld* Level, const FString& Source, const FString& Graphs, const FString& Built, const FString& How, const FString& Server = FString());

	/** Builds a dedicated server of a level's match, a program with no Unreal in it, with the project's authenticator beside it (notes/unreal/server.md). Program: without .exe. bPackaged: for packaged games, else for Play. */
	static bool BuildServer(UWorld* Level, const FString& Program, bool bPackaged, bool bLinux = false);

	/** Fields: what `purr unreal` wrote of what the match holds. Named: the curves its Blueprints' graphs name. */
	static FPurrLevelText LevelText(UWorld* Level, const TArray<FString>& Fields, TConstArrayView<TStrongObjectPtr<const UCurveBase>> Named = {});

	/** The levels a match opens or streams, by what the build wrote of it (Fields), that a packaged game with the levels Cooked would lack. */
	static TArray<FString> LeftOut(const TArray<FString>& Fields, const TSet<FString>& Cooked);

	/** What the last build read of the project. A change to any makes the match an older one. */
	static TArray<FPurrRead> Reads;

	/** The folder of the project's C++, read whole. */
	static FString SourceFolder();

	/** For a test: the folder that is, in place of the project's own. */
	static FString OtherSource;
};
