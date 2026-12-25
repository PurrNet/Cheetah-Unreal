#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "PurrPlaces.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

/**
 * Tools > Cheetah Profiler: how long each system and view of the match that plays takes, while Record is on, slowest first.
 * The match works the rows out (purr/profile_window.h). What was read stays while the match is paused, with Record off and
 * once it ended, until another match runs.
 */
class SPurrProfiler : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrProfiler) {}
	SLATE_END_ARGS()

	static const FName Tab;

	void Construct(const FArguments&);
	virtual ~SPurrProfiler() override;

	/** What a tick took in each quarter second kept, in milliseconds, the newest last. */
	const TArray<double>& GetBars() const { return Now().Bars; }

private:
	struct FTable
	{
		TArray<FPurrProfileRow> FPurrProfile::* Of; // Its rows
		TArray<FPurrPlace> Places;                  // Of each
		TSharedPtr<SVerticalBox> Box;
		int32 Made = 0; // Its rows' widgets
	};

	const FPurrProfile& Now() const { return Spans[Span]; }
	bool Shows() const { return Now().Number != 0; }
	TSharedRef<SWidget> Head(const FText& Name, const FText& Per) const;
	TSharedRef<SWidget> Row(const FTable& Table, int32 Index) const;
	void Fill(FTable& Table);
	void Follow();
	void Clear();
	void Show();
	FText State() const;

	FTSTicker::FDelegateHandle Ticker;
	TWeakObjectPtr<UPurrMatch> Match;
	FPurrPlaces Places;
	FPurrProfile Spans[3]; // The last second, the last five and since it was cleared: each may be asked for once Play ended
	int32 Span = 0;
	double AskedAt = 0;
	FTable Systems{ &FPurrProfile::Systems }, Views{ &FPurrProfile::Views };
	FText Frame;
};
