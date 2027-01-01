#include "PurrLinks.h"

#include "AI/NavigationSystemBase.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "K2Node_CallFunction.h"
#include "NavAreas/NavArea.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"
#include "NavigationSystem.h"
#include "NavLinkComponent.h"
#include "NavLinkCustomComponent.h"
#include "Navigation/NavLinkProxy.h"
#include "PurrCuts.h"
#include "PurrNavBake.h"
#include "PurrObstacles.h"
#include "PurrText.h"
#include "PurrWheel.h"
#include "PurrWhole.h"
#include "Simulated.h"

using namespace PurrText;

namespace
{
	// The match's are in meters, with y up
	FString Place(const FVector& At)
	{
		return Vector(FVector(At.X, At.Z, At.Y) / 100);
	}

	const TArray<FNavDataConfig>& Agents()
	{
		return GetDefault<UNavigationSystemV1>()->GetSupportedAgents();
	}

	FString Centimeters(double Far)
	{
		return FString::Printf(TEXT("%d cm"), FMath::Max(FMath::RoundToInt32(FMath::Abs(Far)), 1));
	}
}

FPurrLinks::FPurrLinks(TConstArrayView<FString> Fields, FPurrNavBake& InGround) : Ground(InGround)
{
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		if (Line.ParseIntoArray(Words, TEXT("\t"), false) == 3 && (Words[0] == TEXT("navhears") || Words[0] == TEXT("navlinks")))
		{
			(Words[0] == TEXT("navhears") ? Hears : Lays).Emplace(Words[1], Words[2]);
		}
	}
	bHas = Fields.Contains(TEXT("links"));
	bSwitches = Fields.Contains(TEXT("smartlinks"));
}

void FPurrLinks::Say(const FString& Once, const FString& Why)
{
	bool bHad = false;
	Told.Add(Once, &bHad);
	if (!bHad)
	{
		Warnings.Emplace(Why, false);
	}
}

TArray<FPurrLinks::FHas> FPurrLinks::LinksOf(const AActor& Actor)
{
	TArray<FHas> Out;
	const ANavLinkProxy* Proxy = Cast<ANavLinkProxy>(&Actor);
	if (Proxy && Proxy->PointLinks.Num())
	{
		Out.Add({ nullptr, Proxy->PointLinks });
	}
	TInlineComponentArray<UActorComponent*> All(&Actor);
	All.Sort([](const UActorComponent& A, const UActorComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	for (const UActorComponent* One : All)
	{
		if (const UNavLinkComponent* Simple = Cast<UNavLinkComponent>(One); Simple && Simple->Links.Num() && Simple->CanEverAffectNavigation())
		{
			Out.Add({ Simple, Simple->Links, FPurrObstacles::OnActor(*Simple) });
		}
		else if (const UNavLinkCustomComponent* Smart = Cast<UNavLinkCustomComponent>(One))
		{
			FNavigationLink Link = Smart->GetLinkModifier(); // Its ends are its Actor's
			Link.LeftProjectHeight = Link.MaxFallDownLength = 0;
			Out.Add({ Smart, { Link }, FTransform::Identity, true, Smart->IsNavigationRelevant() && (!Proxy || Smart != Proxy->GetSmartLinkComp() || Proxy->bSmartLinkIsRelevant) });
		}
	}
	return Out;
}

// Whether it goes with an Actor that the match moves
bool FPurrLinks::Moves(const AActor& Actor)
{
	for (const AActor* On = &Actor; On; On = On->GetAttachParentActor())
	{
		if (On->IsA<ASimulatedActor>())
		{
			return true;
		}
	}
	return false;
}

TArray<const AActor*> FPurrLinks::Of(const UWorld& Level) const
{
	TArray<const AActor*> Out;
	for (TActorIterator<AActor> Actor(&Level); Actor; ++Actor)
	{
		if (Actor->IsA<ASimulatedActor>() || Actor->IsEditorOnly() || !FPurrWhole::Begins(**Actor))
		{
			continue;
		}
		if (LinksOf(**Actor).ContainsByPredicate([bMoves = Moves(**Actor)](const FHas& One) { return One.bRelevant && (One.bSmart || bMoves); }))
		{
			Out.Add(*Actor);
		}
	}
	Out.Sort([](const AActor& A, const AActor& B) { return A.GetName() != B.GetName() ? A.GetName() < B.GetName() : A.GetPathName() < B.GetPathName(); });
	return Out;
}

// The one that a meta area stands for
const UClass* FPurrLinks::AreaFor(const UClass* Area, const AActor& Actor, int32 Agent) const
{
	Area = Area ? Area : UNavArea_Default::StaticClass();
	return Area->GetDefaultObject<UNavAreaBase>()->IsMetaArea() && Agents().IsValidIndex(Agent)
		? UNavAreaBase::PickAreaClassForAgent(const_cast<UClass*>(Area), Actor, Agents()[Agent]).Get() : Area;
}

// Of the project's agents, those that a link is for and that have ground here
int32 FPurrLinks::AgentsFor(const FNavigationLink& Link, const UWorld* Level, const FString& Called)
{
	const int32 Here = Ground.AgentsHere(Level), For = Link.SupportedAgents.GetAgentBits() & int32((uint64(1) << FMath::Max(Agents().Num(), 1)) - 1);
	if (!For)
	{
		Say(TEXT("agents ") + Called, FString::Printf(TEXT("%s is for no agent, so nobody goes over it. Tick those it's for in its Supported Agents."), *Called));
	}
	else if (Here && !(For & Here))
	{
		Say(TEXT("agents ") + Called, FString::Printf(TEXT("%s is only for agents that have no ground here, so nobody goes over it. Tick another in its Supported Agents, or have paths built for those: Project Settings > Navigation System > Agents has them."), *Called));
	}
	return Here ? For & Here : For;
}

void FPurrLinks::Info(const FNavigationLink& Link, bool bIsSmart, const AActor& Actor, const UWorld* Level, const FString& Called, TArray<FString>& Out)
{
	const int32 Count = FMath::Max(Agents().Num(), 1), Here = Ground.AgentsHere(Level), For = AgentsFor(Link, Level, Called);
	if (!For)
	{
		return;
	}
	const bool bBack = Link.Direction == ENavLinkDirection::RightToLeft; // Its ends are turned round, and which of them falls isn't
	FString Fields = TEXT("start = ") + Place(bBack ? Link.Right : Link.Left) + TEXT(", end = ") + Place(bBack ? Link.Left : Link.Right);
	if (Link.Direction != ENavLinkDirection::BothWays) Fields += TEXT(", bothWays = false");
	if (Link.LeftProjectHeight > 0) Fields += TEXT(", startFalls = ") + Number(Link.LeftProjectHeight / 100);
	if (Link.MaxFallDownLength > 0) Fields += TEXT(", endFalls = ") + Number(Link.MaxFallDownLength / 100);
	Fields += TEXT(", reach = ") + Number(FMath::Max(Link.SnapRadius, 1.0f) / 100) + TEXT(", rise = ") + (Link.bUseSnapHeight ? Number(FMath::Max(Link.SnapHeight, 1.0f) / 100) : FString(TEXT("-1")));
	if (bIsSmart) Fields += TEXT(", smart = true");
	TArray<const UClass*> Areas;
	for (int32 i = 0; i < Count; i++)
	{
		Areas.Add(For >> i & 1 ? AreaFor(Link.GetAreaClass(), Actor, i) : nullptr);
	}
	const bool bAll = (For & Here) == Here && !Areas.ContainsByPredicate([&Areas](const UClass* One) { return One && One != *Areas.FindByPredicate([](const UClass* Any) { return Any != nullptr; }); });
	for (int32 i = 0; i < Count; i++)
	{
		if (!Areas[i])
		{
			continue;
		}
		if (const bool bWalked = Purr::IsWalked(Areas[i]); bWalked || bIsSmart) // A simple one that nobody may cross stays so
		{
			const FString Area = bWalked ? Ground.NumberOf(Areas[i]) : FString();
			Out.Add(TEXT("Navigation.LinkInfo { ") + Fields + (bWalked ? FString::Printf(TEXT(", area = %s - 1, mask = 1 << (%s - 1)"), *Area, *Area) : FString(TEXT(", enabled = false")))
				+ (bAll ? FString() : FString::Printf(TEXT(", everyAgent = false, agent = \"%s\""), Agents().IsValidIndex(i) ? *Ground.AgentName(Agents()[i].Name) : TEXT(""))) + TEXT(" }"));
		}
		if (bAll)
		{
			break;
		}
	}
}

void FPurrLinks::Write(const AActor& Actor, const UWorld* Level, const FPurrBodies& Bodies, TArray<FString>& Parts, TArray<FPurrBodies::FChild>& Children)
{
	const ANavLinkProxy* Proxy = Cast<ANavLinkProxy>(&Actor);
	const bool bPlain = !Actor.IsA<ASimulatedActor>();
	const FString Whose = Actor.GetActorNameOrLabel(), Class = Actor.GetClass()->GetPathName();
	int32 Count = 0;
	for (const FHas& One : LinksOf(Actor))
	{
		const bool bItself = Proxy && One.By && One.By == Proxy->GetSmartLinkComp();
		const FString Called = One.By && !bItself ? Whose + TEXT("'s ") + One.By->GetName() : One.bSmart ? Whose + TEXT("'s smart link") : Whose;
		TArray<FString> Infos;
		for (int32 i = 0; One.bRelevant && i < One.Links.Num(); i++)
		{
			const FNavigationLink& Link = One.Links[i];
			Info(Link, One.bSmart, Actor, Level, One.bSmart ? Called : FString::Printf(TEXT("%s's simple link %d"), *Called, i), Infos);
			if (Level && !One.bSmart)
			{
				const FTransform Place = One.On * Actor.GetActorTransform();
				Ground.Has(*Level, Place.TransformPosition(Link.Left), Place.TransformPosition(Link.Right));
			}
		}
		const UNavLinkCustomComponent* Smart = Cast<UNavLinkCustomComponent>(One.By);
		if (Smart && Level)
		{
			Ground.Has(Smart->GetId().GetId());
		}
		bSmart |= One.bSmart && One.bRelevant;
		bNeeds |= !bHas && Infos.Num();
		if (Smart && bPlain && bSwitches && !One.bRelevant && bItself)
		{
			Say(TEXT("irrelevant ") + Actor.GetPathName(), FString::Printf(TEXT("Simulated code has %s, which has no smart link: switching it does nothing. Tick Smart Link Is Relevant in its Details."), *Whose));
		}
		if (const FBoolProperty* Box = Smart && One.bRelevant && Moves(Actor) ? FindFProperty<FBoolProperty>(UNavLinkCustomComponent::StaticClass(), TEXT("bCreateBoxObstacle")) : nullptr; Box && Box->GetPropertyValue_InContainer(Smart))
		{
			Say(TEXT("box ") + Class + Smart->GetName(), FString::Printf(TEXT("%s has Create Box Obstacle on. Its box stays on the NavMesh where the Actor stood when paths were built, wherever the match moves it. For one that goes along, give the Actor a Nav Modifier."), *Called));
		}
		if (One.bRelevant && !bPlain)
		{
			const USceneComponent* By = Cast<USceneComponent>(One.By);
			if (const USceneComponent* On = By ? Bodies.Shifted(&Actor, By) : nullptr)
			{
				Say(TEXT("shifted ") + Class + By->GetName(), FString::Printf(TEXT("%s's %s, which simulated code may move, has the links of %s on it. In the match a link stays where it is on its Actor. Attach %s to the root, or have simulated code give the Actor its links with FMatchNavigation::SetLinks or Match Navigation Set Links as it moves."),
					*Whose, *On->GetName(), *By->GetName(), *By->GetName()));
			}
		}
		if ((!bHas || !Infos.Num()) && !(Smart && bSwitches))
		{
			continue;
		}
		FString Text;
		if (Smart && bSwitches)
		{
			const FNavigationLink& Link = One.Links[0];
			const int32 First = FMath::CountTrailingZeros(Link.SupportedAgents.GetAgentBits());
			const auto NumberFor = [&](const UClass* Area) { return Ground.NumberOf(Area ? AreaFor(Area, Actor, First) : nullptr); };
			TArray<FString> Has = { FString::Printf(TEXT("Which = %llu"), Purr::ComponentKey(*Smart)) };
			if (!One.bRelevant) Has.Add(TEXT("Relevant = false"));
			if (!Smart->IsEnabled()) Has.Add(TEXT("Enabled = false"));
			if (const FString Area = NumberFor(Smart->GetEnabledArea()); Area != TEXT("0")) Has.Add(TEXT("EnabledArea = ") + Area);
			if (const FString Area = NumberFor(Smart->GetDisabledArea()); Area != TEXT("-1")) Has.Add(TEXT("DisabledArea = ") + Area);
			FString Ends = FString::Printf(TEXT("Left = %s, Right = %s"), *Vector(Link.Left), *Vector(Link.Right));
			if (Link.Direction != ENavLinkDirection::BothWays) Ends += FString(TEXT(", Direction = ENavLinkDirection.")) + (Link.Direction == ENavLinkDirection::LeftToRight ? TEXT("LeftToRight") : TEXT("RightToLeft"));
			if (Link.SupportedAgents.GetAgentBits() != FNavAgentSelector::AllAgentsMask) Ends += FString::Printf(TEXT(", SupportedAgents = %d"), int32(Link.SupportedAgents.GetAgentBits()));
			Has.Add(TEXT("Link = FNavigationLink { ") + Ends + TEXT(" }"));
			Text = TEXT("UNavLinkCustomComponent { ") + FString::Join(Has, TEXT(", ")) + TEXT(" }");
		}
		const FString Links = Infos.Num() ? TEXT("Navigation.Links { zUp = true, all = [") + FString::Join(Infos, TEXT(", ")) + TEXT("] }") : FString();
		if (bItself)
		{
			for (const FString& Part : { Text, Links })
			{
				if (!Part.IsEmpty()) Parts.Add(Part);
			}
			continue;
		}
		FPurrBodies::FChild& Child = Children.AddDefaulted_GetRef();
		Child.Is = One.By;
		Child.bPlace = One.bSmart;
		Child.Name = FString::Printf(TEXT("PurrLink%d"), Count++);
		Child.Text = FString::Printf(TEXT("entity %s { %s "), *Child.Name, *FPurrObstacles::Place(Actor, One.On, FVector::ZeroVector, FQuat::Identity, false)) + (Text.IsEmpty() ? FString() : Text + TEXT("; ")) + (Links.IsEmpty() ? FString() : Links + TEXT("; ")) + TEXT("}");
	}
}

TArray<FString> FPurrLinks::Own(const AActor& Proxy)
{
	TArray<FString> Out;
	const UBlueprint* Blueprint = Proxy.IsA<ANavLinkProxy>() && CastChecked<ANavLinkProxy>(&Proxy)->bSmartLinkIsRelevant ? UBlueprint::GetBlueprintFromClass(Proxy.GetClass()) : nullptr;
	const UFunction* Reached = Blueprint ? Proxy.GetClass()->FindFunctionByName(TEXT("ReceiveSmartLinkReached")) : nullptr;
	if (Reached && Reached->GetOwnerClass() != ANavLinkProxy::StaticClass())
	{
		Out.Add(TEXT("Event Receive Smart Link Reached doesn't run in the match, which tells the Actor that came to the link. Move its nodes to that Actor's Blueprint, after On Smart Link Reached (Simulated)."));
	}
	TArray<UEdGraph*> Graphs;
	if (Blueprint)
	{
		Blueprint->GetAllGraphs(Graphs);
	}
	for (const UEdGraph* Graph : Graphs)
	{
		if (Graph->GetFName() != UEdGraphSchema_K2::FN_UserConstructionScript && Graph->Nodes.ContainsByPredicate([](const UEdGraphNode* Node)
		{
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
			return Call && Call->IsNodeEnabled() && Call->FunctionReference.GetMemberName() == TEXT("SetSmartLinkEnabled");
		}))
		{
			Out.Add(TEXT("Set Smart Link Enabled is this machine's alone in a Nav Link Proxy's own graph, and the match's agents go on as before. Have a simulated Actor do it: give that a variable of the type Nav Link Proxy, and use Set Smart Link Enabled on it after a (Simulated) event."));
			break;
		}
	}
	return Out;
}

void FPurrLinks::Check(const UWorld& Level)
{
	if (!Ground.AgentsHere(&Level))
	{
		return; // Which is said of those who walk, and of nobody else
	}
	for (TActorIterator<AActor> Actor(&Level); Actor; ++Actor)
	{
		const TArray<FHas> All = Actor->IsEditorOnly() ? TArray<FHas>() : LinksOf(**Actor);
		const bool bMoves = All.Num() && Moves(**Actor);
		for (const FHas& One : All)
		{
			for (int32 i = 0; One.bRelevant && !bMoves && i < One.Links.Num(); i++)
			{
				CheckOne(One, i, **Actor, Level);
			}
		}
		for (const FString& Why : All.Num() ? Own(**Actor) : TArray<FString>())
		{
			Say(Why + Actor->GetClass()->GetPathName(), GetNameSafe(Actor->GetClass()->ClassGeneratedBy) + TEXT(": ") + Why);
		}
	}
}

// Whether someone comes to it, and over it. As the first of the agents it's for finds it
void FPurrLinks::CheckOne(const FHas& Has, int32 Index, const AActor& Actor, const UWorld& Level)
{
	const FNavigationLink& Link = Has.Links[Index];
	const FString Whose = Actor.GetActorNameOrLabel(), Called = Has.bSmart ? (Has.By && !Actor.IsA<ANavLinkProxy>() ? Whose + TEXT("'s ") + Has.By->GetName() : Whose + TEXT("'s smart link"))
		: FString::Printf(TEXT("%s's simple link %d"), Has.By ? *(Whose + TEXT("'s ") + Has.By->GetName()) : *Whose, Index);
	const int32 For = AgentsFor(Link, &Level, Called);
	const int32 First = For ? FMath::CountTrailingZeros(For) : 0;
	if (!For || (!Has.bSmart && !Purr::IsWalked(AreaFor(Link.GetAreaClass(), Actor, First))))
	{
		return;
	}
	const FName Agent = Agents().IsValidIndex(First) ? Agents()[First].Name : UNavigationSystemV1::GetDefaultSupportedAgent().Name;
	const FTransform Place = Has.On * Actor.GetActorTransform();
	const bool bBack = Link.Direction == ENavLinkDirection::RightToLeft;
	const double Reach = FMath::Max(Link.SnapRadius, 1.0f), Step = Ground.StepOf(Level, Agent), Rise = Link.bUseSnapHeight ? FMath::Max(Link.SnapHeight, 1.0f) : Step;
	const FVector Ends[] = { Place.TransformPosition(Link.Left), Place.TransformPosition(Link.Right) };
	const FPurrNavBake::FNear On[] = { Ground.Near(Level, Agent, Ends[0], Reach, Rise, bBack ? Link.MaxFallDownLength : Link.LeftProjectHeight),
		Ground.Near(Level, Agent, Ends[1], Reach, Rise, bBack ? Link.LeftProjectHeight : Link.MaxFallDownLength) };
	const FString Key = Actor.GetPathName() + GetNameSafe(Has.By) + FString::FromInt(Index);
	for (int32 i = 0; i < 2; i++)
	{
		if (On[i].bJoins)
		{
			continue;
		}
		const TCHAR* const Of = Has.bSmart ? (i ? TEXT("its end") : TEXT("its start")) : i ? TEXT("its Right end") : TEXT("its Left end");
		const bool bBeside = On[i].Aside > Reach, bOff = !bBeside || FMath::Abs(On[i].Under) > Rise;
		const FString Far = On[i].Aside >= UE_BIG_NUMBER ? FString(TEXT("there's none in the level")) : FString::Printf(TEXT("the nearest is %s%s%s"), bBeside ? *(Centimeters(On[i].Aside) + TEXT(" beside it")) : TEXT(""),
			bBeside && bOff ? TEXT(" and ") : TEXT(""), bOff ? *(Centimeters(On[i].Under) + (On[i].Under > 0 ? TEXT(" under it") : TEXT(" over it"))) : TEXT(""));
		Say(TEXT("joins ") + Key, FString::Printf(TEXT("%s has no ground at %s, so nobody goes over it: %s. Move that end onto the ground%s."), *Called, Of, *Far,
			!Has.bSmart && bBeside ? TEXT(", or raise its Snap Radius") : TEXT("")));
		return;
	}
	const double Up = (Ends[1].Z - On[1].Under) - (Ends[0].Z - On[0].Under), Across = FVector::Dist2D(Ends[0], Ends[1]);
	const double Climbs = Link.Direction == ENavLinkDirection::BothWays ? FMath::Abs(Up) : bBack ? -Up : Up;
	if (!Has.bSmart && Climbs > FMath::Max(Step, Across)) // Else there may be a slope
	{
		Say(TEXT("climbs ") + Key, FString::Printf(TEXT("%s goes up %s, and who comes to a simple link walks straight on, into the wall there. %sFor a way up, tick Smart Link Is Relevant instead, and have the Actor launch itself as it comes to it: ON(SmartLinkReached), or On Smart Link Reached (Simulated)."), *Called, *Centimeters(Climbs),
			Link.Direction == ENavLinkDirection::BothWays ? *FString::Printf(TEXT("Set its Direction to %s, and it's only a way down. "), Up > 0 ? TEXT("Right to Left") : TEXT("Left to Right")) : TEXT("")));
	}
}

void FPurrLinks::End()
{
	bNeeds |= !bHas && Ground.HasLinks();
	const auto Line = [this](const TArray<TPair<FString, FString>>& Of) { return Of.FindByPredicate([this](const TPair<FString, FString>& One) { return Ground.IsIn(One.Key); }); };
	if (const TPair<FString, FString>* One = bSmart || Ground.HasLinks(true) ? nullptr : Line(Hears))
	{
		Warnings.Add(FPurrSaid::Of(One->Value, TEXT(""), TEXT("Nothing in the match has a smart link, so this never runs. Put a Nav Link Proxy where it should, tick Smart Link Is Relevant in its Details, and put the ends of its Smart Link on the ground."), false));
	}
	if (const TPair<FString, FString>* One = Ground.AgentsHere() ? nullptr : Line(Lays))
	{
		Warnings.Add(FPurrSaid::Of(One->Value, TEXT(""), TEXT("The match has no ground for these links to join. Put a Nav Mesh Bounds Volume over the level's floor, choose Build > Build Paths and save the level."), false));
	}
}
