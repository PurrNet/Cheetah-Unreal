#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
#include "PurrBlueprints.h"
#include "PurrSaid.h"
#include "UObject/StrongObjectPtr.h"

class FPurrWhole;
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
	TUniquePtr<FPurrWhole> Whole;
	bool bMade = false; // For this reader, whose it is to let go of
};

/** One run of purr. */
class FPurrProgram
{
public:
	FPurrProgram() = default;
	FPurrProgram(const FPurrProgram&) = delete;
	~FPurrProgram(); // Ends it where it runs yet

	/** Input is all purr reads from its own, for what mustn't be among its Words, which every program of the machine can read. */
	bool Start(const FString& Purr, const FString& Words, const FString& Input = FString());
	bool Runs();
	/** What it said goes to the Output Log and the Message Log. Whether it did its work. */
	bool End(const FPurrBlueprints& Blueprints);
	/** ...or to Output. */
	bool End(FString& Output);
	int32 ExitCode() const { return Code; }
	const TArray<FPurrSaid>& Messages() const { return Heard.Messages; }
	/** What it read of the project, once it ended. */
	const TArray<FPurrRead>& Reads() const { return Heard.Reads; }

private:
	void Close();

	FProcHandle Process;
	void* Read = nullptr;
	void* Write = nullptr;
	TArray<uint8> Said;
	FPurrHeard Heard;
	int32 Code = 1;
	bool bKilled = false; // It has no exit code of its own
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
	/** The Blueprints of every level the match goes to, where the first level's code names one with some it hasn't. False for an error in one. */
	bool WriteOthers(UWorld* World, const TArray<FString>& Fields);
	bool WriteFiles(const TMap<FString, TArray<uint8>>& Files) const;

	FPurrBlueprints Blueprints;
	FPurrProgram Program;
	TWeakObjectPtr<UWorld> Level;
	FString Purr, From, Drawn, To, How, Server;
	FString Lowers;       // What purr is asked for them
	TSet<FString> Asked;  // ...with the plugin's own that levels alone have, by their classes, and what levels alone need the match to have
	bool bAgain = false;  // More was asked for since
	bool bRuns = false, bLast = false, bBuilt = false;
};
