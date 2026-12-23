#include "PurrTimelines.h"

#include "Components/TimelineComponent.h"

void FPurrTimeline::Show(UTimelineComponent& On) const
{
	// The component's own Play and Reverse have it tick, and what it runs is the match's to run
	static const FStructProperty* const Of = FindFProperty<FStructProperty>(UTimelineComponent::StaticClass(), TEXT("TheTimeline"));
	if (!Of || Of->Struct != FTimeline::StaticStruct())
	{
		return;
	}
	FTimeline& Its = *Of->ContainerPtrToValuePtr<FTimeline>(&On);
	On.SetIgnoreTimeDilation(bIgnoreTimeDilation);
	Its.SetPlayRate(PlayRate);
	Its.SetLooping(bLooping);
	if (Its.GetTimelineLength() != Length)
	{
		if (Its.GetPlaybackPosition() > Length)
		{
			Its.SetPlaybackPosition(0, false, false); // One past the new end is moved there with its Update called
		}
		Its.SetTimelineLength(Length);
	}
	if (bBegan)
	{
		bBack ? Its.Reverse() : Its.Play(); // Its Direction is what it was as it was put there
		Its.SetPlaybackPosition(Position, false, false);
	}
	bReverse ? Its.Reverse() : Its.Play();
	if (!bPlaying)
	{
		Its.Stop();
	}
}
