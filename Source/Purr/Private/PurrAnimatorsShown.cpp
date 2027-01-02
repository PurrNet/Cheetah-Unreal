#include "PurrAnimatorsShown.h"

#include "PurrAnimator.h"
#include "PurrModule.h"
#include "Simulated.h"

namespace
{
	template<typename T> T Take(const uint8* From)
	{
		T Is;
		FMemory::Memcpy(&Is, From, sizeof Is); // Not aligned
		return Is;
	}
}

void FPurrAnimators::Learn(const purr_unreal_api& Api, purr_unreal_match* Match, TConstArrayView<FString> Lines)
{
	Type = Api.type(Match, "Animator.Animated");
	Local = Type == PURR_UNREAL_NONE ? PURR_UNREAL_NONE : Api.type(Match, "Animator.Animated.local");
	if (Local == PURR_UNREAL_NONE)
	{
		Type = PURR_UNREAL_NONE;
		return;
	}
	bool bAll = true;
	const auto Of = [&](const char* Name) { const uint32 Is = Api.type(Match, Name); bAll &= Is != PURR_UNREAL_NONE; return Is; };
	const auto Field = [&](uint32 In, const char* Name, uint32 Size)
	{
		purr_unreal_field Its = {};
		bAll &= Api.field(Match, In, Name, &Its) && Its.size == Size;
		return Its.offset;
	};
	const auto List = [&](uint32 In, const char* Name)
	{
		purr_unreal_field Its = {};
		bAll &= Api.field(Match, In, Name, &Its) && Its.element_size > 0;
		return FList{ Its.offset, Its.element_size };
	};
	SpeedAt = Field(Type, "speed", 4);
	RootMotionAt = Field(Type, "applyRootMotion", 1);
	MovedAt = Field(Type, "rootPosition", 12);
	TurnedAt = Field(Type, "rootRotation", 16);
	Values = List(Type, "values");
	Weights = List(Type, "weights");
	purr_unreal_field Shows = {};
	bAll &= Api.field(Match, Local, "shownController", &Shows) && Shows.size <= 4;
	ControllerAt = Shows.offset;
	ControllerSize = Shows.size;
	UnseenAt = Field(Local, "unseen", 1);
	Pose = List(Local, "pose");
	States = List(Local, "shownStates");
	Transitions = List(Local, "shownTransitions");
	Parameters = List(Local, "parameterHashes");
	Layers = List(Local, "layerNames");
	Bones = List(Local, "boneNames");
	Keys = List(Local, "states");
	Clips = List(Local, "shownClips");
	const uint32 Bone = Of("Animator.BonePose"), State = Of("Animator.StateInfo"), Transition = Of("Animator.TransitionInfo"), Key = Of("Animator.ShownState"), Clip = Of("Animator.ShownClip");
	PoseAt[0] = Field(Bone, "position", 12);
	PoseAt[1] = Field(Bone, "rotation", 16);
	PoseAt[2] = Field(Bone, "scale", 12);
	const char* const OfState[] = { "state", "fullPathHash", "shortNameHash", "normalizedTime", "length", "speed", "speedMultiplier" };
	for (int32 i = 0; i < 7; i++) StateAt[i] = Field(State, OfState[i], 4);
	StateAt[7] = Field(State, "loop", 1);
	const char* const OfTransition[] = { "transition", "normalizedTime", "duration" }, *const OfKey[] = { "hash", "pathHash", "layer" };
	for (int32 i = 0; i < 3; i++) TransitionAt[i] = Field(Transition, OfTransition[i], 4);
	for (int32 i = 0; i < 3; i++) KeyAt[i] = Field(Key, OfKey[i], 4);
	const char* const OfClip[] = { "hash", "layer", "weight", "time" };
	for (int32 i = 0; i < 4; i++) ClipAt[i] = Field(Clip, OfClip[i], 4);
	if (!bAll)
	{
		UE_LOG(LogPurr, Error, TEXT("The match's animators aren't laid out as this plugin reads them, so none is shown. Its purr is of another version: clear Editor Preferences > Plugins > PurrNet Cheetah > Purr Path to use the plugin's own."));
		Type = PURR_UNREAL_NONE;
		return;
	}
	Names = MakeShared<Purr::FAnimatorNames>();
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		const int32 Count = Line.ParseIntoArray(Words, TEXT("\t"), false);
		if (Count == 4 && Words[0] == TEXT("clip"))
		{
			Names->Clips.Add(FCString::Atoi(*Words[1]), { Words[3], Words[2] == TEXT("loop") });
		}
		else if (Count == 3 && Words[0] == TEXT("state"))
		{
			Names->States.Add(FCString::Atoi(*Words[1]), Words[2]);
		}
		else if (Count == 4 && Words[0] == TEXT("slot")) // slot <Animation Blueprint> <name> <bone>:<part>,...
		{
			Purr::FAnimatorNames::FSlot Slot;
			Slot.Name = *Words[2];
			TArray<FString> Parts;
			Words[3].ParseIntoArray(Parts, TEXT(","));
			for (const FString& Part : Parts)
			{
				FString Named, By;
				if (Part.Split(TEXT(":"), &Named, &By, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
				{
					Slot.Bones.Add(*Named, FCString::Atof(*By));
				}
			}
			Names->Slots.FindOrAdd(Words[1]).Add(MoveTemp(Slot));
		}
	}
}

void FPurrAnimators::Read(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<ASimulatedActor*(uint64, uint64)> ActorOf, TArray<FShows>& Out) const
{
	purr_unreal_rows Plays, Shows;
	if (Type == PURR_UNREAL_NONE || !Api.rows(Match, Type, &Plays) || !Plays.values || !Api.rows(Match, Local, &Shows) || !Shows.values)
	{
		return;
	}
	const auto Each = [&](const uint8* Value, const FList& List, TFunctionRef<void(int32)> Count, TFunctionRef<void(int32, const uint8*)> Item)
	{
		const uint8* Bytes = nullptr;
		uint32 Size = 0;
		Api.bytes(Match, Value + List.At, &Bytes, &Size);
		const int32 Has = Bytes ? int32(Size / List.Size) : 0;
		Count(Has);
		for (int32 i = 0; i < Has; i++)
		{
			Item(i, Bytes + SIZE_T(i) * List.Size);
		}
	};
	const auto Text = [&](const uint8* Item)
	{
		const uint8* Bytes = nullptr;
		uint32 Size = 0;
		Api.bytes(Match, Item, &Bytes, &Size);
		const FUTF8ToTCHAR Read(reinterpret_cast<const ANSICHAR*>(Bytes), int32(Size));
		return FName(FStringView(Read.Get(), Read.Length()));
	};
	struct FTold
	{
		uint64 Birth, Lineage;
		uint8 Unseen;
	};
	TArray<FTold> Told; // Once all are read: what's read is the match's own
	uint32 Next = 0; // Both are in the entities' order
	for (uint32 k = 0; k < Plays.count; k++)
	{
		const uint32 Row = Take<uint32>(Plays.rows + SIZE_T(k) * 4);
		while (Next < Shows.count && Take<uint32>(Shows.rows + SIZE_T(Next) * 4) < Row)
		{
			Next++;
		}
		purr_unreal_entity Entity;
		ASimulatedActor* Actor = Api.entity(Match, Row, &Entity) ? ActorOf(Entity.birth, Entity.lineage) : nullptr;
		if (!Actor || Next == Shows.count || Take<uint32>(Shows.rows + SIZE_T(Next) * 4) != Row)
		{
			continue;
		}
		const UPurrAnimatorComponent* By = Actor->FindComponentByClass<UPurrAnimatorComponent>();
		TSharedPtr<Purr::FAnimatorShown> Is = By && By->Shown ? By->Shown : MakeShared<Purr::FAnimatorShown>();
		const uint8* Value = Plays.values + SIZE_T(k) * Plays.stride, *Here = Shows.values + SIZE_T(Next) * Shows.stride;
		Is->bDrawn = !By || By->IsDrawn();
		if (const uint8 Unseen = Is->bDrawn ? 0 : 1; Here[UnseenAt] != Unseen)
		{
			Told.Add({ Entity.birth, Entity.lineage, Unseen });
		}
		uint32 Controller = 0;
		FMemory::Memcpy(&Controller, Here + ControllerAt, ControllerSize);
		if (Is->Controller != Controller || Is->Names != Names || Is->Bones.IsEmpty())
		{
			Is->Controller = Controller;
			Is->Names = Names;
			Each(Here, Parameters, [&](int32 Count) { Is->Parameters.SetNum(Count); }, [&](int32 i, const uint8* Item) { Is->Parameters[i] = Take<int32>(Item); });
			Each(Here, Layers, [&](int32 Count) { Is->Layers.SetNum(Count); }, [&](int32 i, const uint8* Item) { Is->Layers[i] = Text(Item); });
			Each(Here, Bones, [&](int32 Count) { Is->Bones.SetNum(Count); }, [&](int32 i, const uint8* Item) { Is->Bones[i] = Text(Item); });
			Each(Here, Keys, [&](int32 Count) { Is->Keys.SetNum(Count); }, [&](int32 i, const uint8* Item)
			{
				Is->Keys[i] = { Take<int32>(Item + KeyAt[0]), Take<int32>(Item + KeyAt[1]), Take<int32>(Item + KeyAt[2]) };
			});
		}
		Is->Speed = Take<float>(Value + SpeedAt);
		Is->bRootMotion = Value[RootMotionAt] != 0;
		Is->Moved = Take<FVector3f>(Value + MovedAt);
		FMemory::Memcpy(&Is->Turned, Value + TurnedAt, 4 * sizeof(float));
		Each(Value, Values, [&](int32 Count) { Is->Values.SetNumUninitialized(Count); }, [&](int32 i, const uint8* Item) { Is->Values[i] = Take<float>(Item); });
		Each(Value, Weights, [&](int32 Count) { Is->Weights.SetNumUninitialized(Count); }, [&](int32 i, const uint8* Item) { Is->Weights[i] = Take<float>(Item); });
		Each(Here, States, [&](int32 Count) { Is->States.SetNum(Count); }, [&](int32 i, const uint8* Item)
		{
			Is->States[i] = { Take<int32>(Item + StateAt[0]), Take<int32>(Item + StateAt[1]), Take<int32>(Item + StateAt[2]), Take<float>(Item + StateAt[3]),
				Take<float>(Item + StateAt[4]), Take<float>(Item + StateAt[5]), Take<float>(Item + StateAt[6]), Item[StateAt[7]] != 0 };
		});
		Each(Here, Transitions, [&](int32 Count) { Is->Transitions.SetNum(Count); }, [&](int32 i, const uint8* Item)
		{
			Is->Transitions[i] = { Take<int32>(Item + TransitionAt[0]), Take<float>(Item + TransitionAt[1]), Take<float>(Item + TransitionAt[2]) };
		});
		if (Is->bDrawn || Is->Pose.IsEmpty())
		{
			Each(Here, Pose, [&](int32 Count) { Is->Pose.SetNumUninitialized(Count); }, [&](int32 i, const uint8* Item)
			{
				const FVector3f Place = Take<FVector3f>(Item + PoseAt[0]), Scale = Take<FVector3f>(Item + PoseAt[2]);
				FQuat4f Turn;
				FMemory::Memcpy(&Turn, Item + PoseAt[1], 4 * sizeof(float));
				Is->Pose[i] = FTransform(FQuat(Turn).GetNormalized(), FVector(Place), FVector(Scale));
			});
		}
		Each(Here, Clips, [&](int32 Count) { Is->Clips.SetNum(Count); }, [&](int32 i, const uint8* Item)
		{
			Is->Clips[i] = { Take<int32>(Item + ClipAt[0]), Take<int32>(Item + ClipAt[1]), Take<float>(Item + ClipAt[2]), Take<float>(Item + ClipAt[3]) };
		});
		Out.Add({ Actor, Is });
	}
	for (const FTold& One : Told)
	{
		Api.local(Match, Local, UnseenAt, One.Birth, One.Lineage, &One.Unseen, sizeof One.Unseen);
	}
}

void FPurrAnimators::Show(TConstArrayView<FShows> All)
{
	for (const FShows& One : All)
	{
		if (UPurrAnimatorComponent* By = IsValid(One.Actor) ? One.Actor->FindComponentByClass<UPurrAnimatorComponent>() : nullptr)
		{
			By->Show(One.Is);
		}
	}
}
