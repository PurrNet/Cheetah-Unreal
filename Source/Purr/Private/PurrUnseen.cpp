// What the match doesn't show this machine: Visibility::Set of an Actor, whose entity isn't among this machine's then, or of
// a component of one, which has no row. An Actor spawned for the match goes and is spawned
// again. One of the level's stays, at rest, until this machine is shown it.

#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "PurrMirror.h"
#include "PurrNames.h"
#include "Simulated.h"

void FPurrMirror::LearnHides(TConstArrayView<FString> Lines)
{
	bHides = Lines.Contains(TEXT("hides"));
	bUnclaimed = true; // Another build may hide where the last didn't
	DestroyedEvent = bHides ? Api->type(Match, "Destroyed") : 0;
	for (TArray<FClass>* Its : { &Classes, &Locals })
	{
		for (FClass& Class : *Its)
		{
			Class.bHides = bHides && Lines.Contains(TEXT("hides\t") + Purr::CodeName(*Class.Class));
		}
	}
}

// A component this machine isn't shown has what its class or its Blueprint gives it, and nothing the match last had
void FPurrMirror::Unshow(const FClass& Class, USimulatedComponent* Part)
{
	Part->bUnseen = true;
	for (const FStep& Step : Class.Steps)
	{
		Step.Property->CopyCompleteValue_InContainer(Part, Part->GetArchetype());
	}
}

// At rest, one draws, collides, sounds and ticks nothing, nor do those attached to it that aren't simulated themselves
void FPurrMirror::Rest(ASimulatedActor* Actor, bool bRest)
{
	if (Actor->bResting == bRest)
	{
		return;
	}
	Actor->bResting = bRest;
	TArray<AActor*> All = { Actor };
	for (int32 i = 0; i < All.Num(); i++)
	{
		AActor* One = All[i];
		One->ForEachAttachedActors([&All](AActor* On)
		{
			if (!On->IsA<ASimulatedActor>())
			{
				All.AddUnique(On);
			}
			return true;
		});
		if (!bRest)
		{
			One->RegisterAllComponents();
			continue;
		}
		Actor->Paused.Add({ One, One->IsActorTickEnabled(), One->PrimaryActorTick.bStartWithTickEnabled != 0, One->PrimaryActorTick.IsTickFunctionRegistered() });
		One->SetActorTickEnabled(false);
		One->PrimaryActorTick.bStartWithTickEnabled = false; // It may begin to play while it rests, which would have it tick
		One->UnregisterAllComponents();
	}
	if (!bRest)
	{
		for (const ASimulatedActor::FPaused& Was : Actor->Paused)
		{
			AActor* One = Was.Actor.Get();
			if (!One)
			{
				continue;
			}
			One->PrimaryActorTick.bStartWithTickEnabled = Was.bStarts;
			const bool bBegins = !Was.bBegan && Was.bStarts && One->PrimaryActorTick.IsTickFunctionRegistered();
			if (Was.bTicked || (bBegins && !(One == Actor && Actor->bIdle)))
			{
				One->SetActorTickEnabled(true);
			}
		}
		Actor->Paused.Reset();
	}
}
