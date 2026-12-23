// What the match doesn't show this machine: Visibility::Set of an Actor, whose entity isn't among this machine's then, or of
// a component of one, which has no row (notes/unreal/visibility.md). An Actor spawned for the match goes and is spawned
// again. One of the level's stays, at rest, until this machine is shown it.

#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "PurrMirror.h"
#include "PurrNames.h"
#include "Simulated.h"

void FPurrMirror::LearnHides(TConstArrayView<FString> Lines)
{
	Hides.Reset();
	bHides = Lines.Contains(TEXT("hides"));
	bLookAgain = bHides;
	DestroyedEvent = bHides ? Api->type(Match, "Destroyed") : 0;
	for (const FClass& Class : Classes)
	{
		if (!bHides || !Lines.Contains(TEXT("hides\t") + Purr::CodeName(*Class.Class)))
		{
			continue;
		}
		FHides& One = Hides.Add_GetRef({ Class.Class, Class.Type });
		for (const FStep& Step : Class.Steps)
		{
			One.Has.Add(Step.Property);
		}
	}
}

// A component this machine isn't shown has what its class or its Blueprint gives it, and nothing the match last had
void FPurrMirror::LookForHidden(TConstArrayView<FPurrEntity> Fresh)
{
	TArray<FPurrEntity> All;
	if (bLookAgain)
	{
		Actors.GenerateKeyArray(All);
		Fresh = All;
		bLookAgain = false;
	}
	for (FHides& One : Hides)
	{
		TSet<FPurrEntity> Has;
		purr_unreal_rows Section;
		if (Api->rows(Match, One.Type, &Section))
		{
			Has.Reserve(int32(Section.count));
			for (uint32 k = 0; k < Section.count; k++)
			{
				uint32 Row;
				purr_unreal_entity Entity;
				FMemory::Memcpy(&Row, Section.rows + SIZE_T(k) * sizeof Row, sizeof Row);
				if (Api->entity(Match, Row, &Entity))
				{
					Has.Add({ Entity.birth, Entity.lineage });
				}
			}
		}
		auto Mark = [&](const FPurrEntity& Entity, bool bUnseen)
		{
			const ASimulatedActor* Actor = Find(Entity);
			USimulatedComponent* Part = Actor ? Cast<USimulatedComponent>(Actor->FindComponentByClass(One.Class)) : nullptr;
			if (!Part)
			{
				return;
			}
			Part->bUnseen = bUnseen;
			for (const FProperty* Each : bUnseen ? One.Has : TArray<const FProperty*>())
			{
				Each->CopyCompleteValue_InContainer(Part, Part->GetArchetype());
			}
		};
		for (const FPurrEntity& Entity : One.Of)
		{
			if (!Has.Contains(Entity)) Mark(Entity, true);
		}
		for (const FPurrEntity& Entity : Has)
		{
			if (!One.Of.Contains(Entity)) Mark(Entity, false);
		}
		for (const FPurrEntity& Entity : Fresh)
		{
			if (!Has.Contains(Entity)) Mark(Entity, true);
		}
		One.Of = MoveTemp(Has);
	}
}

TArray<UClass*> FPurrMirror::LackedBy(const FPurrEntity& Entity) const
{
	TArray<UClass*> Lacks;
	for (const FHides& One : Hides)
	{
		if (!One.Of.Contains(Entity))
		{
			Lacks.Add(One.Class);
		}
	}
	return Lacks;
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
		if (One->IsActorTickEnabled())
		{
			Actor->Paused.Add(One);
			One->SetActorTickEnabled(false);
		}
		One->UnregisterAllComponents();
	}
	if (!bRest)
	{
		for (const TWeakObjectPtr<AActor>& One : Actor->Paused)
		{
			if (AActor* Ticked = One.Get())
			{
				Ticked->SetActorTickEnabled(true);
			}
		}
		Actor->Paused.Reset();
	}
}
