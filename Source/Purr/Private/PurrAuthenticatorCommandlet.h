#pragma once

#include "Commandlets/Commandlet.h"

#include "PurrAuthenticatorCommandlet.generated.h"

/**
 * -run=PurrAuthenticator: the project's authenticator beside a dedicated server, which has no Unreal in it. The server asks a
 * line a player on its standard input, and it's answered on its output (notes/authentication.md). It ends as its input does.
 */
UCLASS()
class UPurrAuthenticatorCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UPurrAuthenticatorCommandlet();
	virtual int32 Main(const FString& Words) override;
};
