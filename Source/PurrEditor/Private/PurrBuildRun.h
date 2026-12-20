#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
#include "PurrBlueprints.h"

class UWorld;

/** One run of purr. */
class FPurrProgram
{
public:
	FPurrProgram() = default;
	FPurrProgram(const FPurrProgram&) = delete;
	~FPurrProgram(); // Ends it where it runs yet

	bool Start(const FString& Purr, const FString& Words);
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
	bool WriteLevel() const;

	FPurrBlueprints Blueprints;
	FPurrProgram Program;
	TWeakObjectPtr<UWorld> Level;
	FString Purr, From, To, How, Server;
	bool bRuns = false, bLast = false, bBuilt = false;
};
