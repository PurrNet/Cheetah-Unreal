#pragma once

#include "Commandlets/Commandlet.h"

#include "PurrServerCommandlet.generated.h"

/**
 * Builds a dedicated server from a command line, as a build machine does:
 *   UnrealEditor-Cmd <project>.uproject -run=PurrServer -Map=/Game/Maps/Arena -Out=<program> [-Play] [-Linux]
 * -Play: for Play in the editor to join, not packaged games.
 */
UCLASS()
class UPurrServerCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Words) override;
};
