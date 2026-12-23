#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** Play with the match's code compiled as a packaged game's is, by the toolbar's second Play button (notes/unreal/optimized-play.md). */
struct PURREDITOR_API FPurrOptimizedPlay
{
	/** What a press does: Play where nothing plays, else its end. */
	static void Press();
	/** As any Play begins, before its match is built: whether it's the button's. */
	static void Begins();
	/** Whether the Play that goes on is the button's. */
	static bool Plays();

private:
	static bool bAsked; // Pressed, and its Play is still to begin
};

/** That button, orange beside Unreal's own. */
class SPurrPlayButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrPlayButton) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&);
};
