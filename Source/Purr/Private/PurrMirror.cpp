#include "PurrMirror.h"

#include "AI/NavigationSystemBase.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Components/TimelineComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "NavAreas/NavArea.h"
#include "NavAreas/NavArea_Null.h"
#include "NavLinkCustomComponent.h"
#include "NavModifierComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrAssets.h"
#include "PurrBody.h"
#include "PurrCurves.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrTimelines.h"
#include "PurrWheel.h"
#include "Simulated.h"
#include "UObject/UObjectIterator.h"

namespace
{
	uint32 RowAt(const purr_unreal_rows& Rows, uint32 Index)
	{
		uint32 Row;
		FMemory::Memcpy(&Row, Rows.rows + SIZE_T(Index) * sizeof Row, sizeof Row);
		return Row;
	}

	int32 DepthOf(const UStruct* Type)
	{
		int32 Depth = 0;
		for (; Type; Type = Type->GetSuperStruct())
		{
			Depth++;
		}
		return Depth;
	}

	bool IsPart(const UClass* Class)
	{
		return Class->IsChildOf(USimulatedComponent::StaticClass());
	}

	// An entity as one of a class: its Actor, or that Actor's component
	UObject* AsOne(ASimulatedActor* Actor, UClass* Class)
	{
		if (!Actor)
		{
			return nullptr;
		}
		return IsPart(Class) ? static_cast<UObject*>(Actor->FindComponentByClass(Class)) : Actor->IsA(Class) ? Actor : nullptr;
	}

	bool IsTimeline(const FProperty* Property)
	{
		const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property);
		return Object && Object->PropertyClass->IsChildOf(UTimelineComponent::StaticClass());
	}

	// Whether it holds another Actor or a component of one, which is there only once that one has come
	bool Refers(const FProperty* Property)
	{
		if (Property->IsA<FClassProperty>() || IsTimeline(Property)) return false;
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property)) return !Purr::IsAsset(Object->PropertyClass);
		if (Property->IsA<FInterfaceProperty>()) return true;
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Property)) return Refers(Array->Inner);
		if (const FMapProperty* Map = CastField<FMapProperty>(Property)) return Refers(Map->KeyProp) || Refers(Map->ValueProp);
		if (const FSetProperty* Set = CastField<FSetProperty>(Property)) return Refers(Set->ElementProp);
		if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
		{
			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (Refers(*It)) return true;
			}
		}
		return false;
	}

	template <typename T>
	bool Take(const uint8* From, uint32 Size, T& Out)
	{
		if (Size != sizeof(T))
		{
			return false;
		}
		FMemory::Memcpy(&Out, From, sizeof(T));
		return true;
	}

	// What the match has as a number, in however many bytes: a map's key of few choices has one or two
	bool TakeNumber(const uint8* From, uint32 Size, int64& Out)
	{
		uint8 Byte;
		uint16 Short;
		int32 Int;
		if (Take(From, Size, Byte)) Out = Byte;
		else if (Take(From, Size, Short)) Out = Short;
		else if (Take(From, Size, Int)) Out = Int;
		else return Take(From, Size, Out);
		return true;
	}

	// The value a component has at an entity's row, null where it has none there. Next: where to look first. Entities of the
	// same components are in one order in each, so it's mostly there
	const uint8* ValueAt(const purr_unreal_rows& Rows, uint32 Row, uint32& Next)
	{
		for (uint32 i = 0; i < Rows.count; i++)
		{
			const uint32 At = (Next + i) % Rows.count;
			if (RowAt(Rows, At) == Row)
			{
				Next = At + 1;
				return Rows.values + SIZE_T(At) * Rows.stride;
			}
		}
		return nullptr;
	}

	UPurrWheelComponent* WheelNamed(const AActor* Car, uint64 Which)
	{
		if (Car)
		{
			TInlineComponentArray<UPurrWheelComponent*> Its(Car);
			for (UPurrWheelComponent* One : Its)
			{
				if (Purr::ComponentKey(*One) == Which)
				{
					return One;
				}
			}
		}
		return nullptr;
	}
}

FPurrMirror::FPurrMirror(UWorld* InWorld, const FString& InFolder)
	: Folder(InFolder), World(InWorld)
{
#if WITH_EDITOR
	Replacing = FCoreUObjectDelegates::OnObjectsReplaced.AddRaw(this, &FPurrMirror::Replaced);
#endif
	if (InWorld)
	{
		Leaving = InWorld->AddOnActorDestroyedHandler(FOnActorDestroyed::FDelegate::CreateRaw(this, &FPurrMirror::ActorLeft));
		for (TActorIterator<ASimulatedActor> Actor(InWorld); Actor; ++Actor)
		{
			Level.Add(Purr::LevelActorKey(**Actor), *Actor);
			Home(0, **Actor);
		}
	}
}

// The commands whose first parameter the match fills in, as Purr has their names
static TSet<FString> WithSender;

// A C++ command a Blueprint calls: sent, where the method itself would run here and change nothing
static void SendCalled(UObject* Context, FFrame& Stack, void* const Result)
{
	const UFunction* Function = Stack.CurrentNativeFunction;
	const FString Name = Purr::CodeName(*Function->GetOwnerClass()) + TEXT("_") + Function->GetName();
	bool bSender = WithSender.Contains(Name);
	FStructOnScope Given(Function);
	TArray<Purr::FArgument> Arguments;
	const FProperty* Wrong = nullptr;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		void* At = It->ContainerPtrToValuePtr<void>(Given.GetStructMemory());
		Stack.StepCompiledIn<FProperty>(At);
		if (!bSender)
		{
			if (!Purr::PackValue(Arguments.AddDefaulted_GetRef(), **It, At)) Wrong = *It;
		}
		bSender = false;
	}
	P_FINISH;
	const ASimulatedActor* Actor = Purr::ActorOf(Context);
	if (!Actor)
	{
		return; // Said as it began to play
	}
	if (!Wrong)
	{
		Purr::SendNamed(*Actor, Name, Arguments);
	}
	else
	{
		UE_LOG(LogPurr, Error, TEXT("Can't send %s to %s: a command can't take its %s, a %s. It takes numbers, bool, enums, FString, FName, vectors, rotators, players, simulated Actors, structs of those, and a TArray of all of them but text."),
			*Name, *Actor->GetActorNameOrLabel(), *Wrong->GetName(), *Wrong->GetCPPType());
	}
}

void FPurrMirror::LearnCommands(TConstArrayView<FString> Lines) const
{
	WithSender.Reset();
	for (const FClass& Class : Classes)
	{
		const FString Name = Purr::CodeName(*Class.Class);
		for (const FString& Line : Lines)
		{
			TArray<FString> Words;
			if (!Class.Class->HasAnyClassFlags(CLASS_Native) || !Line.StartsWith(TEXT("command\t")) || Line.ParseIntoArray(Words, TEXT("\t")) != 4 || Words[1] != Name)
			{
				continue;
			}
			if (Words[3] == TEXT("Sender"))
			{
				WithSender.Add(Name + TEXT("_") + Words[2]);
			}
			UFunction* Function = Class.Class->FindFunctionByName(*Words[2], EIncludeSuperFlag::ExcludeSuper);
			if (Function && Function->HasAllFunctionFlags(FUNC_Native | FUNC_BlueprintCallable))
			{
				Function->SetNativeFunc(&SendCalled);
			}
		}
	}
}

FPurrMirror::~FPurrMirror()
{
#if WITH_EDITOR
	FCoreUObjectDelegates::OnObjectsReplaced.Remove(Replacing);
#endif
	FPurrAssets::Learn({});
	if (const UWorld* Of = World.Get(true))
	{
		Of->RemoveOnActorDestroyedHandler(Leaving);
	}
	if (UWorld* In = World.Get(); In && bHides && !In->bIsTearingDown)
	{
		for (TActorIterator<ASimulatedActor> Actor(In); Actor; ++Actor)
		{
			Rest(*Actor, false);
		}
	}
}

void FPurrMirror::StreamShown(int32 Stream, const ULevel& Shown)
{
	bUnclaimed = true;
	StreamLevels.Add(Stream, &Shown);
	TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& Its = Streams.FindOrAdd(Stream);
	for (AActor* Actor : Shown.Actors)
	{
		if (ASimulatedActor* One = Cast<ASimulatedActor>(Actor))
		{
			Its.Add(Purr::LevelActorKey(*One), One);
			Home(Stream, *One);
		}
	}
}

void FPurrMirror::StreamAgain(const purr_unreal_api& InApi, purr_unreal_match* InMatch, int32 Stream, const ULevel& Shown)
{
	bUnclaimed = true;
	TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& Unclaimed = Streams.FindOrAdd(Stream);
	for (auto It = SlotOf.CreateIterator(); It; ++It)
	{
		const uint32 Slot = It->Value;
		const AActor* Plain = Plains.IsValidIndex(int32(Slot)) && Plains[Slot].Entity == It->Key ? Plains[Slot].Actor.Get() : nullptr;
		if (Slots[Slot].From == Stream)
		{
			if (Slots[Slot].Actor.IsValid())
			{
				Unclaimed.Add(Slots[Slot].Key, Slots[Slot].Actor);
			}
			Slots[Slot] = {};
		}
		else if (Plain && Plain->GetLevel() == &Shown)
		{
			Plains[Slot] = {};
		}
		else
		{
			continue;
		}
		InApi.let_go(InMatch, Slot); // The last scene's go with nothing to show them, and one the match still has comes again
		It.RemoveCurrent();
	}
}

void FPurrMirror::InstanceShown(const ULevel& Shown)
{
	for (AActor* Actor : Shown.Actors)
	{
		ASimulatedActor* One = Cast<ASimulatedActor>(Actor);
		if (One && Purr::IsInInstance(*One))
		{
			bUnclaimed = true;
			Streams.FindOrAdd(Purr::Instances).Add(Purr::LevelActorKey(*One), One);
			Home(Purr::Instances, *One);
		}
	}
}

void FPurrMirror::Again()
{
	for (const FSlot& Each : Slots)
	{
		if (Each.Actor.IsValid())
		{
			if (Each.From == Spawned) Stale.Add(Each.Actor);
			else (Each.From == Placed ? Level : Streams.FindOrAdd(Each.From)).Add(Each.Key, Each.Actor);
		}
	}
	Slots.Reset();
	SlotOf.Reset();
	Struck.Reset();
	Wheels.Reset();
	Switches.Reset();
	Plains.Reset();
	bUnclaimed = true;
	Build = 0; // The next Update learns the classes and follows them anew
}

// An Actor is destroyed: one its level takes with it isn't, and the ones the match lets go of show nothing by now
void FPurrMirror::ActorLeft(AActor* Actor)
{
	const ASimulatedActor* One = Cast<ASimulatedActor>(Actor);
	const FPurrEntity Entity = One ? FPurrEntity{ One->Birth, One->Lineage } : FPurrEntity{};
	const uint32* Slot = One ? SlotOf.Find(Entity) : nullptr;
	if (Slot && Slots[*Slot].Actor.Get(true) == One)
	{
		Struck.Add(Entity, *Slot);
	}
}

void FPurrMirror::LetGo()
{
	for (const TPair<FPurrEntity, uint32>& Pair : Struck)
	{
		const uint32* Slot = SlotOf.Find(Pair.Key);
		if (!Slot || *Slot != Pair.Value || Slots[*Slot].Actor.IsValid())
		{
			continue; // Unreal compiled its class, and another stands for it already
		}
		Slots[*Slot] = {};
		Api->let_go(Match, *Slot);
		SlotOf.Remove(Pair.Key);
		Remade.Add(Pair.Key);
	}
	Struck.Reset();
}

// Unreal makes each Actor of a class it compiled again, and destroys the old one
void FPurrMirror::Replaced(const TMap<UObject*, UObject*>& By)
{
	bReplaced = true;
	FPurrAssets::Again();
	const auto Change = [&By](TWeakObjectPtr<ASimulatedActor>& Actor)
	{
		if (UObject* const* Now = By.Find(Actor.Get(true)))
		{
			Actor = Cast<ASimulatedActor>(*Now);
		}
	};
	for (auto& Pair : Level)
	{
		Change(Pair.Value);
	}
	for (auto& Stream : Streams)
	{
		for (auto& Pair : Stream.Value)
		{
			Change(Pair.Value);
		}
	}
	bUnclaimed = true; // One at rest is made anew, and doesn't
	for (const TPair<FPurrEntity, uint32>& Pair : SlotOf)
	{
		TWeakObjectPtr<ASimulatedActor>& Actor = Slots[Pair.Value].Actor;
		Change(Actor);
		if (ASimulatedActor* Is = Actor.Get())
		{
			Is->Birth = Pair.Key.Birth; // No UPROPERTY, so Unreal copied none to the new one
			Is->Lineage = Pair.Key.Lineage;
		}
	}
	for (FPlain& Plain : Plains)
	{
		if (UObject* const* Now = By.Find(Plain.Actor.Get(true)))
		{
			Plain.Actor = Cast<AActor>(*Now);
		}
	}
	for (FTrackedWheel& Wheel : Wheels)
	{
		Change(Wheel.Car);
		Wheel.Wheel = nullptr; // Found again by its name
	}
	for (FTrackedSwitch& Switch : Switches)
	{
		Change(Switch.Car);
		Switch.Component = nullptr;
		Switch.Show();
	}
}

// A class's own function by the name the match has for it: a Custom Event's may have spaces
static UFunction* FunctionOf(const UClass* Class, const FString& Code)
{
	for (TFieldIterator<UFunction> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (Purr::CodeName(It->GetName()) == Code)
		{
			return *It;
		}
	}
	return nullptr;
}

void FPurrMirror::Learn(const purr_unreal_api& InApi, purr_unreal_match* InMatch)
{
	Classes.Reset();
	Locals.Reset();
	Structs.Reset();
	Owned.Reset();
	Handlers.Reset();
	ViewCalls.Reset();
	Idle.Reset();
	Idles.Reset();
	Result.Reset();
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *(Folder / TEXT("game.fields")));
	FPurrAssets::Learn(Lines);
	TMap<FString, FString> Paths;
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("idle\t")))
		{
			Idle.Add(Line.Mid(5));
		}
		else if (Line.StartsWith(TEXT("result\t")))
		{
			Result = Line.Mid(7);
		}
		if (Line.ParseIntoArray(Words, TEXT("\t")) != 3)
		{
			continue;
		}
		if (Words[0] == TEXT("prefab"))
		{
			Paths.Add(Words[1], Words[2]);
		}
		else if (Words[0] == TEXT("own")) // FMatchMesh is Geometry.Mesh there, and its Vertices vertices. A .purr file's UDuelPlayer is Duel.Player
		{
			Owned.Add(Words[1], Words[2]);
		}
		else if (Owned.Contains(Words[0]))
		{
			Owned.Add(Words[0] + TEXT(".") + Words[1], Words[2]);
		}
	}
	Prefabs.Reset();
	while (const char* Prefab = InApi.prefab(InMatch, uint32(Prefabs.Num())))
	{
		const FString* Path = Paths.Find(UTF8_TO_TCHAR(Prefab));
		UClass* Class = Path ? LoadObject<UClass>(nullptr, **Path) : nullptr;
		if (Class && !Class->IsChildOf(ASimulatedActor::StaticClass()))
		{
			Class = nullptr;
		}
		Prefabs.Emplace(Class);
	}
	// A Blueprint the level has is loaded with it, and one the match spawns is a prefab's
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (Purr::IsSimulated(*It) && !It->HasAnyClassFlags(CLASS_NewerVersionExists))
		{
			const FString Name = Purr::CodeName(**It), *Own = Owned.Find(Name);
			const uint32 Type = InApi.type(InMatch, TCHAR_TO_UTF8(Own ? **Own : *Name));
			const uint32 Local = Own ? InApi.type(InMatch, TCHAR_TO_UTF8(*(*Own + TEXT(".local")))) : PURR_UNREAL_NONE;
			if (Local != PURR_UNREAL_NONE)
			{
				Locals.Add({ *It, Local, StepsOf(*It, Local) });
			}
			if (Type != PURR_UNREAL_NONE)
			{
				FClass& Class = Classes.Add_GetRef({ *It, Type, StepsOf(*It, Type) });
				if (*It == ASimulatedActor::StaticClass()) LearnTags(Class, Lines);
				Class.bPlays = Class.Steps.ContainsByPredicate([](const FStep& Step) { return IsTimeline(Step.Property); });
			}
		}
	}
	LearnWheels();
	LearnSwitches(Lines);
	LearnPlains(Lines);
	Animators.Learn(InApi, InMatch, Lines);
	Links.Learn(InApi, InMatch);
	LearnCommands(Lines);
	Purr::LearnLeft(Lines);
	LearnHides(Lines);
	Classes.StableSort([](const FClass& A, const FClass& B) { return DepthOf(A.Class) < DepthOf(B.Class); });
	TArray<purr_unreal_class> Shows;
	for (const FClass& Class : Classes)
	{
		Shows.Add({ Class.Type, IsPart(Class.Class), Class.Steps.ContainsByPredicate([](const FStep& Step) { return Refers(Step.Property); }) });
	}
	if (MarkType != PURR_UNREAL_NONE)
	{
		Shows.Add({ MarkType, false, false }); // Past the classes, so one that came with a class_index past them is a wheel
		Shows.Add({ WheelType, true, false });
	}
	SwitchClass = uint32(Shows.Num()); // ...but for these, which are the last
	if (PlaceType != PURR_UNREAL_NONE)
	{
		Shows.Add({ PlaceType, false, false });
	}
	if (SwitchType != PURR_UNREAL_NONE)
	{
		Shows.Add({ SwitchType, PlaceType != PURR_UNREAL_NONE, false }); // One that says where it is is that alone
	}
	ModifierClass = uint32(Shows.Num());
	if (ModifierType != PURR_UNREAL_NONE)
	{
		Shows.Add({ ModifierType, false, false });
	}
	if (CutType != PURR_UNREAL_NONE)
	{
		Shows.Add({ CutType, true, false }); // Of either
	}
	PlainClass = uint32(Shows.Num()); // ...and these
	if (PlainType != PURR_UNREAL_NONE)
	{
		Shows.Add({ PlainType, false, false });
	}
	for (const FClass& Class : Locals) // A part's, so no class_index is one of these
	{
		Shows.Add({ Class.Type, true, Class.Steps.ContainsByPredicate([](const FStep& Step) { return Refers(Step.Property); }) });
	}
	InApi.follow(InMatch, Shows.GetData(), uint32(Shows.Num()), SlotOf.IsEmpty());
	for (const FClass& Class : Classes)
	{
		const FString Name = Purr::CodeName(*Class.Class);
		for (const FString& Line : Lines)
		{
			TArray<FString> Words;
			if (!Line.StartsWith(TEXT("on\t")) || Line.ParseIntoArray(Words, TEXT("\t")) != 6 || Words[1] != Name)
			{
				continue;
			}
			UFunction* Function = Class.Class->FindFunctionByName(*Words[2], EIncludeSuperFlag::ExcludeSuper);
			const uint32 Event = InApi.type(InMatch, TCHAR_TO_UTF8(*Words[3]));
			bool bSame = Function && Event != PURR_UNREAL_NONE;
			// Purr's own events are handed to the function a field a parameter; one of the game's is its struct, whole
			static const char* const OfChange[] = { "old", "value" };
			static const char* const OfPlayer[] = { "player", "rejoined" };
			const char* const* Fields = Words[3].StartsWith(TEXT("Changed<")) ? OfChange : Words[3] == TEXT("PlayerJoined") || Words[3] == TEXT("PlayerLeft") ? OfPlayer : nullptr;
			TArray<FStep> Takes;
			if (bSame && Fields)
			{
				for (TFieldIterator<FProperty> It(Function); bSame && It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
				{
					FStep Step = { *It, {} };
					bSame = Takes.Num() < 2 && InApi.field(InMatch, Event, Fields[Takes.Num()], &Step.Field);
					Takes.Add(Step);
				}
			}
			if (bSame)
			{
				Handlers.Add({ Class.Class, Function, Event, Words[4] == TEXT("Verified"), Words[5] == TEXT("Owned"), MoveTemp(Takes) });
			}
			else if (!bReplaced) // Else the match built of it is on its way
			{
				UE_LOG(LogPurr, Error, TEXT("%s::%s can't hear %s: Unreal's build and the match's differ. Build the project in your IDE, and press Play again."), *Name, *Words[2], *Words[3]);
			}
		}
		for (const FString& Line : Lines) // view <class> <method> <event> Verified|Predicted Static|Actor
		{
			TArray<FString> Words;
			if (!Line.StartsWith(TEXT("view\t")) || Line.ParseIntoArray(Words, TEXT("\t")) != 6 || Words[1] != Name)
			{
				continue;
			}
			FShown Shown = { Class.Class, FunctionOf(Class.Class, Words[2]), InApi.type(InMatch, TCHAR_TO_UTF8(*Words[3])),
				Words[4] == TEXT("Verified"), Words[5] == TEXT("Static"), {}, {} };
			bool bSame = Shown.Function && Shown.Event != PURR_UNREAL_NONE && InApi.field(InMatch, Shown.Event, "self", &Shown.Self)
				&& Shown.Function->HasAnyFunctionFlags(FUNC_Static) == Shown.bStatic;
			if (bSame) // Each parameter is a value the event has, and it has no other
			{
				for (TFieldIterator<FProperty> It(Shown.Function); bSame && It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
				{
					FStep Step = { *It, {} };
					bSame = !It->HasAnyPropertyFlags(CPF_ReturnParm) && InApi.field(InMatch, Shown.Event, TCHAR_TO_UTF8(*FString::Printf(TEXT("a%d"), Shown.Takes.Num())), &Step.Field);
					Shown.Takes.Add(Step);
				}
				purr_unreal_field Past;
				bSame = bSame && !InApi.field(InMatch, Shown.Event, TCHAR_TO_UTF8(*FString::Printf(TEXT("a%d"), Shown.Takes.Num())), &Past);
			}
			if (bSame)
			{
				ViewCalls.Add(MoveTemp(Shown));
			}
			else if (!bReplaced)
			{
				UE_LOG(LogPurr, Error, TEXT("%s::%s can't be played: Unreal's build and the match's differ. Build the project in your IDE, and press Play again."), *Name, *Words[2]);
			}
		}
	}
}

// Its Actors' Tags: a bool for each the code names, or the whole list
void FPurrMirror::LearnTags(FClass& Class, TConstArrayView<FString> Lines) const
{
	purr_unreal_field Field;
	if (Api->field(Match, Class.Type, "Tags", &Field))
	{
		Class.Steps.Add({ FindFProperty<FArrayProperty>(AActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AActor, Tags)), Field });
		return;
	}
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("tag\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 3 && Api->field(Match, Class.Type, TCHAR_TO_UTF8(*Words[1]), &Field))
		{
			Class.Tags.Add({ FName(Words[2].ReplaceEscapedCharWithChar()), Field });
		}
	}
}

void FPurrMirror::LearnWheels()
{
	WheelSteps.Reset();
	MarkSteps.Reset();
	WheelType = Api->type(Match, "Box3D.Wheel");
	MarkType = Api->type(Match, "UPurrWheelComponent"); // None where the match has no physics
	purr_unreal_field Which;
	if (WheelType == PURR_UNREAL_NONE || MarkType == PURR_UNREAL_NONE || !Api->field(Match, MarkType, "Which", &Which) || Which.size != sizeof(uint64))
	{
		MarkType = PURR_UNREAL_NONE;
		return;
	}
	WhichAt = Which.offset;
	const auto Add = [this](TArray<FWheelStep>& To, uint32 Type, const char* Name, SIZE_T At, SIZE_T Size)
	{
		purr_unreal_field Field;
		if (ensureMsgf(Api->field(Match, Type, Name, &Field) && Field.size >= Size, TEXT("The match has no %s of a wheel's"), UTF8_TO_TCHAR(Name)))
		{
			To.Add({ Field.offset, uint32(At), uint32(Size) });
		}
	};
#define WHEEL(Name, Member) Add(WheelSteps, WheelType, Name, STRUCT_OFFSET(Purr::FWheelState, Member), sizeof(Purr::FWheelState::Member))
	WHEEL("center", Center);
	WHEEL("radius", Radius);
	WHEEL("mass", Mass);
	WHEEL("dampingRate", DampingRate);
	WHEEL("suspensionDistance", SuspensionDistance);
	WHEEL("forceAppPointDistance", ForceHeight);
	WHEEL("spring", Spring);
	WHEEL("damper", Damper);
	WHEEL("targetPosition", TargetPosition);
	WHEEL("forwardFriction", ForwardFriction);
	WHEEL("sidewaysFriction", SidewaysFriction);
	WHEEL("category", Category);
	WHEEL("mask", Mask);
	WHEEL("enabled", bEnabled);
	WHEEL("expansionLimited", bExpansionLimited);
	WHEEL("grounded", bGrounded);
	WHEEL("motorTorque", MotorTorque);
	WHEEL("brakeTorque", BrakeTorque);
	WHEEL("steerAngle", SteerAngle);
	WHEEL("turned", Turned); // Its angle, which a WheelTurn has first
	WHEEL("spin", Spin);
	WHEEL("compression", Compression);
	WHEEL("sprungMass", SprungMass);
	WHEEL("point", Point);
	WHEEL("normal", Normal);
	WHEEL("forward", Forward);
	WHEEL("force", Force);
	WHEEL("forwardSlip", ForwardSlip);
	WHEEL("sidewaysSlip", SidewaysSlip);
	WHEEL("ground", Ground);
#undef WHEEL
	static_assert(sizeof(FPurrWheelFriction) == 5 * sizeof(float), "FPurrWheelFriction is Box3D.WheelFriction's five, in its order");
	Add(MarkSteps, MarkType, "Turn", STRUCT_OFFSET(Purr::FWheelState, Turn), sizeof(Purr::FWheelState::Turn));
	Add(MarkSteps, MarkType, "Scale", STRUCT_OFFSET(Purr::FWheelState, Scale), sizeof(Purr::FWheelState::Scale));
	Add(MarkSteps, MarkType, "Size", STRUCT_OFFSET(Purr::FWheelState, Size), sizeof(Purr::FWheelState::Size));
}

void FPurrMirror::LearnSwitches(TConstArrayView<FString> Lines)
{
	CutType = Api->type(Match, "UnrealCuts");
	if (CutType != PURR_UNREAL_NONE && !(Api->field(Match, CutType, "On", &CutOn) && Api->field(Match, CutType, "Affects", &CutAffects) && Api->field(Match, CutType, "Area", &CutArea)
		&& CutOn.size == sizeof(uint8) && CutAffects.size == sizeof(uint8) && CutArea.size == sizeof(int32)))
	{
		CutType = PURR_UNREAL_NONE;
	}
	ModifierType = CutType == PURR_UNREAL_NONE ? CutType : Api->type(Match, "UNavModifierComponent");
	if (ModifierType != PURR_UNREAL_NONE && !(Api->field(Match, ModifierType, "Which", &ModifierWhich) && Api->field(Match, ModifierType, "FailsafeExtent", &ModifierExtent)
		&& Api->field(Match, ModifierType, "bIncludeAgentHeight", &ModifierTall) && ModifierWhich.size == sizeof(uint64) && ModifierExtent.size == sizeof(FVector3f) && ModifierTall.size == sizeof(uint8)))
	{
		ModifierType = PURR_UNREAL_NONE;
	}
	bObstacles = Lines.Contains(TEXT("obstacles"));
	bLinks = Lines.Contains(TEXT("links"));
	Areas.Reset();
	Areas.Emplace(-1, TStrongObjectPtr<UClass>(UNavArea_Null::StaticClass()));
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("navnumber\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 3)
		{
			Areas.Emplace(FCString::Atoi(*Words[1]), TStrongObjectPtr<UClass>(LoadObject<UClass>(nullptr, *Words[2])));
		}
	}
	SwitchType = Api->type(Match, "UPrimitiveComponent");
	SwitchSize = {};
	if (SwitchType != PURR_UNREAL_NONE && !(Api->field(Match, SwitchType, "Which", &SwitchWhich) && Api->field(Match, SwitchType, "Enabled", &SwitchEnabled)
		&& SwitchWhich.size == sizeof(uint64) && SwitchEnabled.size == sizeof(int32)))
	{
		SwitchType = PURR_UNREAL_NONE;
	}
	if (SwitchType != PURR_UNREAL_NONE && !(Api->field(Match, SwitchType, "Size", &SwitchSize) && SwitchSize.size == sizeof(FVector3f)))
	{
		SwitchSize = {};
		if (!GetDefault<UPurrSettings>()->bUnrealCollision && CutType == PURR_UNREAL_NONE)
		{
			SwitchType = PURR_UNREAL_NONE; // With nothing to show
		}
	}
	PlaceType = Lines.Contains(TEXT("shifts")) ? Api->type(Match, "USceneComponent") : PURR_UNREAL_NONE;
	if (PlaceType != PURR_UNREAL_NONE && !(Api->field(Match, PlaceType, "Which", &PlaceWhich) && Api->field(Match, PlaceType, "At", &PlaceAt) && Api->field(Match, PlaceType, "Turn", &PlaceTurn)
		&& Api->field(Match, PlaceType, "Scale", &PlaceScale) && Api->field(Match, PlaceType, "Kept", &PlaceKept) && PlaceWhich.size == sizeof(uint64) && PlaceAt.size == sizeof(FVector3f)
		&& PlaceTurn.size == sizeof(FQuat4f) && PlaceScale.size == sizeof(FVector3f) && PlaceKept.size == sizeof(int32)))
	{
		PlaceType = PURR_UNREAL_NONE;
	}
}

void FPurrMirror::ReadSwitch(FTrackedSwitch& To, const uint8* From) const
{
	if (GetDefault<UPurrSettings>()->bUnrealCollision)
	{
		FMemory::Memcpy(&To.Enabled, From + SwitchEnabled.offset, sizeof To.Enabled);
	}
	if (SwitchSize.size)
	{
		FMemory::Memcpy(&To.Size.Emplace(), From + SwitchSize.offset, sizeof(FVector3f));
	}
}

void FPurrMirror::ReadPlace(FTrackedSwitch& To, const uint8* From) const
{
	int32 Kept = 0;
	FMemory::Memcpy(&Kept, From + PlaceKept.offset, sizeof Kept);
	if (Kept)
	{
		return; // Its Actor's place is the root's, and what code can't move is this machine's to show
	}
	FVector3f At, Scale;
	FQuat4f Turn;
	FMemory::Memcpy(&At, From + PlaceAt.offset, sizeof At);
	FMemory::Memcpy(&Turn, From + PlaceTurn.offset, sizeof Turn);
	FMemory::Memcpy(&Scale, From + PlaceScale.offset, sizeof Scale);
	const FTransform3f Now(Turn, At, Scale);
	To.bMoves |= !To.At || !To.At->Equals(Now, 0);
	To.At = Now;
}

void FPurrMirror::ReadModifier(FTrackedSwitch& To, const uint8* From) const
{
	FVector3f Extent;
	uint8 bTall = 0;
	FMemory::Memcpy(&Extent, From + ModifierExtent.offset, sizeof Extent);
	FMemory::Memcpy(&bTall, From + ModifierTall.offset, sizeof bTall);
	To.bCuts |= !To.Failsafe || *To.Failsafe != Extent || To.bTall != (bTall != 0);
	To.Failsafe = Extent;
	To.bTall = bTall != 0;
}

void FPurrMirror::ReadCut(FTrackedSwitch& To, const uint8* From) const
{
	uint8 bOn = 0, bAffects = 0;
	int32 Area = 0;
	FMemory::Memcpy(&bOn, From + CutOn.offset, sizeof bOn);
	FMemory::Memcpy(&bAffects, From + CutAffects.offset, sizeof bAffects);
	FMemory::Memcpy(&Area, From + CutArea.offset, sizeof Area);
	const TStrongObjectPtr<UClass>* Is = Areas.Find(Area);
	const FCutNow Now = { bOn != 0, bAffects != 0, Is ? Is->Get() : nullptr };
	To.bCuts |= !To.Cut || !(*To.Cut == Now);
	To.Cut = Now;
}

// What this machine's code reads of one, and what its own NavMesh is changed by, is as the match has it
static void ShowCut(UActorComponent& One, bool bOn, bool bAffects, UClass* Area)
{
	One.SetCanEverAffectNavigation(bAffects);
	if (UNavModifierComponent* Modifier = Cast<UNavModifierComponent>(&One))
	{
		Modifier->SetAreaClass(Area);
		if (bAffects)
		{
			Modifier->SetNavigationRelevancy(bOn);
		}
	}
	UShapeComponent* Shape = Cast<UShapeComponent>(&One);
	if (Shape && (bool(Shape->bDynamicObstacle) != bOn || Shape->GetDesiredAreaClass() != Area))
	{
		Shape->bDynamicObstacle = bOn;
		if (Shape->GetDesiredAreaClass() != Area)
		{
			Shape->SetAreaClassOverride(Area);
		}
		FNavigationSystem::UpdateComponentData(*Shape);
	}
}

// This machine's traces and its own physics meet what the match does, and what it shows is where the match has it
bool FPurrMirror::FTrackedSwitch::Show()
{
	const ASimulatedActor* On = Car.Get();
	if (!On || (Enabled < 0 && !Size && !At && !Cut))
	{
		return true;
	}
	UActorComponent* One = Component.Get();
	if (!One || One->GetOwner() != On)
	{
		TInlineComponentArray<UActorComponent*> Its(On);
		UActorComponent** Is = Its.FindByPredicate([this](const UActorComponent* Any) { return Purr::ComponentKey(*Any) == Which; });
		if (!Is)
		{
			return false;
		}
		Component = One = *Is;
		bCuts = true;
	}
	UPrimitiveComponent* Meets = Cast<UPrimitiveComponent>(One);
	if (Meets && Enabled >= 0 && Meets->BodyInstance.GetCollisionEnabled(false) != Enabled)
	{
		Meets->SetCollisionEnabled(ECollisionEnabled::Type(Enabled));
	}
	if (Size)
	{
		if (UBoxComponent* Box = Cast<UBoxComponent>(One); Box && FVector3f(Box->GetUnscaledBoxExtent()) != *Size)
		{
			Box->SetBoxExtent(FVector(*Size));
		}
		else if (USphereComponent* Ball = Cast<USphereComponent>(One); Ball && Ball->GetUnscaledSphereRadius() != Size->X)
		{
			Ball->SetSphereRadius(Size->X);
		}
		else if (UCapsuleComponent* Pill = Cast<UCapsuleComponent>(One); Pill && (Pill->GetUnscaledCapsuleRadius() != Size->X || Pill->GetUnscaledCapsuleHalfHeight() != Size->Z))
		{
			Pill->SetCapsuleSize(Size->X, Size->Z);
		}
	}
	USceneComponent* Stands = Cast<USceneComponent>(One);
	if (At && bMoves && Stands && Stands != On->GetRootComponent())
	{
		if (const FTransform To(*At); !Stands->GetRelativeTransform().Equals(To, 1e-5)) // Where it has it already, nothing is told
		{
			Stands->SetRelativeTransform(To);
		}
	}
	bMoves = false;
	UNavModifierComponent* Modifier = Failsafe && bCuts ? Cast<UNavModifierComponent>(One) : nullptr;
	if (Modifier && (FVector3f(Modifier->FailsafeExtent) != *Failsafe || bool(Modifier->bIncludeAgentHeight) != bTall))
	{
		Modifier->FailsafeExtent = FVector(*Failsafe);
		Modifier->bIncludeAgentHeight = bTall;
		Modifier->RefreshNavigationModifiers();
	}
	if (Cut && bCuts)
	{
		ShowCut(*One, Cut->bOn, Cut->bAffects, Cut->Area.Get());
	}
	bCuts = false;
	return true;
}

void FPurrMirror::ReadWheel(Purr::FWheelState& To, const uint8* From, const TArray<FWheelStep>& Steps)
{
	for (const FWheelStep& Step : Steps)
	{
		FMemory::Memcpy(reinterpret_cast<uint8*>(&To) + Step.To, From + Step.From, Step.Size);
	}
}

// The Actor a value names. While values are written, none for one that goes this frame, which what hears it go still finds
ASimulatedActor* FPurrMirror::PointsAt(const FPurrEntity& Entity) const
{
	const uint32* Slot = SlotOf.Find(Entity);
	return Slot && !Slots[*Slot].bGoes ? Slots[*Slot].Actor.Get() : nullptr;
}

void FPurrMirror::PointAt(const FProperty& Property, void* To, const FPurrEntity& Entity)
{
	const uint64 Key[2] = { Entity.Birth, Entity.Lineage };
	Copy(&Property, To, reinterpret_cast<const uint8*>(Key), sizeof Key, 0);
}

const FPurrMirror::FTrackedWheel* FPurrMirror::WheelOf(const FPurrEntity& Entity) const
{
	const uint32* Slot = SlotOf.Find(Entity);
	return !Slot ? Coming.Find(Entity) : Wheels.IsValidIndex(int32(*Slot)) && Wheels[*Slot].Car.IsValid() ? &Wheels[*Slot] : nullptr;
}

// Once their Actors have them
void FPurrMirror::Point(const TArray<FLate>& At)
{
	for (const FLate& One : At)
	{
		if (One.Plays)
		{
			if (UTimelineComponent* On = Cast<UTimelineComponent>(One.Property->GetObjectPropertyValue(One.To)))
			{
				One.Plays->Show(*On);
			}
			continue;
		}
		UPurrWheelComponent* Wheel = WheelNamed(One.Car.Get(), One.Which);
		if (Wheel && Wheel->IsA(One.Property->PropertyClass))
		{
			One.Property->SetObjectPropertyValue(One.To, Wheel);
		}
	}
}

namespace
{
	// A pointer to a component of the Actor's own but a wheel, or some: simulated code changes none of them, so what this
	// machine's Actor has is right
	bool HoldsConstraints(const FProperty* Type)
	{
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Type)) return (Object->PropertyClass->IsChildOf(USceneComponent::StaticClass()) && !Object->PropertyClass->IsChildOf(UPurrWheelComponent::StaticClass())) || Object->PropertyClass->IsChildOf(UNavModifierComponent::StaticClass()) || Object->PropertyClass->IsChildOf(UNavLinkCustomComponent::StaticClass());
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Type)) return HoldsConstraints(Array->Inner);
		if (const FSetProperty* Set = CastField<FSetProperty>(Type)) return HoldsConstraints(Set->ElementProp);
		const FMapProperty* Map = CastField<FMapProperty>(Type);
		return Map && (HoldsConstraints(Map->KeyProp) || HoldsConstraints(Map->ValueProp));
	}
}

TArray<FPurrMirror::FStep> FPurrMirror::StepsOf(const UStruct* Type, uint32 Id) const
{
	TArray<FStep> Steps;
	const UScriptStruct* Struct = Cast<UScriptStruct>(Type);
	const FString Called = Struct ? Purr::CodeName(*Struct) : Purr::CodeName(*CastChecked<UClass>(Type));
	const FString In = Owned.Contains(Called) ? Called + TEXT(".") : FString();
	// A struct has the fields of the one it derives from, where a class's super has its own in the match
	for (TFieldIterator<FProperty> It(Type, Struct ? EFieldIteratorFlags::IncludeSuper : EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		FStep Step = { *It, {} };
		const FString* Own = In.IsEmpty() ? nullptr : Owned.Find(In + It->GetName());
		const FString Name = Own ? *Own : Purr::CodeName(**It);
		// A name that is a word of Purr's has an underscore there (compiler/unreal/lower.c, `safe`)
		if (!HoldsConstraints(*It) && (Api->field(Match, Id, TCHAR_TO_UTF8(*Name), &Step.Field) || Api->field(Match, Id, TCHAR_TO_UTF8(*(Name + TEXT("_"))), &Step.Field)))
		{
			Steps.Add(Step);
		}
	}
	return Steps;
}

const TArray<FPurrMirror::FStep>& FPurrMirror::StepsOfStruct(const UScriptStruct* Struct)
{
	if (const TArray<FStep>* Known = Structs.Find(Struct))
	{
		return *Known;
	}
	const FString Name = Purr::CodeName(*Struct), *Own = Owned.Find(Name);
	const uint32 Type = Api->type(Match, TCHAR_TO_UTF8(Own ? **Own : *Name));
	return Structs.Add(Struct, Type == PURR_UNREAL_NONE ? TArray<FStep>() : StepsOf(Struct, Type));
}

namespace
{
	// A map's bytes and a set's (purr_unreal_field): how many, a zero, the keys side by side to 8 bytes, then the values
	constexpr uint32 MapHead = 2 * sizeof(uint32);

	uint64 ValuesAt(uint32 Count, uint32 KeySize)
	{
		return MapHead + Align(uint64(Count) * KeySize, 8);
	}

	// A TMap and a TSet, as their keys with or without values
	struct FMapPairs
	{
		FScriptMapHelper Has;
		const FProperty* Key;
		const FProperty* Value;
		FMapPairs(const FMapProperty* Map, const void* At) : Has(Map, At), Key(Map->KeyProp), Value(Map->ValueProp) {}
		uint8* KeyAt(int32 Index) { return Has.GetKeyPtr(Index); }
		uint8* ValueAt(int32 Index) { return Has.GetValuePtr(Index); }
		void Empty(int32 Slack) { Has.EmptyValues(Slack); }
	};
	struct FSetItems
	{
		FScriptSetHelper Has;
		const FProperty* Key;
		const FProperty* Value = nullptr;
		FSetItems(const FSetProperty* Set, const void* At) : Has(Set, At), Key(Set->ElementProp) {}
		uint8* KeyAt(int32 Index) { return Has.GetElementPtr(Index); }
		uint8* ValueAt(int32) { return nullptr; }
		void Empty(int32 Slack) { Has.EmptyElements(Slack); }
	};

	// `Read(Property, To, From, Size)`. Where the keys are those it has, its values are written where they are
	template <typename FPairs, typename FRead>
	void CopyPairs(FPairs Pairs, const uint8* Bytes, uint32 Length, uint32 KeySize, uint32 ValueSize, const FRead& Read)
	{
		uint32 Count = 0;
		if (Bytes && Length >= MapHead)
		{
			FMemory::Memcpy(&Count, Bytes, sizeof Count);
		}
		if (!KeySize || (Pairs.Value && !ValueSize) || (Count && ValuesAt(Count, KeySize) + uint64(Count) * ValueSize > Length))
		{
			return;
		}
		const uint8* Keys = Bytes + MapHead;
		const uint8* Values = Bytes + ValuesAt(Count, KeySize);
		FDefaultConstructedPropertyElement Key(Pairs.Key);
		const FStrProperty* Text = CastField<FStrProperty>(Pairs.Key);
		bool bSame = Pairs.Has.Num() == int32(Count) && Pairs.Has.GetMaxIndex() == int32(Count);
		for (uint32 i = 0; bSame && i < Count; i++)
		{
			Read(Pairs.Key, Key.GetObjAddress(), Keys + SIZE_T(i) * KeySize, KeySize);
			bSame = Text ? Text->GetPropertyValue(Key.GetObjAddress()).Equals(Text->GetPropertyValue(Pairs.KeyAt(int32(i))), ESearchCase::CaseSensitive)
				: Pairs.Key->Identical(Key.GetObjAddress(), Pairs.KeyAt(int32(i)));
		}
		if (!bSame)
		{
			Pairs.Empty(int32(Count));
		}
		const FObjectPropertyBase* Actor = CastField<FObjectPropertyBase>(Pairs.Key);
		const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(Pairs.Key);
		for (uint32 i = 0; i < Count && (!bSame || Pairs.Value); i++)
		{
			int32 At = int32(i);
			if (!bSame)
			{
				Read(Pairs.Key, Key.GetObjAddress(), Keys + SIZE_T(i) * KeySize, KeySize);
				if ((Actor && !Actor->GetObjectPropertyValue(Key.GetObjAddress())) || (Interface && !Interface->GetPropertyValue(Key.GetObjAddress()).GetObject()))
				{
					continue; // An Actor the match no longer has
				}
				At = Pairs.Has.AddDefaultValue_Invalid_NeedsRehash();
				Pairs.Key->CopyCompleteValue(Pairs.KeyAt(At), Key.GetObjAddress());
			}
			if (Pairs.Value)
			{
				Read(Pairs.Value, Pairs.ValueAt(At), Values + SIZE_T(i) * ValueSize, ValueSize);
			}
		}
		if (!bSame)
		{
			Pairs.Has.Rehash();
		}
	}

	// `Put(Property, From, To, Size)`. Empty where there are none
	template <typename FPairs, typename FPut>
	bool WritePairs(FPairs Pairs, uint32 KeySize, uint32 ValueSize, TArray<uint8>& All, const FPut& Put)
	{
		const uint32 Count = uint32(Pairs.Has.Num());
		if (!KeySize || (Pairs.Value && !ValueSize))
		{
			return false;
		}
		if (!Count)
		{
			return true;
		}
		const uint64 Values = ValuesAt(Count, KeySize);
		All.SetNumZeroed(int32(Values + uint64(Count) * ValueSize));
		FMemory::Memcpy(All.GetData(), &Count, sizeof Count);
		uint32 At = 0;
		for (int32 i = 0; i < Pairs.Has.GetMaxIndex(); i++)
		{
			if (!Pairs.Has.IsValidIndex(i))
			{
				continue; // Where one was removed
			}
			if (!Put(Pairs.Key, Pairs.KeyAt(i), All.GetData() + MapHead + SIZE_T(At) * KeySize, KeySize)
				|| (Pairs.Value && !Put(Pairs.Value, Pairs.ValueAt(i), All.GetData() + Values + SIZE_T(At) * ValueSize, ValueSize)))
			{
				return false;
			}
			At++;
		}
		return true;
	}
}

void FPurrMirror::Copy(const FProperty* Property, void* To, const uint8* From, uint32 Size, uint32 ElementSize, uint32 KeySize)
{
	if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
	{
		Bool->SetPropertyValue(To, *From != 0);
	}
	else if (const FStrProperty* Text = CastField<FStrProperty>(Property))
	{
		const uint8* Bytes = nullptr;
		uint32 Length = 0;
		if (Size >= sizeof(uint32) && Api->bytes(Match, From, &Bytes, &Length))
		{
			const FUTF8ToTCHAR Read(reinterpret_cast<const ANSICHAR*>(Bytes), int32(Length));
			FString& Has = *static_cast<FString*>(To);
			if (!FStringView(Has).Equals(FStringView(Read.Get(), Read.Length()), ESearchCase::CaseSensitive))
			{
				Has = FString::ConstructFromPtrSize(Read.Get(), Read.Length());
			}
		}
		else
		{
			static_cast<FString*>(To)->Reset(); // An empty text has no bytes
		}
	}
	else if (const FNameProperty* Named = CastField<FNameProperty>(Property))
	{
		const uint8* Bytes = nullptr;
		uint32 Length = 0;
		const bool bAny = Size >= sizeof(uint32) && Api->bytes(Match, From, &Bytes, &Length);
		const FUTF8ToTCHAR Read(reinterpret_cast<const ANSICHAR*>(Bytes), bAny ? int32(Length) : 0);
		Named->SetPropertyValue(To, bAny ? Purr::NameOf(FStringView(Read.Get(), Read.Length())) : NAME_None);
	}
	else if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
	{
		const uint8* Bytes = nullptr;
		uint32 Length = 0;
		if (Size < sizeof(uint32) || !ElementSize)
		{
			return;
		}
		Api->bytes(Match, From, &Bytes, &Length);
		FScriptArrayHelper Items(Array, To);
		const int32 Count = Bytes ? int32(Length / ElementSize) : 0;
		Items.Resize(Count);
		for (int32 i = 0; i < Count; i++)
		{
			Copy(Array->Inner, Items.GetRawPtr(i), Bytes + SIZE_T(i) * ElementSize, ElementSize, 0);
		}
	}
	else if (Property->IsA<FMapProperty>() || Property->IsA<FSetProperty>())
	{
		const uint8* Bytes = nullptr;
		uint32 Length = 0;
		if (Size < sizeof(uint32))
		{
			return;
		}
		Api->bytes(Match, From, &Bytes, &Length);
		const TGuardValue<TArray<FLate>*> Moves(Late, nullptr); // What it has, as it grows
		const auto Read = [this](const FProperty* Part, void* Into, const uint8* At, uint32 Takes) { Copy(Part, Into, At, Takes, 0); };
		if (const FMapProperty* Map = CastField<FMapProperty>(Property))
		{
			CopyPairs(FMapPairs(Map, To), Bytes, Length, KeySize, ElementSize, Read);
		}
		else
		{
			CopyPairs(FSetItems(CastFieldChecked<FSetProperty>(Property), To), Bytes, Length, KeySize, 0, Read);
		}
	}
	else if (const FClassProperty* Class = CastField<FClassProperty>(Property))
	{
		int32 Number;
		if (Class->MetaClass->IsChildOf(UNavAreaBase::StaticClass()))
		{
			const TStrongObjectPtr<UClass>* Area = Take(From, Size, Number) ? Areas.Find(Number) : nullptr;
			Class->SetObjectPropertyValue(To, Area ? Area->Get() : nullptr);
		}
		else if (Take(From, Size, Number))
		{
			Class->SetObjectPropertyValue(To, Prefabs.IsValidIndex(Number - 1) ? Prefabs[Number - 1].Get() : nullptr);
		}
	}
	else if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(Property))
	{
		uint64 Key[2];
		if (Take(From, Size, Key))
		{
			FPurrEntity Entity;
			Entity.Birth = Key[0];
			Entity.Lineage = Key[1];
			Purr::SetInterface(*Interface, To, Purr::AsInterface(PointsAt(Entity), Interface->InterfaceClass));
		}
	}
	else if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
	{
		FPurrEntity Entity;
		uint64 Key[2];
		int64 Asset;
		if (IsTimeline(Property))
		{
			FPurrTimeline Is;
			for (const FStep& Step : StepsOfStruct(FPurrTimeline::StaticStruct()))
			{
				if (Step.Field.offset + Step.Field.size <= Size)
				{
					Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(&Is), From + Step.Field.offset, Step.Field.size, 0);
				}
			}
			if (UTimelineComponent* On = Cast<UTimelineComponent>(Object->GetObjectPropertyValue(To)))
			{
				Is.Show(*On);
			}
			else if (Late)
			{
				Late->Add({ Object, To, nullptr, 0, MakeShared<FPurrTimeline>(Is) });
			}
		}
		else if (Purr::IsAsset(Object->PropertyClass))
		{
			if (TakeNumber(From, Size, Asset)) Object->SetObjectPropertyValue(To, FPurrAssets::Find(Object->PropertyClass, int32(Asset)));
		}
		else if (Take(From, Size, Key))
		{
			Entity.Birth = Key[0];
			Entity.Lineage = Key[1];
			if (!Object->PropertyClass->IsChildOf(UPurrWheelComponent::StaticClass()))
			{
				UObject* Is = AsOne(PointsAt(Entity), Object->PropertyClass);
				AActor* Plain = Is ? nullptr : PlainAt(Entity);
				Object->SetObjectPropertyValue(To, Plain && Plain->IsA(Object->PropertyClass) ? Plain : Is);
				return;
			}
			const FTrackedWheel* Is = WheelOf(Entity);
			UPurrWheelComponent* Wheel = Is ? Is->Wheel.Get() : nullptr;
			if (Is && !Wheel)
			{
				if (Late)
				{
					Late->Add({ Object, To, Is->Car, Is->Which });
				}
				return;
			}
			Object->SetObjectPropertyValue(To, Wheel && Wheel->IsA(Object->PropertyClass) ? Wheel : nullptr);
		}
	}
	else if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
	{
		const FName Name = Struct->Struct->GetFName();
		FVector3f Vector;
		FVector2f Pair;
		FQuat4f Turn;
		FVector4f Four;
		int32 Number;
		if (Name == NAME_Vector)
		{
			if (Take(From, Size, Vector)) *static_cast<FVector*>(To) = FVector(Vector);
		}
		else if (Name == NAME_Vector2D)
		{
			if (Take(From, Size, Pair)) *static_cast<FVector2D*>(To) = FVector2D(Pair);
		}
		else if (Name == NAME_Vector4)
		{
			if (Take(From, Size, Four)) *static_cast<FVector4*>(To) = FVector4(Four);
		}
		else if (Name == NAME_IntPoint)
		{
			Take(From, Size, *static_cast<FIntPoint*>(To));
		}
		else if (Name == NAME_IntVector)
		{
			Take(From, Size, *static_cast<FIntVector*>(To));
		}
		else if (Name == NAME_Quat)
		{
			if (Take(From, Size, Turn)) *static_cast<FQuat*>(To) = FQuat(Turn);
		}
		else if (Name == NAME_LinearColor)
		{
			Take(From, Size, *static_cast<FLinearColor*>(To));
		}
		else if (Name == NAME_Rotator)
		{
			if (Take(From, Size, Vector)) *static_cast<FRotator*>(To) = FRotator(Vector.X, Vector.Y, Vector.Z);
		}
		else if (Struct->Struct == FPlayerID::StaticStruct())
		{
			if (Take(From, Size, Number)) static_cast<FPlayerID*>(To)->Number = Number;
		}
		else if (Struct->Struct == FNavAvoidanceMask::StaticStruct())
		{
			if (Take(From, Size, Number)) static_cast<FNavAvoidanceMask*>(To)->Packed = Number;
		}
		else if (Struct->Struct == FNavAgentSelector::StaticStruct())
		{
			if (Take(From, Size, Number)) static_cast<FNavAgentSelector*>(To)->PackedBits = uint32(Number) | FNavAgentSelector::InitializedBit;
		}
		else if (FPurrCurve::IsOne(Struct->Struct))
		{
			int64 Which;
			if (TakeNumber(From, Size, Which)) FPurrAssets::Draw(*Struct->Struct, To, int32(Which));
		}
		else
		{
			for (const FStep& Step : StepsOfStruct(Struct->Struct))
			{
				if (Step.Field.offset + Step.Field.size <= Size)
				{
					Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(To), From + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
				}
			}
		}
	}
	else
	{
		const FEnumProperty* Enum = CastField<FEnumProperty>(Property);
		const FNumericProperty* Numeric = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Property);
		if (!Numeric)
		{
			return;
		}
		if (Numeric->IsFloatingPoint())
		{
			float Single;
			double Double;
			if (Take(From, Size, Single)) Numeric->SetFloatingPointPropertyValue(To, double(Single));
			else if (Take(From, Size, Double)) Numeric->SetFloatingPointPropertyValue(To, Double);
			return;
		}
		int64 Number;
		if (TakeNumber(From, Size, Number)) Numeric->SetIntPropertyValue(To, Number);
	}
}

template <typename T>
static bool Fill(uint8* To, uint32 Size, const T& Value)
{
	if (Size == sizeof(T))
	{
		FMemory::Memcpy(To, &Value, sizeof(T));
	}
	return Size == sizeof(T);
}

static bool FillNumber(uint8* To, uint32 Size, int64 Value)
{
	return Fill(To, Size, uint8(Value)) || Fill(To, Size, uint16(Value)) || Fill(To, Size, int32(Value)) || Fill(To, Size, Value);
}

// A text or a list begins with its entry's place and one, 0 for an empty one
static bool FillEntry(uint8* To, uint32 Size, int32 Place)
{
	return Size >= sizeof(uint32) && Fill(To, sizeof(uint32), uint32(Place));
}

// What Copy reads, written
bool FPurrMirror::Write(const FProperty* Property, const void* From, uint8* To, uint32 Size, uint32 ElementSize, TArray<TArray<uint8>>& Entries, uint32 KeySize)
{
	if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
	{
		return Fill(To, Size, uint8(Bool->GetPropertyValue(From)));
	}
	const FStrProperty* Text = CastField<FStrProperty>(Property);
	if (const FNameProperty* Name = CastField<FNameProperty>(Property); Text || Name)
	{
		const FTCHARToUTF8 Bytes(Text ? *Text->GetPropertyValue(From) : *Purr::NameText(*Name, From));
		if (Bytes.Length())
		{
			Entries.Emplace(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
		}
		return FillEntry(To, Size, Bytes.Length() ? Entries.Num() : 0);
	}
	if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
	{
		FScriptArrayHelper Items(Array, From);
		TArray<uint8> All;
		All.SetNumZeroed(Items.Num() * int32(ElementSize));
		for (int32 i = 0; i < Items.Num(); i++)
		{
			if (!ElementSize || !Write(Array->Inner, Items.GetRawPtr(i), All.GetData() + SIZE_T(i) * ElementSize, ElementSize, 0, Entries))
			{
				return false;
			}
		}
		const bool bAny = All.Num() > 0;
		if (bAny)
		{
			Entries.Add(MoveTemp(All));
		}
		return FillEntry(To, Size, bAny ? Entries.Num() : 0);
	}
	if (Property->IsA<FMapProperty>() || Property->IsA<FSetProperty>())
	{
		TArray<uint8> All;
		const auto Put = [this, &Entries](const FProperty* Part, const void* Is, uint8* Into, uint32 Takes) { return Write(Part, Is, Into, Takes, 0, Entries); };
		const FMapProperty* Map = CastField<FMapProperty>(Property);
		if (!(Map ? WritePairs(FMapPairs(Map, From), KeySize, ElementSize, All, Put) : WritePairs(FSetItems(CastFieldChecked<FSetProperty>(Property), From), KeySize, 0, All, Put)))
		{
			return false;
		}
		const bool bAny = All.Num() > 0;
		if (bAny)
		{
			Entries.Add(MoveTemp(All));
		}
		return FillEntry(To, Size, bAny ? Entries.Num() : 0);
	}
	if (const FClassProperty* Class = CastField<FClassProperty>(Property))
	{
		const UObject* Is = Class->GetObjectPropertyValue(From);
		if (Class->MetaClass->IsChildOf(UNavAreaBase::StaticClass()))
		{
			int32 Number = 0;
			for (const TPair<int32, TStrongObjectPtr<UClass>>& One : Areas)
			{
				Number = Is && One.Value.Get() == Is ? One.Key : Number;
			}
			return (!Is || Number) && Fill(To, Size, Number);
		}
		const int32 Index = Prefabs.IndexOfByPredicate([Is](const TStrongObjectPtr<UClass>& One) { return One.Get() == Is; });
		return (!Is || Index != INDEX_NONE) && Fill(To, Size, Is ? Index + 1 : 0);
	}
	if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(Property))
	{
		const ASimulatedActor* Actor = Purr::ActorOf(Interface->GetPropertyValue(From).GetObject());
		const uint64 Key[2] = { Actor ? Actor->Birth : 0, Actor ? Actor->Lineage : 0 };
		return Size == sizeof Key && FMemory::Memcpy(To, Key, sizeof Key);
	}
	if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
	{
		const UObject* Is = Object->GetObjectPropertyValue(From);
		if (int32 Asset; Purr::IsAsset(Object->PropertyClass))
		{
			return FPurrAssets::Number(Is, Asset) && FillNumber(To, Size, Asset);
		}
		const ASimulatedActor* Actor = Purr::ActorOf(Is);
		const UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(Is);
		const uint64 Key[2] = { Actor ? Actor->Birth : Wheel ? Wheel->Birth : 0, Actor ? Actor->Lineage : Wheel ? Wheel->Lineage : 0 };
		return Size == sizeof Key && FMemory::Memcpy(To, Key, sizeof Key);
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
	{
		const FName Name = Struct->Struct->GetFName();
		if (Name == NAME_Vector) return Fill(To, Size, FVector3f(*static_cast<const FVector*>(From)));
		if (Name == NAME_Vector2D) return Fill(To, Size, FVector2f(*static_cast<const FVector2D*>(From)));
		if (Name == NAME_Vector4) return Fill(To, Size, FVector4f(*static_cast<const FVector4*>(From)));
		if (Name == NAME_IntPoint) return Fill(To, Size, *static_cast<const FIntPoint*>(From));
		if (Name == NAME_IntVector) return Fill(To, Size, *static_cast<const FIntVector*>(From));
		if (Name == NAME_Quat) return Fill(To, Size, FQuat4f(*static_cast<const FQuat*>(From)));
		if (Name == NAME_LinearColor) return Fill(To, Size, *static_cast<const FLinearColor*>(From));
		if (Name == NAME_Rotator)
		{
			const FRotator& Turn = *static_cast<const FRotator*>(From);
			return Fill(To, Size, FVector3f(Turn.Pitch, Turn.Yaw, Turn.Roll));
		}
		if (Struct->Struct == FPlayerID::StaticStruct()) return Fill(To, Size, static_cast<const FPlayerID*>(From)->Number);
		if (Struct->Struct == FNavAvoidanceMask::StaticStruct()) return Fill(To, Size, static_cast<const FNavAvoidanceMask*>(From)->Packed);
		if (Struct->Struct == FNavAgentSelector::StaticStruct()) return Fill(To, Size, int32(static_cast<const FNavAgentSelector*>(From)->GetAgentBits()));
		if (int32 Curve; FPurrCurve::IsOne(Struct->Struct)) return FPurrAssets::Number(*Struct->Struct, From, Curve) && FillNumber(To, Size, Curve);
		for (const FStep& Step : TArray<FStep>(StepsOfStruct(Struct->Struct))) // A struct in it may move the map's
		{
			if (Step.Field.offset + Step.Field.size > Size
				|| !Write(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(From), To + Step.Field.offset, Step.Field.size, Step.Field.element_size, Entries, Step.Field.key_size))
			{
				return false;
			}
		}
		return true;
	}
	const FEnumProperty* Enum = CastField<FEnumProperty>(Property);
	const FNumericProperty* Numeric = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Property);
	if (!Numeric)
	{
		return false;
	}
	if (Numeric->IsFloatingPoint())
	{
		const double Value = Numeric->GetFloatingPointPropertyValue(From);
		return Fill(To, Size, float(Value)) || Fill(To, Size, Value);
	}
	return FillNumber(To, Size, Numeric->GetSignedIntPropertyValue(From));
}

bool FPurrMirror::CopyResult(const purr_unreal_api& InApi, purr_unreal_match* InMatch, const UScriptStruct& Struct, void* Into, FString& Why)
{
	if (!Build) // No frame of this match was shown yet
	{
		return false;
	}
	if (const FString Called = Purr::CodeName(Struct); Called != Result)
	{
		Why = Result.IsEmpty() ? FString::Printf(TEXT("no simulated code sets %s, so no match comes to one"), *Called)
			: FString::Printf(TEXT("the match comes to %s, not %s: a game has one result"), *Result, *Called);
		return false;
	}
	const TGuardValue<const purr_unreal_api*> Asks(Api, &InApi);
	const TGuardValue<purr_unreal_match*> Reads(Match, InMatch);
	const uint32 Type = Api->type(Match, "UnrealMatchResult"); // compiler/unreal/result.inc
	purr_unreal_field Field;
	const uint8* Value = nullptr;
	uint32 Size = 0;
	if (Type == PURR_UNREAL_NONE || !Api->field(Match, Type, "result", &Field) || !Api->singleton(Match, Type, &Value, &Size) || uint64(Field.offset) + Field.size > Size)
	{
		return false;
	}
	for (const FStep& Step : StepsOfStruct(&Struct))
	{
		if (Step.Field.offset + Step.Field.size <= Field.size)
		{
			Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(Into), Value + Field.offset + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
		}
	}
	return true;
}

int32 FPurrMirror::CopyAll(const purr_unreal_api& InApi, purr_unreal_match* InMatch, const UClass& Class, const UClass* Part, FName Field, const FArrayProperty& Into, void* To, TFunctionRef<bool(uint32, FTransform&)> Place, FString& Why)
{
	const UClass& From = Part ? *Part : Class;
	const UScriptStruct* Of = Part ? nullptr : Purr::FieldOfPlace(Field);
	const FProperty* Property = Of ? nullptr : FindFProperty<FProperty>(&From, Field);
	const FStructProperty* Struct = CastField<FStructProperty>(Into.Inner);
	if (Of ? !Struct || Struct->Struct != Of : !Property || !Into.Inner->SameType(Property))
	{
		Why = Of || Property ? FString::Printf(TEXT("%s of %s isn't what the array holds"), *Field.ToString(), *From.GetName()) : FString::Printf(TEXT("%s has no %s"), *From.GetName(), *Field.ToString());
		return INDEX_NONE;
	}
	const TGuardValue<const purr_unreal_api*> Asks(Api, &InApi);
	const TGuardValue<purr_unreal_match*> Reads(Match, InMatch);
	const auto Known = [this](const UClass* One) { return Classes.FindByPredicate([One](const FClass& Its) { return Its.Class == One; }); };
	const FClass* Shows = Known(&Class);
	const FClass* Has = Property ? Known(Property->GetOwnerClass()) : nullptr;
	const FStep* Step = Has ? Has->Steps.FindByPredicate([Property](const FStep& One) { return One.Property == Property; }) : nullptr;
	if (Shows && Property && !Step)
	{
		Why = FString::Printf(TEXT("%s of %s isn't the match's"), *Field.ToString(), *From.GetName());
		return INDEX_NONE;
	}
	purr_unreal_rows Rows = {}, Values = {};
	if (!Shows || !Api->rows(Match, Shows->Type, &Rows)) Rows.count = 0;
	if (!Step || !Api->rows(Match, Has->Type, &Values) || uint64(Step->Field.offset) + Step->Field.size > Values.stride) Values.count = 0;
	FScriptArrayHelper Items(&Into, To);
	const int32 Count = int32(Rows.count);
	if (Items.Num() > Count) Items.RemoveValues(Count, Items.Num() - Count);
	else if (Items.Num() < Count) Items.AddValues(Count - Items.Num());
	uint32 At = 0;
	for (int32 k = 0; k < Count; k++)
	{
		void* Item = Items.GetRawPtr(k);
		const uint32 Row = RowAt(Rows, k);
		if (Of)
		{
			FTransform Is;
			Place(Row, Is);
			if (Of == TBaseStructure<FVector>::Get()) *static_cast<FVector*>(Item) = Is.GetLocation();
			else if (Of == TBaseStructure<FRotator>::Get()) *static_cast<FRotator*>(Item) = Is.Rotator();
			else *static_cast<FTransform*>(Item) = Is;
		}
		else if (const uint8* Value = Values.count ? ValueAt(Values, Row, At) : nullptr)
		{
			Copy(Property, Item, Value + Step->Field.offset, Step->Field.size, Step->Field.element_size, Step->Field.key_size);
		}
		else // It has no such component, or one this machine isn't shown
		{
			Property->CopyCompleteValue(Item, Property->ContainerPtrToValuePtr<void>(From.GetDefaultObject()));
		}
	}
	return Count;
}

bool FPurrMirror::Took(bool bTaken, FString& Why) const
{
	if (!bTaken)
	{
		Why = UTF8_TO_TCHAR(Api->refused(Match));
		Why.RemoveFromEnd(TEXT("."));
	}
	return bTaken;
}

bool FPurrMirror::Give(const purr_unreal_api& InApi, purr_unreal_match* InMatch, UObject& Of, const FProperty& Property, FGive To, FString& Why)
{
	const UPurrBodyComponent* Body = Cast<UPurrBodyComponent>(&Of);
	UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(&Of);
	const USceneComponent* Root = Wheel ? nullptr : Cast<USceneComponent>(&Of);
	const ASimulatedActor* Actor = Wheel ? Wheel->GetOwner() : Body ? Cast<ASimulatedActor>(Body->GetOwner()) : Root ? Cast<ASimulatedActor>(Root->GetOwner()) : Purr::ActorOf(&Of);
	if (!Actor || (Wheel && !Wheel->Birth) || (Root && Actor->GetRootComponent() != Root) || Find({ Actor->Birth, Actor->Lineage }) != Actor)
	{
		return false;
	}
	const FPurrEntity Entity = { Actor->Birth, Actor->Lineage };
	InApi.again(InMatch, SlotOf.FindChecked(Entity)); // The Actor has what was typed, whether the match takes it or not
	Api = &InApi;
	Match = InMatch;
	ON_SCOPE_EXIT
	{
		Api = nullptr;
		Match = nullptr;
	};
	if (Body || Wheel)
	{
		return Body ? GiveBody(*Body, Entity, Property, To, Why) : GiveWheel(*Wheel, Property, To, Why);
	}
	const FString Name = Property.GetName();
	purr_unreal_field Field;
	uint32 Type = PURR_UNREAL_NONE;
	TArray<uint8> Value;
	TArray<TArray<uint8>> Entries;
	bool bWritten = true;
	if (Root)
	{
		const char* Which = Name == TEXT("RelativeLocation") ? "localPosition" : Name == TEXT("RelativeRotation") ? "localRotation" : Name == TEXT("RelativeScale3D") ? "localScale" : nullptr;
		Type = Api->type(Match, "Transform");
		if (!Which || !Api->field(Match, Type, Which, &Field))
		{
			return false;
		}
		Value.SetNumZeroed(Field.size);
		if (Name == TEXT("RelativeRotation"))
		{
			// The match turns a Transform by a quaternion, as PlaceOfRow reads it, and an FRotator elsewhere by its three
			const FQuat4f Turn(static_cast<const FRotator*>(Property.ContainerPtrToValuePtr<void>(&Of))->Quaternion());
			bWritten = Field.size == sizeof Turn;
			FMemory::Memcpy(Value.GetData(), &Turn, bWritten ? sizeof Turn : 0);
		}
		else
		{
			bWritten = Write(&Property, Property.ContainerPtrToValuePtr<void>(&Of), Value.GetData(), Field.size, 0, Entries);
		}
	}
	else
	{
		const UClass* Owner = Property.GetOwnerClass();
		const FClass* Class = Classes.FindByPredicate([Owner](const FClass& One) { return One.Class == (Owner == AActor::StaticClass() ? ASimulatedActor::StaticClass() : Owner); });
		if (Class && Name == GET_MEMBER_NAME_CHECKED(AActor, Tags))
		{
			for (const FTag& Tag : Class->Tags)
			{
				const uint8 bHas = Actor->Tags.Contains(Tag.Name);
				if (!Took(To(Class->Type, Tag.Field.offset, Entity, MakeArrayView(&bHas, 1)), Why))
				{
					return false;
				}
			}
			if (Class->Tags.Num())
			{
				return true;
			}
		}
		const FStep* Step = Class ? Class->Steps.FindByPredicate([&Property](const FStep& One) { return One.Property == &Property; }) : nullptr;
		if (!Step)
		{
			return false; // This machine's own
		}
		Type = Class->Type;
		Field = Step->Field;
		Value.SetNumZeroed(Field.size);
		bWritten = Write(&Property, Property.ContainerPtrToValuePtr<void>(&Of), Value.GetData(), Field.size, Field.element_size, Entries, Field.key_size);
	}
	if (!bWritten)
	{
		Why = FString::Printf(TEXT("%s holds something the match doesn't have"), *Name);
		return false;
	}
	if (Entries.Num())
	{
		uint32 At = 0;
		const auto Add = [&Value](uint32 Number) { Value.Append(reinterpret_cast<const uint8*>(&Number), sizeof Number); };
		Add(uint32(Entries.Num()));
		for (const TArray<uint8>& One : Entries)
		{
			Add(At);
			Add(uint32(One.Num()));
			At += uint32(One.Num());
		}
		for (const TArray<uint8>& One : Entries)
		{
			Value.Append(One);
		}
	}
	return Took(To(Type, Field.offset, Entity, Value), Why);
}

// A function's parameters, each filled from where the event has it. None where the event hasn't them all
TSharedPtr<FStructOnScope> FPurrMirror::Hand(UFunction* Function, const TArray<FStep>& Takes, const purr_unreal_event& Event)
{
	TSharedPtr<FStructOnScope> Given = MakeShared<FStructOnScope>(Function);
	for (const FStep& Step : Takes)
	{
		if (Step.Field.offset + Step.Field.size > Event.size)
		{
			return nullptr;
		}
		Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(Given->GetStructMemory()), Event.value + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
	}
	return Given;
}

// The events of this frame, as calls of who hears them. One for an Actor whose level is still loading is the next frame's,
// too, until the Actor is there or the match has it no more
void FPurrMirror::Hear(purr_unreal_match* From, TArray<FCall>& Calls)
{
	const auto Later = [this, From](const FPurrEntity& Whom)
	{
		return !Find(Whom) && Api->later(From, Whom.Birth, Whom.Lineage);
	};
	purr_unreal_event Event;
	while (Api->event(From, &Event))
	{
		FPurrEntity To;
		To.Birth = Event.birth;
		To.Lineage = Event.lineage;
		const bool bAll = !To.Birth && !To.Lineage;
		if (bHides && Event.type == DestroyedEvent)
		{
			Destroyed.Add(To);
		}
		for (const FHeard& Heard : Handlers)
		{
			if (Heard.Event != Event.type || Heard.bVerified != bool(Event.verified) || (bAll ? Event.again != 0 : Later(To)))
			{
				continue;
			}
			TSharedPtr<FStructOnScope> Given;
			if (Heard.Takes.Num())
			{
				Given = Hand(Heard.Function, Heard.Takes, Event);
				if (!Given)
				{
					continue;
				}
			}
			else if (const FProperty* Takes = Heard.Function->PropertyLink; Takes && Takes->HasAnyPropertyFlags(CPF_Parm))
			{
				Given = MakeShared<FStructOnScope>(Heard.Function);
				Copy(Takes, Takes->ContainerPtrToValuePtr<void>(Given->GetStructMemory()), Event.value, Event.size, 0);
			}
			auto Call = [&](ASimulatedActor* Actor)
			{
				if (Actor && (IsPart(Heard.Class) || Actor->IsA(Heard.Class)) && (!Heard.bOwned || Actor->OwnerId != FPlayerID()))
				{
					Calls.Add({ Actor, Heard.Class, Heard.Function, Given }); // A new one's components may not be there yet
				}
			};
			if (!bAll)
			{
				Call(Find(To));
				continue;
			}
			for (const FSlot& Each : Slots)
			{
				Call(Each.Actor.Get());
			}
		}
		for (const FShown& Shown : ViewCalls) // A VIEW_CALL simulated code called: the method, handed what the call was
		{
			if (Shown.Event != Event.type || Shown.bVerified != bool(Event.verified) || Shown.Self.offset + Shown.Self.size > Event.size)
			{
				continue;
			}
			uint64 Key[2];
			if (!Take(Event.value + Shown.Self.offset, Shown.Self.size, Key) || (!Shown.bStatic && Later({ Key[0], Key[1] })))
			{
				continue;
			}
			TSharedPtr<FStructOnScope> Given = Shown.Takes.Num() ? Hand(Shown.Function, Shown.Takes, Event) : nullptr;
			if (Shown.Takes.Num() && !Given)
			{
				continue;
			}
			ASimulatedActor* On = Shown.bStatic ? nullptr : Find({ Key[0], Key[1] });
			if (Shown.bStatic || (On && (IsPart(Shown.Class) || On->IsA(Shown.Class))))
			{
				Calls.Add({ On, Shown.Class, Shown.Function, Given, Shown.bStatic }); // An Actor with none of the class here plays nothing
			}
		}
	}
}

// The match moves it, so Unreal's own physics doesn't
static void Still(const AActor* Actor)
{
	TInlineComponentArray<UPrimitiveComponent*> Components(Actor);
	for (UPrimitiveComponent* One : Components)
	{
		if (One->BodyInstance.bSimulatePhysics)
		{
			One->SetSimulatePhysics(false);
		}
	}
}

// The class an entity has that such an Actor shows it by: the last one, as its class_index is
int32 FPurrMirror::ShownBy(const ASimulatedActor* Actor) const
{
	return Classes.FindLastByPredicate([Actor](const FClass& Class) { return Actor->IsA(Class.Class); });
}

// Whether one of a class has nothing for Unreal to call each frame: no Tick in its C++, and no Event Tick in its Blueprint
bool FPurrMirror::IsIdle(const UClass* Class)
{
	if (const bool* Known = Idles.Find(Class))
	{
		return *Known;
	}
	const UClass* Native = Class;
	while (!Native->HasAnyClassFlags(CLASS_Native))
	{
		Native = Native->GetSuperClass();
	}
	const UFunction* Event = Class->FindFunctionByName(TEXT("ReceiveTick"));
	const bool bOwn = Native == ASimulatedActor::StaticClass() || Native == USimulatedComponent::StaticClass() || Idle.Contains(Purr::CodeName(*Native));
	return Idles.Add(Class, bOwn && (!Event || Event->GetOwnerClass()->HasAnyClassFlags(CLASS_Native)));
}

// An Actor and its simulated components tick, so that a Tick in C++ is called with nothing set for it. Those that have none
// are told not to: Unreal takes 0.4 us a frame for each
void FPurrMirror::Quiet(ASimulatedActor* Actor)
{
	Actor->bIdle = IsIdle(Actor->GetClass()) && !Actor->GetAutoDestroyWhenFinished(); // Which Unreal looks at as it ticks
	if (Actor->bIdle)
	{
		Actor->SetActorTickEnabled(false);
	}
	TInlineComponentArray<USimulatedComponent*> Parts(Actor);
	for (USimulatedComponent* Part : Parts)
	{
		Part->bIdle = IsIdle(Part->GetClass());
		if (Part->bIdle)
		{
			Part->SetComponentTickEnabled(false);
		}
	}
}

// An Actor in its place on the one the match has it attached to, or in the level: attached so in Unreal too, where it then
// moves as that one does. False where Unreal can't attach it, which it says why
bool FPurrMirror::PutOn(AActor* Actor, AActor* On, const FTransform& At) const
{
	USceneComponent* Root = Actor->GetRootComponent();
	USceneComponent* To = On ? On->GetRootComponent() : nullptr;
	const USceneComponent* Was = Root ? Root->GetAttachParent() : nullptr;
	if (!Root || (On && !To))
	{
		return false;
	}
	if (!Actor->IsA<ASimulatedActor>())
	{
		if (!To && !(Was && (Cast<ASimulatedActor>(Was->GetOwner()) || IsPlain(Was->GetOwner()))) && Actor->GetActorTransform().Equals(At, 0.01))
		{
			return true; // Where the level has it
		}
		TInlineComponentArray<USceneComponent*> Parts(Actor);
		for (USceneComponent* Part : Parts)
		{
			if (Part->Mobility != EComponentMobility::Movable)
			{
				Part->SetMobility(EComponentMobility::Movable); // Unreal moves no other as a game plays
			}
		}
	}
	if (To && (Was != To || !Root->GetAttachSocketName().IsNone()))
	{
		Root->SetAbsolute(false, false, false);
		if (!Root->AttachToComponent(To, FAttachmentTransformRules::KeepWorldTransform))
		{
			return false;
		}
	}
	if (To)
	{
		Actor->SetActorRelativeTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
		return true;
	}
	if (Was && (Cast<ASimulatedActor>(Was->GetOwner()) || IsPlain(Was->GetOwner()))) // On what isn't the match's, it was put by the level or by this machine's own code
	{
		Root->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	}
	Actor->SetActorTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

void FPurrMirror::Update(const purr_unreal_api& InApi, purr_unreal_match* InMatch, TFunctionRef<bool(uint32, FTransform&)> Place)
{
	UWorld* In = World.Get();
	purr_unreal_status Status;
	InApi.status(InMatch, &Status);
	if (!In || !Status.in_match)
	{
		return;
	}
	Api = &InApi;
	Match = InMatch;
	LetGo();
	if (const uint64 Now = Api->build(Match); Now != Build || bReplaced)
	{
		const bool bMade = bReplaced;
		bReplaced = bReplaced && Now == Build;
		Build = Now;
		Learn(InApi, InMatch);
		bReplaced = false;
		if (bMade) // Those Unreal made anew tick as they come
		{
			for (const FSlot& Each : Slots)
			{
				if (ASimulatedActor* Actor = Each.Actor.Get()) Quiet(Actor);
			}
		}
	}
	purr_unreal_changes Frame;
	Api->changes(InMatch, &Frame); // Nothing, where the match has no simulated class

	// The level's Actors of what goes: an entity that comes may be one's now, as in a save made before an update of the level
	TMap<TPair<int32, uint64>, uint32> Freed;
	for (uint32 i = 0; Frame.came_count && i < Frame.gone_count; i++)
	{
		const uint32 Slot = Frame.gone[i];
		if (Slots.IsValidIndex(int32(Slot)) && Slots[Slot].From != Spawned && Slots[Slot].Actor.IsValid())
		{
			Freed.Add({ Slots[Slot].From, Slots[Slot].Key }, Slot);
		}
	}
	TMap<uint32, uint64> InLevel; // What the level put there, by its row
	TMap<uint32, TPair<uint64, int32>> FromStream; // What a streamed level did: its key and the level's number
	purr_unreal_rows Section;
	if (Frame.came_count && (Level.Num() || Freed.Num()) && Api->rows(Match, Api->type(Match, "PurrLevelActor"), &Section) && Section.stride == sizeof(uint64))
	{
		for (uint32 k = 0; k < Section.count; k++)
		{
			uint64 Which;
			FMemory::Memcpy(&Which, Section.values + SIZE_T(k) * sizeof Which, sizeof Which);
			InLevel.Add(RowAt(Section, k), Which);
		}
	}
	purr_unreal_field StreamKey, StreamNumber;
	if (const uint32 StreamType = Frame.came_count ? Api->type(Match, "PurrStreamActor") : 0; StreamType && Api->rows(Match, StreamType, &Section) && Section.values
		&& Api->field(Match, StreamType, "Which", &StreamKey) && Api->field(Match, StreamType, "stream", &StreamNumber)
		&& StreamKey.size == sizeof(uint64) && StreamNumber.size == sizeof(int32)
		&& StreamKey.offset + sizeof(uint64) <= Section.stride && StreamNumber.offset + sizeof(int32) <= Section.stride)
	{
		for (uint32 k = 0; k < Section.count; k++)
		{
			const uint8* Value = Section.values + SIZE_T(k) * Section.stride;
			TPair<uint64, int32> Its;
			FMemory::Memcpy(&Its.Key, Value + StreamKey.offset, sizeof Its.Key);
			FMemory::Memcpy(&Its.Value, Value + StreamNumber.offset, sizeof Its.Value);
			FromStream.Add(RowAt(Section, k), Its);
		}
	}

	TArray<uint32> New, Moved;
	TArray<ASimulatedActor*> Back;
	for (uint32 i = 0; i < Frame.came_count; i++)
	{
		const uint32 Slot = Frame.came[i];
		const purr_unreal_shown& One = Frame.shown[Slot];
		if (!Classes.IsValidIndex(int32(One.class_index)))
		{
			continue; // A wheel, below
		}
		ASimulatedActor* Actor = nullptr;
		TWeakObjectPtr<ASimulatedActor> Own;
		const TPair<uint64, int32>* Streamed = FromStream.Find(One.row);
		TMap<uint64, TWeakObjectPtr<ASimulatedActor>>* StreamActors = Streamed ? Streams.Find(Streamed->Value) : nullptr;
		const uint64* Which = InLevel.Find(One.row);
		if (Streamed && Streamed->Value == Purr::Instances && (Level.Contains(Streamed->Key) || Freed.Contains({ int32(Placed), Streamed->Key })))
		{
			Which = &Streamed->Key; // Its Level Instance is there already, or a World Partition has what that holds as its own
		}
		else if (Streamed && (!StreamActors || (Streamed->Value == Purr::Instances && !StreamActors->Contains(Streamed->Key) && !Freed.Contains({ Streamed->Value, Streamed->Key }) && !Remade.Contains(FPurrEntity{ One.birth, One.lineage }))))
		{
			continue; // Its level is on its way, with the Actor that shows it
		}
		const auto Claim = [&](TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& From, int32 Of, uint64 Key)
		{
			const TWeakObjectPtr<ASimulatedActor>* Found = From.Find(Key);
			const uint32* Left = Found ? nullptr : Freed.Find({ Of, Key });
			if (Left)
			{
				Found = &Slots[*Left].Actor;
			}
			if (!Found || (Found->IsValid() && ShownBy(Found->Get()) != int32(One.class_index)))
			{
				return false; // The entity is of another class than the level's own Actor of it
			}
			Own = *Found;
			if (Left)
			{
				Slots[*Left] = {}; // It stays as what it showed goes
			}
			else
			{
				From.Remove(Key);
			}
			return true;
		};
		if ((Which && Claim(Level, Placed, *Which)) || (StreamActors && Claim(*StreamActors, Streamed->Value, Streamed->Key)))
		{
			Actor = Own.Get();
			if (Actor)
			{
				Still(Actor);
				Moved.Add(Slot);
				if (Actor->bResting)
				{
					Back.Add(Actor);
				}
				else
				{
					Quiet(Actor);
				}
			}
		}
		const bool bNew = !Actor;
		if (bNew)
		{
			FTransform At;
			Place(One.row, At);
			// Its place is whole: the scale of the class's own root is in it
			Actor = In->SpawnActorDeferred<ASimulatedActor>(Classes[One.class_index].Class, At, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn, ESpawnActorScaleMethod::OverrideRootScale);
			if (!Actor) continue;
			New.Add(Slot);
		}
		Actor->Birth = One.birth;
		Actor->Lineage = One.lineage;
		Actor->bMine = One.mine != 0;
		Actor->OwnerId.Number = One.owner;
		if (Slots.Num() <= int32(Slot)) Slots.SetNum(int32(Slot) + 1);
		Slots[Slot] = { Actor, bNew };
		if (!bNew)
		{
			Slots[Slot].From = Which ? int32(Placed) : Streamed->Value;
			Slots[Slot].Key = Which ? *Which : Streamed->Key;
		}
		SlotOf.Add(FPurrEntity{ One.birth, One.lineage }, Slot);
		Api->hold(InMatch, Slot);
	}
	Remade.Reset();
	// What's left of the level's the match no longer has, or doesn't show this machine
	TArray<TWeakObjectPtr<ASimulatedActor>> Gone = MoveTemp(Stale);
	Stale.Reset();
	const auto Leave = [this, &Gone](TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& Its)
	{
		for (const TPair<uint64, TWeakObjectPtr<ASimulatedActor>>& Left : Its)
		{
			if (!bHides)
			{
				Gone.Add(Left.Value);
			}
			else if (ASimulatedActor* Actor = Left.Value.Get())
			{
				Rest(Actor, true);
			}
		}
		if (!bHides)
		{
			Its.Reset();
		}
	};
	const bool bLeaves = bUnclaimed;
	if (bUnclaimed)
	{
		bUnclaimed = false;
		Leave(Level);
		for (TPair<int32, TMap<uint64, TWeakObjectPtr<ASimulatedActor>>>& Stream : Streams) // ...and of each streamed level shown
		{
			Leave(Stream.Value);
		}
	}

	// Each wheel that came, before what points at one. It's held once its Actor has its component. A new Actor's are put in
	// their places as it finishes spawning, when its Blueprint has made them
	struct FArrives
	{
		uint64 Which;
		FPurrEntity Entity;
		Purr::FWheelState Is;
	};
	TMap<uint32, TArray<FArrives>> Arrives; // By their Actor's slot
	TArray<UPurrWheelComponent*> Rolls;
	Coming.Reset();
	uint32 NextMark = 0, NextWheel = 0;
	const auto Fit = [&](uint32 Slot, bool bHeld)
	{
		const purr_unreal_shown& One = Frame.shown[Slot];
		purr_unreal_entity Entity = {}, Parent = {};
		const bool bUnder = Api->entity(Match, One.row, &Entity) && Entity.parent != PURR_UNREAL_NONE && Api->entity(Match, Entity.parent, &Parent);
		const uint32* Of = bUnder ? SlotOf.Find(FPurrEntity{ Parent.birth, Parent.lineage }) : nullptr;
		const FSlot Its = Of ? Slots[*Of] : FSlot();
		if (bHeld)
		{
			if (Wheels[Slot].Car == Its.Actor)
			{
				return;
			}
			Wheels[Slot].Car = Its.Actor;
			Wheels[Slot].Wheel = nullptr;
		}
		purr_unreal_rows Marks;
		const uint8* Mark = Its.Actor.IsValid() && Api->rows(Match, MarkType, &Marks) ? ValueAt(Marks, One.row, NextMark) : nullptr;
		const uint8* Value = Mark && Api->rows(Match, WheelType, &Section) ? ValueAt(Section, One.row, NextWheel) : nullptr;
		if (!Value)
		{
			return; // Its Actor is on its way, with its level, or isn't shown to this machine
		}
		const FPurrEntity Key{ One.birth, One.lineage };
		FTrackedWheel Is;
		Is.Car = Its.Actor;
		FMemory::Memcpy(&Is.Which, Mark + WhichAt, sizeof Is.Which);
		UPurrWheelComponent* Wheel = WheelNamed(Is.Car.Get(), Is.Which);
		Is.Wheel = Wheel;
		if (Its.bNew)
		{
			FArrives& Arrive = Arrives.FindOrAdd(*Of).Add_GetRef({ Is.Which, Key, {} });
			ReadWheel(Arrive.Is, Mark, MarkSteps);
			ReadWheel(Arrive.Is, Value, WheelSteps);
		}
		if (bHeld)
		{
			Wheels[Slot] = Is;
			Api->again(InMatch, Slot); // A new Actor's may be made by then
		}
		else if (Its.bNew || !Wheel)
		{
			Coming.Add(Key, Is);
		}
		if (Its.bNew || !Wheel)
		{
			return;
		}
		Wheel->Birth = Key.Birth;
		Wheel->Lineage = Key.Lineage;
		if (bHeld)
		{
			ReadWheel(Wheel->Shown, Mark, MarkSteps);
			ReadWheel(Wheel->Shown, Value, WheelSteps);
			Rolls.Add(Wheel);
			return;
		}
		if (Slots.Num() <= int32(Slot)) Slots.SetNum(int32(Slot) + 1);
		if (Wheels.Num() <= int32(Slot)) Wheels.SetNum(int32(Slot) + 1);
		Wheels[Slot] = Is;
		SlotOf.Add(Key, Slot);
		Api->hold(InMatch, Slot);
	};
	uint32 NextSwitch = 0, NextPlace = 0, NextModifier = 0, NextCut = 0;
	const auto Follow = [&](uint32 Slot) // The same, of a component that is moved, or turned off and on, or cuts the NavMesh
	{
		const purr_unreal_shown& One = Frame.shown[Slot];
		purr_unreal_entity Entity = {}, Parent = {};
		const bool bUnder = Api->entity(Match, One.row, &Entity) && Entity.parent != PURR_UNREAL_NONE && Api->entity(Match, Entity.parent, &Parent);
		const uint32* Of = bUnder ? SlotOf.Find(FPurrEntity{ Parent.birth, Parent.lineage }) : nullptr;
		const FSlot Its = Of ? Slots[*Of] : FSlot();
		const bool bHeld = Switches.IsValidIndex(int32(Slot)) && Switches[Slot].Which;
		if (bHeld && Switches[Slot].Car == Its.Actor)
		{
			return;
		}
		purr_unreal_rows Rows;
		const uint8* Place = Its.Actor.IsValid() && PlaceType != PURR_UNREAL_NONE && Api->rows(Match, PlaceType, &Rows) ? ValueAt(Rows, One.row, NextPlace) : nullptr;
		const uint8* Value = Its.Actor.IsValid() && SwitchType != PURR_UNREAL_NONE && Api->rows(Match, SwitchType, &Rows) ? ValueAt(Rows, One.row, NextSwitch) : nullptr;
		const uint8* Modifier = Its.Actor.IsValid() && ModifierType != PURR_UNREAL_NONE && Api->rows(Match, ModifierType, &Rows) ? ValueAt(Rows, One.row, NextModifier) : nullptr;
		const uint8* Cuts = Its.Actor.IsValid() && CutType != PURR_UNREAL_NONE && Api->rows(Match, CutType, &Rows) ? ValueAt(Rows, One.row, NextCut) : nullptr;
		if (!Value && !Place && !Modifier)
		{
			if (bHeld) Switches[Slot].Car = nullptr;
			return; // Its Actor is on its way, with its level, or isn't shown to this machine
		}
		FTrackedSwitch Is;
		Is.Car = Its.Actor;
		FMemory::Memcpy(&Is.Which, Place ? Place + PlaceWhich.offset : Value ? Value + SwitchWhich.offset : Modifier + ModifierWhich.offset, sizeof Is.Which);
		if (!Is.Which)
		{
			return; // A socket another is on, which nothing shows
		}
		if (Place) ReadPlace(Is, Place);
		if (Value) ReadSwitch(Is, Value);
		if (Modifier) ReadModifier(Is, Modifier);
		if (Cuts) ReadCut(Is, Cuts);
		if (!bHeld)
		{
			if (Slots.Num() <= int32(Slot)) Slots.SetNum(int32(Slot) + 1);
			if (Switches.Num() <= int32(Slot)) Switches.SetNum(int32(Slot) + 1);
			SlotOf.Add(FPurrEntity{ One.birth, One.lineage }, Slot);
			Api->hold(InMatch, Slot);
		}
		Switches[Slot] = Is;
		if (Its.bNew || !Is.Show())
		{
			Api->again(InMatch, Slot); // Once its Blueprint has made it
		}
	};
	for (uint32 i = 0; i < Frame.came_count; i++)
	{
		const uint32 Class = Frame.shown[Frame.came[i]].class_index;
		if (PlainType != PURR_UNREAL_NONE && Class == PlainClass)
		{
			if (PlainCame(Frame.came[i], Frame.shown[Frame.came[i]]))
			{
				Moved.Add(Frame.came[i]);
			}
		}
		else if (((SwitchType != PURR_UNREAL_NONE || PlaceType != PURR_UNREAL_NONE) && Class == SwitchClass) || (ModifierType != PURR_UNREAL_NONE && Class == ModifierClass))
		{
			Follow(Frame.came[i]);
		}
		else if (!Classes.IsValidIndex(int32(Class)))
		{
			Fit(Frame.came[i], false);
		}
	}
	// ...and one whose Actor this machine is no longer shown, or is again: another Actor, where the match spawned it
	for (uint32 i = 0; i < (Frame.came_count || Frame.gone_count ? Frame.moved_count : 0); i++)
	{
		if (Wheels.IsValidIndex(int32(Frame.moved[i])) && Wheels[Frame.moved[i]].Which)
		{
			Fit(Frame.moved[i], true);
		}
		else if (Switches.IsValidIndex(int32(Frame.moved[i])) && Switches[Frame.moved[i]].Which)
		{
			Follow(Frame.moved[i]);
		}
	}
	TArray<TWeakObjectPtr<AActor>> PlainGone;
	if (bLeaves)
	{
		PlainsLeft(PlainGone);
	}
	const auto Roll = [&](uint32 Type, const TArray<FWheelStep>& Steps)
	{
		purr_unreal_values Rows = {};
		if (Wheels.Num() && MarkType != PURR_UNREAL_NONE) Api->values(InMatch, Type, &Rows);
		for (uint32 k = 0; k < Rows.count; k++)
		{
			const uint32 Slot = Rows.slots[k];
			FTrackedWheel& Its = Wheels[Slot];
			UPurrWheelComponent* Wheel = Its.Wheel.Get();
			if (!Wheel)
			{
				Wheel = WheelNamed(Its.Car.Get(), Its.Which);
				if (!Wheel)
				{
					if (Its.Car.IsValid()) Api->again(InMatch, Slot); // It may be made later
					continue;
				}
				Its.Wheel = Wheel;
				Wheel->Birth = Frame.shown[Slot].birth;
				Wheel->Lineage = Frame.shown[Slot].lineage;
			}
			ReadWheel(Wheel->Shown, Rows.values[k], Steps);
			Rolls.Add(Wheel);
		}
	};
	Roll(MarkType, MarkSteps);
	Roll(WheelType, WheelSteps);
	TSet<uint32> Shown; // Once each, whichever of them changed
	for (const uint32 Type : { PlaceType, SwitchType, ModifierType, CutType })
	{
		purr_unreal_values Rows = {};
		if (Switches.Num() && Type != PURR_UNREAL_NONE) Api->values(InMatch, Type, &Rows);
		for (uint32 k = 0; k < Rows.count; k++)
		{
			FTrackedSwitch& Its = Switches[Rows.slots[k]];
			Type == PlaceType ? ReadPlace(Its, Rows.values[k]) : Type == SwitchType ? ReadSwitch(Its, Rows.values[k]) : Type == CutType ? ReadCut(Its, Rows.values[k]) : ReadModifier(Its, Rows.values[k]);
			Shown.Add(Rows.slots[k]);
		}
	}
	for (const uint32 Slot : Shown)
	{
		if (!Switches[Slot].Show())
		{
			Api->again(InMatch, Slot);
		}
	}

	struct FEarly
	{
		UClass* Class;
		TArray<const FProperty*> Which;
		TSharedPtr<FStructOnScope> Values;
	};
	TMap<uint32, TArray<FEarly>> Early; // By slot, as are these
	TMap<uint32, TArray<FLate>> Points;
	TMap<uint32, TArray<UClass*>> Lacks; // The components this machine isn't shown, of a new Actor's
	for (uint32 i = 0; i < Frame.gone_count; i++)
	{
		const uint32 Slot = Frame.gone[i];
		Slots[Slot].bGoes = true;
		if (Wheels.IsValidIndex(int32(Slot))) Wheels[Slot] = {};
		if (Switches.IsValidIndex(int32(Slot))) Switches[Slot] = {};
	}
	for (int32 c = 0; c < Classes.Num() + Locals.Num(); c++)
	{
		const FClass& Class = c < Classes.Num() ? Classes[c] : Locals[c - Classes.Num()];
		purr_unreal_values Rows = {};
		if (!Class.Steps.IsEmpty() || !Class.Tags.IsEmpty() || Class.bHides) Api->values(InMatch, Class.Type, &Rows);
		for (uint32 k = 0; k < Rows.count; k++)
		{
			const uint32 Slot = Rows.slots[k];
			ASimulatedActor* Actor = Slots[Slot].Actor.Get();
			if (AActor* Plain = Actor || Class.Class != ASimulatedActor::StaticClass() ? nullptr : PlainAt(Slot))
			{
				ShowTags(Class, *Plain, Rows.values[k], Rows.stride);
			}
			if (!Actor) continue;
			UObject* Is = AsOne(Actor, Class.Class);
			if (USimulatedComponent* Part = Class.bHides ? Cast<USimulatedComponent>(Is) : nullptr)
			{
				Part->bUnseen = false;
			}
			void* Of = Is;
			if (!Of && Slots[Slot].bNew)
			{
				// Its Blueprint gives it that component as it finishes spawning
				TSharedPtr<FStructOnScope> Values = MakeShared<FStructOnScope>(Class.Class);
				TArray<const FProperty*> Which;
				for (const FStep& Step : Class.Steps)
				{
					Which.Add(Step.Property);
				}
				Of = Values->GetStructMemory();
				Early.FindOrAdd(Slot).Add({ Class.Class, MoveTemp(Which), Values });
			}
			if (!Of)
			{
				Api->again(InMatch, Slot); // The component may be given to it later
				continue;
			}
			Late = Slots[Slot].bNew && (Arrives.Num() || Class.bPlays) ? &Points.FindOrAdd(Slot) : nullptr;
			for (const FStep& Step : Class.Steps)
			{
				if (Step.Field.offset + Step.Field.size <= Rows.stride)
				{
					Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(Of), Rows.values[k] + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
				}
			}
			if (Class.Tags.Num())
			{
				ShowTags(Class, *Actor, Rows.values[k], 0);
			}
		}
		const uint32* Lost = nullptr;
		const uint32 LostCount = Class.bHides ? Api->lost(InMatch, Class.Type, &Lost) : 0;
		for (uint32 k = 0; k < LostCount; k++)
		{
			const FSlot& Its = Slots[Lost[k]];
			if (USimulatedComponent* Part = Cast<USimulatedComponent>(AsOne(Its.Actor.Get(), Class.Class)))
			{
				Unshow(Class, Part);
			}
			if (Its.bNew) // Its Blueprint may give it one yet
			{
				Lacks.FindOrAdd(Lost[k]).Add(Class.Class);
			}
		}
	}
	for (uint32 i = 0; i < Frame.gone_count; i++)
	{
		Slots[Frame.gone[i]].bGoes = false;
	}
	for (uint32 i = 0; i < Frame.owned_count; i++)
	{
		if (ASimulatedActor* Actor = Slots[Frame.owned[i]].Actor.Get())
		{
			Actor->bMine = Frame.shown[Frame.owned[i]].mine != 0;
			Actor->OwnerId.Number = Frame.shown[Frame.owned[i]].owner;
		}
	}
	const auto StandsFor = [this](const FPurrEntity& Entity) -> AActor*
	{
		const uint32* Slot = SlotOf.Find(Entity);
		return Slot ? StoodAt(*Slot) : nullptr;
	};
	Links.Show(InApi, InMatch, StandsFor, [this](int32 Number) { const TStrongObjectPtr<UClass>* Is = Areas.Find(Number); return Is ? Is->Get() : nullptr; });
	TArray<FPurrAnimators::FShows> Plays;
	Animators.Read(InApi, InMatch, [&](uint32 Row) -> ASimulatedActor*
	{
		purr_unreal_entity Its;
		return Api->entity(InMatch, Row, &Its) ? Find({ Its.birth, Its.lineage }) : nullptr;
	}, Plays);
	struct FOn // What an Actor is on, by its slot, and its place there. None: it's in the level
	{
		uint32 Slot = PURR_UNREAL_NONE;
		FTransform At;
	};
	const auto OnWhat = [&](uint32 Row, FOn& On)
	{
		purr_unreal_place Own;
		purr_unreal_entity Above;
		if (!Api->place(Match, Row, &Own))
		{
			return false;
		}
		if (Own.parent != PURR_UNREAL_NONE)
		{
			const uint32* Slot = Api->entity(Match, Own.parent, &Above) ? SlotOf.Find(FPurrEntity{ Above.birth, Above.lineage }) : nullptr;
			if (!Slot || !StoodAt(*Slot))
			{
				return Place(Row, On.At); // This machine shows no Actor of that one
			}
			On.Slot = *Slot;
		}
		On.At = FTransform(FQuat(Own.rotation[0], Own.rotation[1], Own.rotation[2], Own.rotation[3]),
			FVector(Own.position[0], Own.position[1], Own.position[2]), FVector(Own.scale[0], Own.scale[1], Own.scale[2]));
		return true;
	};
	TMap<uint32, FOn> Ons; // Of those that come now, or that go on one that does
	Moved.Append(Frame.moved, int32(Frame.moved_count));
	for (const uint32 Slot : Moved)
	{
		AActor* Actor = StoodAt(Slot);
		const uint32 Row = Frame.shown[Slot].row;
		FOn On;
		if (!Actor || !OnWhat(Row, On))
		{
			continue;
		}
		const bool bOn = On.Slot != PURR_UNREAL_NONE;
		const bool bComes = bOn && Slots[On.Slot].bNew;
		if (bComes)
		{
			Ons.Add(Slot, On);
		}
		if ((bComes || !PutOn(Actor, bOn ? StoodAt(On.Slot) : nullptr, On.At)) && bOn && Place(Row, On.At))
		{
			PutOn(Actor, nullptr, On.At);
		}
	}
	for (const uint32 Slot : New)
	{
		if (FOn On; OnWhat(Frame.shown[Slot].row, On) && On.Slot != PURR_UNREAL_NONE)
		{
			Ons.Add(Slot, On);
		}
	}
	for (UPurrWheelComponent* Wheel : Rolls)
	{
		Wheel->Show();
	}
	for (ASimulatedActor* Actor : Back) // In its place, with the match's values
	{
		Rest(Actor, false);
		Quiet(Actor);
	}
	Destroyed.Reset();
	TArray<TWeakObjectPtr<ASimulatedActor>> Resting;
	TArray<FCall> Calls;
	TArray<FLate> Given; // Of what those are handed
	Late = &Given;
	Hear(InMatch, Calls); // By those that go too: what destroyed them may be what they hear
	Late = nullptr;
	for (uint32 i = 0; i < Frame.gone_count; i++)
	{
		const uint32 Slot = Frame.gone[i];
		const FPurrEntity Entity{ Frame.shown[Slot].birth, Frame.shown[Slot].lineage };
		if (Plains.IsValidIndex(int32(Slot)) && Plains[Slot].Entity == Entity)
		{
			AActor* Plain = Plains[Slot].Actor.Get();
			Plains[Slot] = {};
			if (IsPlain(Plain))
			{
				// Another entity is it now
			}
			else if (Plain && bHides && !Destroyed.Contains(Entity))
			{
				HidePlain(Plain, true); // It waits for this machine to be shown it again
			}
			else
			{
				PlainGone.Add(Plain);
			}
		}
		const FSlot Its = Slots[Slot]; // None, for a wheel
		TMap<uint64, TWeakObjectPtr<ASimulatedActor>>* Of = !bHides || Destroyed.Contains(Entity) ? nullptr : Its.From == Placed ? &Level : Streams.Find(Its.From);
		if (Of) // The level's, which nothing makes again as it was: it waits there for this machine to be shown it
		{
			Of->Add(Its.Key, Its.Actor);
		}
		(Of ? Resting : Gone).Add(Its.Actor);
		Slots[Slot] = {};
		if (const uint32* Now = SlotOf.Find(Entity); Now && *Now == Slot)
		{
			SlotOf.Remove(Entity); // Else it's of another class now, and another Actor shows it
		}
	}
	Api = nullptr;
	Match = nullptr;

	// From here the game's own code runs, which reads every Actor as the match has it and may stop the match
	const auto Finish = [&](uint32 Slot)
	{
		ASimulatedActor* Actor = Slots[Slot].Actor.Get();
		Slots[Slot].bNew = false;
		if (!Actor)
		{
			return; // Another's beginning destroyed it
		}
		const FOn* On = Ons.Find(Slot);
		const TWeakObjectPtr<AActor> To = On ? StoodAt(On->Slot) : nullptr;
		TArray<FEarly> Values;
		TArray<FArrives> Its;
		TArray<FLate> Pointed;
		TArray<UClass*> Lacked;
		Early.RemoveAndCopyValue(Slot, Values);
		Arrives.RemoveAndCopyValue(Slot, Its);
		Points.RemoveAndCopyValue(Slot, Pointed);
		Lacks.RemoveAndCopyValue(Slot, Lacked);
		if (Values.Num() || Its.Num() || Pointed.Num() || Lacked.Num() || To.IsValid())
		{
			Actor->Arrive = [this, Actor, To, At = On ? On->At : FTransform::Identity, Values = MoveTemp(Values), Its = MoveTemp(Its), Pointed = MoveTemp(Pointed), Lacked = MoveTemp(Lacked)]
			{
				if (To.IsValid())
				{
					PutOn(Actor, To.Get(), At);
				}
				for (const FArrives& One : Its)
				{
					if (UPurrWheelComponent* Wheel = WheelNamed(Actor, One.Which))
					{
						Wheel->Birth = One.Entity.Birth;
						Wheel->Lineage = One.Entity.Lineage;
						Wheel->Shown = One.Is;
						Wheel->Show();
					}
				}
				Point(Pointed);
				for (UClass* One : Lacked)
				{
					if (USimulatedComponent* Part = Cast<USimulatedComponent>(AsOne(Actor, One)))
					{
						Part->bUnseen = true;
					}
				}
				for (const FEarly& One : Values)
				{
					UObject* Part = AsOne(Actor, One.Class);
					for (const FProperty* Each : Part ? One.Which : TArray<const FProperty*>())
					{
						Each->CopyCompleteValue_InContainer(Part, One.Values->GetStructMemory());
					}
				}
			};
		}
		Actor->FinishSpawning(Actor->GetActorTransform(), true, nullptr, ESpawnActorScaleMethod::OverrideRootScale);
		Still(Actor);
		Quiet(Actor);
	};
	for (const uint32 First : New)
	{
		TArray<uint32, TInlineAllocator<4>> Chain; // What it's on begins before it, so that it's there as it begins
		for (uint32 Slot = First; Slot != PURR_UNREAL_NONE && Slots[Slot].bNew; Slot = Ons.Contains(Slot) ? Ons[Slot].Slot : PURR_UNREAL_NONE)
		{
			Chain.Add(Slot);
		}
		while (Chain.Num())
		{
			Finish(Chain.Pop());
		}
	}
	for (const uint32 Slot : Moved)
	{
		const FOn* On = Ons.Find(Slot);
		AActor* Actor = On ? StoodAt(Slot) : nullptr;
		if (AActor* To = Actor ? StoodAt(On->Slot) : nullptr)
		{
			PutOn(Actor, To, On->At);
		}
	}
	Point(Given);
	FPurrAnimators::Show(Plays);
	for (const FCall& Call : Calls)
	{
		if (UObject* By = Call.bStatic ? Call.Class->GetDefaultObject() : AsOne(Call.Actor.Get(), Call.Class))
		{
			UFunction* Its = By->FindFunction(Call.Function->GetFName()); // A Blueprint's own, where it overrides C++'s or another's
			By->ProcessEvent(Its ? Its : Call.Function, Call.Given ? Call.Given->GetStructMemory() : nullptr);
		}
	}
	for (const TWeakObjectPtr<ASimulatedActor>& Left : Resting)
	{
		if (ASimulatedActor* Actor = Left.Get())
		{
			Actor->Birth = Actor->Lineage = 0;
			Actor->OwnerId = FPlayerID();
			Actor->bMine = false;
			Rest(Actor, true);
		}
	}
	for (const TWeakObjectPtr<AActor>& Left : PlainGone)
	{
		if (AActor* Actor = Left.Get())
		{
			Actor->Destroy();
		}
	}
	for (const TWeakObjectPtr<ASimulatedActor>& Left : Gone)
	{
		if (ASimulatedActor* Actor = Left.Get())
		{
			Actor->Destroy();
		}
	}
}
