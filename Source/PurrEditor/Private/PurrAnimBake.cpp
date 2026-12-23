#include "PurrAnimBake.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PurrAnimClips.h"
#include "PurrAnimator.h"
#include "PurrBlueprints.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrText.h"
#include "Simulated.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectIterator.h"

using FParameter = FPurrAnimGraph::FParameter;
using FBone = FPurrAnimGraph::FBone;
using namespace PurrText;

namespace
{
	FString Pair(const FVector2D& V)
	{
		return FString::Printf(TEXT("float2(%s, %s)"), *Number(V.X), *Number(V.Y));
	}

	FString Quoted(const FString& Is)
	{
		return TEXT("\"") + Is.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")).Replace(TEXT("\n"), TEXT("\\n")).Replace(TEXT("\r"), TEXT("\\r")).Replace(TEXT("\t"), TEXT("\\t")) + TEXT("\"");
	}

	FString Floats(const TArray<float>& All)
	{
		return TEXT("[") + FString::JoinBy(All, TEXT(", "), [](float One) { return Float(One); }) + TEXT("]");
	}

	FString Ints(const TArray<int32>& All)
	{
		return TEXT("[") + FString::JoinBy(All, TEXT(", "), [](int32 One) { return FString::FromInt(One); }) + TEXT("]");
	}

	FString Hashed(const FString& Name)
	{
		return FString::FromInt(Purr::NameHash(Name));
	}

	// A value of the package's, its fields said where they aren't what it has without
	struct FFields
	{
		TArray<FString> All;

		void Say(const TCHAR* Name, const FString& Is) { All.Add(FString::Printf(TEXT("%s = %s"), Name, *Is)); }
		void Say(const TCHAR* Name, double Is, double Without) { if (Is != Without) Say(Name, Number(Is)); }
		void Index(const TCHAR* Name, int32 Is, int32 Without = INDEX_NONE) { if (Is != Without) Say(Name, FString::FromInt(Is)); }
		void Flag(const TCHAR* Name, bool bIs) { if (bIs) Say(Name, FString(TEXT("true"))); }
		void List(const TCHAR* Name, const TArray<FString>& Is) { if (Is.Num()) Say(Name, TEXT("[") + FString::Join(Is, TEXT(", ")) + TEXT("]")); }

		FString As(const TCHAR* Type) const { return All.IsEmpty() ? FString::Printf(TEXT("Animator.%s { }"), Type) : FString::Printf(TEXT("Animator.%s { %s }"), Type, *FString::Join(All, TEXT(", "))); }
		FString Data(const TCHAR* Type, const FString& Name) const { return FString::Printf(TEXT("data Animator.%s %s\n{\n    %s\n}\n"), Type, *Name, *FString::Join(All, TEXT(",\n    "))); }
	};

	// The end of a name that keeps it apart from another's
	FString Apart(const FString& Key)
	{
		return FString::Printf(TEXT("_%08x"), uint32(Purr::NameHash(Key)));
	}

	// The one the plugin finds a sequence by, as this machine shows it: none for a pose
	int32 HashOf(const FPurrAnimGraph::FClip& Is)
	{
		return Is.Of && Is.Frame == INDEX_NONE ? Purr::NameHash(Is.Of->GetPathName() + (Is.bLoop ? TEXT("|loop") : TEXT("|once"))) : 0;
	}

	// Where a mesh is on its Actor, the same for each Actor of a class wherever that is
	FTransform Placed(const USceneComponent* Is, const AActor* Actor)
	{
		FTransform Out = FTransform::Identity;
		for (const USceneComponent* One = Is; One && One != Actor->GetRootComponent(); One = One->GetAttachParent())
		{
			if (!One->GetAttachSocketName().IsNone() || One->IsUsingAbsoluteLocation() || One->IsUsingAbsoluteRotation() || One->IsUsingAbsoluteScale() || !One->GetAttachParent())
			{
				return Is->GetComponentTransform().GetRelativeTransform(Actor->GetActorTransform());
			}
			Out = Out * One->GetRelativeTransform();
		}
		return Out;
	}

	FString Listed(TArray<FString> Names)
	{
		constexpr int32 Most = 12;
		Names.RemoveAll([](const FString& One) { return One.IsEmpty(); });
		const int32 More = Names.Num() - Most;
		if (More > 0)
		{
			Names.SetNum(Most);
			Names.Add(FString::Printf(TEXT("%d more"), More));
		}
		return Names.IsEmpty() ? FString(TEXT("none")) : FString::Join(Names, TEXT(", "));
	}

	// Each notify of an animation and when it is, those of a composite's parts too
	void EachNotify(const UAnimSequenceBase* Of, TFunctionRef<void(const FAnimNotifyEvent&, double)> Do)
	{
		for (const FAnimNotifyEvent& One : Of->Notifies)
		{
			Do(One, One.GetTriggerTime());
		}
		const UAnimComposite* Whole = Cast<UAnimComposite>(Of);
		for (const FAnimSegment& Part : Whole ? Whole->AnimationTrack.AnimSegments : TArray<FAnimSegment>())
		{
			const UAnimSequenceBase* Its = Part.GetAnimReference();
			const double Rate = Part.GetValidPlayRate(), Takes = Part.AnimEndTime - Part.AnimStartTime;
			for (int32 Round = 0; Its && Round < FMath::Max(Part.LoopingCount, 1); Round++)
			{
				EachNotify(Its, [&](const FAnimNotifyEvent& One, double At)
				{
					if (At >= Part.AnimStartTime && At <= Part.AnimEndTime)
					{
						Do(One, Part.StartPos + (Round * Takes + (Rate > 0 ? At - Part.AnimStartTime : Part.AnimEndTime - At)) / FMath::Abs(Rate));
					}
				});
			}
		}
	}

	const FProperty* FieldOf(const UStruct* In, const FString& Name)
	{
		for (TFieldIterator<FProperty> It(In); It && !Name.IsEmpty(); ++It)
		{
			if (Purr::CodeName(**It).Equals(Name, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// What an object or an event has in a field of its own of that name. Out stays where it has none
	void Take(const UStruct* In, const void* At, const FString& Name, double& Out)
	{
		if (const FNumericProperty* Is = CastField<FNumericProperty>(FieldOf(In, Name)))
		{
			const void* Its = Is->ContainerPtrToValuePtr<void>(At);
			Out = Is->IsFloatingPoint() ? Is->GetFloatingPointPropertyValue(Its) : double(Is->GetSignedIntPropertyValue(Its));
		}
	}

	void Take(const UStruct* In, const void* At, const FString& Name, FString& Out)
	{
		const FProperty* Is = FieldOf(In, Name);
		if (const FStrProperty* String = CastField<FStrProperty>(Is))
		{
			Out = String->GetPropertyValue_InContainer(At);
		}
		else if (const FNameProperty* Named = CastField<FNameProperty>(Is))
		{
			Out = Named->GetPropertyValue_InContainer(At).ToString();
		}
	}

	const UScriptStruct* StructNamed(const FString& Name)
	{
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			if (It->GetStructCPPName().Equals(Name, ESearchCase::CaseSensitive))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// By an EKind
	const TCHAR* const Kinds[] = { TEXT("Float"), TEXT("Int"), TEXT("Bool") };
	const TCHAR* const Called[] = { TEXT("a float"), TEXT("a whole number"), TEXT("a bool") };
	const TCHAR* const Setters[] = { TEXT("SetFloat"), TEXT("SetInteger"), TEXT("SetBool") };
	const TCHAR* const Getters[] = { TEXT("GetFloat"), TEXT("GetInteger"), TEXT("GetBool") };

	// An Actor's class and those of its simulated components, and what they're made from: whose code is about it
	TSet<FString> ClassesOf(const AActor* Actor)
	{
		TSet<FString> Classes;
		const auto Add = [&Classes](const UClass* Class)
		{
			for (; Class && Class != AActor::StaticClass() && Class != UActorComponent::StaticClass(); Class = Class->GetSuperClass())
			{
				Classes.Add(Purr::CodeName(*Class));
			}
		};
		Add(Actor->GetClass());
		Actor->ForEachComponent<USimulatedComponent>(false, [&Add](const USimulatedComponent* Part) { Add(Part->GetClass()); });
		return Classes;
	}
}

FPurrAnimBake::FPurrAnimBake(TConstArrayView<FString> Fields)
{
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		const int32 Count = Line.ParseIntoArray(Words, TEXT("\t"), false);
		if (Count == 6 && Words[0] == TEXT("animator"))
		{
			bAny |= Words[2] == TEXT("any");
			Asks.Add({ Words[1], Words[2], Words[3], Words[4], Words[5] });
		}
		else if (Count == 9 && Words[0] == TEXT("notify"))
		{
			FHeard& Is = Heard.Add(*Words[1]);
			Is.Event = Words[2];
			Is.bCan = Words[3] == TEXT("yes");
			Is.Float = Words[4];
			Is.Int = Words[5];
			Is.Text = Words[6];
			Words[7].ParseIntoArray(Is.By, TEXT(" "));
			Is.At = Words[8];
		}
	}
}

void FPurrAnimBake::Fail(const FString& Why)
{
	bGood = false;
	UE_LOG(LogPurr, Error, TEXT("%s"), *Why);
}

FString FPurrAnimBake::Of(const AActor* Actor)
{
	TInlineComponentArray<UPurrAnimatorComponent*> Its(Actor);
	Last = nullptr;
	const TSet<FString> Classes = ClassesOf(Actor);
	Here.Append(Classes);
	if (Its.IsEmpty())
	{
		Miss(Actor);
		return FString();
	}
	Playing.Append(Classes);
	const FString Name = Actor->GetActorNameOrLabel();
	if (Its.Num() > 1)
	{
		Fail(FString::Printf(TEXT("%s has %d Purr Animators, %s and %s among them, and an Actor of the match has one. Remove the others, and give each mesh that plays its own an Actor of its own."),
			*Name, Its.Num(), *Its[0]->GetName(), *Its[1]->GetName()));
		return FString();
	}
	FString Why;
	const USkeletalMeshComponent* Plays = Its[0]->FindMesh(&Why);
	const USkeletalMesh* Mesh = Plays ? Plays->GetSkeletalMeshAsset() : nullptr;
	const UAnimBlueprint* Blueprint = Plays ? Cast<UAnimBlueprint>(UBlueprint::GetBlueprintFromClass(Plays->AnimClass)) : nullptr;
	if (!Mesh || !Blueprint)
	{
		Fail(!Plays ? Why : !Mesh ? FString::Printf(TEXT("%s's %s has an Animation Blueprint and no mesh to play it on. Pick a Skeletal Mesh Asset in its Details."), *Name, *Plays->GetName())
			: FString::Printf(TEXT("%s's %s plays %s, whose Animation Blueprint isn't in the project. Pick one that is as its Anim Class."), *Name, *Plays->GetName(), *GetNameSafe(Plays->AnimClass)));
		return FString();
	}
	const FTransform On = Placed(Plays, Actor);
	const FString Key = FString::Join(TArray<FString>{ Plays->AnimClass->GetPathName(), Mesh->GetPathName(), Vector(On.GetLocation()), Turn(On.GetRotation()), Vector(On.GetScale3D()) }, TEXT("|"));
	int32 Which = All.IndexOfByPredicate([&Key](const TUniquePtr<FPlayed>& One) { return One->Key == Key; });
	if (Which == INDEX_NONE)
	{
		Which = All.Add(MakeUnique<FPlayed>());
		FPlayed& New = *All[Which];
		New.Blueprint = Blueprint;
		New.Mesh = Mesh;
		New.Key = Key;
		New.Name = Purr::CodeName(Blueprint->GetName()) + Apart(Key);
		New.Class = Plays->AnimClass->GetPathName();
		bGood &= New.Graph.Read(Blueprint, Mesh, On);
		TSet<TPair<FName, const UEdGraphNode*>> Said;
		for (const FPurrAnimGraph::FUnsent& One : New.Graph.Unsent)
		{
			const UEdGraphNode* At = One.Node.Get();
			if (At && Hears(One.Name) && !Said.Contains({ One.Name, At }))
			{
				Said.Add({ One.Name, At });
				bGood = false;
				FPurrBlueprints::SayOf(At, FString::Printf(TEXT("The match sends %s as a state that plays an animation is entered or left, and has no moment for this one. Name it in that state's Details, as its Entered or Left State Event."), *One.Name.ToString()), true);
			}
		}
	}
	FPlayed& Is = *All[Which];
	Last = Plays;
	LastIs = Which;
	Check(Actor, Is);
	return FString::Printf(TEXT("Animator.Animated { controller = Animator.Controller.%s"), *Is.Name) + (Is.Graph.bMovesActor ? TEXT(", applyRootMotion = true") : TEXT(""))
		+ (Plays->GlobalAnimRateScale != 1 ? TEXT(", speed = ") + Number(Plays->GlobalAnimRateScale) : FString()) + TEXT(" }");
}

int32 FPurrAnimBake::BoneOf(const USkeletalMeshComponent* On, FName Bone) const
{
	return On && On == Last && !Bone.IsNone() ? All[LastIs]->Graph.Bones.IndexOfByPredicate([Bone](const FBone& One) { return One.Name == Bone; }) : INDEX_NONE;
}

// ---- The names code has for what's in one

// Whether it hasn't what's asked for, and what to do
bool FPurrAnimBake::Lacks(const FAsk& Ask, const FPurrAnimGraph& Graph, FString& Why) const
{
	const auto Is = [&Ask](const FString& Name) { return Name.Equals(Ask.Name, ESearchCase::IgnoreCase); };
	TArray<FString> Names;
	if (Ask.Kind == TEXT("parameter"))
	{
		const FParameter* Its = Graph.Parameters.FindByPredicate([&Is](const FParameter& One) { return Is(One.Name); });
		if (!Its)
		{
			for (const FParameter& One : Graph.Parameters)
			{
				Names.Add(One.Name);
			}
			Why = FString::Printf(TEXT("uses the variable \"%s\", and there's no number, bool or enum of that name in it. It has %s. Use one of those, or add \"%s\" to its Variables"), *Ask.Name, *Listed(Names), *Ask.Name);
			return true;
		}
		const int32 Has = int32(Its->Kind), Wants = Ask.Type == TEXT("Float") ? 0 : Ask.Type == TEXT("Int") ? 1 : 2;
		if (Has != Wants && !(Has == 0 && Wants == 1)) // A whole number is a float too
		{
			Why = FString::Printf(TEXT("uses the variable \"%s\" as %s, and in it that's %s. Use %s and %s"), *Ask.Name, Called[Wants], Called[Has], Setters[Has], Getters[Has]);
			return true;
		}
		return false;
	}
	if (Ask.Kind == TEXT("state"))
	{
		const int32 Layer = Ask.Type.IsEmpty() ? INDEX_NONE : FCString::Atoi(*Ask.Type);
		const bool bOne = Graph.Layers.IsValidIndex(Layer);
		for (const FPurrAnimGraph::FState& One : Graph.States)
		{
			int32 Machine = One.Machine;
			while (bOne && Machine != INDEX_NONE && Machine != Graph.Layers[Layer].Machine)
			{
				Machine = Graph.Machines[Machine].Parent;
			}
			if (Machine == INDEX_NONE)
			{
				continue; // Another layer's
			}
			if (Is(One.Name) || Is(One.Path))
			{
				return false;
			}
			Names.AddUnique(One.Path);
		}
		Why = FString::Printf(TEXT("asks for the state \"%s\", which isn't in it%s. It has %s there. Use one of those, by its path or its last name alone, or add the state to its state machine"), *Ask.Name,
			bOne ? *FString::Printf(TEXT(" on layer %d, %s"), Layer, *Graph.Layers[Layer].Name) : TEXT(""), *Listed(Names));
		return true;
	}
	if (Ask.Kind == TEXT("layer"))
	{
		for (const FPurrAnimGraph::FLayer& One : Graph.Layers)
		{
			if (Is(One.Name))
			{
				return false;
			}
			Names.Add(One.Name);
		}
		Why = FString::Printf(TEXT("asks for the layer \"%s\", which isn't in it. Each state machine and player of its AnimGraph is one, by its name: %s. Use one of those"), *Ask.Name, *Listed(Names));
		return true;
	}
	if (Ask.Kind == TEXT("bone"))
	{
		for (const FBone& One : Graph.Bones)
		{
			const FString Name = One.Name.IsNone() ? FString() : One.Name.ToString();
			if (Is(Name))
			{
				return false;
			}
			if (!Name.IsEmpty() && (Name.Contains(Ask.Name) || Ask.Name.Contains(Name)))
			{
				Names.Add(Name);
			}
		}
		Why = FString::Printf(TEXT("asks for the bone or socket \"%s\", which its Skeletal Mesh hasn't. "), *Ask.Name)
			+ (Names.Num() ? FString::Printf(TEXT("Near that are %s: use one of those, or add a socket named \"%s\" in its Skeleton Tree"), *Listed(Names), *Ask.Name) : FString(TEXT("Use a name of its Skeleton Tree, or add a socket there")));
		return true;
	}
	return false;
}

// One with no animator: a method that uses one never runs for it
void FPurrAnimBake::Miss(const AActor* Actor)
{
	const TSet<FString> Classes = ClassesOf(Actor);
	const FAsk* Ask = Asks.FindByPredicate([&Classes](const FAsk& One) { return One.Kind == TEXT("uses") && Classes.Contains(One.Class); });
	const FString Class = Purr::CodeName(*Actor->GetClass());
	if (Ask && !Missed.Contains(Class))
	{
		Missed.Add(Class);
		bGood = false;
		Errors.Add(FString::Printf(TEXT("%s:1: error: PUE0018: %s uses its Actor's Purr Animator, and %s has none, so the match couldn't run this. Add one to %s, in its constructor (Animator = CreateDefaultSubobject<UPurrAnimatorComponent>(TEXT(\"Animator\"))) or with Add in its Blueprint's Components."),
			*Ask->At, *Ask->Class, *Actor->GetActorNameOrLabel(), *Class));
	}
}

void FPurrAnimBake::Check(const AActor* Actor, FPlayed& Its)
{
	const TSet<FString> Classes = ClassesOf(Actor);
	const bool bLooks = Asks.ContainsByPredicate([&Classes](const FAsk& One) { return One.Kind == TEXT("looks") && Classes.Contains(One.Class); })
		|| Its.Graph.Bones.ContainsByPredicate([](const FBone& One) { return One.Name == TEXT("head"); });
	for (int32 i = 0; i < Asks.Num(); i++)
	{
		const FAsk& Ask = Asks[i];
		if (!Classes.Contains(Ask.Class) || Its.Asked.Contains(i))
		{
			continue;
		}
		Its.Asked.Add(i);
		if (Ask.Kind == TEXT("parameter"))
		{
			Its.Set.Add(Ask.Name.ToLower());
		}
		FString Why;
		if (Ask.Kind == TEXT("head") && !bLooks)
		{
			Why = TEXT("looks at something, and its Skeletal Mesh has no bone named head to look with. Name the one that looks in the same method: Animator->SetLookAtBone(TEXT(\"...\"))");
		}
		else if (!Lacks(Ask, Its.Graph, Why))
		{
			continue;
		}
		bGood = false;
		Errors.Add(FString::Printf(TEXT("%s:1: error: PUE0018: %s, played by %s's Purr Animator: %s %s."), *Ask.At, *Its.Blueprint->GetName(), *Actor->GetActorNameOrLabel(), *Ask.Class, *Why));
	}
}

// A match runs no Event Graph, so a variable that only one sets, or a C++ Anim Instance, stays as it begins
void FPurrAnimBake::CheckSet(const FPlayed& Its) const
{
	const FPurrAnimGraph& Graph = Its.Graph;
	TSet<int32> Used;
	const auto Ways = [&Used](const TArray<FPurrAnimGraph::FTransition>& Out)
	{
		for (const FPurrAnimGraph::FTransition& Way : Out)
		{
			for (const FPurrAnimGraph::FCondition& One : Way.When)
			{
				Used.Append({ One.Of == FPurrAnimGraph::EMeasure::Parameter ? One.Parameter : INDEX_NONE, One.Against });
			}
		}
	};
	for (const FPurrAnimGraph::FState& One : Graph.States)
	{
		Used.Append({ One.SpeedParameter, One.TimeParameter });
		Ways(One.Out);
	}
	for (const FPurrAnimGraph::FMachine& One : Graph.Machines)
	{
		Ways(One.Entries);
	}
	for (const FPurrAnimGraph::FLayer& One : Graph.Layers)
	{
		Used.Add(One.WeightParameter);
	}
	for (const FPurrAnimGraph::FMotion& One : Graph.Motions)
	{
		Used.Append({ One.X, One.Y });
		for (const FPurrAnimGraph::FChild& Child : One.Children)
		{
			Used.Add(Child.Weight);
		}
	}
	TArray<UK2Node_VariableSet*> Sets;
	for (const UAnimBlueprint* One = Its.Blueprint; One; One = UAnimBlueprint::GetParentAnimBlueprint(One))
	{
		FBlueprintEditorUtils::GetAllNodesOfClass(One, Sets);
	}
	for (int32 i = 0; i < Graph.Parameters.Num(); i++)
	{
		const FParameter& Is = Graph.Parameters[i];
		if (!Used.Contains(i) || Is.Name.IsEmpty() || Its.Set.Contains(Is.Name.ToLower()))
		{
			continue;
		}
		FString Root = Is.Name;
		Is.Name.Split(TEXT("."), &Root, nullptr);
		UK2Node_VariableSet* const* By = Sets.FindByPredicate([&Root](const UK2Node_VariableSet* One) { return One->GetVarNameString().Equals(Root, ESearchCase::IgnoreCase); });
		const FProperty* Own = Its.Blueprint->GeneratedClass ? Its.Blueprint->GeneratedClass->FindPropertyByName(*Root) : nullptr;
		const UClass* In = Own ? Own->GetOwnerClass() : nullptr;
		const FString Fix = FString::Printf(TEXT("a match runs no code of an Animation Blueprint, so %s stays %s in one. Set it in a SIMULATE() method, as Animator->%s(TEXT(\"%s\"), ...)."), *Is.Name,
			Is.Kind == FPurrAnimGraph::EKind::Bool ? Is.Value != 0 ? TEXT("true") : TEXT("false") : *Number(Is.Value), Setters[int32(Is.Kind)], *Is.Name);
		if (By)
		{
			FPurrBlueprints::SayOf(*By, FString::Printf(TEXT("The animations go by %s, and "), *Is.Name) + Fix, false);
		}
		else if (In && !In->ClassGeneratedBy)
		{
			UE_LOG(LogPurr, Warning, TEXT("The animations of %s go by %s, which is its C++ class's, %s, and %s"), *Its.Blueprint->GetName(), *Is.Name, *In->GetName(), *Fix);
		}
	}
}

// ---- What they play

// The notifies that are events of the match. This machine hears the rest, as Unreal does
TArray<FPurrAnimBake::FEvent> FPurrAnimBake::EventsOf(const FPurrAnimGraph::FClip& Is, double Length)
{
	TArray<FEvent> Out;
	if (!Is.Of || Is.Frame != INDEX_NONE)
	{
		return Out;
	}
	EachNotify(Is.Of, [&](const FAnimNotifyEvent& One, double At)
	{
		const UAnimNotify* Notify = One.Notify;
		const UAnimNotifyState* Lasts = One.NotifyStateClass;
		const FName Name = Notify ? FName(*Notify->GetNotifyName()) : Lasts ? FName(*Lasts->GetNotifyName()) : One.NotifyName;
		FHeard* Its = Hears(Name);
		if (!Its)
		{
			return;
		}
		if (Lasts)
		{
			Fail(FString::Printf(TEXT("%s's %s is a Notify State, which lasts, and the match's event %s is a moment. Put a notify named %s where the match is to hear it."), *Is.Of->GetName(), *Name.ToString(), *Its->Event, *Name.ToString()));
			return;
		}
		if (!Its->bCan)
		{
			Fail(FString::Printf(TEXT("%s's notify %s is the match's event %s, which has more than a notify gives one: a float, an int32 and an FString at most, each from a UPROPERTY of its name in the notify's class. Leave the event those, and look up the rest where it's heard."),
				*Is.Of->GetName(), *Name.ToString(), *Its->Event));
			return;
		}
		Its->bSent = true;
		FEvent& New = Out.AddDefaulted_GetRef();
		New.Time = FMath::Clamp(At, 0.0, Length);
		New.Name = Name.ToString();
		double Int = 0;
		const auto Give = [&](const UStruct* From, const void* Value)
		{
			Take(From, Value, Its->Float, New.Float);
			Take(From, Value, Its->Int, Int);
			Take(From, Value, Its->Text, New.Text);
		};
		if (const UScriptStruct* Type = StructNamed(Its->Event)) // As the event has them, where the notify doesn't say
		{
			const FStructOnScope Without(Type);
			Give(Type, Without.GetStructMemory());
		}
		if (Notify)
		{
			Give(Notify->GetClass(), Notify);
		}
		New.Int = int32(Int);
	});
	Out.StableSort([](const FEvent& A, const FEvent& B) { return A.Time < B.Time; });
	return Out;
}

FString FPurrAnimBake::Clip(const FPlayed& Its, const FPurrAnimGraph::FClip& Is)
{
	// One animation is another on another mesh
	const FString Of = Is.Of ? Is.Of->GetPathName() : FString(TEXT("ReferencePose"));
	const FString Name = Purr::CodeName(Is.Of ? Is.Of->GetName() : Of) + Apart(FString::Printf(TEXT("%s|%d|%d|%d|%s"), *Of, Is.bLoop, Is.bAdds, Is.Frame, *Its.Key));
	if (Clips.Contains(Name))
	{
		return Name;
	}
	FPurrAnimClip Made(Its.Graph, Is, Its.Mesh);
	const FString File = TEXT("clips/") + Name + TEXT(".clip");
	const int32 Hash = HashOf(Is);
	FFields Out;
	Out.Say(TEXT("length"), Number(Made.Length));
	Out.Say(TEXT("loop"), FString(Is.bLoop ? TEXT("true") : TEXT("false")));
	Out.Say(TEXT("rate"), Number(Made.Rate));
	Out.Say(TEXT("frames"), FString::FromInt(Made.Frames));
	Out.Say(TEXT("tracks"), FString::FromInt(Made.Tracks));
	Out.Say(TEXT("trackOf"), Ints(Made.TrackOf));
	Out.Say(TEXT("samples"), TEXT("S_") + Name);
	Out.Flag(TEXT("rooted"), Made.bRooted);
	TArray<FString> Events, Functions, Strings;
	for (const FEvent& One : EventsOf(Is, Made.Length))
	{
		Events.Add(FString::Printf(TEXT("Animator.ClipEvent { time = %s, kind = %s, floatParameter = %s, intParameter = %d }"), *Number(One.Time), *Hashed(One.Name), *Number(One.Float), One.Int));
		Functions.Add(Quoted(One.Name));
		Strings.Add(Quoted(One.Text));
	}
	Out.List(TEXT("events"), Events);
	Out.List(TEXT("eventFunctions"), Functions);
	Out.List(TEXT("eventStrings"), Strings);
	Out.Index(TEXT("hash"), Hash, 0);
	if (Hash)
	{
		Lines.AddUnique(FString::Printf(TEXT("clip\t%d\t%s\t%s"), Hash, Is.bLoop ? TEXT("loop") : TEXT("once"), *Of));
	}
	Files.Add(File, MoveTemp(Made.Samples));
	Clips.Add(Name, FString::Printf(TEXT("asset List<byte> S_%s = \"%s\";\n"), *Name, *File) + Out.Data(TEXT("Clip"), Name));
	return Name;
}

namespace
{
	// Every list of a controller's that others count into
	struct FLists
	{
		TArray<FString> Conditions, Transitions, States, Machines, Layers, Motions, Children, Planes;
		TArray<int32> Triangles;
		TArray<float> Shares, Eases;
		TArray<FString> Marks;

		// Adds the ways out of something, and says which are its
		void Ways(const TArray<FPurrAnimGraph::FTransition>& All, FFields& Of, const TCHAR* First, const TCHAR* Count)
		{
			const TCHAR* const Modes[] = { TEXT("If"), TEXT("IfNot"), TEXT("Greater"), TEXT("Less"), TEXT("Equals"), TEXT("NotEqual"), TEXT("GreaterOrEqual"), TEXT("LessOrEqual") };
			const TCHAR* const Measures[] = { TEXT("Parameter"), TEXT("Seconds"), TEXT("Part"), TEXT("Left"), TEXT("PartLeft"), TEXT("Ending"), TEXT("InState") };
			if (All.IsEmpty())
			{
				return;
			}
			Of.Index(First, Transitions.Num(), 0);
			Of.Index(Count, All.Num(), 0);
			for (const FPurrAnimGraph::FTransition& One : All)
			{
				FFields Is;
				Is.Index(TEXT("destination"), One.To.State);
				Is.Index(TEXT("destinationMachine"), One.To.Machine);
				Is.Index(TEXT("firstCondition"), Conditions.Num(), 0);
				Is.Index(TEXT("conditions"), One.When.Num(), 0);
				Is.Say(TEXT("duration"), One.Duration, 0);
				Is.Index(TEXT("ease"), One.Ease);
				if (One.Takes != FPurrAnimGraph::ETakes::Part) Is.Say(TEXT("takes"), FString(TEXT("Animator.Takes.")) + (One.Takes == FPurrAnimGraph::ETakes::Whole ? TEXT("Whole") : TEXT("Cubic")));
				Is.Flag(TEXT("early"), One.bEarly);
				Is.Flag(TEXT("stops"), One.bStops);
				Transitions.Add(Is.As(TEXT("Transition")));
				for (const FPurrAnimGraph::FCondition& When : One.When)
				{
					FFields What;
					What.Say(TEXT("mode"), FString(TEXT("Animator.ConditionMode.")) + Modes[int32(When.Mode)]);
					What.Index(TEXT("parameter"), When.Parameter, 0);
					What.Say(TEXT("threshold"), When.Threshold, 0);
					if (When.Of != FPurrAnimGraph::EMeasure::Parameter) What.Say(TEXT("of"), FString(TEXT("Animator.Measure.")) + Measures[int32(When.Of)]);
					What.Index(TEXT("against"), When.Against);
					Conditions.Add(What.As(TEXT("Condition")));
				}
			}
		}

		void Layer(const FPurrAnimGraph::FLayer& One, int32 Bones)
		{
			const TCHAR* const Blendings[] = { TEXT("Override"), TEXT("AdditiveOnParent"), TEXT("AdditiveOnMesh"), TEXT("OverrideOnMesh") };
			FFields Is;
			TArray<float> Its = One.Shares;
			if (One.WeightParameter == INDEX_NONE && One.Hides == INDEX_NONE)
			{
				Is.Say(TEXT("weight"), One.Weight, 1);
			}
			else if (One.Weight != 1) // Its weight is how much of it is on, so what that's times goes to the bones
			{
				if (Its.IsEmpty()) Its.Init(1, Bones);
				for (float& Share : Its) Share *= float(One.Weight);
			}
			Is.Say(TEXT("blending"), FString(TEXT("Animator.LayerBlending.")) + Blendings[int32(One.Blending)]);
			Is.Say(TEXT("machine"), FString::FromInt(One.Machine));
			if (Its.Num())
			{
				Is.Say(TEXT("firstShare"), FString::FromInt(Shares.Num()));
				Shares.Append(Its);
			}
			Is.Index(TEXT("synced"), One.Synced);
			Is.Flag(TEXT("quiet"), One.Synced != INDEX_NONE);
			Is.Index(TEXT("weightParameter"), One.WeightParameter);
			Is.Index(TEXT("steps"), One.Steps, 3);
			Is.Flag(TEXT("jumps"), One.bJumps);
			Is.Flag(TEXT("startsOver"), One.bStartsOver);
			Is.Flag(TEXT("ticks"), One.bTicks);
			Is.Index(TEXT("hides"), One.Hides);
			Is.Say(TEXT("hash"), Hashed(One.Name));
			Layers.Add(Is.As(TEXT("Layer")));
		}

		// One that blends others
		void Blend(const FPurrAnimGraph::FMotion& One)
		{
			const TCHAR* const Blends[] = { TEXT("Clip"), TEXT("Blend1D"), TEXT("Triangles2D"), TEXT("Direct") };
			FFields Is;
			Is.Say(TEXT("kind"), FString(TEXT("Animator.MotionKind.")) + Blends[int32(One.Kind)]);
			Is.Index(TEXT("parameterX"), One.X);
			Is.Index(TEXT("parameterY"), One.Y);
			Is.Index(TEXT("firstChild"), Children.Num(), 0);
			Is.Index(TEXT("children"), One.Children.Num(), 0);
			Is.Flag(TEXT("normalized"), One.bNormalized);
			Is.Flag(TEXT("led"), One.bLed);
			if (One.bPlane)
			{
				Is.Index(TEXT("plane"), Planes.Num());
				FFields Goes;
				Goes.Say(TEXT("low"), Pair(One.Low));
				Goes.Say(TEXT("high"), Pair(One.High));
				Goes.Flag(TEXT("wrapX"), One.bWrapX);
				Goes.Flag(TEXT("wrapY"), One.bWrapY);
				Goes.Index(TEXT("firstTriangle"), Triangles.Num(), 0);
				Goes.Index(TEXT("triangles"), One.Triangles.Num() / 3, 0);
				Planes.Add(Goes.As(TEXT("Plane")));
				Triangles.Append(One.Triangles);
			}
			for (const FPurrAnimGraph::FChild& Child : One.Children)
			{
				FFields Has;
				Has.Say(TEXT("motion"), FString::FromInt(Child.Motion));
				if (!Child.Place.IsZero()) Has.Say(TEXT("position"), Pair(Child.Place));
				Has.Say(TEXT("timeScale"), Child.Rate, 1);
				Has.Say(TEXT("cycleOffset"), Child.Start, 0);
				Has.Index(TEXT("directParameter"), Child.Weight);
				Children.Add(Has.As(TEXT("Child")));
			}
			Motions.Add(Is.As(TEXT("MotionNode")));
		}
	};

	// Epic's skeletons' limbs, spine and head, by the numbers the package has a humanoid's by (Unity's HumanBodyBones)
	TArray<int32> HumanOf(const FPurrAnimGraph& Graph)
	{
		const auto Find = [&Graph](const TCHAR* Name) { return Graph.Bones.IndexOfByPredicate([Name](const FBone& One) { return One.Name == Name; }); };
		const bool bFive = Find(TEXT("spine_05")) != INDEX_NONE; // A spine of five has its chest in the third
		const TPair<int32, const TCHAR*> Parts[] = { { 0, TEXT("pelvis") }, { 1, TEXT("thigh_l") }, { 2, TEXT("thigh_r") }, { 3, TEXT("calf_l") }, { 4, TEXT("calf_r") }, { 5, TEXT("foot_l") }, { 6, TEXT("foot_r") },
			{ 7, TEXT("spine_01") }, { 8, bFive ? TEXT("spine_03") : TEXT("spine_02") }, { 54, bFive ? TEXT("spine_05") : TEXT("spine_03") }, { 9, TEXT("neck_01") }, { 10, TEXT("head") }, { 13, TEXT("upperarm_l") },
			{ 14, TEXT("upperarm_r") }, { 15, TEXT("lowerarm_l") }, { 16, TEXT("lowerarm_r") }, { 17, TEXT("hand_l") }, { 18, TEXT("hand_r") } };
		TArray<int32> Out;
		Out.Init(INDEX_NONE, 55);
		for (const TPair<int32, const TCHAR*>& One : Parts)
		{
			Out[One.Key] = Find(One.Value);
		}
		return Out;
	}
}

FString FPurrAnimBake::Controller(const FPlayed& Its)
{
	const FPurrAnimGraph& Graph = Its.Graph;
	FLists Lists;
	FFields Out;
	const auto Named = [](const TCHAR* Field, const auto& All, FFields& To)
	{
		TArray<FString> Names;
		for (const auto& One : All) Names.Add(Quoted(One.Name));
		To.List(Field, Names);
	};

	TArray<FString> Parameters;
	for (const FParameter& One : Graph.Parameters)
	{
		FFields Is;
		Is.Say(TEXT("kind"), FString(TEXT("Animator.ParameterKind.")) + Kinds[int32(One.Kind)]);
		Is.Say(TEXT("value"), One.Value, 0);
		if (!One.Name.IsEmpty()) Is.Say(TEXT("hash"), Hashed(One.Name));
		Parameters.Add(Is.As(TEXT("Parameter")));
	}
	Out.List(TEXT("parameters"), Parameters);
	Named(TEXT("parameterNames"), Graph.Parameters, Out);

	TArray<FString> Paths, Tags;
	TArray<int32> Plays; // Each state's motion
	for (const FPurrAnimGraph::FState& One : Graph.States)
	{
		FFields Is;
		Is.Say(TEXT("machine"), FString::FromInt(One.Machine));
		Is.Index(TEXT("motion"), One.Motion);
		Is.Say(TEXT("speed"), One.Speed, 1);
		Is.Index(TEXT("speedParameter"), One.SpeedParameter);
		Is.Say(TEXT("cycleOffset"), One.Start, 0);
		Is.Index(TEXT("timeParameter"), One.TimeParameter);
		Is.Say(TEXT("timeScale"), One.TimeScale, 1);
		Lists.Ways(One.Out, Is, TEXT("firstTransition"), TEXT("transitions"));
		Is.Say(TEXT("hash"), Hashed(One.Name));
		Is.Say(TEXT("pathHash"), Hashed(One.Path));
		Is.Index(TEXT("added"), One.Added);
		Is.Flag(TEXT("addedOnMesh"), One.bAddedOnMesh);
		Is.Flag(TEXT("startsOver"), One.bStartsOver);
		Is.Flag(TEXT("waits"), One.bWaits);
		if (One.Group != INDEX_NONE)
		{
			const TCHAR* const Leads[] = { TEXT("ByWeight"), TEXT("Always"), TEXT("Never"), TEXT("Alone") };
			Is.Index(TEXT("group"), One.Group);
			Is.Say(TEXT("leads"), FString(TEXT("Animator.Leads.")) + Leads[int32(One.Leads)]);
			Is.Flag(TEXT("joinsLate"), One.bJoinsLate);
		}
		Lists.States.Add(Is.As(TEXT("State")));
		Paths.Add(Quoted(One.Path));
		Tags.Add(TEXT("\"\""));
		Plays.Add(One.Motion);
		Lines.AddUnique(FString::Printf(TEXT("state\t%s\t%s"), *Hashed(One.Name), *One.Name));
	}
	for (const FPurrAnimGraph::FMachine& One : Graph.Machines)
	{
		FFields Is;
		Is.Index(TEXT("parent"), One.Parent);
		Is.Index(TEXT("defaultState"), One.Default);
		Lists.Ways(One.Entries, Is, TEXT("firstEntry"), TEXT("entries"));
		Is.Flag(TEXT("startsOver"), One.bStartsOver);
		Is.Flag(TEXT("waits"), One.bWaits);
		Lists.Machines.Add(Is.As(TEXT("Machine")));
	}
	bool bSynced = false;
	for (const FPurrAnimGraph::FLayer& One : Graph.Layers)
	{
		Lists.Layer(One, Graph.Bones.Num());
		bSynced |= One.Synced != INDEX_NONE;
	}
	for (const FPurrAnimGraph::FMotion& One : Graph.Motions)
	{
		if (One.Kind != FPurrAnimGraph::EMotion::Clip)
		{
			Lists.Blend(One);
			continue;
		}
		FFields Is;
		Is.Say(TEXT("clip"), TEXT("Animator.Clip.") + Clip(Its, Graph.Clips[One.Clip]));
		if (One.Marks.Num())
		{
			Is.Index(TEXT("firstMark"), Lists.Marks.Num());
			Is.Index(TEXT("marks"), One.Marks.Num() - 1);
			for (const FVector2D& At : One.Marks)
			{
				FFields Mark;
				Mark.Say(TEXT("time"), At.X, 0);
				Mark.Say(TEXT("own"), At.Y, 0);
				Lists.Marks.Add(Mark.As(TEXT("Mark")));
			}
		}
		Lists.Motions.Add(Is.As(TEXT("MotionNode")));
	}
	for (const TArray<float>& One : Graph.Eases)
	{
		Lists.Eases.Append(One);
	}
	Out.List(TEXT("layers"), Lists.Layers);
	Named(TEXT("layerNames"), Graph.Layers, Out);
	Out.List(TEXT("machines"), Lists.Machines);
	Out.List(TEXT("states"), Lists.States);
	Named(TEXT("stateNames"), Graph.States, Out);
	Out.List(TEXT("statePaths"), Paths);
	Out.List(TEXT("stateTags"), Tags);
	Out.List(TEXT("transitions"), Lists.Transitions);
	Out.List(TEXT("conditions"), Lists.Conditions);
	Out.List(TEXT("motions"), Lists.Motions);
	Out.List(TEXT("children"), Lists.Children);
	Out.List(TEXT("planes"), Lists.Planes);
	Out.List(TEXT("marks"), Lists.Marks);
	Out.Index(TEXT("groups"), Graph.Groups, 0);
	Out.Flag(TEXT("goesOn"), true);
	if (Lists.Triangles.Num()) Out.Say(TEXT("triangles"), Ints(Lists.Triangles));
	if (Lists.Eases.Num()) Out.Say(TEXT("eases"), Floats(Lists.Eases));
	if (bSynced) Out.Say(TEXT("syncedMotions"), Ints(Plays)); // Each has its source's own
	if (Lists.Shares.Num()) Out.Say(TEXT("shares"), Floats(Lists.Shares));

	TArray<FString> Bones, BoneNames;
	TArray<int32> BoneHashes;
	for (const FBone& One : Graph.Bones)
	{
		const FVector At = One.Rest.GetLocation(), Scale = One.Rest.GetScale3D();
		const FQuat Rests = One.Rest.GetRotation().GetNormalized();
		const FString Name = One.Name.IsNone() ? FString() : One.Name.ToString();
		FFields Is;
		Is.Index(TEXT("parent"), One.Parent);
		if (!At.IsZero()) Is.Say(TEXT("position"), Vector(At));
		if (!Rests.IsIdentity(0)) Is.Say(TEXT("rotation"), Turn(Rests));
		if (Scale != FVector::OneVector) Is.Say(TEXT("scale"), Vector(Scale));
		Bones.Add(Is.As(TEXT("Bone")));
		BoneNames.Add(Quoted(Name));
		BoneHashes.Add(Name.IsEmpty() ? 0 : Purr::NameHash(Name));
	}
	Out.List(TEXT("bones"), Bones);
	Out.List(TEXT("boneNames"), BoneNames);
	Out.Say(TEXT("boneHashes"), Ints(BoneHashes));
	const TArray<int32> Human = HumanOf(Graph);
	if (Human.ContainsByPredicate([](int32 One) { return One != INDEX_NONE; }))
	{
		Out.Say(TEXT("human"), Ints(Human));
	}
	Out.Flag(TEXT("tellsClips"), true);
	Out.Flag(TEXT("stacked"), true);
	Out.Say(TEXT("forward"), Vector(FVector::ForwardVector));

	for (const FPurrAnimGraph::FSlot& One : Graph.Slots)
	{
		TArray<FString> Parts;
		bool bWhole = true;
		for (int32 b = 1; b < One.Shares.Num(); b++)
		{
			bWhole &= One.Shares[b] >= 1;
			if (One.Shares[b] > 0) Parts.Add(Graph.Bones[b].Name.ToString() + TEXT(":") + Number(One.Shares[b]));
		}
		const FString Line = FString::Printf(TEXT("slot\t%s\t%s\t"), *Its.Class, *One.Name.ToString());
		if (!Lines.ContainsByPredicate([&Line](const FString& Other) { return Other.StartsWith(Line); }))
		{
			Lines.Add(Line + (bWhole ? FString() : FString::Join(Parts, TEXT(","))));
		}
	}
	for (const FPurrAnimGraph::FNotify& One : Graph.Notifies)
	{
		if (FHeard* Sent = Hears(One.Name))
		{
			Sent->bSent = true;
			Changes.Add(FString::Printf(TEXT("        if (a.controller == Animator.Controller.%s && c.state == %d && %sc.entered) this.Send(%s { });\n"), *Its.Name, One.State, One.bEntered ? TEXT("") : TEXT("!"), *Sent->Event));
		}
	}
	return Out.Data(TEXT("Controller"), Its.Name);
}

// Gives the match its notifies, as events its Actors send
FString FPurrAnimBake::Notifies()
{
	FString Fired, Elsewhere;
	for (const TPair<FName, FHeard>& One : Heard)
	{
		if (!One.Value.bSent)
		{
			const auto Hear = [&One](const TSet<FString>& Those) { return One.Value.By.FindByPredicate([&Those](const FString& Class) { return Those.Contains(Class); }); };
			const FString* Plays = Hear(Playing);
			if (Plays)
			{
				Errors.Add(FString::Printf(TEXT("%s:1: warning: PUE0018: %s hears %s, and nothing sends it: no simulated code does, and nothing that its Purr Animator plays has a notify of that name, nor a state an Entered or Left State Event. Add a notify named %s where it's to happen, or send it with Send(%s{ ... })."),
					*One.Value.At, **Plays, *One.Key.ToString(), *One.Key.ToString(), *One.Value.Event));
			}
			if (One.Value.By.Num() && (Plays || !Hear(Here))) // Another level's Actors hear it, or that was said. Never called, so purrc says nothing of it
			{
				Elsewhere += FString::Printf(TEXT("void PurrElsewhere_%s(Entity by) { by.Send(%s { }); }\n"), *One.Value.Event, *One.Value.Event);
			}
			continue;
		}
		TArray<FString> Has;
		if (!One.Value.Float.IsEmpty()) Has.Add(One.Value.Float + TEXT(" = f.floatParameter"));
		if (!One.Value.Int.IsEmpty()) Has.Add(One.Value.Int + TEXT(" = f.intParameter"));
		if (!One.Value.Text.IsEmpty()) Has.Add(One.Value.Text + TEXT(" = f.clip.eventStrings[f.index]"));
		Fired += FString::Printf(TEXT("        if (f.kind == %s) this.Send(%s { %s });\n"), *Hashed(One.Key.ToString()), *One.Value.Event, *FString::Join(Has, TEXT(", ")));
	}
	if (Fired.IsEmpty() && Changes.IsEmpty())
	{
		return Elsewhere;
	}
	return Elsewhere + TEXT("[After(Animator.AnimatorStages.Step)]\nsystem PurrNotifies(Animator.Animated a)\n{\n")
		+ (Fired.IsEmpty() ? FString() : TEXT("    foreach (var f in a.fired)\n    {\n") + Fired + TEXT("    }\n"))
		+ (Changes.IsEmpty() ? FString() : TEXT("    foreach (var c in a.changes)\n    {\n") + FString::Join(Changes, TEXT("")) + TEXT("    }\n")) + TEXT("}\n");
}

FString FPurrAnimBake::Text()
{
	for (const FAsk& Ask : Asks) // FAnimatorStateInfo::IsName's, which says no Actor
	{
		FString Why;
		if (Ask.Class == TEXT("*") && Ask.Kind == TEXT("state") && All.Num() && !All.ContainsByPredicate([&](const TUniquePtr<FPlayed>& One) { return !Lacks(Ask, One->Graph, Why); }))
		{
			bGood = false;
			Errors.Add(FString::Printf(TEXT("%s:1: error: PUE0018: no Animation Blueprint of the match has this state. In %s: the code %s."), *Ask.At, *All.Last()->Blueprint->GetName(), *Why));
		}
	}
	TArray<FString> Written;
	for (int32 i = 0; i < All.Num() && bGood; i++)
	{
		if (!bAny)
		{
			CheckSet(*All[i]);
		}
		Written.Add(Controller(*All[i]));
	}
	if (!bGood)
	{
		return FString(); // Which was said, and nothing is built
	}
	// The same level is the same text, so nothing is built again for it
	Written.Sort();
	Lines.Sort();
	Changes.Sort();
	Heard.KeySort(FNameLexicalLess());
	Clips.KeySort([](const FString& A, const FString& B) { return A < B; });
	TArray<FString> Out;
	Clips.GenerateValueArray(Out);
	return FString::Join(Out, TEXT("")) + FString::Join(Written, TEXT("")) + Notifies();
}
