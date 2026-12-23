#pragma once

#include "CoreMinimal.h"

/**
 * The project's authenticator beside a dedicated server, which has no Unreal in it to check who joins: <server>.authenticator
 * names the program the server asks, an argument on each line. For Play that is this editor with no window, for a packaged
 * game's server the project itself, packaged into <server>.auth (notes/unreal/server.md).
 */
class FPurrServerAuth
{
public:
	/** Takes away what an older build left beside the server. False where one still runs, which the Output Log says. */
	static bool Clear(const FString& Program);

	/** Puts it there, where the project names one. In the editor a package is made as the editor goes on. A commandlet waits for it. */
	static bool Place(const FString& Program, bool bPackaged, bool bLinux);
};
