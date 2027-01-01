#include "PurrLinksShown.h"

#include "NavAreas/NavArea.h"
#include "NavLinkCustomComponent.h"
#include "PurrPathFollowing.h"
#include "PurrWheel.h"
#include "Simulated.h"

namespace
{
	template <typename T>
	T Read(const uint8* From, uint32 At)
	{
		T Out;
		FMemory::Memcpy(&Out, From + At, sizeof Out);
		return Out;
	}

	// Who comes to one is kept by Unreal's own, which tells its Actor of it. Here the match told who's to hear
	struct FOpen : public UNavLinkCustomComponent
	{
		static TArray<TWeakObjectPtr<UObject>>& AgentsOf(UNavLinkCustomComponent& Link) { return Link.*(&FOpen::MovingAgents); }
	};
}

void FPurrLinksShown::Learn(const purr_unreal_api& Api, purr_unreal_match* Match)
{
	Links.Reset();
	Type = Api.type(Match, "UNavLinkCustomComponent");
	Walker = PURR_UNREAL_NONE;
	const uint32 Ends = Type == PURR_UNREAL_NONE ? PURR_UNREAL_NONE : Api.type(Match, "FNavigationLink");
	purr_unreal_field Link;
	if (Ends == PURR_UNREAL_NONE || !Api.field(Match, Type, "Which", &Which) || !Api.field(Match, Type, "Enabled", &Enabled) || !Api.field(Match, Type, "EnabledArea", &EnabledArea)
		|| !Api.field(Match, Type, "DisabledArea", &DisabledArea) || !Api.field(Match, Type, "Link", &Link) || !Api.field(Match, Ends, "Left", &Left) || !Api.field(Match, Ends, "Right", &Right)
		|| !Api.field(Match, Ends, "Direction", &Direction) || !Api.field(Match, Ends, "SupportedAgents", &Agents) || Which.size != sizeof(uint64) || Enabled.size != sizeof(uint8)
		|| EnabledArea.size != sizeof(int32) || DisabledArea.size != sizeof(int32) || Left.size != sizeof(FVector3f) || Right.size != sizeof(FVector3f) || Direction.size > sizeof(int32) || Agents.size != sizeof(int32))
	{
		Type = PURR_UNREAL_NONE;
		return;
	}
	for (purr_unreal_field* One : { &Left, &Right, &Direction, &Agents })
	{
		One->offset += Link.offset;
	}
	purr_unreal_field Status, Way, Over, Any, By, To;
	const uint32 Follows = Api.type(Match, "UPurrPathFollowing"), Ways = Api.type(Match, "Navigation.Walker"), Overs = Api.type(Match, "Navigation.LinkOver"), Crosses = Api.type(Match, "Navigation.LinkCrossing");
	if (Follows != PURR_UNREAL_NONE && Ways != PURR_UNREAL_NONE && Overs != PURR_UNREAL_NONE && Crosses != PURR_UNREAL_NONE && Api.field(Match, Follows, "Status", &Status)
		&& Api.field(Match, Follows, "Way", &Way) && Api.field(Match, Ways, "over", &Over) && Api.field(Match, Overs, "any", &Any) && Api.field(Match, Overs, "by", &By)
		&& Api.field(Match, Crosses, "link", &To) && To.size == sizeof(uint64) * 2)
	{
		Walker = Follows;
		StatusAt = Status.offset;
		AnyAt = Way.offset + Over.offset + Any.offset;
		LinkAt = Way.offset + Over.offset + By.offset + To.offset;
	}
}

void FPurrLinksShown::Show(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<AActor*(const FPurrEntity&)> ActorOf, TFunctionRef<UClass*(int32)> AreaOf)
{
	purr_unreal_rows Rows;
	if (Type == PURR_UNREAL_NONE)
	{
		return;
	}
	for (TPair<FPurrEntity, FShown>& One : Links)
	{
		One.Value.bThere = false;
	}
	const auto EntityOf = [&](uint32 k, purr_unreal_entity& Its)
	{
		return Api.entity(Match, Read<uint32>(Rows.rows, k * sizeof(uint32)), &Its);
	};
	const uint32 Count = Api.rows(Match, Type, &Rows) && Rows.values ? Rows.count : 0;
	for (uint32 k = 0; k < Count; k++)
	{
		const uint8* Value = Rows.values + SIZE_T(k) * Rows.stride;
		purr_unreal_entity Its, Above;
		if (!EntityOf(k, Its))
		{
			continue;
		}
		const FPurrEntity Entity{ Its.birth, Its.lineage };
		FShown& Link = Links.FindOrAdd(Entity);
		Link.bThere = true;
		UNavLinkCustomComponent* On = Link.Component.Get();
		if (!On)
		{
			const AActor* Actor = ActorOf(Entity); // A Nav Link Proxy's is on that, and any other on a child of its Actor's
			if (!Actor && Its.parent != PURR_UNREAL_NONE && Api.entity(Match, Its.parent, &Above))
			{
				Actor = ActorOf({ Above.birth, Above.lineage });
			}
			TInlineComponentArray<UNavLinkCustomComponent*> All(Actor);
			UNavLinkCustomComponent* const* Is = Actor ? All.FindByPredicate([Key = Read<uint64>(Value, Which.offset)](const UNavLinkCustomComponent* One) { return Purr::ComponentKey(*One) == Key; }) : nullptr;
			if (!Is)
			{
				continue; // Not made yet, or not shown to this machine
			}
			Link.Component = On = *Is;
			Link.Goes.Reset();
		}
		// What a view or Details changed of one here is the match's again too
		FNavAgentSelector For, Was;
		For.PackedBits = uint32(Read<int32>(Value, Agents.offset)) | FNavAgentSelector::InitializedBit;
		On->GetSupportedAgents(Was);
		if (Was.GetAgentBits() != For.GetAgentBits())
		{
			On->SetSupportedAgents(For);
			On->RefreshNavigationModifiers();
		}
		FVector From, To;
		ENavLinkDirection::Type Goes;
		On->GetLinkData(From, To, Goes);
		int32 Way = 0;
		FMemory::Memcpy(&Way, Value + Direction.offset, Direction.size);
		const FVector3f Start = Read<FVector3f>(Value, Left.offset), End = Read<FVector3f>(Value, Right.offset);
		if (FVector3f(From) != Start || FVector3f(To) != End || int32(Goes) != Way)
		{
			On->SetLinkData(FVector(Start), FVector(End), ENavLinkDirection::Type(Way));
		}
		if (UClass* Area = AreaOf(Read<int32>(Value, EnabledArea.offset)); Area && On->GetEnabledArea() != Area)
		{
			On->SetEnabledArea(Area);
		}
		if (UClass* Area = AreaOf(Read<int32>(Value, DisabledArea.offset)); Area && On->GetDisabledArea() != Area)
		{
			On->SetDisabledArea(Area);
		}
		On->SetEnabled(Value[Enabled.offset] != 0);
	}
	for (auto It = Links.CreateIterator(); It; ++It)
	{
		if (!It->Value.bThere)
		{
			It.RemoveCurrent();
		}
	}
	TMap<FPurrEntity, TSet<TWeakObjectPtr<UObject>>> Now; // Who's on each
	const uint32 Walkers = Links.Num() && Walker != PURR_UNREAL_NONE && Api.rows(Match, Walker, &Rows) && Rows.values ? Rows.count : 0;
	for (uint32 k = 0; k < Walkers; k++)
	{
		const uint8* Value = Rows.values + SIZE_T(k) * Rows.stride;
		purr_unreal_entity Its;
		if (!Value[StatusAt] || !Value[AnyAt] || !EntityOf(k, Its))
		{
			continue;
		}
		const uint64 Birth = Read<uint64>(Value, LinkAt), Lineage = Read<uint64>(Value, LinkAt + sizeof(uint64));
		const AActor* Actor = Links.Contains({ Birth, Lineage }) ? ActorOf({ Its.birth, Its.lineage }) : nullptr;
		if (UObject* Path = Actor ? Actor->FindComponentByClass<UPurrPathFollowing>() : nullptr)
		{
			Now.FindOrAdd({ Birth, Lineage }).Add(Path);
		}
	}
	for (TPair<FPurrEntity, FShown>& One : Links)
	{
		UNavLinkCustomComponent* On = One.Value.Component.Get();
		const TSet<TWeakObjectPtr<UObject>>* Has = Now.Find(One.Key);
		TSet<TWeakObjectPtr<UObject>>& Had = One.Value.Goes;
		if (!On || (Has ? Has->Num() == Had.Num() && Has->Includes(Had) : Had.IsEmpty()))
		{
			continue;
		}
		TArray<TWeakObjectPtr<UObject>>& All = FOpen::AgentsOf(*On);
		All.RemoveAll([&Had](const TWeakObjectPtr<UObject>& Path) { return Had.Contains(Path); }); // Unreal's own agents stay
		Had = Has ? *Has : TSet<TWeakObjectPtr<UObject>>();
		All.Append(Had.Array());
	}
}
