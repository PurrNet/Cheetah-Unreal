#pragma once

#include "CoreMinimal.h"

class ASimulatedActor;

/** The project's simulated C++ and a level's simulated Actors, built into the match that Play runs (notes/unreal/play.md). */
class PURREDITOR_API FPurrBuild
{
public:
	/** Whether the project or the level has anything simulated. */
	static bool IsWanted(const UWorld* Level);

	/** Builds the match for a level. False where it couldn't, which the Output Log then says. Waits, with its progress shown. */
	static bool Build(UWorld* Level);

	/** Builds it into Built, from the Purr written into Source and Graphs. How: more words for purr, each after a space. Server: builds that program, and no match to play. */
	static bool Build(UWorld* Level, const FString& Source, const FString& Graphs, const FString& Built, const FString& How, const FString& Server = FString());

	/** Builds a dedicated server of a level's match, a program with no Unreal in it (notes/unreal/server.md). Program: without .exe. bPackaged: for packaged games, else for Play. */
	static bool BuildServer(UWorld* Level, const FString& Program, bool bPackaged, bool bLinux = false);

	/**
	 * A level's simulated Actors as the Purr that starts its match, and the classes it spawns as prefabs. Fields: what
	 * `purr unreal` wrote of what the match holds. Classes: gets a line for each prefab's class, as FPurrMirror reads them.
	 * Own: the plugin's own components that they have.
	 */
	static FString LevelText(UWorld* Level, const TArray<FString>& Fields, TArray<FString>& Classes, TSet<FString>& Own);

	/** The folder of the project's C++, read whole. */
	static FString SourceFolder();
};
