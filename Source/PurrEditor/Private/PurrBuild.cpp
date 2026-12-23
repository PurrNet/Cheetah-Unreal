#include "PurrBuild.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PurrAnimBake.h"
#include "PurrActionLimits.h"
#include "PurrAnimator.h"
#include "PurrBodies.h"
#include "PurrJoints.h"
#include "PurrBuildRun.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrShared.h"
#include "PurrToolchain.h"
#include "PurrWheel.h"
#include "Simulated.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UnrealEngine.h"

#define LOCTEXT_NAMESPACE "Purr"

namespace
{
	// What a level alone may need the match to have, each asked of purr by a flag of its own: two by the component the match
	// has for it, and two by their lines in game.fields
	const TCHAR* const Animator = TEXT("UPurrAnimatorComponent");
	const TCHAR* const LifeSpan = TEXT("UnrealLifeSpan");
	const TCHAR* const Physics = TEXT("physics");
	const TCHAR* const Attached = TEXT("attaches");

	// A type's UPROPERTYs the match holds, by the names Purr has for them
	using FHeld = TMap<FString, TMap<FString, FString>>;

	// Whether a UPROPERTY's type has a pointer to a wheel in it
	bool HoldsWheels(const FProperty* Type)
	{
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Type)) return Object->PropertyClass->IsChildOf(UPurrWheelComponent::StaticClass());
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Type)) return HoldsWheels(Array->Inner);
		if (const FSetProperty* Set = CastField<FSetProperty>(Type)) return HoldsWheels(Set->ElementProp);
		if (const FMapProperty* Map = CastField<FMapProperty>(Type)) return HoldsWheels(Map->KeyProp) || HoldsWheels(Map->ValueProp);
		if (const FStructProperty* Struct = CastField<FStructProperty>(Type))
		{
			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (HoldsWheels(*It))
				{
					return true;
				}
			}
		}
		return false;
	}

	struct FLevelWriter
	{
		const FHeld& Held;
		const TMap<const AActor*, FString>& Names; // The level's simulated Actors
		FPurrBodies& Bodies;
		FPurrAnimBake* Animators = nullptr;        // Where the match has any
		FPurrActionLimits* Actions = nullptr;
		TSet<const AActor*> Written;
		TSet<const AActor*> Pointed;               // ...and then pointed at
		TArray<const AActor*> Ahead;               // Asked for before it was written
		TArray<const UClass*> Classes;             // Those whose prefabs are asked for
		bool bPhysics = false;
		bool bScales = false;                      // ...and code spawns a class at a scale it gives (UnrealMadeAt)
		int32 Stream = 0;                          // The streamed level being written, by its number: 0 for none
		struct FShaped
		{
			TArray<FString> Parts;                 // Its body and its shapes, and its animator
			TArray<FPurrBodies::FWheel> Wheels;
		};
		TMap<const AActor*, FShaped> Shaped;       // An Actor waits for those it points at, and is asked for its own once
		const AActor* Writing = nullptr;           // The one being written, and its wheels
		TArray<FPurrBodies::FWheel> Wheels;
		bool bWheel = false, bActor = false;       // Whether the UPROPERTY being written names one, and an Actor
		TArray<FString> Cars;                      // What the level's Actors with wheels are, a prefab each: PurrWheels0
		TSet<FString> Ships;                       // The plugin's own components they have, UPurrCharacterMovement
		TSet<FString> Lives;                       // Classes whose code sets how long one lasts

		FShaped Shape(const AActor* Actor)
		{
			FShaped Out;
			if (Animators)
			{
				const FString Its = Animators->Of(Actor); // First, as its shapes may be on its bones
				if (!Its.IsEmpty())
				{
					Out.Parts.Add(Its);
				}
			}
			else if (Actor->FindComponentByClass<UPurrAnimatorComponent>())
			{
				Ships.Add(Animator);
			}
			if (bPhysics)
			{
				Out.Parts.Append(Bodies.Of(Actor, Out.Wheels));
			}
			return Out;
		}

		// What the match calls a type of Unreal's: a package's own name for one of ours, FMatchMesh as Geometry.Mesh
		FString TypeNamed(const FString& Name) const
		{
			const TMap<FString, FString>* Own = Held.Find(TEXT("own"));
			const FString* Is = Own ? Own->Find(Name) : nullptr;
			return Is ? *Is : Name;
		}

		FString Number(double Value, bool bDouble) const
		{
			return !FMath::IsFinite(Value) ? FString(TEXT("0")) : bDouble ? FString::Printf(TEXT("%.17g"), Value) : FString::Printf(TEXT("%.9g"), Value);
		}

		FString Vector(const FVector& V) const
		{
			return FString::Printf(TEXT("float3(%s, %s, %s)"), *Number(V.X, false), *Number(V.Y, false), *Number(V.Z, false));
		}

		FString Turn(const FQuat& Q) const
		{
			return FString::Printf(TEXT("quaternion(%s, %s, %s, %s)"), *Number(Q.X, false), *Number(Q.Y, false), *Number(Q.Z, false), *Number(Q.W, false));
		}

		FString Text(const FString& Said) const
		{
			FString Out = TEXT("\"");
			for (const TCHAR Letter : Said)
			{
				switch (Letter)
				{
				case '"': Out += TEXT("\\\""); break;
				case '\\': Out += TEXT("\\\\"); break;
				case '\n': Out += TEXT("\\n"); break;
				case '\r': Out += TEXT("\\r"); break;
				case '\t': Out += TEXT("\\t"); break;
				default: Out += Letter;
				}
			}
			return Out + TEXT("\"");
		}

		// ` { Speed = 600, Hp = 3 }` of a class's or a struct's own UPROPERTYs. Made: where those that hold wheels are read
		// instead, an Actor of the class. Wheeled: where those that name one go, which only the prefab that has it can say
		FString Fields(const UStruct* Type, const FString& Name, const void* In, const void* Made = nullptr, FString* Wheeled = nullptr)
		{
			const TMap<FString, FString>* Its = Held.Find(Name);
			FString Out;
			for (TFieldIterator<FProperty> It(Type, EFieldIteratorFlags::ExcludeSuper); Its && It; ++It)
			{
				if (Wheeled)
				{
					bWheel = bActor = false;
				}
				const FString* As = Its->Find(Purr::CodeName(**It));
				const FString Has = As ? Value(*It, It->ContainerPtrToValuePtr<void>(Made && HoldsWheels(*It) ? Made : In)) : FString();
				if (Has.IsEmpty())
				{
					continue;
				}
				if (Wheeled && bWheel && bActor)
				{
					UE_LOG(LogPurr, Error, TEXT("%s's %s holds both a wheel of its own and another Actor of the level, and the match can't start with the two in one yet. Give each a UPROPERTY of its own, or leave it empty in the level and set it in an ON(Spawned) method."),
						*Writing->GetActorNameOrLabel(), *It->GetName());
					continue;
				}
				FString& To = Wheeled && bWheel ? *Wheeled : Out;
				To += FString::Printf(TEXT("%s%s = %s"), To.IsEmpty() ? TEXT("") : TEXT(", "), **As, *Has);
			}
			return Out.IsEmpty() ? Out : TEXT(" { ") + Out + TEXT(" }");
		}

		// `UHealth { Hp = 3 }` into Out. What names a wheel goes to Own instead, where that's given, and then one of nothing
		// else isn't in Out: bare, it would be its defaults over what the prefab has
		void Component(const UClass* Class, const void* In, const void* Made, TArray<FString>& Out, TArray<FString>* Own)
		{
			const FString Name = Purr::CodeName(*Class);
			if (Class->GetOutermost() == USimulatedComponent::StaticClass()->GetOutermost())
			{
				Ships.Add(Name);
			}
			FString Wheeled;
			const FString Has = Fields(Class, Name, In, Made, Own ? &Wheeled : nullptr);
			if (Wheeled.IsEmpty() || !Has.IsEmpty())
			{
				Out.Add(Name + Has);
			}
			if (!Wheeled.IsEmpty())
			{
				Own->Add(Name + TEXT(" { ") + Wheeled + TEXT(" }"));
			}
		}

		// Empty where what the class declares is right
		FString Value(const FProperty* Property, const void* At)
		{
			if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
			{
				return Bool->GetPropertyValue(At) ? TEXT("true") : TEXT("false");
			}
			if (const FStrProperty* String = CastField<FStrProperty>(Property))
			{
				return Text(String->GetPropertyValue(At));
			}
			if (const FClassProperty* Class = CastField<FClassProperty>(Property))
			{
				return Prefab(Cast<UClass>(Class->GetObjectPropertyValue(At)));
			}
			if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
			{
				const UObject* Is = Object->GetObjectPropertyValue(At);
				if (const UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(Is))
				{
					return WheelName(Wheel, Property);
				}
				const AActor* Other = Purr::ActorOf(Is);
				const FString* Name = Other ? Names.Find(Other) : nullptr;
				bActor |= Name != nullptr;
				if (Name && !Written.Contains(Other))
				{
					Ahead.AddUnique(Other);
					return FString();
				}
				if (Name)
				{
					Pointed.Add(Other);
				}
				return Name ? *Name : FString();
			}
			if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper Items(Array, At);
				FString Out = TEXT("[");
				for (int32 i = 0; i < Items.Num(); i++)
				{
					const FString Item = Value(Array->Inner, Items.GetRawPtr(i));
					Out += (i ? TEXT(", ") : TEXT("")) + (Item.IsEmpty() ? FString(TEXT("default")) : Item);
				}
				return Out + TEXT("]");
			}
			if (const FMapProperty* Map = CastField<FMapProperty>(Property))
			{
				FScriptMapHelper Pairs(Map, At);
				TArray<FString> Out;
				for (int32 i = 0; i < Pairs.GetMaxIndex(); i++)
				{
					const FString Key = Pairs.IsValidIndex(i) ? Value(Map->KeyProp, Pairs.GetKeyPtr(i)) : FString();
					if (!Key.IsEmpty()) // Else a pointer to what the match has none of
					{
						const FString Item = Value(Map->ValueProp, Pairs.GetValuePtr(i));
						Out.Add(Key + TEXT(": ") + (Item.IsEmpty() ? FString(TEXT("default")) : Item));
					}
				}
				return TEXT("[") + FString::Join(Out, TEXT(", ")) + TEXT("]");
			}
			if (const FSetProperty* Set = CastField<FSetProperty>(Property))
			{
				FScriptSetHelper Items(Set, At);
				TArray<FString> Out;
				for (int32 i = 0; i < Items.GetMaxIndex(); i++)
				{
					const FString Item = Items.IsValidIndex(i) ? Value(Set->ElementProp, Items.GetElementPtr(i)) : FString();
					if (!Item.IsEmpty())
					{
						Out.Add(Item);
					}
				}
				return TEXT("[") + FString::Join(Out, TEXT(", ")) + TEXT("]");
			}
			if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
			{
				const FName Name = Struct->Struct->GetFName();
				if (Name == NAME_Vector) return Vector(*static_cast<const FVector*>(At));
				if (Name == NAME_Quat) return Turn(*static_cast<const FQuat*>(At));
				if (Name == NAME_Rotator)
				{
					const FRotator& Angles = *static_cast<const FRotator*>(At);
					return Vector(FVector(Angles.Pitch, Angles.Yaw, Angles.Roll));
				}
				if (Name == NAME_Vector2D)
				{
					const FVector2D& Pair = *static_cast<const FVector2D*>(At);
					return FString::Printf(TEXT("float2(%s, %s)"), *Number(Pair.X, false), *Number(Pair.Y, false));
				}
				if (Name == NAME_Vector4)
				{
					const FVector4& Four = *static_cast<const FVector4*>(At);
					return FString::Printf(TEXT("float4(%s, %s, %s, %s)"), *Number(Four.X, false), *Number(Four.Y, false), *Number(Four.Z, false), *Number(Four.W, false));
				}
				if (Name == NAME_IntPoint)
				{
					const FIntPoint& Pair = *static_cast<const FIntPoint*>(At);
					return FString::Printf(TEXT("int2(%d, %d)"), Pair.X, Pair.Y);
				}
				if (Name == NAME_IntVector)
				{
					const FIntVector& Three = *static_cast<const FIntVector*>(At);
					return FString::Printf(TEXT("int3(%d, %d, %d)"), Three.X, Three.Y, Three.Z);
				}
				const FString Type = Struct->Struct->GetStructCPPName();
				const FString Its = Fields(Struct->Struct, Type, At);
				return Its.IsEmpty() ? Its : TypeNamed(Type) + Its;
			}
			const FEnumProperty* Enum = CastField<FEnumProperty>(Property);
			const FNumericProperty* Numeric = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Property);
			if (!Numeric)
			{
				return FString();
			}
			if (const UEnum* Type = Enum ? Enum->GetEnum() : Numeric->GetIntPropertyEnum())
			{
				const int64 Is = Numeric->GetSignedIntPropertyValue(At);
				FString Named = Type->CppType; // EEasingFunc::Type of a namespace is EEasingFunc in the match, as C++ says its values
				if (Type->GetCppForm() == UEnum::ECppForm::Namespaced)
				{
					Named.Split(TEXT("::"), &Named, nullptr, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				}
				return Type->IsValidEnumValue(Is) ? TypeNamed(Named) + TEXT(".") + Type->GetNameStringByValue(Is) : FString();
			}
			return Numeric->IsFloatingPoint() ? Number(Numeric->GetFloatingPointPropertyValue(At), Numeric->IsA<FDoubleProperty>())
				: FString::Printf(TEXT("%lld"), Numeric->GetSignedIntPropertyValue(At));
		}

		// Empty where the match has no such wheel, which was said
		FString WheelName(const UPurrWheelComponent* Wheel, const FProperty* In)
		{
			const FPurrBodies::FWheel* Its = Wheels.FindByPredicate([Wheel](const FPurrBodies::FWheel& One) { return One.Is == Wheel; });
			if (Its)
			{
				bWheel = true;
				return Its->Name;
			}
			const AActor* Car = Wheel->GetOwner();
			if (Writing && Car && Car != Writing)
			{
				UE_LOG(LogPurr, Error, TEXT("%s's %s holds %s, a wheel of %s, and the match can't start with another Actor's wheel yet. Leave it empty in the level, and set it in an ON(Spawned) method from that Actor."),
					*Writing->GetActorNameOrLabel(), *In->GetName(), *Wheel->GetName(), *Car->GetActorNameOrLabel());
			}
			return FString();
		}

		// The name a class's prefab has in the Purr, which is what compiler/unreal/lower.c calls it (prefab_of)
		FString Prefab(const UClass* Class)
		{
			if (!Class || !Class->IsChildOf(ASimulatedActor::StaticClass()))
			{
				return FString();
			}
			Classes.AddUnique(Class);
			return TEXT("Class_") + Purr::CodeName(*Class);
		}

		// `prefab Class_ABullet { ASimulatedActor; ABullet { Speed = 2000 }; ... }`: as its constructor, and a Blueprint its
		// Details, leave one
		FString Declare(const UClass* Class)
		{
			const AActor* As = Class->GetDefaultObject<AActor>();
			Writing = Bodies.Make(Class);
			const FShaped Its = Writing ? Shape(Writing) : FShaped();
			Wheels = Its.Wheels;
			const AActor* Made = Wheels.Num() ? Writing : nullptr; // A pointer to one of its wheels is to one of an Actor's
			FString Out = TEXT("prefab ") + Prefab(Class) + TEXT(" { ");
			TArray<FString> Has;
			for (const UClass* One : ChainOf(Class))
			{
				Component(One, As, Made, Has, nullptr);
			}
			TArray<const USimulatedComponent*> Simulated;
			AActor::ForEachComponentOfActorClassDefault<USimulatedComponent>(const_cast<UClass*>(Class), [&Simulated](const USimulatedComponent* Part) { Simulated.Add(Part); return true; });
			Parts(Simulated, Class->GetName(), Made, Has, nullptr);
			Has.Append(Its.Parts);
			Lasts(Class, Has);
			for (const FString& One : Has)
			{
				Out += One + TEXT("; ");
			}
			const USceneComponent* Root = As->GetRootComponent();
			const FString Scale = Vector(Root ? Root->GetRelativeScale3D() : FVector::OneVector);
			if (bScales && !Its.Parts.IsEmpty())
			{
				Out += FString::Printf(TEXT("UnrealMadeAt { scale = %s }; "), *Scale); // Its shapes were sized by its root's scale
			}
			Out += FString::Printf(TEXT("Transform { localScale = %s }; "), *Scale);
			for (const FPurrBodies::FWheel& Wheel : Wheels)
			{
				Out += Wheel.Text + TEXT(" ");
			}
			return Out + TEXT("}\n");
		}

		// `USimulatedComponent`, `UHealth { Hp = 3 }` of an Actor's simulated components
		void Parts(const TArray<const USimulatedComponent*>& Its, const FString& Whose, const AActor* Made, TArray<FString>& Out, TArray<FString>* Own)
		{
			TMap<const UClass*, const USimulatedComponent*> By;
			for (const USimulatedComponent* Part : Its)
			{
				const TArray<const UClass*> Chain = ChainOf(Part->GetClass());
				if (const USimulatedComponent* const* First = Chain.Num() > 1 ? By.Find(Chain[1]) : nullptr)
				{
					UE_LOG(LogPurr, Error, TEXT("%s has two %s components, %s and %s, and an Actor of the match has one of a class. Remove one, or keep them in an array in one component."),
						*Whose, *Chain[1]->GetName(), *(*First)->GetName(), *Part->GetName());
					continue;
				}
				for (const UClass* Class : Chain)
				{
					if (!By.Contains(Class))
					{
						By.Add(Class, Part);
						Component(Class, Part, Made ? Made->FindComponentByClass(Part->GetClass()) : nullptr, Out, Own);
					}
				}
			}
		}

		// `UnrealLifeSpan { seconds = 3 }`: its class's Initial Life Span, where it has one or simulated code sets how long one lasts
		void Lasts(const UClass* Class, TArray<FString>& Out)
		{
			const float Seconds = Class->GetDefaultObject<AActor>()->InitialLifeSpan;
			bool bAny = Seconds > 0;
			for (const UClass* One : ChainOf(Class))
			{
				bAny |= Lives.Contains(Purr::CodeName(*One));
			}
			if (bAny)
			{
				Ships.Add(LifeSpan);
				Out.Add(FString::Printf(TEXT("UnrealLifeSpan { seconds = %s }"), *FString::SanitizeFloat(FMath::Max(Seconds, 0.0f))));
			}
		}

		static TArray<const UClass*> ChainOf(const UClass* Of)
		{
			TArray<const UClass*> Chain;
			for (const UClass* Class = Of; Class != AActor::StaticClass() && Class != UActorComponent::StaticClass(); Class = Class->GetSuperClass())
			{
				Chain.Insert(Class, 0);
			}
			return Chain;
		}

		FString Spawn(const ASimulatedActor* Actor)
		{
			FShaped* Known = Shaped.Find(Actor);
			if (!Known)
			{
				Known = &Shaped.Add(Actor, Shape(Actor));
			}
			Writing = Actor;
			Wheels = Known->Wheels;
			TArray<FString> Has, Own;
			TArray<FString>* Apart = Wheels.Num() ? &Own : nullptr;
			for (const UClass* Class : ChainOf(Actor->GetClass()))
			{
				Component(Class, Actor, nullptr, Has, Apart);
			}
			TArray<const USimulatedComponent*> Its;
			Actor->ForEachComponent<USimulatedComponent>(false, [&Its](const USimulatedComponent* Part) { Its.Add(Part); });
			Parts(Its, Actor->GetActorNameOrLabel(), nullptr, Has, Apart);
			Has.Append(Known->Parts);
			Lasts(Actor->GetClass(), Has);
			FString Out = TEXT("Spawn(");
			if (Apart) // Its wheels are there before it hears that it spawned, in a prefab of them and of what names them
			{
				FString Car;
				for (const FString& One : Own)
				{
					Car += One + TEXT("; ");
				}
				for (const FPurrBodies::FWheel& Wheel : Wheels)
				{
					Car += Wheel.Text + TEXT(" ");
				}
				Out += FString::Printf(TEXT("PurrWheels%d, "), Cars.AddUnique(Car));
			}
			for (const FString& One : Has)
			{
				Out += One + TEXT(", ");
			}
			const FTransform Place = Actor->GetActorTransform();
			// A streamed level's Actor is found in that level once Unreal has loaded it (UPurrMatch::FollowStreams)
			const FString Found = Stream ? FString::Printf(TEXT("PurrStreamActor { Which = %llu, stream = %d }"), Purr::LevelActorKey(*Actor), Stream)
				: FString::Printf(TEXT("PurrLevelActor { Which = %llu }"), Purr::LevelActorKey(*Actor));
			return Out + FString::Printf(TEXT("%s, Transform { localPosition = %s, localRotation = %s, localScale = %s })"),
				*Found, *Vector(Place.GetLocation()), *Turn(Place.GetRotation()), *Vector(Place.GetScale3D()));
		}
	};


	// What purr said: an error or a warning with the lines that explain it is one message
	void Say(const FString& Output, const FPurrBlueprints& Blueprints)
	{
		TArray<FString> Lines;
		Output.ParseIntoArrayLines(Lines);
		for (int32 i = 0; i < Lines.Num();)
		{
			FString Whole = Lines[i];
			const bool bError = Whole.Contains(TEXT("error: "));
			const bool bWarning = !bError && Whole.Contains(TEXT("warning: "));
			for (i++; i < Lines.Num() && Lines[i].StartsWith(TEXT(" ")); i++)
			{
				Whole += LINE_TERMINATOR + Lines[i];
			}
			// purrc sees one level's Actors, so it can't know that no other level has the class
			if (bWarning && Whole.Contains(TEXT("this method never runs")))
			{
				continue;
			}
			if ((bError || bWarning) && Blueprints.Say(Whole))
			{
				continue;
			}
			if (bError)
			{
				UE_LOG(LogPurr, Error, TEXT("%s"), *Whole);
			}
			else if (bWarning)
			{
				UE_LOG(LogPurr, Warning, TEXT("%s"), *Whole);
			}
		}
	}
}

FPurrLevel::FPurrLevel(const FString& Name)
{
	// The level itself, also while Play opens one, where a package loaded is a copy that plays
	const FTemporaryPlayInEditorIDOverride AsEdited(INDEX_NONE);
	const TGuardValue<bool> NotPlaying(GIsPlayInEditorWorld, false);
	UPackage* Package = FindPackage(nullptr, *Name); // One that was never saved has no file
	UWorld* There = Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	if (!There)
	{
		Package = LoadPackage(nullptr, *Name, LOAD_None);
		There = Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	}
	Is.Reset(There);
	bMade = Is && !Is->bIsWorldInitialized;
	if (bMade)
	{
		Is->WorldType = EWorldType::Editor;
		Is->InitWorld(UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).RequiresHitProxies(false)
			.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false));
		Is->UpdateWorldComponents(true, false);
	}
}

FPurrLevel::~FPurrLevel()
{
	if (bMade)
	{
		Is->CleanupWorld();
	}
}

FPurrProgram::~FPurrProgram()
{
	if (Process.IsValid())
	{
		FPlatformProcess::TerminateProc(Process, true);
		FPlatformProcess::CloseProc(Process);
		FPlatformProcess::ClosePipe(Read, Write);
	}
}

bool FPurrProgram::Start(const FString& Purr, const FString& Words)
{
	Said.Reset();
	// Linux logs its own error for a missing executable. Give the developer just the fix below.
	// Leave a bare command name to the platform's executable search.
	if (FPaths::GetPath(Purr).IsEmpty() || IFileManager::Get().FileExists(*Purr))
	{
		FPlatformProcess::CreatePipe(Read, Write);
		Process = FPlatformProcess::CreateProc(*Purr, *Words, false, true, true, nullptr, 0, nullptr, Write);
		if (Process.IsValid()) return true;
		FPlatformProcess::ClosePipe(Read, Write);
	}
	UE_LOG(LogPurr, Error, TEXT("Can't start %s, which builds the match. Set Editor Preferences > Plugins > PurrNet Cheetah > Purr Path, or clear it to use the plugin's own."), *Purr);
	return false;
}

bool FPurrProgram::Runs()
{
	const bool bRuns = FPlatformProcess::IsProcRunning(Process); // Asked first, so its last words are read below
	TArray<uint8> Some;
	while (FPlatformProcess::ReadPipeToArray(Read, Some) && Some.Num())
	{
		Said.Append(Some);
	}
	return bRuns;
}

bool FPurrProgram::End(const FPurrBlueprints& Blueprints)
{
	int32 Code = 1;
	FPlatformProcess::GetProcReturnCode(Process, &Code);
	FPlatformProcess::CloseProc(Process);
	FPlatformProcess::ClosePipe(Read, Write);
	FString Output = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Said.GetData()), Said.Num());
	if (!Staged.IsEmpty())
	{
		Output.ReplaceInline(*Staged, *FPurrBuild::SourceFolder());
	}
	Say(Output, Blueprints);
	if (Code && !Output.Contains(TEXT("error: "))) // What it says of itself has no such word, and is last
	{
		TArray<FString> Lines;
		Output.ParseIntoArrayLines(Lines);
		UE_LOG(LogPurr, Error, TEXT("The match didn't build: purr ended with %d. %s"), Code,
			Lines.Num() ? *FString::Join(TArrayView<FString>(Lines).Right(5), TEXT(" ")) : TEXT("It gave no reason."));
	}
	return Code == 0;
}

FString FPurrBuild::OtherSource;

FString FPurrBuild::SourceFolder()
{
	return FPaths::ConvertRelativePathToFull(OtherSource.IsEmpty() ? FPaths::GameSourceDir() : OtherSource);
}

bool FPurrBuild::IsWanted(const UWorld* Level)
{
	return Level && bool(TActorIterator<ASimulatedActor>(Level));
}

namespace
{
	FString LevelPath(const FString& Name);
	FString Fill(FLevelWriter& Writer, UWorld* Level, const FString& Head, const TCHAR* First = TEXT(""));
}

// Unreal's own replication carries nothing of a match, so what a class says of it would do nothing. C++'s specifiers purr
// refuses at their line (PUE0020)
static void SayReplicated(const UClass* Class, FPurrLevelText& Text)
{
	const AActor* Default = Class->GetDefaultObject<AActor>();
	if (Default->GetIsReplicated())
	{
		Text.Errors.Add(FString::Printf(TEXT("%s has Replicates on, which is Unreal's own replication and carries nothing of a match: every machine has the match by itself. Turn Replicates off in its Details, or take bReplicates = true out of its constructor."), *Class->GetName()));
		Text.bGood = false;
	}
	for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (It->HasAnyPropertyFlags(CPF_Net))
		{
			Text.Errors.Add(FString::Printf(TEXT("%s's variable %s has a Replication, which is Unreal's own and carries nothing of a match: every machine has the variable by itself. Set its Replication to None. On %s Changed (Local) hears it change."), *Class->GetName(), *It->GetAuthoredName(), *It->GetAuthoredName()));
			Text.bGood = false;
		}
	}
}

FPurrLevelText FPurrBuild::LevelText(UWorld* Level, const TArray<FString>& Fields)
{
	FHeld Held;
	TSet<FString> Lives;
	FPurrBodies Bodies;
	TSet<FString> Asked;
	TArray<TPair<FString, FString>> Opened; // What OpenLevel names, by its scene's number and as it names it
	TArray<TPair<FString, FString>> Streamed; // ...and LoadStreamLevel
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		const int32 Count = Line.ParseIntoArray(Words, TEXT("\t"));
		if (Count == 2 && Words[0] == TEXT("mesh"))
		{
			Bodies.Meshes.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("answers"))
		{
			Bodies.Changed.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("life"))
		{
			Lives.Add(Words[1]);
		}
		if (Count != 3)
		{
			continue;
		}
		if (Words[0] == TEXT("class"))
		{
			Asked.Add(Words[1]);
		}
		else if (Words[0] == TEXT("level"))
		{
			Opened.Emplace(Words[1], Words[2]);
		}
		else if (Words[0] == TEXT("stream"))
		{
			Streamed.Emplace(Words[1], Words[2]);
		}
		else
		{
			Held.FindOrAdd(Words[0]).Add(Words[1], Words[2]);
		}
	}
	TMap<const AActor*, FString> Names;
	const TUniquePtr<FPurrAnimBake> Animators = Fields.Contains(TEXT("animator")) ? MakeUnique<FPurrAnimBake>(Fields) : nullptr;
	Bodies.Animators = Animators.Get();
	FPurrActionLimits Actions(Fields);
	FLevelWriter Writer = { Held, Names, Bodies, Animators.Get(), &Actions };
	Writer.Lives = MoveTemp(Lives);
	Writer.bPhysics = Fields.Contains(TEXT("physics"));
	Bodies.bTouches = Fields.Contains(TEXT("touches"));
	Writer.bScales = Bodies.bScales = Fields.Contains(TEXT("scales"));
	FString Out = TEXT("// Generated from a level's simulated Actors by the Cheetah plugin. Do not edit: edit the level.\n"
		"component PurrLevelActor { long Which; }\n");
	// A match can begin in another of its levels (UPurrMatch::SayOpening): this one's Actors aren't in that one
	Out += Opened.IsEmpty() ? Fill(Writer, Level, TEXT("PurrLevel(with Main)"))
		: Fill(Writer, Level, TEXT("PurrLevel(with Main, UnrealLevels levels)"), TEXT("    if (levels.begins > 0) return;\n"));
	bool bBodies = FPurrBodies::Any(Level);
	FPurrLevelText Text;
	auto Stop = [&Text](const FString& Why) { Text.Errors.Add(Why); Text.bGood = false; };
	// Each level simulated code opens or streams, a scene of the match (notes/unreal/scene-loads.md)
	auto FillNamed = [&](const FString& Named, const FString& Head, const TCHAR* Does)
	{
		const FString Path = LevelPath(Named);
		if (Path.IsEmpty())
		{
			Stop(FString::Printf(TEXT("The project's simulated code %s the level %s, and the project has no level of that name. Name a level the Content Browser has, as \"Level2\" or \"/Game/Maps/Level2\"."), Does, *Named));
			return;
		}
		if (Path == UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName()))
		{
			Out += Fill(Writer, Level, Head);
			return;
		}
		const FPurrLevel Other(Path);
		if (!Other.World())
		{
			Stop(FString::Printf(TEXT("Can't load the level %s, which the project's simulated code %s. Open it in the editor to see why, and press Play again."), *Path, Does));
			return;
		}
		Out += Fill(Writer, Other.World(), Head);
		bBodies |= FPurrBodies::Any(Other.World());
	};
	for (const TPair<FString, FString>& One : Opened)
	{
		FillNamed(One.Value, FString::Printf(TEXT("PurrLevel%s(with UnrealLevel%s)"), *One.Key, *One.Key), TEXT("opens"));
	}
	if (Streamed.Num())
	{
		Out += TEXT("component PurrStreamActor { long Which; int stream; }\n");
	}
	for (const TPair<FString, FString>& One : Streamed)
	{
		Writer.Stream = FCString::Atoi(*One.Key);
		FillNamed(One.Value, FString::Printf(TEXT("PurrStream%s(with UnrealStream%s)"), *One.Key, *One.Key), TEXT("streams"));
		Writer.Stream = 0;
	}
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->IsChildOf(ASimulatedActor::StaticClass()) && Asked.Remove(Purr::CodeName(**It)))
		{
			Writer.Prefab(*It);
		}
	}
	for (const FString& Missing : Asked)
	{
		Stop(FString::Printf(TEXT("Unreal has no class %s, which the project's C++ spawns. Build the project in your IDE, and press Play again."), *Missing));
	}
	// What one names may be named by no other. In the same order each time, so nothing is built again for it
	TArray<FString> Declared;
	for (int32 i = 0; i < Writer.Classes.Num(); i++)
	{
		const UClass* Class = Writer.Classes[i];
		bBodies |= FPurrBodies::Any(Class);
		Actions.Take(Class->GetDefaultObject());
		Declared.Add(Writer.Declare(Class));
		SayReplicated(Class, Text);
		Text.Lines.Add(FString::Printf(TEXT("prefab\t%s\t%s"), *Writer.Prefab(Class), *Class->GetPathName()));
	}
	Declared.Sort();
	for (int32 i = 0; i < Writer.Cars.Num(); i++)
	{
		Out += FString::Printf(TEXT("prefab PurrWheels%d { %s}\n"), i, *Writer.Cars[i]);
	}
	if (Fields.Contains(TEXT("rewinds")) && !Bodies.bRewinds)
	{
		UE_LOG(LogPurr, Warning, TEXT("The game's code calls Match::Rewind, and nothing it shoots at keeps its past, so each is where it is now. Tick Rewind on the Purr Body of what can be shot."));
	}
	if (bBodies)
	{
		Writer.Ships.Add(Physics);
	}
	Text.Needs = MoveTemp(Writer.Ships);
	Text.Purr = Out + FString::Join(Declared, TEXT("")) + Bodies.Parts() + Actions.Text();
	Text.Files = MoveTemp(Bodies.Files);
	if (Animators)
	{
		Text.Purr += Animators->Text();
		Text.Lines.Append(Animators->Lines);
		Text.Files.Append(MoveTemp(Animators->Files));
		Text.Errors.Append(Animators->Errors);
		Text.bGood &= Animators->bGood;
	}
	return Text;
}

namespace
{
// A level as OpenLevel names it, "Level2" or "/Game/Maps/Level2", as its package. Empty where the project has none
FString LevelPath(const FString& Name)
{
	FString Long;
	if (Name.StartsWith(TEXT("/")))
	{
		return FPackageName::DoesPackageExist(Name) ? Name : FString();
	}
	return FPackageName::SearchForPackageOnDisk(Name + FPackageName::GetMapPackageExtension(), &Long) ? Long : FString();
}

// What the level has attached to what: each Actor to the first above it that the match has, where it stands
FString Links(FLevelWriter& Writer, const TArray<TPair<const AActor*, FString>>& Spawns)
{
	FString Out;
	for (const TPair<const AActor*, FString>& Spawn : Spawns)
	{
		const AActor* On = Spawn.Key->GetAttachParentActor();
		while (On && !Writer.Names.Contains(On))
		{
			On = On->GetAttachParentActor();
		}
		const USceneComponent* Root = Spawn.Key->GetRootComponent();
		if (!On || Root->IsUsingAbsoluteLocation() || FPurrBodies::Simulates(Spawn.Key))
		{
			continue;
		}
		if (Root->IsUsingAbsoluteRotation() || Root->IsUsingAbsoluteScale())
		{
			UE_LOG(LogPurr, Warning, TEXT("%s is attached to %s with a rotation or a scale of its own, and in the match it turns and scales with it. Set its root's Rotation and Scale to Relative, or turn it back in a SIMULATE() method."),
				*Spawn.Key->GetActorNameOrLabel(), *On->GetActorNameOrLabel());
		}
		Out += FString::Printf(TEXT("    Entity<%s>(%s).SetParent(Entity<%s>(%s));\n"), *Purr::CodeName(*Spawn.Key->GetClass()), *Writer.Names[Spawn.Key], *Purr::CodeName(*On->GetClass()), *Writer.Names[On]);
		Writer.Pointed.Add(Spawn.Key);
		Writer.Pointed.Add(On);
		Writer.Ships.Add(Attached);
	}
	return Out;
}

// One level's simulated Actors, spawned as its scene of the match begins
FString Fill(FLevelWriter& Writer, UWorld* Level, const FString& Head, const TCHAR* First)
{
	TMap<const AActor*, FString>& Names = const_cast<TMap<const AActor*, FString>&>(Writer.Names);
	Names.Reset();
	Writer.Written.Reset();
	Writer.Pointed.Reset();
	TArray<const ASimulatedActor*> Left;
	for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
	{
		Left.Add(*Actor);
		Writer.Actions->Take(*Actor);
	}
	// The same level is the same text, so nothing is built again for it
	Left.Sort([](const ASimulatedActor& A, const ASimulatedActor& B) { return A.GetName() < B.GetName(); });
	for (const ASimulatedActor* Actor : Left)
	{
		Names.Add(Actor, FString::Printf(TEXT("purrActor%d"), Names.Num()));
	}
	FString Out = TEXT("event(EarlySpawned) ") + Head + TEXT("\n{\n") + First;
	TArray<TPair<const AActor*, FString>> Spawns;
	// One that points at another comes after it
	while (Left.Num())
	{
		const int32 Before = Left.Num();
		for (int32 i = 0; i < Left.Num();)
		{
			Writer.Ahead.Reset();
			const FString Spawn = Writer.Spawn(Left[i]);
			// Itself is never there before it
			if (Writer.Ahead.Num())
			{
				i++;
				continue;
			}
			Spawns.Emplace(Left[i], Spawn);
			Writer.Written.Add(Left[i]);
			Left.RemoveAt(i);
		}
		if (Left.Num() == Before)
		{
			Writer.Ahead.Reset();
			const FString Spawn = Writer.Spawn(Left[0]);
			UE_LOG(LogPurr, Error, TEXT("%s points at %s, which points back at it or at itself, and the match can't start with that yet. Leave one of the two empty in the level, and set it in an ON(Spawned) method."),
				*Left[0]->GetActorNameOrLabel(), *Writer.Ahead[0]->GetActorNameOrLabel());
			Spawns.Emplace(Left[0], Spawn);
			Writer.Written.Add(Left[0]);
			Left.RemoveAt(0);
		}
	}
	const FString Attachments = Links(Writer, Spawns), Joints = Writer.bPhysics ? PurrJoints::Write(Level, Names, Writer.Pointed) : FString();
	for (const TPair<const AActor*, FString>& Spawn : Spawns)
	{
		Out += TEXT("    ") + (Writer.Pointed.Contains(Spawn.Key) ? TEXT("Entity ") + Names[Spawn.Key] + TEXT(" = ") : FString()) + Spawn.Value + TEXT(";\n");
	}
	return Out + Attachments + Joints + (Writer.bPhysics ? Writer.Bodies.Scenery(Level) : FString()) + TEXT("}\n");
}
}

bool FPurrBuild::Build(UWorld* Level)
{
	const FString Place = FPaths::ProjectIntermediateDir();
	return Build(Level, Place / TEXT("PurrSource"), Place / TEXT("PurrBlueprints"), FPaths::GetPath(UPurrMatch::LevelFile()), TEXT(" --dev"));
}

bool FPurrBuild::BuildServer(UWorld* Level, const FString& Program, bool bPackaged, bool bLinux)
{
	const FString Place = FPaths::ProjectIntermediateDir() / TEXT("PurrServer") / UPurrMatch::StagedName(Level->GetOutermost()->GetName());
	const FString How = FString(bPackaged ? TEXT(" --release") : TEXT(" --dev")) + (bLinux ? TEXT(" --linux") : TEXT(""));
	if (!Build(Level, Place / TEXT("Source"), Place / TEXT("Blueprints"), Place / TEXT("Built"), How, FPaths::ConvertRelativePathToFull(Program)))
	{
		return false;
	}
	const TSoftClassPtr<UMatchAuthenticator>& Named = GetDefault<UPurrSettings>()->Authenticator;
	if (!Named.IsNull())
	{
		UE_LOG(LogPurr, Warning, TEXT("The dedicated server has no Unreal, so it can't run %s. Start it with --authenticator \"<command>\", a program of yours that checks who joins, or with --anonymous to let anyone in."), *Named.GetAssetName());
	}
	return true;
}

bool FPurrBuild::Build(UWorld* Level, const FString& Source, const FString& Graphs, const FString& Built, const FString& How, const FString& Server)
{
	IFileManager& Files = IFileManager::Get();
	const FString From = FPaths::ConvertRelativePathToFull(Source), Drawn = FPaths::ConvertRelativePathToFull(Graphs), To = FPaths::ConvertRelativePathToFull(Built);
	const FString Whole = To / FPaths::GetCleanFilename(UPurrMatch::LevelFile());
	Files.Delete(*Whole, false, true, true); // Until this build is whole, nothing plays
	FScopedSlowTask Task(3.0f, LOCTEXT("Building", "Building the match"));
	Task.MakeDialogDelayed(0.5f);
	Task.EnterProgressFrame(1.0f);

	FPurrToolchain& Own = FPurrToolchain::The();
	FString Why; // A named purr of another version
	if (FPurrToolchain::FindPurr(&Why).IsEmpty() && Why.IsEmpty())
	{
		Own.Begin();
		while (Own.GetPhase() == FPurrToolchain::EPhase::Fetching)
		{
			Task.TickProgress();
			FPlatformProcess::Sleep(0.02f);
		}
	}
	const FString Purr = FPurrToolchain::FindPurr(&Why);
	if (Purr.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), !Why.IsEmpty() ? *Why : Own.GetWords().IsEmpty()
			? TEXT("There's no purr to build the match with. Set Editor Preferences > Plugins > PurrNet Cheetah > Purr Path to one.") : *Own.GetWords());
		return false;
	}
	FPurrBuildRun Run;
	if (!Run.Start(Purr, Level, From, Drawn, To, How, Server))
	{
		return false;
	}
	bool bLinks = false;
	while (Run.Step())
	{
		if (Run.IsLast() && !bLinks)
		{
			bLinks = true;
			Task.EnterProgressFrame(1.0f);
		}
		Task.TickProgress();
		FPlatformProcess::Sleep(0.01f);
	}
	if (!Server.IsEmpty())
	{
		return Run.IsBuilt();
	}
	return Run.IsBuilt() && FFileHelper::SaveStringToFile(UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName()), *Whole, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool FPurrBuildRun::Start(const FString& InPurr, UWorld* InLevel, const FString& InFrom, const FString& Drawn, const FString& InTo, const FString& InHow, const FString& InServer)
{
	Server = InServer;
	Purr = InPurr;
	Level = InLevel;
	From = InFrom;
	To = InTo;
	How = InHow;
	if (!Blueprints.Write(InLevel, Drawn))
	{
		return false;
	}
	const FString Folders = FString::Printf(TEXT("\"%s\""), *FPurrBuild::SourceFolder()) + (Blueprints.HasAny() ? FString::Printf(TEXT(" \"%s\""), *Drawn) : FString());
	const FString Library = IPluginManager::Get().FindPlugin(TEXT("Purr"))->GetBaseDir() / TEXT("Source/Purr/Simulated"); // What is simulated C++ of the plugin's own
	const UPurrSettings& Game = *GetDefault<UPurrSettings>(); // Held to what purr takes, as DefaultGame.ini may say anything
	FString Flags = FString::Printf(TEXT(" --tick-rate %d --max-players %d"), FMath::Clamp(Game.TickRate, 1, 1000), FMath::Clamp(Game.MaxPlayers, 1, 65536));
	if (Game.bHostMigration && Game.HostingMode == EPurrHostingMode::PlayerHosted)
	{
		Flags += TEXT(" --host-migration");
	}
	if (Game.MaxRewind > 0)
	{
		Flags += FString::Printf(TEXT(" --max-rewind %f"), Game.MaxRewind);
	}
	FString Channels; // Which are kinds of object, as Project Settings > Collision has them
	for (int32 Channel = 0; FPurrBodies::Objects() >> Channel; Channel++)
	{
		Channels += FPurrBodies::Objects() >> Channel & 1 ? (Channels.IsEmpty() ? TEXT(" --object-channels ") : TEXT(",")) + FString::FromInt(Channel) : FString();
	}
	Flags += Channels;
	FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	FPaths::NormalizeDirectoryName(Project); // A \ or a / before the quote would be its own on Windows
	Lowers = FString::Printf(TEXT("unreal %s -o \"%s\" --title \"%s\" --level \"%s\" --library \"%s\" --project \"%s\" --gravity %g%s"), *Folders, *From, FApp::GetProjectName(), *FPackageName::GetShortName(InLevel->GetOutermost()), *FPaths::ConvertRelativePathToFull(Library), *Project,
		InLevel->GetGravityZ(), *Flags);
	if (FPurrShared::HasPackages())
	{
		How += FString::Printf(TEXT(" --project-packages \"%s\""), *Project);
	}
	Program.Staged = From / TEXT("shared");
	// What is known before the level is written isn't asked for twice
	if (FPurrBodies::Any(InLevel))
	{
		Asked.Add(Physics);
	}
	for (TActorIterator<ASimulatedActor> Actor(InLevel); Actor; ++Actor)
	{
		if (Actor->FindComponentByClass<UPurrAnimatorComponent>())
		{
			Asked.Add(Animator);
			break;
		}
	}
	return Lower();
}

bool FPurrBuildRun::Lower()
{
	FString Words = Lowers;
	bAgain = false;
	for (const FString& One : Asked)
	{
		Words += One == Animator ? FString(TEXT(" --animator")) : One == LifeSpan ? FString(TEXT(" --life-spans")) : One == Physics ? FString(TEXT(" --physics"))
			: One == Attached ? FString(TEXT(" --attached")) : TEXT(" --library-class ") + One;
	}
	bRuns = Program.Start(Purr, Words);
	return bRuns;
}

bool FPurrBuildRun::Step()
{
	if (!bRuns || Program.Runs())
	{
		return bRuns;
	}
	bRuns = false;
	if (!Program.End(Blueprints))
	{
		return false;
	}
	if (bLast)
	{
		bBuilt = true;
		return false;
	}
	if (!WriteLevel())
	{
		return false;
	}
	if (bAgain)
	{
		return Lower();
	}
	bLast = true;
	// A server is the same simulation as a match inside Unreal only by --embedded-clients, else none could join it
	bRuns = Program.Start(Purr, Server.IsEmpty() ? FString::Printf(TEXT("unity \"%s\" -o \"%s\" --once%s"), *From, *To, *How)
		: FString::Printf(TEXT("build \"%s\" --server --embedded-clients -o \"%s\"%s"), *From, *Server, *How));
	return bRuns;
}

// Animations' poses, those that changed alone: purr reads one again where it's newer. What the level hasn't any more goes
bool FPurrBuildRun::WriteFiles(const TMap<FString, TArray<uint8>>& Files) const
{
	for (const TCHAR* Kind : { TEXT("clips/*.clip"), TEXT("meshes/*.mesh"), TEXT("meshes/*.terrain") })
	{
		const FString Folder = FPaths::GetPath(Kind);
		TArray<FString> There;
		IFileManager::Get().FindFiles(There, *(From / Kind), true, false);
		for (const FString& One : There)
		{
			if (!Files.Contains(Folder / One))
			{
				IFileManager::Get().Delete(*(From / Folder / One), false, true, true);
			}
		}
	}
	for (const TPair<FString, TArray<uint8>>& One : Files)
	{
		TArray<uint8> Had;
		if (!(FFileHelper::LoadFileToArray(Had, *(From / One.Key), FILEREAD_Silent) && Had == One.Value) && !FFileHelper::SaveArrayToFile(One.Value, *(From / One.Key)))
		{
			return false;
		}
	}
	return true;
}

bool FPurrBuildRun::WriteLevel()
{
	UWorld* World = Level.Get();
	if (!World)
	{
		return false; // Closed meanwhile
	}
	TArray<FString> Fields;
	FFileHelper::LoadFileToStringArray(Fields, *(From / TEXT("game.fields")));
	const FPurrLevelText Text = FPurrBuild::LevelText(World, Fields);
	// What the project's code never names isn't in the match yet, as a Purr Character Movement added to an Actor in the level
	FString Lowered;
	FFileHelper::LoadFileToString(Lowered, *(From / TEXT("game.purr")));
	for (const FString& One : Text.Needs)
	{
		const bool bHas = One == Physics || One == Attached ? Fields.Contains(One) : Lowered.Contains(TEXT("component ") + One + TEXT("\n"), ESearchCase::CaseSensitive);
		if (!bHas && !Asked.Contains(One))
		{
			Asked.Add(One);
			bAgain = true;
		}
	}
	if (bAgain)
	{
		return true;
	}
	for (const FString& One : Text.Errors)
	{
		if (!Blueprints.Say(One))
		{
			if (One.Contains(TEXT(": warning: ")))
			{
				UE_LOG(LogPurr, Warning, TEXT("%s"), *One);
			}
			else
			{
				UE_LOG(LogPurr, Error, TEXT("%s"), *One);
			}
		}
	}
	if (!Text.bGood)
	{
		return false;
	}
	// Who hears what on this machine, and which class a prefab is, for the plugin's own side of the match (FPurrMirror).
	// Before the library, as a match that runs reads them as it takes that in
	Fields.Append(Text.Lines);
	if (!How.Contains(TEXT("--dev")))
	{
		Fields.RemoveAll([](const FString& Line) { return Line.StartsWith(TEXT("local\t")); });
	}
	const FString Names = To / TEXT("game.fields"), Place = From / TEXT("level.purr");
	FString Had;
	const bool bSame = FFileHelper::LoadFileToString(Had, *Place, FFileHelper::EHashOptions::None, FILEREAD_Silent) && Had == Text.Purr;
	if (!WriteFiles(Text.Files) || (!bSame && !FFileHelper::SaveStringToFile(Text.Purr, *Place, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		|| !FFileHelper::SaveStringArrayToFile(Fields, *Names, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogPurr, Error, TEXT("Can't write %s and %s. Check that the disk has room and the files aren't read-only."), *Place, *Names);
		return false;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
