#include "PurrMirror.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PurrModule.h"
#include "PurrNames.h"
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
				if (Purr::WheelKey(*One) == Which)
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
		for (TActorIterator<ASimulatedActor> Actor(InWorld); Actor; ++Actor)
		{
			Level.Add(Purr::LevelActorKey(**Actor), *Actor);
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
	bool bTakes = true;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		void* At = It->ContainerPtrToValuePtr<void>(Given.GetStructMemory());
		Stack.StepCompiledIn<FProperty>(At);
		if (!bSender)
		{
			bTakes &= Purr::PackValue(Arguments.AddDefaulted_GetRef(), **It, At);
		}
		bSender = false;
	}
	P_FINISH;
	const ASimulatedActor* Actor = Purr::ActorOf(Context);
	if (!Actor)
	{
		return; // Said as it began to play
	}
	if (bTakes)
	{
		Purr::SendNamed(*Actor, Name, Arguments);
	}
	else
	{
		UE_LOG(LogPurr, Error, TEXT("Can't send %s to %s: a command can't take a TArray<FString> or a struct from a Blueprint yet. Give it one FString, or the struct's fields one by one."), *Name, *Actor->GetActorNameOrLabel());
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
	TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& Its = Streams.FindOrAdd(Stream);
	for (AActor* Actor : Shown.Actors)
	{
		if (ASimulatedActor* One = Cast<ASimulatedActor>(Actor))
		{
			Its.Add(Purr::LevelActorKey(*One), One);
		}
	}
}

// Unreal makes each Actor of a class it compiled again, and destroys the old one
void FPurrMirror::Replaced(const TMap<UObject*, UObject*>& By)
{
	bReplaced = true;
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
	for (auto& Pair : Actors)
	{
		Change(Pair.Value.Actor);
		if (ASimulatedActor* Is = Pair.Value.Actor.Get())
		{
			Is->Birth = Pair.Key.Birth; // No UPROPERTY, so Unreal copied none to the new one
			Is->Lineage = Pair.Key.Lineage;
		}
	}
	Wheels.Reset(); // Found again by their names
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

void FPurrMirror::Learn(const purr_unreal_api& InApi, const purr_unreal_match* InMatch)
{
	Classes.Reset();
	Structs.Reset();
	Owned.Reset();
	Handlers.Reset();
	ViewCalls.Reset();
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *(Folder / TEXT("game.fields")));
	TMap<FString, FString> Paths;
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.ParseIntoArray(Words, TEXT("\t")) != 3)
		{
			continue;
		}
		if (Words[0] == TEXT("prefab"))
		{
			Paths.Add(Words[1], Words[2]);
		}
		else if (Words[0] == TEXT("own")) // FMatchMesh is Geometry.Mesh there, and its Vertices vertices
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
			const uint32 Type = InApi.type(InMatch, TCHAR_TO_UTF8(*Purr::CodeName(**It)));
			if (Type != PURR_UNREAL_NONE)
			{
				Classes.Add({ *It, Type, StepsOf(*It, Type) });
			}
		}
	}
	LearnWheels();
	LearnCommands(Lines);
	LearnHides(Lines);
	Classes.StableSort([](const FClass& A, const FClass& B) { return DepthOf(A.Class) < DepthOf(B.Class); });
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
			TArray<FStep> Takes;
			if (bSame && Words[3].StartsWith(TEXT("Changed<")))
			{
				for (TFieldIterator<FProperty> It(Function); bSame && It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
				{
					FStep Step = { *It, {} };
					bSame = Takes.Num() < 2 && InApi.field(InMatch, Event, Takes.Num() ? "value" : "old", &Step.Field);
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

void FPurrMirror::ReadWheel(Purr::FWheelState& To, const uint8* From, const TArray<FWheelStep>& Steps)
{
	for (const FWheelStep& Step : Steps)
	{
		FMemory::Memcpy(reinterpret_cast<uint8*>(&To) + Step.To, From + Step.From, Step.Size);
	}
}

// The Actor a value names. One that goes this frame is still among them, for what hears it go
ASimulatedActor* FPurrMirror::PointsAt(const FPurrEntity& Entity) const
{
	const FTrackedActor* Is = Actors.Find(Entity);
	return Is && (Is->bSeen || !Live || (*Live)(Entity)) ? Is->Actor.Get() : nullptr;
}

// Once their Actors have them
void FPurrMirror::Point(const TArray<FLate>& At)
{
	for (const FLate& One : At)
	{
		UPurrWheelComponent* Wheel = WheelNamed(One.Car.Get(), One.Which);
		if (Wheel && Wheel->IsA(One.Property->PropertyClass))
		{
			One.Property->SetObjectPropertyValue(One.To, Wheel);
		}
	}
}

TArray<FPurrMirror::FStep> FPurrMirror::StepsOf(const UStruct* Type, uint32 Id) const
{
	TArray<FStep> Steps;
	const UScriptStruct* Struct = Cast<UScriptStruct>(Type);
	const FString In = Struct && Owned.Contains(Struct->GetStructCPPName()) ? Struct->GetStructCPPName() + TEXT(".") : FString();
	for (TFieldIterator<FProperty> It(Type, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		FStep Step = { *It, {} };
		const FString* Own = In.IsEmpty() ? nullptr : Owned.Find(In + It->GetName());
		const FString Name = Own ? *Own : Purr::CodeName(**It);
		// A name that is a word of Purr's has an underscore there (compiler/unreal/lower.c, `safe`)
		if (Api->field(Match, Id, TCHAR_TO_UTF8(*Name), &Step.Field) || Api->field(Match, Id, TCHAR_TO_UTF8(*(Name + TEXT("_"))), &Step.Field))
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
	const FString Name = Struct->GetStructCPPName(), *Own = Owned.Find(Name);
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
		for (uint32 i = 0; i < Count && (!bSame || Pairs.Value); i++)
		{
			int32 At = int32(i);
			if (!bSame)
			{
				Read(Pairs.Key, Key.GetObjAddress(), Keys + SIZE_T(i) * KeySize, KeySize);
				if (Actor && !Actor->GetObjectPropertyValue(Key.GetObjAddress()))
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
		if (Take(From, Size, Number))
		{
			Class->SetObjectPropertyValue(To, Prefabs.IsValidIndex(Number - 1) ? Prefabs[Number - 1].Get() : nullptr);
		}
	}
	else if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
	{
		FPurrEntity Entity;
		uint64 Key[2];
		if (Take(From, Size, Key))
		{
			Entity.Birth = Key[0];
			Entity.Lineage = Key[1];
			if (!Object->PropertyClass->IsChildOf(UPurrWheelComponent::StaticClass()))
			{
				Object->SetObjectPropertyValue(To, AsOne(PointsAt(Entity), Object->PropertyClass));
				return;
			}
			const FTrackedWheel* Is = Wheels.Find(Entity);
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
		else if (Name == NAME_Rotator)
		{
			if (Take(From, Size, Vector)) *static_cast<FRotator*>(To) = FRotator(Vector.X, Vector.Y, Vector.Z);
		}
		else if (Struct->Struct == FPlayerID::StaticStruct())
		{
			if (Take(From, Size, Number)) static_cast<FPlayerID*>(To)->Number = Number;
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
		uint8 Byte;
		int32 Int;
		int64 Long;
		if (Take(From, Size, Byte)) Numeric->SetIntPropertyValue(To, int64(Byte));
		else if (Take(From, Size, Int)) Numeric->SetIntPropertyValue(To, int64(Int));
		else if (Take(From, Size, Long)) Numeric->SetIntPropertyValue(To, Long);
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
	if (const FStrProperty* Text = CastField<FStrProperty>(Property))
	{
		const FTCHARToUTF8 Bytes(*Text->GetPropertyValue(From));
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
		const int32 Index = Prefabs.IndexOfByPredicate([Is](const TStrongObjectPtr<UClass>& One) { return One.Get() == Is; });
		return (!Is || Index != INDEX_NONE) && Fill(To, Size, Is ? Index + 1 : 0);
	}
	if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
	{
		const UObject* Is = Object->GetObjectPropertyValue(From);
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
		if (Name == NAME_Rotator)
		{
			const FRotator& Turn = *static_cast<const FRotator*>(From);
			return Fill(To, Size, FVector3f(Turn.Pitch, Turn.Yaw, Turn.Roll));
		}
		if (Struct->Struct == FPlayerID::StaticStruct()) return Fill(To, Size, static_cast<const FPlayerID*>(From)->Number);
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
	const int64 Value = Numeric->GetSignedIntPropertyValue(From);
	return Fill(To, Size, uint8(Value)) || Fill(To, Size, int32(Value)) || Fill(To, Size, Value);
}

bool FPurrMirror::Give(const purr_unreal_api& InApi, const purr_unreal_match* InMatch, const UObject& Of, const FProperty& Property, TFunctionRef<bool(uint32, uint32, const FPurrEntity&, TConstArrayView<uint8>)> To, FString& Why)
{
	const USceneComponent* Root = Cast<USceneComponent>(&Of);
	const ASimulatedActor* Actor = Root ? Cast<ASimulatedActor>(Root->GetOwner()) : Purr::ActorOf(&Of);
	if (!Actor || (Root && Actor->GetRootComponent() != Root) || Find({ Actor->Birth, Actor->Lineage }) != Actor)
	{
		return false;
	}
	const FPurrEntity Entity = { Actor->Birth, Actor->Lineage };
	Api = &InApi;
	Match = InMatch;
	ON_SCOPE_EXIT
	{
		Api = nullptr;
		Match = nullptr;
	};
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
		const FClass* Class = Classes.FindByPredicate([&Property](const FClass& One) { return One.Class == Property.GetOwnerClass(); });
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
	if (!To(Type, Field.offset, Entity, Value))
	{
		Why = TEXT("only the machine that runs the match's server can change it, and not while a recording shows");
		return false;
	}
	return true;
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

// The events of this frame, as calls of who hears them
void FPurrMirror::Hear(purr_unreal_match* From, TArray<FCall>& Calls)
{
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
			if (Heard.Event != Event.type || Heard.bVerified != bool(Event.verified))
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
				void* At = Takes->ContainerPtrToValuePtr<void>(Given->GetStructMemory());
				const FStructProperty* Struct = CastField<FStructProperty>(Takes);
				purr_unreal_field Player;
				if (Struct && Struct->Struct == FPlayerID::StaticStruct())
				{
					if (Api->field(Match, Event.type, "player", &Player) && Player.offset + Player.size <= Event.size)
					{
						Copy(Takes, At, Event.value + Player.offset, Player.size, 0);
					}
				}
				else
				{
					Copy(Takes, At, Event.value, Event.size, 0);
				}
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
			for (const auto& Each : Actors)
			{
				Call(Each.Value.Actor.Get());
			}
		}
		for (const FShown& Shown : ViewCalls) // A VIEW_CALL simulated code called: the method, handed what the call was
		{
			if (Shown.Event != Event.type || Shown.bVerified != bool(Event.verified) || Shown.Self.offset + Shown.Self.size > Event.size)
			{
				continue;
			}
			TSharedPtr<FStructOnScope> Given = Shown.Takes.Num() ? Hand(Shown.Function, Shown.Takes, Event) : nullptr;
			uint64 Key[2];
			if ((Shown.Takes.Num() && !Given) || !Take(Event.value + Shown.Self.offset, Shown.Self.size, Key))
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

void FPurrMirror::Update(const purr_unreal_api& InApi, purr_unreal_match* InMatch, TFunctionRef<bool(const FPurrEntity&)> IsLive,
	TFunctionRef<bool(uint32, FTransform&)> Place)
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
	if (const uint64 Now = Api->build(Match); Now != Build || bReplaced)
	{
		bReplaced = bReplaced && Now == Build;
		Build = Now;
		Learn(InApi, InMatch);
		bReplaced = false;
	}

	// Only Actor classes contribute rows. The last class to name a row derives from the others.
	struct FActorRow
	{
		uint32 Row;
		int32 ClassIndex;
		ASimulatedActor* Actor = nullptr;
		bool bMine = false;
		bool bNew = false;
	};
	TArray<FActorRow> Active;
	bool bOrdered = true;
	for (int32 i = 0; i < Classes.Num(); i++)
	{
		if (IsPart(Classes[i].Class))
		{
			continue;
		}
		purr_unreal_rows Section;
		if (!Api->rows(Match, Classes[i].Type, &Section) || !Section.count) continue;
		const int32 Count = int32(Api->entity_count(Match));
		if (SlotOf.Num() < Count)
		{
			const int32 First = SlotOf.Num();
			SlotOf.SetNumUninitialized(Count);
			for (int32 Row = First; Row < Count; ++Row) SlotOf[Row] = INDEX_NONE;
		}
		Active.Reserve(FMath::Max(Active.Num(), int32(Section.count)));
		for (uint32 k = 0; k < Section.count; k++)
		{
			const uint32 Row = RowAt(Section, k);
			int32& Slot = SlotOf[Row];
			if (Slot == INDEX_NONE)
			{
				if (Active.Num() && Row < Active.Last().Row) bOrdered = false;
				Slot = Active.Add(FActorRow{ Row, i });
			}
			else Active[Slot].ClassIndex = i;
		}
	}
	// Preserve spawn and placement order even when disjoint classes are interleaved.
	if (!bOrdered) Active.Sort([](const FActorRow& A, const FActorRow& B) { return A.Row < B.Row; });

	purr_unreal_rows Section;
	TMap<uint32, uint64> InLevel; // What the level put there, by its row
	TMap<uint32, TPair<uint64, int32>> FromStream; // What a streamed level did: its key and the level's number (notes/unreal/scene-loads.md)
	auto ReadPlaced = [&, bRead = false]() mutable // In a frame with an Actor this one doesn't know
	{
		if (bRead)
		{
			return;
		}
		bRead = true;
		if (Level.Num() && Api->rows(Match, Api->type(Match, "PurrLevelActor"), &Section) && Section.stride == sizeof(uint64))
		{
			for (uint32 k = 0; k < Section.count; k++)
			{
				uint64 Which;
				FMemory::Memcpy(&Which, Section.values + SIZE_T(k) * sizeof Which, sizeof Which);
				InLevel.Add(RowAt(Section, k), Which);
			}
		}
		purr_unreal_field StreamKey, StreamNumber;
		if (const uint32 StreamType = Api->type(Match, "PurrStreamActor"); StreamType && Api->rows(Match, StreamType, &Section) && Section.values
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
	};

	TArray<ASimulatedActor*> New, Back;
	TArray<FPurrEntity> Fresh;
	for (int32 i = 0; i < Active.Num(); ++i)
	{
		FActorRow& Entry = Active[i];
		const uint32 Row = Entry.Row;
		SlotOf[Row] = i;
		purr_unreal_entity Entity;
		if (!Api->entity(Match, Row, &Entity) || Entity.local) continue;
		const FPurrEntity Key{ Entity.birth, Entity.lineage };
		Entry.bMine = Entity.mine != 0;
		if (FTrackedActor* Known = Actors.Find(Key))
		{
			Known->bSeen = true;
			Entry.Actor = Known->Actor.Get();
			continue;
		}
		ReadPlaced();
		ASimulatedActor* Actor = nullptr;
		TWeakObjectPtr<ASimulatedActor> Own;
		const TPair<uint64, int32>* Streamed = FromStream.Find(Row);
		TMap<uint64, TWeakObjectPtr<ASimulatedActor>>* StreamActors = Streamed ? Streams.Find(Streamed->Value) : nullptr;
		if (Streamed && !StreamActors)
		{
			continue; // Its level is on its way, with the Actor that shows it
		}
		const uint64* Which = InLevel.Find(Row);
		if ((Which && Level.RemoveAndCopyValue(*Which, Own))
			|| (StreamActors && StreamActors->RemoveAndCopyValue(Streamed->Key, Own)))
		{
			Actor = Own.Get();
			if (Actor)
			{
				Still(Actor);
				if (Actor->bResting)
				{
					Back.Add(Actor);
				}
			}
		}
		if (!Actor)
		{
			FTransform At;
			Place(Row, At);
			// Its place is whole: the scale of the class's own root is in it
			Actor = In->SpawnActorDeferred<ASimulatedActor>(Classes[Entry.ClassIndex].Class, At, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn, ESpawnActorScaleMethod::OverrideRootScale);
			if (!Actor) continue;
			Entry.bNew = true;
			New.Add(Actor);
		}
		Entry.Actor = Actor;
		Actor->Birth = Key.Birth;
		Actor->Lineage = Key.Lineage;
		FTrackedActor& Added = Actors.Add(Key);
		Added.Actor = Actor;
		Added.bSeen = true;
		if (!Entry.bNew)
		{
			Added.From = Which ? int32(Placed) : Streamed->Value;
			Added.Key = Which ? *Which : Streamed->Key;
		}
		Fresh.Add(Key);
	}
	auto ActorAt = [&](uint32 Row) -> ASimulatedActor*
	{
		const int32 Slot = SlotOf[Row];
		return Slot == INDEX_NONE ? nullptr : Active[Slot].Actor;
	};
	// The match no longer has what's left of the level's
	TArray<TWeakObjectPtr<ASimulatedActor>> Gone;
	auto Leave = [&](TMap<uint64, TWeakObjectPtr<ASimulatedActor>>& Its)
	{
		for (const TPair<uint64, TWeakObjectPtr<ASimulatedActor>>& Left : Its)
		{
			if (!bHides)
			{
				Gone.Add(Left.Value);
			}
			else if (ASimulatedActor* Actor = Left.Value.Get()) // Or it may not be shown to this machine
			{
				Rest(Actor, true);
			}
		}
		if (!bHides)
		{
			Its.Reset();
		}
	};
	Leave(Level);
	for (TPair<int32, TMap<uint64, TWeakObjectPtr<ASimulatedActor>>>& Stream : Streams) // ...and of each streamed level shown
	{
		Leave(Stream.Value);
	}

	// Each wheel's component, before what points at one. A new Actor's are put in their places as it finishes spawning, when
	// its Blueprint has made them
	struct FRolls
	{
		UPurrWheelComponent* Wheel;
		Purr::FWheelState Is;
	};
	struct FArrives
	{
		uint64 Which;
		FPurrEntity Entity;
		Purr::FWheelState Is;
	};
	TArray<FRolls> Rolls;
	TMap<ASimulatedActor*, TArray<FArrives>> Arrives;
	purr_unreal_rows Marks;
	if (!Active.IsEmpty() && MarkType != PURR_UNREAL_NONE && Api->rows(Match, MarkType, &Marks) && Marks.values && Api->rows(Match, WheelType, &Section) && Section.values)
	{
		uint32 Next = 0;
		Rolls.Reserve(int32(Marks.count));
		for (uint32 k = 0; k < Marks.count; k++)
		{
			const uint32 Row = RowAt(Marks, k);
			purr_unreal_entity Entity;
			ASimulatedActor* Car = Api->entity(Match, Row, &Entity) && !Entity.local && Entity.parent != PURR_UNREAL_NONE ? ActorAt(Entity.parent) : nullptr;
			const uint8* Mark = Marks.values + SIZE_T(k) * Marks.stride;
			const uint8* Value = Car ? ValueAt(Section, Row, Next) : nullptr;
			if (!Value)
			{
				continue; // Its Actor is on its way, with its level
			}
			Purr::FWheelState Is;
			ReadWheel(Is, Mark, MarkSteps);
			ReadWheel(Is, Value, WheelSteps);
			const FPurrEntity Key{ Entity.birth, Entity.lineage };
			FTrackedWheel& Known = Wheels.FindOrAdd(Key);
			Known.bSeen = true;
			UPurrWheelComponent* Wheel = Known.Wheel.Get();
			if (!Wheel)
			{
				Known.Car = Car;
				FMemory::Memcpy(&Known.Which, Mark + WhichAt, sizeof Known.Which);
				Wheel = WheelNamed(Car, Known.Which);
				if (Wheel)
				{
					Known.Wheel = Wheel;
					Wheel->Birth = Key.Birth;
					Wheel->Lineage = Key.Lineage;
				}
			}
			if (Active[SlotOf[Entity.parent]].bNew)
			{
				Arrives.FindOrAdd(Car).Add({ Known.Which, Key, Is });
			}
			else if (Wheel)
			{
				Rolls.Add({ Wheel, Is });
			}
		}
	}
	for (auto It = Wheels.CreateIterator(); It; ++It)
	{
		if (!It->Value.bSeen)
		{
			It.RemoveCurrent();
		}
		else It->Value.bSeen = false;
	}

	struct FEarly
	{
		UClass* Class;
		TArray<const FProperty*> Which;
		TSharedPtr<FStructOnScope> Values;
	};
	TMap<ASimulatedActor*, TArray<FEarly>> Early;
	TMap<ASimulatedActor*, TArray<FLate>> Points;
	Live = &IsLive;
	for (const FClass& Class : Classes)
	{
		if (Active.IsEmpty() || Class.Steps.IsEmpty() || !Api->rows(Match, Class.Type, &Section) || !Section.values)
		{
			continue;
		}
		for (uint32 k = 0; k < Section.count; k++)
		{
			const uint32 Row = RowAt(Section, k);
			ASimulatedActor* Actor = ActorAt(Row);
			if (!Actor) continue;
			const uint8* Value = Section.values + SIZE_T(k) * Section.stride;
			void* Of = AsOne(Actor, Class.Class);
			if (!Of && Active[SlotOf[Row]].bNew)
			{
				// Its Blueprint gives it that component as it finishes spawning
				TSharedPtr<FStructOnScope> Values = MakeShared<FStructOnScope>(Class.Class);
				TArray<const FProperty*> Which;
				for (const FStep& Step : Class.Steps)
				{
					Which.Add(Step.Property);
				}
				Of = Values->GetStructMemory();
				Early.FindOrAdd(Actor).Add({ Class.Class, MoveTemp(Which), Values });
			}
			Late = Active[SlotOf[Row]].bNew && Arrives.Num() ? &Points.FindOrAdd(Actor) : nullptr;
			for (const FStep& Step : Class.Steps)
			{
				if (Of && Step.Field.offset + Step.Field.size <= Section.stride)
				{
					Copy(Step.Property, Step.Property->ContainerPtrToValuePtr<void>(Of), Value + Step.Field.offset, Step.Field.size, Step.Field.element_size, Step.Field.key_size);
				}
			}
		}
	}
	Live = nullptr;
	for (const FActorRow& Entry : Active)
	{
		if (ASimulatedActor* Actor = Entry.Actor)
		{
			Actor->bMine = Entry.bMine;
			Actor->OwnerId = FPlayerID();
			FTransform At;
			if (!Entry.bNew && Place(Entry.Row, At))
			{
				Actor->SetActorTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
	}
	for (const FRolls& One : Rolls)
	{
		One.Wheel->Show(One.Is);
	}
	purr_unreal_field Player;
	const uint32 Owner = Api->type(Match, "Owner");
	if (!Active.IsEmpty() && Owner != PURR_UNREAL_NONE && Api->field(Match, Owner, "player", &Player) && Api->rows(Match, Owner, &Section))
	{
		for (uint32 k = 0; k < Section.count; k++)
		{
			if (ASimulatedActor* Actor = ActorAt(RowAt(Section, k)))
			{
				Take(Section.values + SIZE_T(k) * Section.stride + Player.offset, Player.size, Actor->OwnerId.Number);
			}
		}
	}
	for (const FActorRow& Entry : Active) SlotOf[Entry.Row] = INDEX_NONE;
	for (ASimulatedActor* Actor : Back) // In its place, with the match's values
	{
		Rest(Actor, false);
	}
	if (bHides)
	{
		LookForHidden(Fresh);
	}
	TArray<TArray<UClass*>> Lacks;
	for (const ASimulatedActor* Actor : New)
	{
		Lacks.Add(LackedBy({ Actor->Birth, Actor->Lineage }));
	}
	Destroyed.Reset();
	TArray<TWeakObjectPtr<ASimulatedActor>> Resting;
	TArray<FCall> Calls;
	TArray<FLate> Given; // Of what those are handed
	Late = &Given;
	Hear(InMatch, Calls); // By those that go too: what destroyed them may be what they hear
	Late = nullptr;
	for (auto It = Actors.CreateIterator(); It; ++It)
	{
		// Losing a class alone did not destroy the entity. Check identity only for missing Actors.
		if (!It->Value.bSeen && !IsLive(It->Key))
		{
			const FTrackedActor& Its = It->Value;
			TMap<uint64, TWeakObjectPtr<ASimulatedActor>>* Of = !bHides || Destroyed.Contains(It->Key) ? nullptr : Its.From == Placed ? &Level : Streams.Find(Its.From);
			if (Of) // The level's, which nothing makes again as it was: it waits there for this machine to be shown it
			{
				Of->Add(Its.Key, Its.Actor);
			}
			(Of ? Resting : Gone).Add(Its.Actor);
			It.RemoveCurrent();
		}
		else It->Value.bSeen = false;
	}
	Api = nullptr;
	Match = nullptr;

	// From here the game's own code runs, which reads every Actor as the match has it and may stop the match
	for (int32 i = 0; i < New.Num(); i++)
	{
		ASimulatedActor* Actor = New[i];
		TArray<FEarly> Values;
		TArray<FArrives> Its;
		TArray<FLate> Pointed;
		Early.RemoveAndCopyValue(Actor, Values);
		Arrives.RemoveAndCopyValue(Actor, Its);
		Points.RemoveAndCopyValue(Actor, Pointed);
		if (Values.Num() || Its.Num() || Pointed.Num() || Lacks[i].Num())
		{
			Actor->Arrive = [Actor, Values = MoveTemp(Values), Its = MoveTemp(Its), Pointed = MoveTemp(Pointed), Lacked = MoveTemp(Lacks[i])]
			{
				for (const FArrives& One : Its)
				{
					if (UPurrWheelComponent* Wheel = WheelNamed(Actor, One.Which))
					{
						Wheel->Birth = One.Entity.Birth;
						Wheel->Lineage = One.Entity.Lineage;
						Wheel->Show(One.Is);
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
	}
	Point(Given);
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
	for (const TWeakObjectPtr<ASimulatedActor>& Left : Gone)
	{
		if (ASimulatedActor* Actor = Left.Get())
		{
			Actor->Destroy();
		}
	}
}
