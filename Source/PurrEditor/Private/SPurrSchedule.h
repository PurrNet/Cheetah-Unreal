#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrPlaces.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

/** Tools > Cheetah Schedule: the order a tick's systems run in and why, as purr says it, each name and place a link to where it was written. */
class SPurrSchedule : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrSchedule) {}
	SLATE_END_ARGS()

	static const FName Tab;

	void Construct(const FArguments&);
	virtual ~SPurrSchedule() override;

private:
	using FLine = TSharedPtr<TArray<FPurrSpan>>;

	TSharedRef<ITableRow> Row(FLine Line, const TSharedRef<STableViewBase>& Owner) const;
	void Follow();
	FText Said() const;

	FTSTicker::FDelegateHandle Ticker;
	FPurrPlaces Places;
	FDateTime Of = FDateTime::MinValue(); // The schedule's file, as it was read
	TArray<FLine> Lines;
	int32 Widest = 0; // The longest line's letters: how far there is to scroll
	TSharedPtr<SListView<FLine>> List;
};
