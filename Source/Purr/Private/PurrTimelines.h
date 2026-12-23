#pragma once

#include "CoreMinimal.h"

#include "PurrTimelines.generated.h"

class UTimelineComponent;

/** A Timeline as the match has it, by compiler/unreal/timelines.inc's names (notes/unreal/timelines.md). */
USTRUCT()
struct FPurrTimeline
{
	GENERATED_BODY()

	UPROPERTY() float Position = 0;
	UPROPERTY() float PlayRate = 1;
	UPROPERTY() float Length = 5;
	UPROPERTY() bool bPlaying = false;
	UPROPERTY() bool bReverse = false;
	UPROPERTY() bool bLooping = false;
	UPROPERTY() bool bIgnoreTimeDilation = false;
	UPROPERTY() bool bBegan = false; // It was put somewhere, before which its tracks give 0
	UPROPERTY() bool bBack = false;  // Which way it went then

	/** Sets Unreal's own to it, whose tracks and Direction Event Tick then reads. It ticks nothing and calls nothing. */
	void Show(UTimelineComponent& On) const;
};
