#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "Widgets/SCompoundWidget.h"

/** Tools > Cheetah Time Travel: pauses the match that plays, steps it, drags back through the ticks kept, goes on from one, and saves and opens recordings. */
class SPurrTravel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrTravel) {}
	SLATE_END_ARGS()

	static const FName Tab;

	void Construct(const FArguments&);
	virtual ~SPurrTravel() override;

	/** The tick to show next: a drag asks for many between two frames, and the last is enough. */
	void Choose(int32 Tick);
	const FPurrTravel& Get() const { return Is; }

private:
	TSharedRef<SWidget> Button(const FText& Text, const FText& Tip, TFunction<void(UPurrMatch&)> Does, TFunction<bool()> Can);
	FText Where() const;
	FText Note() const;
	void Save(UPurrMatch& Match);
	void Open(UPurrMatch& Match);
	void Refresh();
	void Follow();

	FTSTicker::FDelegateHandle Ticker; // Not its own Tick, which waits for it to be seen
	TWeakObjectPtr<UPurrMatch> Match;
	FPurrTravel Is;
	FString Problem; // What was pressed last and couldn't be done
	int32 Chosen = INDEX_NONE;
};
