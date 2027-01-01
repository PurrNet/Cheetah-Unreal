// The level's Actors whose class isn't simulated that the match has, as a UPROPERTY simulated code reads is set to them: a
// Target Point, a mesh dragged in (compiler/unreal/plain.inc). Each is an entity with a PurrPlainActor, which the level's own
// Actor shows: its place, its tags and that it's there are the match's, and everything else is Unreal's.
//
// One is found by its name in the level of the simulated Actor that points at it, which game.fields says a line for. A Nav Link
// Proxy with a smart link the match has with nobody to point at it, and that one is found by its name and its place.

#include "Components/PrimitiveComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PurrMirror.h"
#include "PurrNames.h"
#include "Simulated.h"

// plain <stream> <key> <key of who points at it> <its name> <that one's name> <level> <its place, where nobody does>
void FPurrMirror::LearnPlains(TConstArrayView<FString> Lines)
{
	PlainLines.Reset();
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("plain\t")) && Line.ParseIntoArray(Words, TEXT("\t")) >= 7)
		{
			FPlainLine& One = PlainLines.Add_GetRef({ FCString::Atoi(*Words[1]), FCString::Strtoui64(*Words[2], nullptr, 10), FCString::Strtoui64(*Words[3], nullptr, 10), FName(*Words[4]), FName(*Words[5]), Words[6] });
			TArray<FString> At;
			if (Words.IsValidIndex(7) && Words[7].ParseIntoArray(At, TEXT(",")) == 3)
			{
				One.At = FVector(FCString::Atod(*At[0]), FCString::Atod(*At[1]), FCString::Atod(*At[2]));
			}
		}
	}
	PlainType = PlainLines.Num() ? Api->type(Match, "PurrPlainActor") : PURR_UNREAL_NONE;
	if (PlainType != PURR_UNREAL_NONE && !(Api->field(Match, PlainType, "Which", &PlainWhich) && Api->field(Match, PlainType, "stream", &PlainStream)
		&& PlainWhich.size == sizeof(uint64) && PlainStream.size == sizeof(int32)))
	{
		PlainType = PURR_UNREAL_NONE;
	}
	bUnclaimed |= PlainType != PURR_UNREAL_NONE;
}

void FPurrMirror::Home(int32 Stream, const ASimulatedActor& Actor)
{
	Homes.Add({ Stream, Purr::LevelActorKey(Actor) }, { Actor.GetLevel(), Actor.GetFName() });
}

void FPurrMirror::StreamGone(int32 Stream)
{
	Streams.Remove(Stream);
	StreamLevels.Remove(Stream);
	for (auto It = Homes.CreateIterator(); It; ++It)
	{
		if (It->Key.Key == Stream)
		{
			It.RemoveCurrent();
		}
	}
}

// The levels of a world may have Actors of one name, and one that a World Partition has of a Level Instance has the instance in its own:
// Gate_1 is Gate_<instance>_1 there. None stands where another of its name does
AActor* FPurrMirror::PlainNear(const FPlainLine& Line) const
{
	const UWorld* Whole = World.Get();
	const ULevel* Only = Line.Stream > 0 ? StreamLevels.FindRef(Line.Stream).Get() : nullptr;
	if (!Whole || (Line.Stream > 0 && !Only))
	{
		return nullptr;
	}
	const FString Called = Line.Name.GetPlainNameString();
	for (const ULevel* There : Whole->GetLevels())
	{
		for (AActor* One : There && (!Only || There == Only) ? TArrayView<const TObjectPtr<AActor>>(There->Actors) : TArrayView<const TObjectPtr<AActor>>())
		{
			if (!IsValid(One) || One->GetFName().GetNumber() != Line.Name.GetNumber() || One->IsA<ASimulatedActor>())
			{
				continue;
			}
			// A streamed level may be put elsewhere than it was made, and has one of a name
			if (Only ? One->GetFName() == Line.Name : Purr::PlainPlace(*One).Equals(Line.At, 1) && One->GetFName().GetPlainNameString().StartsWith(Called, ESearchCase::IgnoreCase))
			{
				return One;
			}
		}
	}
	return nullptr;
}

// Null where Unreal has it no longer, or not yet
AActor* FPurrMirror::PlainOf(const FPlainLine& Line) const
{
	if (!Line.By)
	{
		return PlainNear(Line);
	}
	const FHome* Of = Homes.Find({ Line.Stream, Line.By });
	if (!Of && Line.Stream == Purr::Instances)
	{
		Of = Homes.Find({ 0, Line.By }); // A World Partition has what a Level Instance holds as its own
	}
	const ULevel* In = Of ? Of->Level.Get() : nullptr;
	if (!In)
	{
		return nullptr;
	}
	// ...and names them by the instance too, the one that points at it and this one alike: Gun_1 is Gun_<instance>_1 there
	FName Name = Line.Name;
	const FString Was = Line.ByName.GetPlainNameString(), Is = Of->Name.GetPlainNameString();
	if (Is.Len() > Was.Len() && Is.StartsWith(Was, ESearchCase::IgnoreCase))
	{
		Name = FName(*(Name.GetPlainNameString() + Is.RightChop(Was.Len())), Name.GetNumber());
	}
	const auto Among = [Name](const ULevel& There) -> AActor*
	{
		const TObjectPtr<AActor>* Found = There.Actors.FindByPredicate([Name](const AActor* One) { return IsValid(One) && One->GetFName() == Name && !One->IsA<ASimulatedActor>(); });
		return Found ? Found->Get() : nullptr;
	};
	if (AActor* Found = Among(*In))
	{
		return Found;
	}
	const UWorld* Whole = World.Get();
	if (Whole && Whole->IsPartitionedWorld() && Line.Stream <= 0) // It may be of another of its cells
	{
		for (const ULevel* There : Whole->GetLevels())
		{
			if (AActor* Found = There && There != In ? Among(*There) : nullptr)
			{
				return Found;
			}
		}
	}
	return nullptr;
}

AActor* FPurrMirror::PlainAt(const FPurrEntity& Entity) const
{
	const uint32* Slot = PlainType != PURR_UNREAL_NONE ? SlotOf.Find(Entity) : nullptr;
	return Slot && !Slots[*Slot].bGoes ? PlainAt(*Slot) : nullptr;
}

AActor* FPurrMirror::StoodAt(uint32 Slot) const
{
	ASimulatedActor* Actor = Slots[Slot].Actor.Get();
	return Actor ? Actor : PlainAt(Slot);
}

FPurrEntity FPurrMirror::EntityOf(const AActor& Actor) const
{
	if (const ASimulatedActor* One = Cast<ASimulatedActor>(&Actor))
	{
		return { One->Birth, One->Lineage };
	}
	const FPlain* Is = Plains.FindByPredicate([&Actor](const FPlain& One) { return One.Actor == &Actor; });
	return Is ? Is->Entity : FPurrEntity{};
}

// Whether the level's Actor for it is there, which shows it from now on
bool FPurrMirror::PlainCame(uint32 Slot, const purr_unreal_shown& One)
{
	purr_unreal_rows Rows;
	if (!Api->rows(Match, PlainType, &Rows) || !Rows.values || PlainWhich.offset + sizeof(uint64) > Rows.stride || PlainStream.offset + sizeof(int32) > Rows.stride)
	{
		return false;
	}
	for (uint32 k = 0; k < Rows.count; k++)
	{
		uint32 Row;
		FMemory::Memcpy(&Row, Rows.rows + SIZE_T(k) * sizeof Row, sizeof Row);
		if (Row != One.row)
		{
			continue;
		}
		uint64 Which;
		int32 Stream;
		FMemory::Memcpy(&Which, Rows.values + SIZE_T(k) * Rows.stride + PlainWhich.offset, sizeof Which);
		FMemory::Memcpy(&Stream, Rows.values + SIZE_T(k) * Rows.stride + PlainStream.offset, sizeof Stream);
		AActor* Actor = nullptr;
		for (const FPlainLine& Line : PlainLines)
		{
			Actor = !Actor && Line.Which == Which && Line.Stream == Stream && IsHere(Line) ? PlainOf(Line) : Actor;
		}
		if (!Actor)
		{
			return false; // Its level is on its way
		}
		HidePlain(Actor, false);
		TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
		for (UPrimitiveComponent* Part : Parts)
		{
			if (Part->BodyInstance.bSimulatePhysics)
			{
				Part->SetSimulatePhysics(false); // The match says where it is
			}
		}
		const FPurrEntity Entity{ One.birth, One.lineage };
		if (Slots.Num() <= int32(Slot)) Slots.SetNum(int32(Slot) + 1);
		if (Plains.Num() <= int32(Slot)) Plains.SetNum(int32(Slot) + 1);
		Plains[Slot] = { Actor, Entity };
		SlotOf.Add(Entity, Slot);
		Api->hold(Match, Slot);
		return true;
	}
	return false;
}

// Whether it's of the level Unreal has: a match may have others, with Actors of the same names
bool FPurrMirror::IsHere(const FPlainLine& Line) const
{
	const UWorld* Whole = World.Get();
	return Line.Stream > 0 || (Whole && UWorld::RemovePIEPrefix(Whole->GetOutermost()->GetName()) == Line.Level);
}

// Those of the level that the match no longer has as this machine first sees it, or doesn't show it
void FPurrMirror::PlainsLeft(TArray<TWeakObjectPtr<AActor>>& Gone)
{
	for (const FPlainLine& Line : PlainType != PURR_UNREAL_NONE ? PlainLines : TArray<FPlainLine>())
	{
		AActor* Actor = IsHere(Line) ? PlainOf(Line) : nullptr;
		if (!Actor || IsPlain(Actor))
		{
			continue;
		}
		if (bHides)
		{
			HidePlain(Actor, true);
		}
		else
		{
			Gone.Add(Actor);
		}
	}
}

void FPurrMirror::HidePlain(AActor* Actor, bool bHide)
{
	if (const FHidden* Was = HiddenPlains.Find(Actor); Was && !bHide)
	{
		Actor->SetActorHiddenInGame(Was->bHidden);
		Actor->SetActorEnableCollision(Was->bCollides);
		Actor->SetActorTickEnabled(Was->bTicks);
		HiddenPlains.Remove(Actor);
	}
	else if (!Was && bHide)
	{
		HiddenPlains.Add(Actor, { Actor->IsHidden(), Actor->GetActorEnableCollision(), Actor->IsActorTickEnabled() });
		Actor->SetActorHiddenInGame(true);
		Actor->SetActorEnableCollision(false);
		Actor->SetActorTickEnabled(false);
	}
}

// The tags the match's code names, or the whole list. Whole: its row, where nothing else copied that
void FPurrMirror::ShowTags(const FClass& Class, AActor& Actor, const uint8* Row, uint32 Whole)
{
	for (const FStep& Step : Class.Steps)
	{
		if (Step.Property->GetOwnerClass() == AActor::StaticClass() && Step.Field.offset + Step.Field.size <= Whole)
		{
			Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(&Actor), Row + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
		}
	}
	for (const FTag& Tag : Class.Tags)
	{
		if (!Row[Tag.Field.offset]) Actor.Tags.Remove(Tag.Name);
		else Actor.Tags.AddUnique(Tag.Name);
	}
}
