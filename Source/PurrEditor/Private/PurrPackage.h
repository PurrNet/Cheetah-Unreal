#pragma once

#include "CoreMinimal.h"

/** Builds the match of each level a packaged game has, as its content is cooked (notes/unreal/package.md). */
class FPurrPackage
{
public:
	static void Begin();
	static void End();

	/** A cook told this has no match built for it: one of the project's authenticator alone (FPurrServerAuth). */
	static const TCHAR* const NoMatches;
};
