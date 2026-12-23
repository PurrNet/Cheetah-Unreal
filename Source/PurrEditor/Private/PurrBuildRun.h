#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
#include "PurrBlueprints.h"
#include "UObject/StrongObjectPtr.h"

class UWorld;

/** A level of the project by its package's name, read from the editor's where it's open there. World is null where there is none. */
class FPurrLevel
{
public:
	explicit FPurrLevel(const FString& Name);
	~FPurrLevel();
	FPurrLevel(const FPurrLevel&) = delete;
	UWorld* World() const { return Is.Get(); }

private:
	TStrongObjectPtr<UWorld> Is;
	bool bMade = false; // For this reader, whose it is to let go of
};

/** One run of purr. */
class FPurrProgram
{
public:
	FPurrProgram() = default;
	FPurrProgram(const FPurrProgram&) = delete;
	~FPurrProgram(); // Ends it where it runs yet

	bool Start(const FString& Purr, const FString& Words);
	/** Where copies of the project's own .purr files are: what's wrong in one is said of the file itself. */
	FString Staged;
	bool Runs();
	/** What it said goes to the Output Log. Whether it did its work. */
	bool End(const FPurrBlueprints& Blueprints);

private:
	FProcHandle Process;
	void* Read = nullptr;
	void* Write = nullptr;
	TArray<uint8> Said;
};

/** A match being built, a step at a time: Play waits for one (FPurrBuild), and one goes on beside a match that runs (FPurrReload). */
class FPurrBuildRun
{
public:
	bool Start(const FString& Purr, UWorld* Level, const FString& From, const FString& Drawn, const FString& To, const FString& How, const FString& Server = FString());
	/** Whether there's more to wait for. */
	bool Step();
	bool IsLast() const { return bLast; }
	bool IsBuilt() const { return bBuilt; }

private:
	/** The match's own classes out of the project's C++ and Blueprints. */
	bool Lower();
	bool WriteLevel();
	bool WriteFiles(const TMap<FString, TArray<uint8>>& Files) const;

	FPurrBlueprints Blueprints;
	FPurrProgram Program;
	TWeakObjectPtr<UWorld> Level;
	FString Purr, From, To, How, Server;
	FString Lowers;       // What purr is asked for them
	TSet<FString> Asked;  // ...with the plugin's own that levels alone have, by their classes, and what levels alone need the match to have
	bool bAgain = false;  // More was asked for since
	bool bRuns = false, bLast = false, bBuilt = false;
};
