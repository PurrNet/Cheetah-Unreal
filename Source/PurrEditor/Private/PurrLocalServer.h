#pragma once

#include "CoreMinimal.h"
#include "PurrMatch.h"

/**
 * Play's own dedicated server: the program Tools > PurrNet > Build Dedicated Server makes, of the level as Play has it, so
 * what's played here is what the deployed server runs. It ends as Play does.
 */
class FPurrLocalServer final : public IPurrLocalServer
{
public:
	virtual ~FPurrLocalServer() override { Stop(); }
	virtual FString Run(const FString& Level, int32 Port, bool bThisComputerAlone) override;
	virtual EState Follow(FString& Why) override;
	virtual void Stop() override;

private:
	/** The level's, made again where the game or who checks its players is another. Empty, or why it isn't. */
	static FString Build(const FString& Level, const FString& Program);
	void Hear();
	void Forget();

	FString Folder;
	FProcHandle Process;
	void* Read = nullptr;
	void* Write = nullptr;
	TArray<uint8> Said;    // ...and is no whole line yet
	TArray<FString> Last;  // Its last few lines, for why it ended
	bool bListens = false;
};
