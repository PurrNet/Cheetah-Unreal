#pragma once

#include "CoreMinimal.h"

class UPurrMatch;

/** Play stopped and pressed again goes on with its match, where Editor Preferences ask it to (notes/unreal/play-resume.md). */
struct PURREDITOR_API FPurrResume
{
	/** As Play ends, its match still there: saves the match of the level Play was pressed in, or forgets the one saved. */
	static void Save(UPurrMatch* Match, const FString& Level);
	/** As the match of that level starts in the next Play, before its first frame. */
	static void GoOn(UPurrMatch& Match, const FString& Level);
	static bool HasSaved();
	static void Forget();

	/** What changed code made a loaded match lose, out of what the loader said of it. Empty for nothing. */
	static FString Losses(const FString& Told);

	/** What the last Play that found something to say said, with its reason. */
	static FString Said;
};
