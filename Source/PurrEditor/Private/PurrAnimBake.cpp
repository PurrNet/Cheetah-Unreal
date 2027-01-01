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
	// What's written is JSON, a row's fields named as the package's (compiler/src/bake_animators.h)
	FString Listed(const TArray<FString>& Is)
	{
		return TEXT("[") + FString::Join(Is, TEXT(", ")) + TEXT("]");
	}

	FString Values(std::initializer_list<double> All)
	{
		TArray<FString> Out;
		for (const double One : All)
		{
			Out.Add(Number(One));
		}
		return Listed(Out);
	}

	FString Numbers(const TArray<float>& All)
	{
		return TEXT("[") + FString::JoinBy(All, TEXT(", "), [](float One) { return Number(One); }) + TEXT("]");
	}

	FString Numbers(const TArray<int32>& All)
	{
		return TEXT("[") + FString::JoinBy(All, TEXT(", "), [](int32 One) { return FString::FromInt(One); }) + TEXT("]");
	}

	FString Pair(const FVector2D& V)
	{
		return Values({ V.X, V.Y });
	}

	FString Quoted(const FString& Is)
	{
		return TEXT("\"") + Is.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")).Replace(TEXT("\n"), TEXT("\\n")).Replace(TEXT("\r"), TEXT("\\r")).Replace(TEXT("\t"), TEXT("\\t")) + TEXT("\"");
	}

	// One of them: its fields said where they aren't what the package has without
	struct FFields
	{
		TArray<FString> All;

		void Say(const TCHAR* Name, const FString& Is) { All.Add(FString::Printf(TEXT("\"%s\": %s"), Name, *Is)); }
		void Say(const TCHAR* Name, double Is, double Without) { if (Is != Without) Say(Name, Number(Is)); }
		void Text(const TCHAR* Name, const FString& Is) { if (!Is.IsEmpty()) Say(Name, Quoted(Is)); }
		void Index(const TCHAR* Name, int32 Is, int32 Without = INDEX_NONE) { if (Is != Without) Say(Name, FString::FromInt(Is)); }
		void Flag(const TCHAR* Name, bool bIs) { if (bIs) Say(Name, FString(TEXT("true"))); }
		void List(const TCHAR* Name, const TArray<FString>& Is) { if (Is.Num()) Say(Name, Listed(Is)); }

		FString Object() const { return All.IsEmpty() ? FString(TEXT("{ }")) : TEXT("{ ") + FString::Join(All, TEXT(", ")) + TEXT(" }"); }
	};

	TArray<uint8> Utf8(const FString& Is)
	{
		const FTCHARToUTF8 Bytes(*Is);
		return TArray<uint8>(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
	}

	// The end of a name that keeps it apart from another's
	FString Apart(const FString& Key)
	{
		return FString::Printf(TEXT("_%08x"), uint32(Purr::NameHash(Key)));
	}

	// The name whose hash the plugin finds a sequence by, as this machine shows it: none for a pose
	FString SequenceOf(const FPurrAnimGraph::FClip& Is)
	{
		return Is.Of && Is.Frame == INDEX_NONE ? Is.Of->GetPathName() + (Is.bLoop ? TEXT("|loop") : TEXT("|once")) : FString();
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
			if (Purr::CodeName(**It).Equals(Name, ESearchCase::CaseSensitive))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// By an EKind
	const TCHAR* const Kinds[] = { TEXT("Float"), TEXT("Int"), TEXT("Bool") };
	const TCHAR* const Setters[] = { TEXT("SetFloat"), TEXT("SetInteger"), TEXT("SetBool") };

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
	FPurrIgnored::OfAnimated(*Plays, Heard.Num() > 0, Ignored);
	Check(Actor, Is);
	return FString::Printf(TEXT("Animator.Animated { controller = Animator.Controller.%s"), *Is.Name) + (Is.Graph.bMovesActor ? TEXT(", applyRootMotion = true") : TEXT(""))
		+ (Plays->GlobalAnimRateScale != 1 ? TEXT(", speed = ") + Number(Plays->GlobalAnimRateScale) : FString()) + TEXT(" }");
}

int32 FPurrAnimBake::BoneOf(const USkeletalMeshComponent* On, FName Bone) const
{
	return On && On == Last && !Bone.IsNone() ? All[LastIs]->Graph.Bones.IndexOfByPredicate([Bone](const FBone& One) { return One.Name == Bone; }) : INDEX_NONE;
}

// ---- The names code has for what's in one, which purr holds to it (bake_animators.c)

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
		Errors.Add(FPurrSaid::Of(Ask->At, TEXT("PUE0018"), FString::Printf(TEXT("%s uses its Actor's Purr Animator, and %s has none, so the match couldn't run this. Add one to %s, in its constructor (Animator = CreateDefaultSubobject<UPurrAnimatorComponent>(TEXT(\"Animator\"))) or with Add in its Blueprint's Components."),
			*Ask->Class, *Actor->GetActorNameOrLabel(), *Class)));
	}
}

void FPurrAnimBake::Check(const AActor* Actor, FPlayed& Its)
{
	const TSet<FString> Classes = ClassesOf(Actor);
	TArray<FString> Names;
	for (const FString& One : Classes)
	{
		Names.Add(Quoted(One));
	}
	Names.Sort();
	FFields Player;
	Player.Text(TEXT("controller"), Its.Name);
	Player.List(TEXT("classes"), Names);
	Players.AddUnique(Player.Object());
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
		if (Ask.Kind == TEXT("head") && !bLooks)
		{
			bGood = false;
			Errors.Add(FPurrSaid::Of(Ask.At, TEXT("PUE0018"), FString::Printf(TEXT("%s looks at something, and the Skeletal Mesh of %s has no bone named head to look with. Name the one that looks in the same method: Animator->SetLookAtBone(TEXT(\"...\"))."), *Ask.Class, *Actor->GetActorNameOrLabel())));
		}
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
		FPurrIgnored::OfNotify(One, FString::Printf(TEXT("%s's notify %s"), *Is.Of->GetName(), *Name.ToString()), Ignored);
		FEvent& New = Out.AddDefaulted_GetRef();
		New.Time = FMath::Clamp(At, 0.0, Length);
		New.Name = Name.ToString();
		New.Least = One.TriggerWeightThreshold > ZERO_ANIMWEIGHT_THRESH ? One.TriggerWeightThreshold : 0;
		New.bFollows = One.bTriggerOnFollower;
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
	const FString File = TEXT("clips/") + Name + TEXT(".clip"), Sequence = SequenceOf(Is);
	FFields Out;
	Out.Text(TEXT("name"), Name);
	Out.Text(TEXT("called"), Sequence);
	Out.Text(TEXT("file"), File);
	Out.Say(TEXT("length"), Number(Made.Length));
	Out.Flag(TEXT("loop"), Is.bLoop);
	Out.Say(TEXT("frames"), FString::FromInt(Made.Frames));
	Out.Say(TEXT("tracks"), FString::FromInt(Made.Tracks));
	Out.Say(TEXT("trackOf"), Numbers(Made.TrackOf));
	Out.Flag(TEXT("rooted"), Made.bRooted);
	TArray<FString> Events;
	for (const FEvent& One : EventsOf(Is, Made.Length))
	{
		FFields Event;
		Event.Say(TEXT("time"), One.Time, 0);
		Event.Text(TEXT("function"), One.Name);
		Event.Say(TEXT("float"), One.Float, 0);
		Event.Index(TEXT("int"), One.Int, 0);
		Event.Text(TEXT("string"), One.Text);
		Event.Say(TEXT("least"), One.Least, 0);
		Event.Flag(TEXT("follows"), One.bFollows);
		Events.Add(Event.Object());
	}
	Out.List(TEXT("events"), Events);
	if (!Sequence.IsEmpty())
	{
		Lines.AddUnique(FString::Printf(TEXT("clip\t%d\t%s\t%s"), Purr::NameHash(Sequence), Is.bLoop ? TEXT("loop") : TEXT("once"), *Of));
	}
	Files.Add(File, MoveTemp(Made.Samples));
	Clips.Add(Name, Out.Object());
	return Name;
}

namespace
{
	// The ways out of something
	TArray<FString> Ways(const TArray<FPurrAnimGraph::FTransition>& All)
	{
		const TCHAR* const Modes[] = { TEXT("If"), TEXT("IfNot"), TEXT("Greater"), TEXT("Less"), TEXT("Equals"), TEXT("NotEqual"), TEXT("GreaterOrEqual"), TEXT("LessOrEqual") };
		const TCHAR* const Measures[] = { TEXT("Parameter"), TEXT("Seconds"), TEXT("Part"), TEXT("Left"), TEXT("PartLeft"), TEXT("Ending"), TEXT("InState") };
		TArray<FString> Out;
		for (const FPurrAnimGraph::FTransition& One : All)
		{
			TArray<FString> Conditions;
			for (const FPurrAnimGraph::FCondition& When : One.When)
			{
				FFields What;
				What.Text(TEXT("mode"), Modes[int32(When.Mode)]);
				What.Index(TEXT("parameter"), When.Parameter, 0);
				What.Say(TEXT("threshold"), When.Threshold, 0);
				What.Text(TEXT("of"), Measures[int32(When.Of)]);
				What.Index(TEXT("against"), When.Against);
				Conditions.Add(What.Object());
			}
			FFields Is;
			Is.Index(TEXT("destination"), One.To.State);
			Is.Index(TEXT("destinationMachine"), One.To.Machine);
			Is.List(TEXT("conditions"), Conditions);
			Is.Say(TEXT("duration"), One.Duration, 0);
			Is.Index(TEXT("ease"), One.Ease);
			Is.Text(TEXT("takes"), One.Takes == FPurrAnimGraph::ETakes::Part ? TEXT("Part") : One.Takes == FPurrAnimGraph::ETakes::Whole ? TEXT("Whole") : TEXT("Cubic"));
			Is.Flag(TEXT("early"), One.bEarly);
			Is.Flag(TEXT("stops"), One.bStops);
			Is.Flag(TEXT("again"), One.bAgain);
			Out.Add(Is.Object());
		}
		return Out;
	}

	FString Layer(const FPurrAnimGraph::FLayer& One, int32 Bones)
	{
		const TCHAR* const Blendings[] = { TEXT("Override"), TEXT("AdditiveOnParent"), TEXT("AdditiveOnMesh"), TEXT("OverrideOnMesh") };
		FFields Is;
		Is.Text(TEXT("name"), One.Name);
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
		Is.Text(TEXT("blending"), Blendings[int32(One.Blending)]);
		Is.Index(TEXT("machine"), One.Machine);
		if (Its.Num()) Is.Say(TEXT("shares"), Numbers(Its));
		Is.Index(TEXT("synced"), One.Synced); // It plays its source's own motions
		Is.Flag(TEXT("quiet"), One.Synced != INDEX_NONE);
		Is.Index(TEXT("weightParameter"), One.WeightParameter);
		Is.Index(TEXT("steps"), One.Steps, 3);
		Is.Flag(TEXT("jumps"), One.bJumps);
		Is.Flag(TEXT("startsOver"), One.bStartsOver);
		Is.Flag(TEXT("ticks"), One.bTicks);
		Is.Index(TEXT("hides"), One.Hides);
		return Is.Object();
	}

	// One that blends others
	FString Blend(const FPurrAnimGraph::FMotion& One)
	{
		const TCHAR* const Blends[] = { TEXT("Clip"), TEXT("Blend1D"), TEXT("Triangles2D"), TEXT("Direct") };
		FFields Is;
		Is.Text(TEXT("kind"), Blends[int32(One.Kind)]);
		Is.Index(TEXT("parameterX"), One.X);
		Is.Index(TEXT("parameterY"), One.Y);
		Is.Flag(TEXT("normalized"), One.bNormalized);
		Is.Flag(TEXT("led"), One.bLed);
		Is.Flag(TEXT("paces"), One.bPaces);
		const TCHAR* const Tells[] = { TEXT("Each"), TEXT("All"), TEXT("Most"), TEXT("None") };
		if (One.Tells != FPurrAnimGraph::ETells::Each) Is.Text(TEXT("tells"), Tells[int32(One.Tells)]);
		if (One.bPlane)
		{
			FFields Goes;
			Goes.Say(TEXT("low"), Pair(One.Low));
			Goes.Say(TEXT("high"), Pair(One.High));
			Goes.Flag(TEXT("wrapX"), One.bWrapX);
			Goes.Flag(TEXT("wrapY"), One.bWrapY);
			Goes.Say(TEXT("triangles"), Numbers(One.Triangles));
			Is.Say(TEXT("plane"), Goes.Object());
		}
		TArray<FString> Children;
		for (const FPurrAnimGraph::FChild& Child : One.Children)
		{
			FFields Has;
			Has.Index(TEXT("motion"), Child.Motion, 0);
			Has.Say(TEXT("position"), Pair(Child.Place));
			Has.Say(TEXT("timeScale"), Child.Rate, 1);
			Has.Say(TEXT("cycleOffset"), Child.Start, 0);
			Has.Index(TEXT("directParameter"), Child.Weight);
			Children.Add(Has.Object());
		}
		Is.List(TEXT("children"), Children);
		return Is.Object();
	}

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
	FFields Out;
	Out.Text(TEXT("name"), Its.Name);
	Out.Text(TEXT("called"), Its.Blueprint->GetName());

	TArray<FString> Parameters;
	for (const FParameter& One : Graph.Parameters)
	{
		FFields Is;
		Is.Text(TEXT("name"), One.Name);
		Is.Text(TEXT("kind"), Kinds[int32(One.Kind)]);
		Is.Say(TEXT("value"), One.Value, 0);
		Parameters.Add(Is.Object());
	}
	Out.List(TEXT("parameters"), Parameters);

	TArray<FString> Machines;
	for (const FPurrAnimGraph::FMachine& One : Graph.Machines)
	{
		FFields Is;
		Is.Index(TEXT("parent"), One.Parent);
		Is.Index(TEXT("defaultState"), One.Default);
		Is.List(TEXT("entries"), Ways(One.Entries));
		Is.Flag(TEXT("startsOver"), One.bStartsOver);
		Is.Flag(TEXT("waits"), One.bWaits);
		Machines.Add(Is.Object());
	}
	Out.List(TEXT("machines"), Machines);

	TArray<FString> Layers;
	for (const FPurrAnimGraph::FLayer& One : Graph.Layers)
	{
		Layers.Add(Layer(One, Graph.Bones.Num()));
	}
	Out.List(TEXT("layers"), Layers);

	TArray<FString> States;
	for (int32 i = 0; i < Graph.States.Num(); i++)
	{
		const FPurrAnimGraph::FState& One = Graph.States[i];
		FFields Is;
		Is.Text(TEXT("name"), One.Name);
		Is.Text(TEXT("path"), One.Path);
		Is.Index(TEXT("machine"), One.Machine, 0);
		Is.Index(TEXT("motion"), One.Motion);
		Is.Say(TEXT("speed"), One.Speed, 1);
		Is.Index(TEXT("speedParameter"), One.SpeedParameter);
		Is.Say(TEXT("cycleOffset"), One.Start, 0);
		Is.Index(TEXT("timeParameter"), One.TimeParameter);
		Is.Say(TEXT("timeScale"), One.TimeScale, 1);
		Is.List(TEXT("transitions"), Ways(One.Out));
		Is.Index(TEXT("added"), One.Added);
		Is.Flag(TEXT("addedOnMesh"), One.bAddedOnMesh);
		Is.Flag(TEXT("startsOver"), One.bStartsOver);
		Is.Flag(TEXT("waits"), One.bWaits);
		const TCHAR* const Ways[] = { TEXT("Straight"), TEXT("None"), TEXT("Nearest"), TEXT("Forwards") };
		if (One.Way != FPurrAnimGraph::EWay::Straight) Is.Text(TEXT("way"), Ways[int32(One.Way)]);
		Is.Say(TEXT("startsFrom"), One.StartsFrom, -1);
		if (One.Group != INDEX_NONE)
		{
			const TCHAR* const Leads[] = { TEXT("ByWeight"), TEXT("Always"), TEXT("Never"), TEXT("Alone") };
			Is.Index(TEXT("group"), One.Group);
			Is.Text(TEXT("leads"), Leads[int32(One.Leads)]);
			Is.Flag(TEXT("joinsLate"), One.bJoinsLate);
		}
		// The notifies it sends as it's entered and left
		for (const bool bEntered : { true, false })
		{
			TArray<FString> Sends;
			for (const FPurrAnimGraph::FNotify& Notify : Graph.Notifies)
			{
				FHeard* Sent = Notify.State == i && Notify.bEntered == bEntered ? Hears(Notify.Name) : nullptr;
				if (Sent)
				{
					Sent->bSent = true;
					Sends.Add(Quoted(Notify.Name.ToString()));
				}
			}
			Is.List(bEntered ? TEXT("entered") : TEXT("left"), Sends);
		}
		States.Add(Is.Object());
		Lines.AddUnique(FString::Printf(TEXT("state\t%d\t%s"), Purr::NameHash(One.Name), *One.Name));
	}
	Out.List(TEXT("states"), States);

	TArray<FString> Motions;
	for (const FPurrAnimGraph::FMotion& One : Graph.Motions)
	{
		if (One.Kind != FPurrAnimGraph::EMotion::Clip)
		{
			Motions.Add(Blend(One));
			continue;
		}
		FFields Is;
		Is.Text(TEXT("clip"), Clip(Its, Graph.Clips[One.Clip]));
		TArray<FString> Marks;
		for (const FVector2D& At : One.Marks)
		{
			FFields Mark;
			Mark.Say(TEXT("time"), At.X, 0);
			Mark.Say(TEXT("own"), At.Y, 0);
			Marks.Add(Mark.Object());
		}
		Is.List(TEXT("marks"), Marks);
		Is.Index(TEXT("round"), One.Round, 0);
		Motions.Add(Is.Object());
	}
	Out.List(TEXT("motions"), Motions);
	TArray<FString> Eases;
	for (const TArray<float>& One : Graph.Eases)
	{
		Eases.Add(Numbers(One));
	}
	Out.List(TEXT("eases"), Eases);
	Out.Index(TEXT("groups"), Graph.Groups, 0);

	TArray<FString> Bones;
	for (const FBone& One : Graph.Bones)
	{
		const FVector At = One.Rest.GetLocation(), Scale = One.Rest.GetScale3D();
		const FQuat Rests = One.Rest.GetRotation().GetNormalized();
		FFields Is;
		Is.Text(TEXT("name"), One.Name.IsNone() ? FString() : One.Name.ToString());
		Is.Index(TEXT("parent"), One.Parent);
		if (!At.IsZero()) Is.Say(TEXT("position"), Values({ At.X, At.Y, At.Z }));
		if (!Rests.IsIdentity(0)) Is.Say(TEXT("rotation"), Values({ Rests.X, Rests.Y, Rests.Z, Rests.W }));
		if (Scale != FVector::OneVector) Is.Say(TEXT("scale"), Values({ Scale.X, Scale.Y, Scale.Z }));
		Bones.Add(Is.Object());
	}
	Out.List(TEXT("bones"), Bones);
	const TArray<int32> Human = HumanOf(Graph);
	if (Human.ContainsByPredicate([](int32 One) { return One != INDEX_NONE; }))
	{
		Out.Say(TEXT("human"), Numbers(Human));
	}
	for (const TCHAR* Has : { TEXT("boneHashes"), TEXT("goesOn"), TEXT("tellsClips"), TEXT("stacked") })
	{
		Out.Flag(Has, true);
	}
	Out.Say(TEXT("forward"), Values({ 1, 0, 0 }));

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
	return Out.Object();
}

// The notifies that are events its Actors send, for purr to send as an animator passes one, into Sent. And Purr for those
// that nothing sends
FString FPurrAnimBake::Notifies(TArray<FString>& Sent)
{
	FString Elsewhere;
	for (const TPair<FName, FHeard>& One : Heard)
	{
		if (!One.Value.bSent)
		{
			const auto Hear = [&One](const TSet<FString>& Those) { return One.Value.By.FindByPredicate([&Those](const FString& Class) { return Those.Contains(Class); }); };
			const FString* Plays = Hear(Playing);
			if (Plays)
			{
				Errors.Add(FPurrSaid::Of(One.Value.At, TEXT("PUE0018"), FString::Printf(TEXT("%s hears %s, and nothing sends it: no simulated code does, and nothing that its Purr Animator plays has a notify of that name, nor a state an Entered or Left State Event. Add a notify named %s where it's to happen, or send it with Send(%s{ ... })."),
					**Plays, *One.Key.ToString(), *One.Key.ToString(), *One.Value.Event), false));
			}
			if (One.Value.By.Num() && (Plays || !Hear(Here))) // Another level's Actors hear it, or that was said. Never called, so purrc says nothing of it
			{
				Elsewhere += FString::Printf(TEXT("void PurrElsewhere_%s(Entity by) { by.Send(%s { }); }\n"), *One.Value.Event, *One.Value.Event);
			}
			continue;
		}
		FFields Is;
		Is.Text(TEXT("function"), One.Key.ToString());
		Is.Text(TEXT("type"), One.Value.Event);
		Is.Text(TEXT("float"), One.Value.Float);
		Is.Text(TEXT("int"), One.Value.Int);
		Is.Text(TEXT("string"), One.Value.Text);
		Sent.Add(Is.Object());
	}
	return Elsewhere;
}

// What code asks animators for, each of its classes' and, by "*", any's. Where each is said is a line of the file's map, as
// a line more above it makes nothing again
FString FPurrAnimBake::Uses(FString& Map) const
{
	TArray<FString> Out;
	for (const FAsk& Ask : Asks)
	{
		FString Path, Line;
		if (!(Ask.Kind == TEXT("parameter") || Ask.Kind == TEXT("state") || Ask.Kind == TEXT("layer") || Ask.Kind == TEXT("bone")) || !Ask.At.Split(TEXT(":"), &Path, &Line, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			continue;
		}
		FFields Is;
		Is.Text(TEXT("class"), Ask.Class == TEXT("*") ? FString() : Ask.Class);
		Is.Text(TEXT("kind"), Ask.Kind);
		Is.Text(TEXT("name"), Ask.Name);
		if (Ask.Kind == TEXT("parameter")) Is.Text(TEXT("type"), Ask.Type);
		else if (!Ask.Type.IsEmpty()) Is.Say(TEXT("layer"), Ask.Type);
		Is.Index(TEXT("at"), Out.Num() + 1);
		Out.Add(Is.Object());
		Map += FString::Printf(TEXT("%d\t%s\t%s\t1\n"), Out.Num(), *Path, *Line);
	}
	return TEXT("[\n") + FString::Join(Out, TEXT(",\n")) + TEXT("\n]");
}

FString FPurrAnimBake::Text()
{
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
	Heard.KeySort(FNameLexicalLess());
	Clips.KeySort([](const FString& A, const FString& B) { return A < B; });
	Players.Sort();
	TArray<FString> Played, Sent;
	Clips.GenerateValueArray(Played);
	const FString Elsewhere = Notifies(Sent);
	if (Written.Num()) // purr makes the controllers' rows of it, and holds what code asks for to them
	{
		FString Map;
		const auto Rows = [](const TArray<FString>& Each) { return TEXT("[\n") + FString::Join(Each, TEXT(",\n")) + TEXT("\n]"); };
		const FString Whole = TEXT("{ \"purrbake\": 1, \"host\": \"unreal\", \"animators\": {\n\"foldsCase\": true,\n\"clips\": ") + Rows(Played) + TEXT(",\n\"controllers\": ") + Rows(Written)
			+ TEXT(",\n\"clipEvents\": ") + Rows(Sent) + TEXT(",\n\"players\": ") + Rows(Players) + TEXT(",\n\"uses\": ") + Uses(Map) + TEXT("\n} }\n");
		Files.Add(TEXT("animators.purrbake"), Utf8(Whole));
		Files.Add(TEXT("animators.purrbake.map"), Utf8(Map));
	}
	return Elsewhere;
}
