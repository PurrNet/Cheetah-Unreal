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
	/**
	 * Puts it there, where the project names one: purr took an older build's away as it built the server. A package of this
	 * system's is then started as the server will. In the editor it's made as the editor goes on. A commandlet waits for it.
	 */
	static bool Place(const FString& Program, bool bPackaged, bool bLinux);
};
