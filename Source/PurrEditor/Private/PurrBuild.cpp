#include "PurrBuild.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TimelineComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "NavAreas/NavArea.h"
#include "NavLinkCustomComponent.h"
#include "NavModifierComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "PurrAnimBake.h"
#include "PurrNavBake.h"
#include "PurrActionLimits.h"
#include "PurrAnimator.h"
#include "PurrAssetRows.h"
#include "PurrCurveRows.h"
#include "PurrCurves.h"
#include "PurrBodies.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrJoints.h"
#include "PurrBuildRun.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrLinks.h"
#include "PurrObstacles.h"
#include "PurrPathFollowing.h"
#include "PurrPlayerSpawner.h"
#include "PurrServer.h"
#include "PurrSettings.h"
#include "PurrShared.h"
#include "PurrTargets.g.h"
#include "PurrToolchain.h"
#include "PurrWheel.h"
#include "PurrWhole.h"
#include "Simulated.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UnrealEngine.h"
#include "WorldPartition/WorldPartition.h"

#define LOCTEXT_NAMESPACE "Purr"

namespace
{
	// What a level alone may need the match to have, each asked of purr by a flag of its own: four by the component the match
	// has for it, and the rest by their lines in game.fields
	const TCHAR* const Animator = TEXT("UPurrAnimatorComponent");
	const TCHAR* const LifeSpan = TEXT("UnrealLifeSpan");
	const TCHAR* const Constraint = TEXT("UPhysicsConstraintComponent");
	const TCHAR* const Centered = TEXT("UnrealCentered");
	const TCHAR* const Physics = TEXT("physics");
	const TCHAR* const Attached = TEXT("attaches");
	const TCHAR* const LevelParents = TEXT("level-parents");
	const TCHAR* const Avoidance = TEXT("avoidance");
	const TCHAR* const Obstacles = TEXT("obstacles");
	const TCHAR* const Ways = TEXT("links");

	// A type's UPROPERTYs the match holds, by the names Purr has for them
	using FHeld = TMap<FString, TMap<FString, FString>>;

	// Whether a UPROPERTY's type has a pointer in it to a component with a place, a Nav Modifier or a smart link, which is a child
	// of its Actor's entity where simulated code names the UPROPERTY
	bool HoldsChildren(const FProperty* Type)
	{
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Type)) return Object->PropertyClass->IsChildOf(USceneComponent::StaticClass()) || Object->PropertyClass->IsChildOf(UNavModifierComponent::StaticClass()) || Object->PropertyClass->IsChildOf(UNavLinkCustomComponent::StaticClass());
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Type)) return HoldsChildren(Array->Inner);
		if (const FSetProperty* Set = CastField<FSetProperty>(Type)) return HoldsChildren(Set->ElementProp);
		if (const FMapProperty* Map = CastField<FMapProperty>(Type)) return HoldsChildren(Map->KeyProp) || HoldsChildren(Map->ValueProp);
		if (const FStructProperty* Struct = CastField<FStructProperty>(Type))
		{
			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (HoldsChildren(*It))
				{
					return true;
				}
			}
		}
		return false;
	}

	// Whether a UPROPERTY's class is one of those the match has as more than a place
	bool IsJoined(const UClass* Class)
	{
		return Class->IsChildOf(UPurrWheelComponent::StaticClass()) || Class->IsChildOf(UPhysicsConstraintComponent::StaticClass());
	}

	// Asks for the components of `Of` that a value of `Type` holds
	void Colliders(const FProperty* Type, const void* At, const AActor* Of, FPurrBodies& Out)
	{
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Type))
		{
			const USceneComponent* Is = IsJoined(Object->PropertyClass) ? nullptr : Cast<USceneComponent>(Object->GetObjectPropertyValue(At));
			if (Is && Is->GetOwner() == Of) Out.Ask(Is, Object->PropertyClass);
		}
		else if (const FArrayProperty* Array = CastField<FArrayProperty>(Type))
		{
			FScriptArrayHelper Its(Array, At);
			for (int32 i = 0; i < Its.Num(); i++) Colliders(Array->Inner, Its.GetRawPtr(i), Of, Out);
		}
		else if (const FSetProperty* Set = CastField<FSetProperty>(Type))
		{
			FScriptSetHelper Its(Set, At);
			for (FScriptSetHelper::FIterator It(Its); It; ++It) Colliders(Set->ElementProp, Its.GetElementPtr(It), Of, Out);
		}
		else if (const FMapProperty* Map = CastField<FMapProperty>(Type))
		{
			FScriptMapHelper Its(Map, At);
			for (FScriptMapHelper::FIterator It(Its); It; ++It)
			{
				Colliders(Map->KeyProp, Its.GetKeyPtr(It), Of, Out);
				Colliders(Map->ValueProp, Its.GetValuePtr(It), Of, Out);
			}
		}
	}

	struct FLevelWriter
	{
		const FHeld& Held;
		const TMap<const AActor*, FString>& Names; // The level's simulated Actors, and the plain ones they point at
		FPurrBodies& Bodies;
		FPurrCurveRows& Curves;
		FPurrAnimBake* Animators = nullptr;        // Where the match has any
		FPurrActionLimits* Actions = nullptr;
		FPurrNavBake* Ground = nullptr;            // Where code asks a baked NavMesh
		FPurrObstacles* Blocks = nullptr;          // ...and what changes one as the match goes
		FPurrLinks* Links = nullptr;               // ...and what goes over from one part of it to another
		TSet<const AActor*> Written;
		TSet<const AActor*> Pointed;               // ...and then pointed at
		TArray<const AActor*> Ahead;               // Asked for before it was written
		TArray<const AActor*> Missed;              // ...and not the match's, or not yet
		bool bAll = false;                         // Each is written as if all were already, those it points at noted in Ahead
		TArray<const UClass*> Classes;             // Those whose prefabs are asked for
		bool bPhysics = false;
		bool bBodies = false; // One of the match's has a body
		bool bStreams = false; // ...or is found in a level that Unreal loads later
		bool bScales = false;                      // ...and code spawns a class at a scale it gives (Box3D.MadeAt)
		bool bPlacesOn = false;                    // Code asks for a place on what an Actor is attached to
		bool bMovesOn = false;                     // ...or only moves one along its own axes
		int32 Stream = 0;                          // The streamed level being written, by its number: 0 for none
		struct FShaped
		{
			TArray<FString> Parts;                 // Its body and its shapes, and its animator
			TArray<FString> Links;                 // A Nav Link Proxy's own
			TArray<FPurrBodies::FChild> Children;
		};
		TMap<const AActor*, FShaped> Shaped;       // An Actor waits for those it points at, and is asked for its own once
		const AActor* Writing = nullptr;           // The one being written, and its wheels and constraints
		TArray<FPurrBodies::FChild> Children;
		bool bChild = false, bActor = false;       // Whether the UPROPERTY being written names one, and an Actor
		TArray<FString> Cars;                      // What the level's Actors with either are, a prefab each: PurrWheels0
		TMap<FString, int32> CarIndex;             // Each of Cars by its text
		TSet<FString> Ships;                       // The plugin's own components they have, UPurrCharacterMovement
		TArray<FPurrSaid> Warnings;                // Said once the match has all the level needs
		TSet<FString> Lives;                       // Classes whose code sets how long one lasts
		TMap<FName, FString> Tags;                 // Those the code names, and the field each is: none where it reads the whole list
		TSet<FString> Interfaces;                  // Those the code reaches things through, IDamageable
		TArray<FString> Errors;                    // What stops the match
		TArray<FPurrSaid> Unavoided;               // What does nothing where nobody has Use RVOAvoidance on
		TSet<TPair<const UClass*, FName>> Unticked; // ...the first of a class says it for the rest
		TMap<const UClass*, TArray<const FProperty*>> NamedOf; // Colliding's answers
		const UWorld* Level = nullptr;             // The one being written
		TMap<const AActor*, const ASimulatedActor*> Plains; // Its Actors whose class isn't simulated that the match has, as one that is points at them: the first that did, and none for what it has for its links
		TArray<const AActor*> Found;               // ...those nothing has written yet
		TArray<FString> PlainLines;                // A line of game.fields for each, by which its Actor is found as the match plays

		// `Tag_Boss = true` for each an Actor has, or `Tags = ["Boss", "Big"]` where the code reads the whole list
		// (compiler/unreal/finds.inc)
		FString Tagged(const AActor& Actor)
		{
			const TMap<FString, FString>* Its = Held.Find(Purr::CodeName(*ASimulatedActor::StaticClass()));
			if (Its && Its->Contains(TEXT("Tags")))
			{
				return Actor.Tags.Num() ? TEXT(" { Tags = ") + Value(FindFProperty<FArrayProperty>(AActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AActor, Tags)), &Actor.Tags) + TEXT(" }") : FString();
			}
			TArray<FString> Has;
			for (const TPair<FName, FString>& Tag : Tags)
			{
				if (Actor.Tags.Contains(Tag.Key))
				{
					Has.Add(Tag.Value + TEXT(" = true"));
				}
			}
			return Has.Num() ? TEXT(" { ") + FString::Join(Has, TEXT(", ")) + TEXT(" }") : FString();
		}

		// Whether a plain Actor's collision can go where it does: a player's Pawn has its own, and instances and a Landscape are the ground
		static bool Moves(const AActor& Actor)
		{
			return !Actor.IsA<APawn>() && !Actor.FindComponentByClass<UInstancedStaticMeshComponent>() && !Actor.FindComponentByClass<ULandscapeHeightfieldCollisionComponent>();
		}

		FShaped Shape(const AActor* Actor)
		{
			FShaped Out = ShapeOf(Actor);
			if (Links)
			{
				Links->Write(*Actor, Actor->GetWorld() == Level ? Level : nullptr, Bodies, Out.Links, Out.Children);
			}
			return Out;
		}

		FShaped ShapeOf(const AActor* Actor)
		{
			FShaped Out;
			if (!Actor->IsA<ASimulatedActor>())
			{
				// Its own collision, where that is one place's and nothing this machine alone moves. Else it stays scenery
				if (bPhysics && Moves(*Actor))
				{
					const TGuardValue<bool> Apart(Bodies.bConstraints, false); // One on it is the level's (PurrJoints::Write)
					Bodies.AskNone();
					Out.Parts = Bodies.Of(Actor, Out.Children);
					Out.Children.Reset();
				}
				return Out;
			}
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
			if (bPhysics || Bodies.bPlaces || Blocks)
			{
				Bodies.AskNone();
				for (const FProperty* One : Colliding(Actor->GetClass()))
				{
					Colliders(One, One->ContainerPtrToValuePtr<void>(Actor), Actor, Bodies);
				}
				Actor->ForEachComponent<USimulatedComponent>(false, [this, Actor](const USimulatedComponent* Part)
				{
					for (const FProperty* One : Colliding(Part->GetClass()))
					{
						Colliders(One, One->ContainerPtrToValuePtr<void>(Part), Actor, Bodies);
					}
				});
				Says(Actor);
				if (Blocks)
				{
					Blocks->Read(Actor, Actor->GetWorld() != Level, Bodies);
				}
				if (!bPhysics)
				{
					if (Bodies.bPlaces || Blocks->bCuts)
					{
						Bodies.Placed(Actor, Out.Children);
					}
					if (Blocks)
					{
						Blocks->Write(Bodies, Out.Children);
					}
					return Out;
				}
				Bodies.NameUnder();
				const TArray<FString> Has = Bodies.Of(Actor, Out.Children);
				if (Blocks)
				{
					Blocks->Write(Bodies, Out.Children);
				}
				if (Out.Parts.Num() && Has.Num())
				{
					// Root motion takes one that code moves as far as its capsule goes, as Match::MoveCapsule does
					Out.Parts.Add(TEXT("Animator.RootMotionWalks { stepOffset = 45, skinWidth = 2, zUp = true }"));
				}
				Out.Parts.Append(Has);
			}
			return Out;
		}

		// Those of the level's Actors on one that simulated code may move, which are the Actor's in the match
		void Says(const AActor* Actor) const
		{
			TArray<AActor*> On;
			Actor->GetAttachedActors(On);
			for (const AActor* One : On)
			{
				const USceneComponent* Root = One->GetRootComponent();
				if (const USceneComponent* By = Names.Contains(One) && Root && !FPurrBodies::Simulates(One) ? Bodies.Shifted(Actor, Root->GetAttachParent()) : nullptr)
				{
					UE_LOG(LogPurr, Warning, TEXT("%s is attached to %s's %s, which simulated code may move, and in the match an Actor is attached to another's root: it goes where %s does and not where %s does. Make it a component of %s, or have simulated code put it where %s is."),
						*One->GetActorNameOrLabel(), *Actor->GetActorNameOrLabel(), *By->GetName(), *Actor->GetActorNameOrLabel(), *By->GetName(), *Actor->GetActorNameOrLabel(), *By->GetName());
				}
			}
		}

		// A class's UPROPERTYs of components that simulated code names
		const TArray<const FProperty*>& Colliding(const UClass* Class)
		{
			if (const TArray<const FProperty*>* Had = NamedOf.Find(Class))
			{
				return *Had;
			}
			TArray<const FProperty*> Its;
			for (const UClass* One = Class; One && One != AActor::StaticClass() && One != UActorComponent::StaticClass(); One = One->GetSuperClass())
			{
				const TMap<FString, FString>* Fields = Held.Find(Purr::CodeName(*One));
				for (TFieldIterator<FProperty> It(One, EFieldIteratorFlags::ExcludeSuper); Fields && It; ++It)
				{
					if (HoldsChildren(*It) && Fields->Contains(Purr::CodeName(**It)))
					{
						Its.Add(*It);
					}
				}
			}
			return NamedOf.Add(Class, MoveTemp(Its));
		}

		// What the match calls a type of Unreal's: a package's own name for one of ours, FMatchMesh as Geometry.Mesh, and a
		// .purr file's for one of its header's, UDuelPlayer as Duel.Player
		FString TypeNamed(const FString& Name) const
		{
			const TMap<FString, FString>* Own = Held.Find(TEXT("own"));
			const FString* Is = Own ? Own->Find(Name) : nullptr;
			return Is ? *Is : Name;
		}

		// A double's has the `d` of its literal: without one it's read as a float
		FString Number(double Value, bool bDouble) const
		{
			return !FMath::IsFinite(Value) ? FString(TEXT("0")) : bDouble ? FString::Printf(TEXT("%.17gd"), Value) : FString::Printf(TEXT("%.9g"), Value);
		}

		// The lowest int32 and int64 are their bits: `-2147483648` is the long 2147483648 made negative, which no int takes
		FString Whole(int64 Value) const
		{
			return Value == MIN_int32 ? FString(TEXT("0x80000000")) : Value == MIN_int64 ? FString(TEXT("0x8000000000000000")) : FString::Printf(TEXT("%lld"), Value);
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

		// ` { Speed = 600, Hp = 3 }`: Listed, or nothing
		FString Fields(const UStruct* Type, const FString& Name, const void* In, const void* Made = nullptr, FString* Childs = nullptr)
		{
			const FString Has = Listed(Type, Name, In, Made, Childs);
			return Has.IsEmpty() ? Has : TEXT(" { ") + Has + TEXT(" }");
		}

		// `Speed = 600, Hp = 3` of a class's or a struct's own UPROPERTYs. Made: where those that hold wheels are read
		// instead, an Actor of the class. Childs: where those that name one go, which only the prefab that has it can say
		FString Listed(const UStruct* Type, const FString& Name, const void* In, const void* Made = nullptr, FString* Childs = nullptr)
		{
			const TMap<FString, FString>* Its = Held.Find(Name);
			FString Out;
			for (TFieldIterator<FProperty> It(Type, Type->IsA<UScriptStruct>() ? EFieldIteratorFlags::IncludeSuper : EFieldIteratorFlags::ExcludeSuper); Its && It; ++It)
			{
				if (Childs)
				{
					bChild = bActor = false;
				}
				const FString* As = Its->Find(Purr::CodeName(**It));
				const FString Has = As ? Value(*It, It->ContainerPtrToValuePtr<void>(Made && HoldsChildren(*It) ? Made : In)) : FString();
				if (Has.IsEmpty())
				{
					continue;
				}
				if (Childs && bChild && bActor)
				{
					UE_LOG(LogPurr, Error, TEXT("%s's %s holds both a component of its own and another Actor of the level, and the match can't start with the two in one yet. Give each a UPROPERTY of its own, or leave it empty in the level and set it in an ON(Spawned) method."),
						*Writing->GetActorNameOrLabel(), *It->GetName());
					continue;
				}
				FString& To = Childs && bChild ? *Childs : Out;
				To += FString::Printf(TEXT("%s%s = %s"), To.IsEmpty() ? TEXT("") : TEXT(", "), **As, *Has);
			}
			return Out;
		}

		// What a Data Table has in the match, into Has, and a line for each of its rows, `data FWeaponRow_PurrRow Guns_1a2b3c4d_0
		// { Damage = 45 }`, into Out (compiler/unreal/tables.inc). Table: nothing for one whose rows the code doesn't ask for
		void Table(const FPurrAssetRows& Assets, const UDataTable* Table, const FString& Row, TArray<FString>& Has, FString& Out)
		{
			const TMap<FString, FString>* Fields = Held.Find(TEXT("UDataTable"));
			auto Asked = [Fields](const FString& Name) { return Fields && Fields->Contains(Name); };
			auto Put = [&](const TCHAR* Name, const TArray<FString>& Items)
			{
				if (Asked(Name))
				{
					Has.Add(FString(Name) + TEXT(" = [") + FString::Join(Items, TEXT(", ")) + TEXT("]"));
				}
			};
			if (!Table)
			{
				if (Asked(TEXT("PurrOther")))
				{
					Has.Add(TEXT("PurrOther = true"));
				}
				return;
			}
			struct FKey
			{
				FString Name;
				TArray<uint8> Bytes; // What the match compares text by
				int32 Row;
			};
			TArray<FKey> Sorted;
			TArray<FString> Said, Keys, Order, Made;
			for (const TPair<FName, uint8*>& One : Table->GetRowMap())
			{
				FKey& Key = Sorted.Add_GetRef({ Purr::NameText(One.Key, true), {}, Said.Num() });
				const FTCHARToUTF8 Bytes(*Key.Name);
				Key.Bytes.Append(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
				Said.Add(Text(Purr::NameText(One.Key)));
			}
			Sorted.Sort([](const FKey& A, const FKey& B)
			{
				const int32 Way = FMemory::Memcmp(A.Bytes.GetData(), B.Bytes.GetData(), FMath::Min(A.Bytes.Num(), B.Bytes.Num()));
				return Way ? Way < 0 : A.Bytes.Num() < B.Bytes.Num();
			});
			for (const FKey& Key : Sorted)
			{
				Keys.Add(Text(Key.Name));
				Order.Add(FString::FromInt(Key.Row));
			}
			Put(TEXT("PurrNames"), Said);
			Put(TEXT("PurrKeys"), Keys);
			Put(TEXT("PurrOrder"), Order);
			const UScriptStruct* Struct = Table->GetRowStruct();
			const FPurrAssetRows::FRowType* Type = Assets.RowTypeOf(Struct);
			if (!Type || !Asked(Type->List))
			{
				return;
			}
			TArray<const FPurrAssetRows::FRowType*> Types; // Its own and those above it, each with its own members
			for (const UScriptStruct* At = Struct; At; At = Cast<UScriptStruct>(At->GetSuperStruct()))
			{
				if (const FPurrAssetRows::FRowType* Its = Assets.RowTypeNamed(*At))
				{
					Types.Add(Its);
				}
			}
			for (const TPair<FName, uint8*>& One : Table->GetRowMap())
			{
				TArray<FString> Members;
				if (Type->Number)
				{
					Members.Add(FString::Printf(TEXT("purrClass = %d"), Type->Number));
				}
				for (const FPurrAssetRows::FRowType* Of : Types)
				{
					const FString Is = Listed(Struct, Of->Type, One.Value);
					if (!Is.IsEmpty())
					{
						Members.Add(Is);
					}
				}
				const FString Name = FString::Printf(TEXT("%s_%d"), *Row, Made.Num());
				Out += FString::Printf(TEXT("data %s %s { %s }\n"), *Type->Family, *Name, *FString::Join(Members, TEXT(", ")));
				Made.Add(Type->Family + TEXT(".") + Name);
			}
			Put(*Type->List, Made);
		}

		// `data UArmoryItem Rifle_1a2b3c4d { Price = 45, UArmoryGun_Shots = 30 }`, a line for each asset
		FString Rows(const FPurrAssetRows& Assets)
		{
			FString Out;
			for (const FPurrAssetRows::FKind& Kind : Assets.Kinds)
			{
				for (const FPurrAssetRows::FRow& One : Kind.Rows)
				{
					const FString Row = FPurrAssetRows::RowOf(One.Path);
					if (Ground)
					{
						Ground->Writes(Row);
					}
					TArray<FString> Has;
					if (Kind.bNamed)
					{
						Has.Add(TEXT("purrName = ") + Text(FSoftObjectPath(One.Path).GetAssetName()));
					}
					if (const int32 Number = One.Is ? Assets.NumberOf(*One.Is) : 0)
					{
						Has.Add(FString::Printf(TEXT("purrClass = %d"), Number));
					}
					const UDataTable* AsTable = Cast<UDataTable>(One.Is);
					if (AsTable || !One.Is)
					{
						Table(Assets, AsTable, Row, Has, Out);
					}
					const UClass* Its = AsTable || !One.Is ? nullptr : One.Is->GetClass();
					for (const UClass *Class = Its, *Past = Its ? FPurrAssetRows::FamilyOf(Its)->GetSuperClass() : nullptr; Class != Past; Class = Class->GetSuperClass())
					{
						const FString Members = Listed(Class, Purr::CodeName(*Class), One.Is);
						if (!Members.IsEmpty())
						{
							Has.Add(Members);
						}
					}
					Out += FString::Printf(TEXT("data %s %s { %s }\n"), *Kind.Name, *Row, *FString::Join(Has, TEXT(", ")));
				}
			}
			return Out;
		}

		// `UHealth { Hp = 3 }` into Out. What names a wheel goes to Own instead, where that's given, and then one of nothing
		// else isn't in Out: bare, it would be its defaults over what the prefab has
		void Component(const UClass* Class, const void* In, const void* Made, TArray<FString>& Out, TArray<FString>* Own)
		{
			const FString Name = Purr::CodeName(*Class), Called = TypeNamed(Name);
			if (Ground)
			{
				Ground->Has(Name);
			}
			if (Class->GetOutermost() == USimulatedComponent::StaticClass()->GetOutermost())
			{
				Ships.Add(Name);
			}
			FString Childs;
			const FString Has = Class == ASimulatedActor::StaticClass() ? Tagged(*static_cast<const AActor*>(In)) : Fields(Class, Name, In, Made, Own ? &Childs : nullptr);
			if (Childs.IsEmpty() || !Has.IsEmpty())
			{
				Out.Add(Called + Has);
			}
			if (!Childs.IsEmpty())
			{
				Own->Add(Called + TEXT(" { ") + Childs + TEXT(" }"));
			}
		}

		// An Actor of the level whose class isn't simulated comes into the match as one that is points at it, by a UPROPERTY its
		// code reads (compiler/unreal/plain.inc). Null for what can't
		const AActor* Plain(const UObject* Is)
		{
			const AActor* One = Cast<AActor>(Is);
			const ASimulatedActor* By = Cast<ASimulatedActor>(Writing);
			if (!One || !By || One->GetWorld() != Level || Names.Contains(One))
			{
				return One;
			}
			const FString Name = One->GetActorNameOrLabel(), Whose = By->GetActorNameOrLabel();
			if (One->IsEditorOnly())
			{
				Errors.AddUnique(FString::Printf(TEXT("%s points at %s, which is Editor Only, so no game has it. Turn Is Editor Only Actor off in its Details, or point %s at another."), *Whose, *Name, *Whose));
				return nullptr;
			}
			if (!FPurrWhole::Begins(*One))
			{
				UE_LOG(LogPurr, Warning, TEXT("%s points at %s, which isn't in the match: it's on a Data Layer that isn't activated as the level opens, so simulated code has nothing there. Take it off the layer."), *Whose, *Name);
				return nullptr;
			}
			const UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(One->GetRootComponent());
			if (Root && Root->BodyInstance.bSimulatePhysics && !One->FindComponentByClass<UPurrBodyComponent>())
			{
				UE_LOG(LogPurr, Warning, TEXT("%s points at %s, which has Simulate Physics on. That's Unreal's own physics, and the match has %s where the level puts it. Add a Purr Body to it to have the match move it, or turn Simulate Physics off."), *Whose, *Name, *Name);
			}
			if (Blocks)
			{
				Blocks->Stands(*One, *By);
			}
			Bring(One, By);
			return One;
		}

		// ...with what's attached to it that something can meet, which goes where it does
		void Bring(const AActor* One, const ASimulatedActor* By)
		{
			const auto Add = [&](const AActor* Its)
			{
				const_cast<TMap<const AActor*, FString>&>(Names).Add(Its, FString::Printf(TEXT("purrActor%d"), Names.Num()));
				Plains.Add(Its, By);
				Found.Add(Its);
			};
			Add(One);
			TArray<AActor*> On;
			if (bPhysics)
			{
				One->GetAttachedActors(On, true, true);
			}
			On.Sort([](const AActor& A, const AActor& B) { return A.GetName() < B.GetName(); }); // The same level is the same text
			for (const AActor* Its : On)
			{
				const AActor* Top = Its->GetAttachParentActor();
				while (Top && Top != One && !Top->IsA<ASimulatedActor>())
				{
					Top = Top->GetAttachParentActor(); // What's on a simulated Actor that is on it is that one's
				}
				if (Top == One && !Its->IsA<ASimulatedActor>() && !Names.Contains(Its) && !Its->IsEditorOnly() && FPurrWhole::Begins(*Its) && Moves(*Its) && FPurrBodies::HasMet(*Its))
				{
					Add(Its);
				}
			}
		}

		// The entity a pointer to an Actor of the level, or to a component of one, names
		FString EntityOf(const UObject* Is, bool bAny = false)
		{
			const AActor* Other = Purr::ActorOf(Is);
			if (!Other && bAny)
			{
				Other = Plain(Is);
			}
			const FString* Name = Other ? Names.Find(Other) : nullptr;
			bActor |= Name != nullptr;
			if (Other && !Name)
			{
				Missed.Add(Other);
			}
			if (Name && !Written.Contains(Other))
			{
				Ahead.AddUnique(Other);
				return bAll ? *Name : FString();
			}
			if (Name)
			{
				Pointed.Add(Other);
			}
			return Name ? *Name : FString();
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
			if (const FNameProperty* Name = CastField<FNameProperty>(Property))
			{
				return Text(Purr::NameText(*Name, At));
			}
			if (const FClassProperty* Class = CastField<FClassProperty>(Property))
			{
				const UClass* Is = Cast<UClass>(Class->GetObjectPropertyValue(At));
				if (Class->MetaClass->IsChildOf(UNavAreaBase::StaticClass()))
				{
					return Ground ? Ground->NumberOf(Is) : FString();
				}
				return Prefab(Is);
			}
			if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
			{
				const UObject* Is = Object->GetObjectPropertyValue(At);
				if (Object->PropertyClass->IsChildOf(UTimelineComponent::StaticClass()))
				{
					return FString(); // The match's own begins as its class says (WriteTimeline)
				}
				if (Object->PropertyClass->IsChildOf(UCurveBase::StaticClass()))
				{
					return Curves.NameOf(FPurrCurve(Cast<UCurveBase>(Is)));
				}
				if (Purr::IsAsset(Object->PropertyClass))
				{
					const FString Named = Is ? FPurrAssetRows::NameOf(*Is) : FString();
					if (Is && Named.IsEmpty())
					{
						UE_LOG(LogPurr, Error, TEXT("%s is set to %s, which is part of %s and no asset of its own, so the match has nothing there. Make it an asset in the Content Browser, and pick that one."),
							*Property->GetName(), *Is->GetName(), *GetNameSafe(Is->GetOuter()));
					}
					if (Ground && Is)
					{
						Ground->Names(FPurrAssetRows::RowOf(*Is));
					}
					return Named;
				}
				if (Is && HoldsChildren(Property))
				{
					return ChildName(CastChecked<UActorComponent>(Is), Property);
				}
				return EntityOf(Is, true);
			}
			if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(Property))
			{
				return EntityOf(Interface->GetPropertyValue(At).GetObject());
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
				if (FPurrCurve::IsOne(Struct->Struct)) return Curves.NameOf(FPurrCurve(*Struct->Struct, At));
				if (Struct->Struct == FNavAvoidanceMask::StaticStruct()) return Whole(static_cast<const FNavAvoidanceMask*>(At)->Packed);
				if (Struct->Struct == FNavAgentSelector::StaticStruct()) return Whole(int32(static_cast<const FNavAgentSelector*>(At)->GetAgentBits()));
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
				if (Name == NAME_LinearColor)
				{
					const FLinearColor& Color = *static_cast<const FLinearColor*>(At);
					return FString::Printf(TEXT("Color(%s, %s, %s, %s)"), *Number(Color.R, false), *Number(Color.G, false), *Number(Color.B, false), *Number(Color.A, false));
				}
				if (Name == NAME_IntPoint)
				{
					const FIntPoint& Pair = *static_cast<const FIntPoint*>(At);
					return FString::Printf(TEXT("int2(%s, %s)"), *Whole(Pair.X), *Whole(Pair.Y));
				}
				if (Name == NAME_IntVector)
				{
					const FIntVector& Three = *static_cast<const FIntVector*>(At);
					return FString::Printf(TEXT("int3(%s, %s, %s)"), *Whole(Three.X), *Whole(Three.Y), *Whole(Three.Z));
				}
				const FString Type = Purr::CodeName(*Struct->Struct);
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
				FString Named = Purr::CodeName(*Type); // EEasingFunc::Type of a namespace is EEasingFunc in the match, as C++ says its values
				if (Type->GetCppForm() == UEnum::ECppForm::Namespaced)
				{
					Named.Split(TEXT("::"), &Named, nullptr, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				}
				return Type->IsValidEnumValue(Is) ? TypeNamed(Named) + TEXT(".") + Type->GetNameStringByValue(Is) : FString();
			}
			return Numeric->IsFloatingPoint() ? Number(Numeric->GetFloatingPointPropertyValue(At), Numeric->IsA<FDoubleProperty>())
				: Whole(Numeric->GetSignedIntPropertyValue(At));
		}

		// Empty where the match has no such wheel or constraint, which was said
		FString ChildName(const UActorComponent* Child, const FProperty* In)
		{
			const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(In);
			const bool bPlace = !Object || !IsJoined(Object->PropertyClass);
			const FPurrBodies::FChild* Its = Children.FindByPredicate([Child, bPlace](const FPurrBodies::FChild& One) { return One.Is == Child && One.bPlace == bPlace; });
			if (Its)
			{
				bChild = true;
				return Its->Name;
			}
			const AActor* Car = Child->GetOwner();
			if (Writing && Car && Car != Writing && bPlace)
			{
				UE_LOG(LogPurr, Error, TEXT("%s's %s holds %s, a component of %s, and an Actor of the match holds only its own. %s"), *Writing->GetActorNameOrLabel(), *In->GetName(), *Child->GetName(),
					*Car->GetActorNameOrLabel(), Car->IsA<ASimulatedActor>() ? TEXT("Hold that Actor instead, and have simulated code name its component, as Door->Shield.")
					: TEXT("Put the component on this Actor, or on one whose class derives from ASimulatedActor."));
			}
			else if (Writing && Car && Car != Writing && !Child->IsA<UPurrWheelComponent>())
			{
				UE_LOG(LogPurr, Error, TEXT("%s's %s holds %s, a Physics Constraint of %s, and an Actor of the match holds only its own. %s"), *Writing->GetActorNameOrLabel(), *In->GetName(), *Child->GetName(),
					*Car->GetActorNameOrLabel(), Car->IsA<ASimulatedActor>() ? TEXT("Hold that Actor instead, and have simulated code read its constraint, as Door->Hinge.")
					: TEXT("Put the constraint on this Actor, or on one whose class derives from ASimulatedActor."));
			}
			else if (Writing && Car && Car != Writing)
			{
				UE_LOG(LogPurr, Error, TEXT("%s's %s holds %s, a wheel of %s, and the match can't start with another Actor's wheel yet. Leave it empty in the level, and set it in an ON(Spawned) method from that Actor."),
					*Writing->GetActorNameOrLabel(), *In->GetName(), *Child->GetName(), *Car->GetActorNameOrLabel());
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
			const FString Name = TEXT("Class_") + Purr::CodeName(*Class);
			if (Ground)
			{
				Ground->Names(Name);
			}
			return Name;
		}

		// `prefab Class_ABullet { ASimulatedActor; ABullet { Speed = 2000 }; ... }`: as its constructor, and a Blueprint its
		// Details, leave one
		FString Declare(const UClass* Class)
		{
			if (Ground)
			{
				Ground->Writes(TEXT("Class_") + Purr::CodeName(*Class));
			}
			const AActor* As = Class->GetDefaultObject<AActor>();
			Writing = Bodies.Make(Class);
			const FShaped Its = Writing ? Shape(Writing) : FShaped();
			Children = Its.Children;
			const AActor* Made = Children.Num() ? Writing : nullptr; // A pointer to one of its wheels is to one of an Actor's
			if (Writing && PurrJoints::Holds(*Writing))
			{
				Ships.Add(Constraint); // One that code spawns has its joints from the match alone
			}
			FString Out = TEXT("prefab ") + Prefab(Class) + TEXT(" { ");
			TArray<FString> Has;
			for (const UClass* One : ChainOf(Class))
			{
				Component(One, As, Made, Has, nullptr);
			}
			TArray<const USimulatedComponent*> Simulated;
			AActor::ForEachComponentOfActorClassDefault<USimulatedComponent>(const_cast<UClass*>(Class), [&Simulated](const USimulatedComponent* Part) { Simulated.Add(Part); return true; });
			Parts(Simulated, *Class, Class->GetName(), Made, Has, nullptr);
			Answers(Class, Simulated, Class->GetName());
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
				Out += FString::Printf(TEXT("Box3D.MadeAt { scale = %s, unreal = true }; "), *Scale); // Its shapes were sized by its root's scale
			}
			Out += FString::Printf(TEXT("Transform { localScale = %s }; "), *Scale);
			for (const FPurrBodies::FChild& One : Children)
			{
				Out += One.Text + TEXT(" ");
			}
			return Out + TEXT("}\n");
		}

		// `USimulatedComponent`, `UHealth { Hp = 3 }` of the simulated components of In, an Actor or a class of them
		void Parts(const TArray<const USimulatedComponent*>& Its, const UObject& In, const FString& Whose, const AActor* Made, TArray<FString>& Out, TArray<FString>* Own)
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
			if (const USimulatedComponent* const* Movement = By.Find(UPurrCharacterMovement::StaticClass()))
			{
				Avoids(*CastChecked<UPurrCharacterMovement>(*Movement), In.IsA<UClass>() ? CastChecked<UClass>(&In) : In.GetClass(), Whose);
			}
			if (const USimulatedComponent* const* Path = By.Find(UPurrPathFollowing::StaticClass()))
			{
				if (Ground)
				{
					Ground->Walks(*CastChecked<UPurrPathFollowing>(*Path), In, Whose);
				}
				if (!By.Contains(UPurrCharacterMovement::StaticClass()))
				{
					Errors.AddUnique(FString::Printf(TEXT("%s has a Purr Path Following and no Purr Character Movement, which is what that walks, so it goes nowhere. Add a Purr Character Movement to it, or remove its Purr Path Following."), *Whose));
				}
			}
		}

		// Whether one goes around the others, and what of its avoidance settings is its own while it doesn't
		void Avoids(const UPurrCharacterMovement& Movement, const UClass* Of, const FString& Whose)
		{
			if (Movement.bUseRVOAvoidance)
			{
				Ships.Add(Avoidance);
				return;
			}
			for (const FName Name : { GET_MEMBER_NAME_CHECKED(UPurrCharacterMovement, AvoidanceConsiderationRadius), GET_MEMBER_NAME_CHECKED(UPurrCharacterMovement, AvoidanceWeight),
				GET_MEMBER_NAME_CHECKED(UPurrCharacterMovement, AvoidanceGroup), GET_MEMBER_NAME_CHECKED(UPurrCharacterMovement, GroupsToAvoid), GET_MEMBER_NAME_CHECKED(UPurrCharacterMovement, GroupsToIgnore) })
			{
				const FProperty* Its = UPurrCharacterMovement::StaticClass()->FindPropertyByName(Name);
				if (!Its->Identical_InContainer(&Movement, GetDefault<UPurrCharacterMovement>()) && !Unticked.Contains({ Of, Name }))
				{
					Unticked.Add({ Of, Name });
					Unavoided.Emplace(FString::Printf(TEXT("%s's Purr Character Movement has %s set, which does nothing: nobody in the match has Use RVOAvoidance on. Tick it on each that goes around the others and that they go around, or call Set Avoidance Enabled on those."), *Whose, *FName::NameToDisplayString(Name.ToString(), false)), false);
				}
			}
		}

		// An IDamageable* is whose Actor it is, so of an Actor and its simulated components one answers to it
		void Answers(const UClass* Class, const TArray<const USimulatedComponent*>& Its, const FString& Whose)
		{
			if (Interfaces.IsEmpty())
			{
				return;
			}
			TMap<const UClass*, FString> By;
			auto Take = [&](const UClass* One, const FString& Called)
			{
				TSet<const UClass*> Has; // A class may name one its parent has too
				for (const UClass* Super = One; Super; Super = Super->GetSuperClass())
				{
					for (const FImplementedInterface& Face : Super->Interfaces)
					{
						for (const UClass* Of = Face.Class; Of && Of != UInterface::StaticClass(); Of = Of->GetSuperClass())
						{
							Has.Add(Of);
						}
					}
				}
				for (const UClass* Face : Has)
				{
					const FString Name = Face->ClassGeneratedBy ? Face->ClassGeneratedBy->GetName() : Purr::FaceName(*Face);
					if (!Interfaces.Contains(Purr::FaceName(*Face)))
					{
						continue;
					}
					if (const FString* First = By.Find(Face))
					{
						Errors.AddUnique(FString::Printf(TEXT("%s and %s of %s both implement %s, and in the match a pointer to that is to an Actor, which answers to it once. Take the interface off one of the two, and call that one by its own class."), **First, *Called, *Whose, *Name));
						continue;
					}
					By.Add(Face, Called);
				}
			};
			Take(Class, TEXT("The class ") + Class->GetName());
			for (const USimulatedComponent* Part : Its)
			{
				Take(Part->GetClass(), TEXT("the component ") + Part->GetName());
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

		// The streamed level that has it, by its number, or Purr::Instances
		int32 StreamOf(const AActor& Actor) const
		{
			return Purr::IsInInstance(Actor) ? int32(Purr::Instances) : Stream;
		}

		static FString Placed(const AActor& Actor, const FLevelWriter& By)
		{
			const FTransform Place = Actor.GetActorTransform();
			return FString::Printf(TEXT("Transform { localPosition = %s, localRotation = %s, localScale = %s })"), *By.Vector(Place.GetLocation()), *By.Turn(Place.GetRotation()), *By.Vector(Place.GetScale3D()));
		}

		// `PurrWheels0, `, a prefab of an Actor's children and of what names them, so they are there before it hears that it spawned
		FString Carried(TConstArrayView<FString> Own, TConstArrayView<FPurrBodies::FChild> Its)
		{
			if (Its.IsEmpty())
			{
				return FString();
			}
			FString Car;
			for (const FString& One : Own)
			{
				Car += One + TEXT("; ");
			}
			for (const FPurrBodies::FChild& One : Its)
			{
				Car += One.Text + TEXT(" ");
			}
			int32& Index = CarIndex.FindOrAdd(Car, INDEX_NONE);
			if (Index == INDEX_NONE)
			{
				Index = Cars.Add(MoveTemp(Car));
			}
			return FString::Printf(TEXT("PurrWheels%d, "), Index);
		}

		// `Spawn(ASimulatedActor { Tag_Lift = true }, PurrPlainActor { Which = 12 }, Transform { ... })`
		FString SpawnPlain(const AActor* Actor)
		{
			FShaped* Known = Shaped.Find(Actor);
			if (!Known)
			{
				Known = &Shaped.Add(Actor, Shape(Actor));
			}
			if (Known->Parts.Num())
			{
				Bodies.Own.Add(Actor);
			}
			const ASimulatedActor* By = Plains[Actor];
			const uint64 Home = By ? Purr::LevelActorKey(*By) : 0, Which = Purr::PlainActorKey(Home, *Actor);
			const int32 In = StreamOf(By ? *By : *Actor);
			const FVector At = Purr::PlainPlace(*Actor);
			PlainLines.AddUnique(FString::Printf(TEXT("plain\t%d\t%llu\t%llu\t%s\t%s\t%s"), In, Which, Home, *Actor->GetName(), By ? *By->GetName() : TEXT("-"), *UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName()))
				+ (By ? FString() : FString::Printf(TEXT("\t%.3f,%.3f,%.3f"), At.X, At.Y, At.Z)));
			TArray<FString> Has = { Purr::CodeName(*ASimulatedActor::StaticClass()) + Tagged(*Actor) };
			Has.Append(Known->Parts);
			Has.Append(Known->Links);
			Has.Add(FString::Printf(TEXT("PurrPlainActor { Which = %llu, stream = %d }"), Which, In));
			return TEXT("Spawn(") + Carried({}, Known->Children) + FString::Join(Has, TEXT(", ")) + TEXT(", ") + Placed(*Actor, *this);
		}

		FString Spawn(const AActor* Any)
		{
			const ASimulatedActor* Actor = Cast<ASimulatedActor>(Any);
			if (!Actor)
			{
				return SpawnPlain(Any);
			}
			FShaped* Known = Shaped.Find(Actor);
			if (!Known)
			{
				Known = &Shaped.Add(Actor, Shape(Actor));
			}
			Writing = Actor;
			Children = Known->Children;
			TArray<FString> Has, Own;
			TArray<FString>* Apart = Children.Num() ? &Own : nullptr;
			for (const UClass* Class : ChainOf(Actor->GetClass()))
			{
				Component(Class, Actor, nullptr, Has, Apart);
			}
			TArray<const USimulatedComponent*> Its;
			Actor->ForEachComponent<USimulatedComponent>(false, [&Its](const USimulatedComponent* Part) { Its.Add(Part); });
			Parts(Its, *Actor, Actor->GetActorNameOrLabel(), nullptr, Has, Apart);
			Answers(Actor->GetClass(), Its, Actor->GetActorNameOrLabel());
			Has.Append(Known->Parts);
			Lasts(Actor->GetClass(), Has);
			FString Out = TEXT("Spawn(") + Carried(Own, Children);
			for (const FString& One : Has)
			{
				Out += One + TEXT(", ");
			}
			// A streamed level's Actor is found in that level once Unreal has loaded it (UPurrMatch::FollowStreams)
			const int32 In = StreamOf(*Actor);
			bStreams |= In != 0;
			const FString Where = In ? FString::Printf(TEXT("PurrStreamActor { Which = %llu, stream = %d }"), Purr::LevelActorKey(*Actor), In)
				: FString::Printf(TEXT("PurrLevelActor { Which = %llu }"), Purr::LevelActorKey(*Actor));
			return Out + Where + TEXT(", ") + Placed(*Actor, *this);
		}
	};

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
		// A cook leaves this to its own steps
		if (UWorldPartition* Partition = Is->GetWorldPartition(); Partition && !Partition->IsInitialized())
		{
			Partition->Initialize(Is.Get(), FTransform::Identity);
		}
		Is->UpdateWorldComponents(true, false);
		Is->LoadSecondaryLevels(true); // Its own sublevels
		Is->FlushLevelStreaming();
	}
	Whole = MakeUnique<FPurrWhole>(Is.Get());
}

FPurrLevel::~FPurrLevel()
{
	Whole.Reset();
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

bool FPurrProgram::Start(const FString& Purr, const FString& Words, const FString& Input)
{
	Said.Reset();
	Heard = FPurrHeard();
	const FString Asks = Words + TEXT(" --messages json");
	// Linux logs its own error for a missing executable. Give the developer just the fix below.
	// Leave a bare command name to the platform's executable search.
	if (FPaths::GetPath(Purr).IsEmpty() || IFileManager::Get().FileExists(*Purr))
	{
		void* Fed = nullptr;
		void* Feed = nullptr;
		FPlatformProcess::CreatePipe(Read, Write);
		if (!Input.IsEmpty())
		{
			FPlatformProcess::CreatePipe(Fed, Feed, true);
		}
		Process = FPlatformProcess::CreateProc(*Purr, *Asks, false, true, true, nullptr, 0, nullptr, Write, Fed);
		if (!Input.IsEmpty())
		{
			const FTCHARToUTF8 Bytes(*Input);
			if (Process.IsValid())
			{
				FPlatformProcess::WritePipe(Feed, reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
			}
			FPlatformProcess::ClosePipe(Fed, Feed); // Its input ends there
		}
		if (Process.IsValid()) return true;
		FPlatformProcess::ClosePipe(Read, Write);
	}
	UE_LOG(LogPurr, Error, TEXT("Can't start %s, which builds the match. Check that it's a purr for this system and that you may run it."), *Purr);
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

void FPurrProgram::Close()
{
	Code = 1;
	bKilled = !FPlatformProcess::GetProcReturnCode(Process, &Code); // On Linux one that was killed or crashed has no code, and Code is left alone
	FPlatformProcess::CloseProc(Process);
	FPlatformProcess::ClosePipe(Read, Write);
	Heard = FPurrHeard(Said);
}

bool FPurrProgram::End(FString& Output)
{
	Close();
	Output = Heard.Text;
	return Code == 0;
}

bool FPurrProgram::End(const FPurrBlueprints& Blueprints)
{
	Close();
	bool bWhy = false;
	for (const FPurrSaid& One : Heard.Messages)
	{
		bWhy |= One.bError;
		if (!Blueprints.Say(One))
		{
			One.Log();
		}
	}
	if (Code && !bWhy) // It ended with no word of its own, as one that crashed does
	{
		TArray<FString> Lines;
		Heard.Text.ParseIntoArrayLines(Lines);
		const FString Last = Lines.Num() ? FString::Join(TArrayView<FString>(Lines).Right(5), TEXT(" ")) : TEXT("It gave no reason.");
		UE_LOG(LogPurr, Error, TEXT("The match didn't build: %s %s"), bKilled
			? TEXT("the system ended purr before it was done, or purr crashed. Mostly the computer ran out of memory, which `sudo dmesg` says. Close what you don't need and build again.")
			: *FString::Printf(TEXT("purr ended with %d."), Code), *Last);
	}
	return Code == 0;
}

TArray<FPurrRead> FPurrBuild::Reads;
FString FPurrBuild::OtherSource;

FString FPurrBuild::SourceFolder()
{
	return FPaths::ConvertRelativePathToFull(OtherSource.IsEmpty() ? FPaths::GameSourceDir() : OtherSource);
}

bool FPurrBuild::IsWanted(const UWorld* Level)
{
	if (!Level || TActorIterator<ASimulatedActor>(Level))
	{
		return Level != nullptr;
	}
	const FPurrWhole Whole(const_cast<UWorld*>(Level)); // Or in a Level Instance that isn't loaded
	return bool(TActorIterator<ASimulatedActor>(Level));
}

namespace
{
	FString LevelPath(const FString& Name);
	FString Fill(FLevelWriter& Writer, UWorld* Level, const FString& Head, const TCHAR* First = TEXT(""));

	// The levels simulated code opens or streams that the project has, each once, by what the lowering wrote
	TArray<FString> LevelsNamed(const TArray<FString>& Fields)
	{
		TArray<FString> Paths;
		for (const FString& Line : Fields)
		{
			TArray<FString> Words;
			if (Line.ParseIntoArray(Words, TEXT("\t")) == 3 && (Words[0] == TEXT("level") || Words[0] == TEXT("stream")))
			{
				if (const FString Path = LevelPath(Words[2]); !Path.IsEmpty())
				{
					Paths.AddUnique(Path);
				}
			}
		}
		return Paths;
	}
}

TArray<FString> FPurrBuild::LeftOut(const TArray<FString>& Fields, const TSet<FString>& Cooked)
{
	return LevelsNamed(Fields).FilterByPredicate([&Cooked](const FString& Path) { return !Cooked.Contains(Path); });
}

// Unreal's own replication carries nothing of a match, so what a class says of it would do nothing. C++'s specifiers purr
// refuses at their line (PUE0020)
static void SayReplicated(const UClass* Class, FPurrLevelText& Text)
{
	const AActor* Default = Class->GetDefaultObject<AActor>();
	if (Default->GetIsReplicated())
	{
		Text.Errors.Emplace(FString::Printf(TEXT("%s has Replicates on, which is Unreal's own replication and carries nothing of a match: every machine has the match by itself. Turn Replicates off in its Details, or take bReplicates = true out of its constructor."), *Class->GetName()));
		Text.bGood = false;
	}
	for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (It->HasAnyPropertyFlags(CPF_Net))
		{
			Text.Errors.Emplace(FString::Printf(TEXT("%s's variable %s has a Replication, which is Unreal's own and carries nothing of a match: every machine has the variable by itself. Set its Replication to None. On %s Changed (Local) hears it change."), *Class->GetName(), *It->GetAuthoredName(), *It->GetAuthoredName()));
			Text.bGood = false;
		}
	}
}

FPurrLevelText FPurrBuild::LevelText(UWorld* Level, const TArray<FString>& Fields, TConstArrayView<TStrongObjectPtr<const UCurveBase>> Named)
{
	FHeld Held;
	TSet<FString> Lives;
	TMap<FName, FString> Tags;
	TSet<FString> Interfaces;
	FPurrBodies Bodies;
	TSet<FString> Asked;
	TArray<TPair<FString, FString>> Opened; // What OpenLevel names, by its scene's number and as it names it
	TArray<TPair<FString, FString>> Streamed; // ...and LoadStreamLevel
	TArray<FPurrSaid> Unavoided; // Code's own lines of avoidance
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
		if (Count == 2 && Words[0] == TEXT("hears"))
		{
			Bodies.Hears.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("centers"))
		{
			Bodies.Centers.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("floats"))
		{
			Bodies.Floats.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("life"))
		{
			Lives.Add(Words[1]);
		}
		if (Count == 2 && Words[0] == TEXT("interface"))
		{
			Interfaces.Add(Words[1]);
		}
		if (Count > 1 && Words[0] == TEXT("tag"))
		{
			Tags.Add(FName(Words.Last().ReplaceEscapedCharWithChar()), Count == 3 ? Words[1] : FString());
			continue;
		}
		if (Count != 3 || Words[0] == TEXT("navigation") || Words[0] == TEXT("navarea") || Words[0] == TEXT("spawns") || Words[0] == TEXT("navobstacle") || Words[0] == TEXT("navlinks") || Words[0] == TEXT("navhears")) // FPurrNavBake's, FPurrObstacles' and FPurrLinks'
		{
			continue;
		}
		if (Words[0] == TEXT("avoids"))
		{
			Unavoided.Add(FPurrSaid::Of(Words[2], TEXT(""), FString::Printf(TEXT("%s does nothing here: nobody in the match has Use RVOAvoidance on. Tick it on the Purr Character Movement of each that goes around the others and that they go around, or call SetAvoidanceEnabled(true) on those."), *Words[1]), false));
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
	FPurrCurveRows Curves(Fields);
	for (const TStrongObjectPtr<const UCurveBase>& One : Named)
	{
		Curves.NameOf(FPurrCurve(One.Get()));
	}
	FPurrActionLimits Actions(Fields);
	const TUniquePtr<FPurrNavBake> Ground = Fields.Contains(TEXT("navigation")) ? MakeUnique<FPurrNavBake>(Fields) : nullptr;
	const TUniquePtr<FPurrObstacles> Blocks = Ground ? MakeUnique<FPurrObstacles>(Fields, *Ground) : nullptr;
	const TUniquePtr<FPurrLinks> Links = Ground ? MakeUnique<FPurrLinks>(Fields, *Ground) : nullptr;
	FLevelWriter Writer = { Held, Names, Bodies, Curves, Animators.Get(), &Actions, Ground.Get(), Blocks.Get(), Links.Get() };
	Writer.Lives = MoveTemp(Lives);
	Writer.Tags = MoveTemp(Tags);
	Writer.Interfaces = MoveTemp(Interfaces);
	Writer.bPhysics = Fields.Contains(TEXT("physics"));
	Bodies.bTouches = Fields.Contains(TEXT("touches"));
	Bodies.bKinds = Fields.Contains(TEXT("kinds"));
	Bodies.bConstraints = Fields.Contains(TEXT("constraints"));
	Writer.bScales = Bodies.bScales = Fields.Contains(TEXT("scales"));
	Bodies.bResizes = Fields.Contains(TEXT("resizes"));
	Bodies.bSizes = Fields.Contains(TEXT("sizes"));
	Bodies.bSwitches = Fields.Contains(TEXT("switches"));
	Bodies.bPlaces = Fields.Contains(TEXT("places"));
	Writer.bPlacesOn = Fields.Contains(TEXT("places-on"));
	Writer.bMovesOn = Fields.Contains(TEXT("moves-on"));
	Bodies.bShifts = Fields.Contains(TEXT("shifts"));
	FString Out = TEXT("// Generated from a level's simulated Actors by the Cheetah plugin. Do not edit: edit the level.\n"
		"component PurrLevelActor { long Which; }\n");
	// An opened level's World Settings are the match's, and a streamed one's aren't, as in Unreal (compiler/unreal/killz.inc)
	const TCHAR* const Bounds = Writer.bPhysics ? TEXT(", mut UnrealWorldBounds purrBounds") : TEXT("");
	auto KillZ = [&Writer](UWorld* Of) -> FString
	{
		const AWorldSettings* Settings = Writer.bPhysics ? Of->GetWorldSettings() : nullptr;
		return Settings ? FString::Printf(TEXT("    purrBounds.killZ = %.9g;\n"), Settings->AreWorldBoundsChecksEnabled() ? Settings->KillZ : -MAX_FLT) : FString();
	};
	// A match can begin in another of its levels (UPurrMatch::SayOpening): this one's Actors aren't in that one
	Out += Opened.IsEmpty() ? Fill(Writer, Level, FString::Printf(TEXT("PurrLevel(with Main%s)"), Bounds), *KillZ(Level))
		: Fill(Writer, Level, FString::Printf(TEXT("PurrLevel(with Main, UnrealOpening opening%s)"), Bounds), *(TEXT("    if (opening.level > 0) return;\n") + KillZ(Level)));
	FPurrLevelText Text;
	auto Stop = [&Text](const FString& Why) { Text.Errors.Emplace(Why); Text.bGood = false; };
	// Each level simulated code opens or streams, a scene of the match
	auto FillNamed = [&](const FString& Named, const FString& Head, const TCHAR* Does, const bool bOpens)
	{
		const FString Path = LevelPath(Named);
		if (Path.IsEmpty())
		{
			Stop(FString::Printf(TEXT("The project's simulated code %s the level %s, and the project has no level of that name. Name a level the Content Browser has, as \"Level2\" or \"/Game/Maps/Level2\"."), Does, *Named));
			return;
		}
		if (Path == UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName()))
		{
			Out += Fill(Writer, Level, Head, bOpens ? *KillZ(Level) : TEXT(""));
			return;
		}
		const FPurrLevel Other(Path);
		if (!Other.World())
		{
			Stop(FString::Printf(TEXT("Can't load the level %s, which the project's simulated code %s. Open it in the editor to see why, and press Play again."), *Path, Does));
			return;
		}
		Out += Fill(Writer, Other.World(), Head, bOpens ? *KillZ(Other.World()) : TEXT(""));
	};
	for (const TPair<FString, FString>& One : Opened)
	{
		FillNamed(One.Value, FString::Printf(TEXT("PurrLevel%s(with UnrealLevel%s%s)"), *One.Key, *One.Key, Bounds), TEXT("opens"), true);
	}
	for (const TPair<FString, FString>& One : Streamed)
	{
		Writer.Stream = FCString::Atoi(*One.Key);
		FillNamed(One.Value, FString::Printf(TEXT("PurrStream%s(with UnrealStream%s)"), *One.Key, *One.Key), TEXT("streams"), false);
		Writer.Stream = 0;
	}
	if (Out.Contains(PurrJoints::Asks, ESearchCase::CaseSensitive))
	{
		Out += PurrJoints::Heard;
	}
	if (Writer.bStreams)
	{
		Out += TEXT("component PurrStreamActor { long Which; int stream; }\n");
	}
	const FPurrAssetRows Assets(Fields); // Before the prefabs, which they may name too
	Out += Writer.Rows(Assets);
	for (const FPurrAssetRows::FKind& Kind : Assets.Kinds)
	{
		for (const FPurrAssetRows::FRow& One : Kind.Rows)
		{
			Text.Lines.Add(FString::Printf(TEXT("row\t%s\t%s"), *Kind.Name, *One.Path));
		}
	}
	for (const FString& Missing : Assets.Missing)
	{
		Stop(FString::Printf(TEXT("Unreal has no class %s, whose data assets the project's C++ reads. Build the project in your IDE, and press Play again."), *Missing));
	}
	if (Ground)
	{
		Ground->Writes(TEXT("*")); // The code's, which its `spawns` lines say whose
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
		Writer.bBodies |= FPurrBodies::Any(Class);
		Actions.Take(Class->GetDefaultObject());
		Declared.Add(Writer.Declare(Class));
		SayReplicated(Class, Text);
		FPurrIgnored::OfClass(*Class, Bodies.Ignored);
		Text.Lines.Add(FString::Printf(TEXT("prefab\t%s\t%s"), *Writer.Prefab(Class), *Class->GetPathName()));
	}
	for (const FString& Why : Writer.Errors)
	{
		Stop(Why);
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
	if (Writer.bBodies)
	{
		Writer.Ships.Add(Physics);
	}
	if (Bodies.bCentered)
	{
		Writer.Ships.Add(Centered);
	}
	if (!Writer.Ships.Contains(Avoidance) && !Fields.Contains(TEXT("avoids\ton")))
	{
		Writer.Warnings.Append(Unavoided);
		Writer.Warnings.Append(Writer.Unavoided);
	}
	if (Blocks)
	{
		Blocks->SayStill();
		if (Blocks->bNeeds)
		{
			Writer.Ships.Add(Obstacles);
		}
		Writer.Warnings.Append(Blocks->Warnings);
		for (const FString& Why : Blocks->Errors)
		{
			Stop(Why);
		}
	}
	if (Links)
	{
		Links->End();
		if (Links->bNeeds)
		{
			Writer.Ships.Add(Ways);
		}
		Writer.Warnings.Append(Links->Warnings);
	}
	Text.Needs = MoveTemp(Writer.Ships);
	Text.Errors.Append(Writer.Warnings);
	Text.Purr = Out + FString::Join(Declared, TEXT("")) + Bodies.Assets() + Bodies.Parts() + Curves.Text() + Actions.Text();
	Text.Files = MoveTemp(Bodies.Files);
	Text.Lines.Append(Curves.Lines());
	Text.Lines.Append(Writer.PlainLines);
	if (Animators)
	{
		Text.Purr += Animators->Text();
		Text.Lines.Append(Animators->Lines);
		Text.Files.Append(MoveTemp(Animators->Files));
		Text.Errors.Append(Animators->Errors);
		Text.bGood &= Animators->bGood;
		Bodies.Ignored.Append(Animators->Ignored);
	}
	Bodies.SayIgnored(Text.Errors);
	if (Ground)
	{
		Text.Purr += Ground->Text();
		Text.Lines.Append(Ground->Lines);
		Text.Files.Append(MoveTemp(Ground->Files));
		Text.Errors.Append(Ground->Errors);
		Text.bGood &= Ground->bGood;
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

// A tag the code asks for on what the match hasn't got, where it's never found: said once a tag
void SayTagged(const TMap<FName, FString>& Asked, const UWorld* Level, const TMap<const AActor*, FString>& Names)
{
	TMap<FName, TArray<const AActor*>> Has;
	for (TActorIterator<AActor> Actor(Level); Asked.Num() && Actor; ++Actor)
	{
		for (const FName& Tag : Actor->IsA<ASimulatedActor>() || Names.Contains(*Actor) ? TArray<FName>() : Actor->Tags)
		{
			if (Asked.Contains(Tag))
			{
				Has.FindOrAdd(Tag).AddUnique(*Actor);
			}
		}
	}
	for (const TPair<FName, TArray<const AActor*>>& Each : Has)
	{
		const FString First = Each.Value[0]->GetActorNameOrLabel();
		UE_LOG(LogPurr, Warning, TEXT("%s the tag %s, which simulated code asks for, but %s in the match, so it finds none there. Make its class derive from ASimulatedActor, set a UPROPERTY that simulated code reads to it, or take the tag off."),
			Each.Value.Num() > 1 ? *FString::Printf(TEXT("%s and %d more have"), *First, Each.Value.Num() - 1) : *(First + TEXT(" has")), *Each.Key.ToString(), Each.Value.Num() > 1 ? TEXT("aren't") : TEXT("isn't"));
	}
}

// While it is one, each Purr Player Spawner with no points of its own has the level's Player Starts, in the order of their names
struct FPlayerStarts
{
	FPlayerStarts(UWorld* Level, TArray<FPurrSaid>& Warnings)
	{
		TArray<const APlayerStart*> Starts;
		for (TActorIterator<APurrPlayerSpawner> Spawner(Level); Spawner; ++Spawner)
		{
			if (!Spawner->PlayerClass)
			{
				const FString Why = FString::Printf(TEXT("%s has no Player Class, so it spawns nobody. Choose one in its Details."), *Spawner->GetActorNameOrLabel());
				if (!Warnings.ContainsByPredicate([&Why](const FPurrSaid& One) { return One.Text == Why; }))
				{
					Warnings.Emplace(Why, false);
				}
			}
			if (Spawner->SpawnPoints.IsEmpty())
			{
				Filled.Add(*Spawner);
			}
		}
		for (TActorIterator<APlayerStart> Start(Level); Filled.Num() && Start; ++Start)
		{
			Starts.Add(*Start);
		}
		Starts.Sort([](const APlayerStart& A, const APlayerStart& B) { return A.GetName() != B.GetName() ? A.GetName() < B.GetName() : A.GetPathName() < B.GetPathName(); });
		for (APurrPlayerSpawner* Spawner : Filled)
		{
			for (const APlayerStart* Start : Starts)
			{
				Spawner->SpawnPoints.Add(Start->GetActorTransform().GetRelativeTransform(Spawner->GetActorTransform()));
			}
		}
	}
	~FPlayerStarts()
	{
		for (APurrPlayerSpawner* Spawner : Filled)
		{
			Spawner->SpawnPoints.Empty();
		}
	}
	UE_NONCOPYABLE(FPlayerStarts);

	TArray<APurrPlayerSpawner*> Filled;
};

// Where what `Root` is attached to stands, where that's an Actor the match doesn't have, as code asks for a place on it: in the
// level, or on `On`, the first above that the match has. One of another size alone matters to code that only moves an Actor
// along its own axes
FString LevelParent(const FLevelWriter& Writer, const USceneComponent& Root, const AActor* On)
{
	const USceneComponent* Above = Root.GetAttachParent();
	if (!(Writer.bPlacesOn || Writer.bMovesOn) || !Above || Above->GetOwner() == On || Above->GetOwner()->IsEditorOnly() || Root.IsUsingAbsoluteRotation() || Root.IsUsingAbsoluteScale())
	{
		return FString();
	}
	FTransform At = Above->GetSocketTransform(Root.GetAttachSocketName());
	if (On)
	{
		At = At.GetRelativeTransform(On->GetActorTransform());
	}
	if (At.Equals(FTransform::Identity, 0) || (!Writer.bPlacesOn && At.GetScale3D() == FVector::OneVector))
	{
		return FString();
	}
	return FString::Printf(TEXT("PlainParents.Parent { at = %s, turn = %s, scale = %s }"), *Writer.Vector(At.GetLocation()), *Writer.Turn(At.GetRotation()), *Writer.Vector(At.GetScale3D()));
}

// What the level has attached to what: each Actor to the first above it that the match has, where it stands
FString Attachments(FLevelWriter& Writer, const TArray<TPair<const AActor*, FString>>& Spawns)
{
	FString Out;
	const auto TypeOf = [](const AActor* Actor) { return Purr::CodeName(Actor->IsA<ASimulatedActor>() ? *Actor->GetClass() : *ASimulatedActor::StaticClass()); };
	for (const TPair<const AActor*, FString>& Spawn : Spawns)
	{
		const AActor* On = Spawn.Key->GetAttachParentActor();
		while (On && !Writer.Names.Contains(On))
		{
			On = On->GetAttachParentActor();
		}
		const USceneComponent* Root = Spawn.Key->GetRootComponent();
		if (!Root || Root->IsUsingAbsoluteLocation() || FPurrBodies::Simulates(Spawn.Key))
		{
			continue;
		}
		if (const FString Parent = LevelParent(Writer, *Root, On); !Parent.IsEmpty())
		{
			Out += FString::Printf(TEXT("    Entity<%s>(%s).Add(%s);\n"), *TypeOf(Spawn.Key), *Writer.Names[Spawn.Key], *Parent);
			Writer.Pointed.Add(Spawn.Key);
			Writer.Ships.Add(LevelParents);
		}
		if (!On)
		{
			continue;
		}
		if (Root->IsUsingAbsoluteRotation() || Root->IsUsingAbsoluteScale())
		{
			UE_LOG(LogPurr, Warning, TEXT("%s is attached to %s with a rotation or a scale of its own, and in the match it turns and scales with it. Set its root's Rotation and Scale to Relative, or turn it back in a SIMULATE() method."),
				*Spawn.Key->GetActorNameOrLabel(), *On->GetActorNameOrLabel());
		}
		Out += FString::Printf(TEXT("    Entity<%s>(%s).SetParent(Entity<%s>(%s));\n"), *TypeOf(Spawn.Key), *Writer.Names[Spawn.Key], *TypeOf(On), *Writer.Names[On]);
		Writer.Pointed.Add(Spawn.Key);
		Writer.Pointed.Add(On);
		Writer.Ships.Add(Attached);
	}
	return Out;
}

// The level's Actors `All`, and those they bring, each with its Spawn: one that points at another comes after it. Each is
// written once, however many wait for others
TArray<TPair<const AActor*, FString>> InOrder(FLevelWriter& Writer, TArray<const AActor*> All)
{
	TArray<FString> Texts;
	TArray<TArray<const AActor*>> At, Missed; // What each points at, and what it does that the match didn't have as it was written
	const auto Write = [&](int32 i)
	{
		Writer.Ahead.Reset();
		Writer.Missed.Reset();
		Texts[i] = Writer.Spawn(All[i]);
		At[i] = Writer.Ahead;
		Missed[i] = Writer.Missed;
		All.Append(MoveTemp(Writer.Found)); // Those it was the first to point at
		Writer.Found.Reset();
	};
	Writer.bAll = true;
	while (Texts.Num() < All.Num())
	{
		for (int32 i = Texts.Num(); i < All.Num(); i++)
		{
			Texts.AddDefaulted();
			At.AddDefaulted();
			Missed.AddDefaulted();
			Write(i);
		}
		for (int32 i = 0; i < Texts.Num(); i++)
		{
			if (Missed[i].ContainsByPredicate([&Writer](const AActor* One) { return Writer.Names.Contains(One); }))
			{
				Write(i); // Another brought it since
			}
		}
	}
	Writer.bAll = false;

	const int32 Count = All.Num();
	TMap<const AActor*, int32> Numbers;
	Numbers.Reserve(Count);
	for (int32 i = 0; i < Count; i++)
	{
		Numbers.Add(All[i], i);
	}
	TArray<TArray<int32>> Waiting; // For each. One that points at itself waits for good
	TArray<int32> Waits;           // How many each waits for
	Waiting.SetNum(Count);
	Waits.SetNumZeroed(Count);
	TArray<int32> Now, Next; // Heaps: those that wait for none, in this round through the list and the one after it
	for (int32 i = 0; i < Count; i++)
	{
		for (const AActor* Other : At[i])
		{
			Waiting[Numbers[Other]].Add(i);
		}
		Waits[i] = At[i].Num();
		if (!Waits[i])
		{
			Now.HeapPush(i);
		}
	}
	TArray<TPair<const AActor*, FString>> Out;
	Out.Reserve(Count);
	for (int32 First = 0; Out.Num() < Count;)
	{
		if (Now.IsEmpty())
		{
			Swap(Now, Next);
		}
		int32 i = 0;
		const bool bLoop = Now.IsEmpty();
		if (bLoop)
		{
			while (Writer.Written.Contains(All[First]))
			{
				First++;
			}
			i = First;
			Writer.Ahead.Reset();
			Texts[i] = Writer.Spawn(All[i]);
			UE_LOG(LogPurr, Error, TEXT("%s points at %s, which points back at it or at itself, and the match can't start with that yet. Leave one of the two empty in the level, and set it in an ON(Spawned) method."),
				*All[i]->GetActorNameOrLabel(), *Writer.Ahead[0]->GetActorNameOrLabel());
		}
		else
		{
			Now.HeapPop(i);
			Writer.Pointed.Append(At[i]);
		}
		Writer.Written.Add(All[i]);
		Out.Emplace(All[i], MoveTemp(Texts[i]));
		for (const int32 One : Waiting[i])
		{
			if (--Waits[One] == 0 && !Writer.Written.Contains(All[One]))
			{
				(bLoop || One > i ? Now : Next).HeapPush(One);
			}
		}
	}
	return Out;
}

// One level's simulated Actors, spawned as its scene of the match begins
FString Fill(FLevelWriter& Writer, UWorld* Level, const FString& Head, const TCHAR* First)
{
	const FPurrWhole Whole(Level, Writer.bPhysics, Writer.Ground != nullptr);
	const FPlayerStarts Starts(Level, Writer.Warnings);
	TMap<const AActor*, FString>& Names = const_cast<TMap<const AActor*, FString>&>(Writer.Names);
	Names.Reset();
	Writer.Written.Reset();
	Writer.Pointed.Reset();
	Writer.Plains.Reset();
	Writer.Found.Reset();
	Writer.Level = Level;
	Writer.Bodies.Own.Reset();
	TArray<const AActor*> Left;
	for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
	{
		if (FPurrWhole::Begins(**Actor))
		{
			Left.Add(*Actor);
			Writer.Actions->Take(*Actor);
			continue;
		}
		UE_LOG(LogPurr, Warning, TEXT("%s isn't in the match: it's on a Data Layer that isn't activated as the level opens. Take it off the layer, or spawn it with Match::Spawn when it's wanted."), *Actor->GetActorNameOrLabel());
	}
	Writer.bBodies |= FPurrBodies::Any(Level);
	// The same level is the same text, so nothing is built again for it
	Left.Sort([](const AActor& A, const AActor& B) { return A.GetName() != B.GetName() ? A.GetName() < B.GetName() : A.GetPathName() < B.GetPathName(); });
	for (const AActor* Actor : Left)
	{
		Names.Add(Actor, FString::Printf(TEXT("purrActor%d"), Names.Num()));
	}
	FString Out = TEXT("event(EarlySpawned) ") + Head + TEXT("\n{\n") + First + (Writer.Ground ? Writer.Ground->Of(Level, Writer.Stream != 0) : FString()); // There before who walks it
	for (const AActor* Actor : Writer.Links ? Writer.Links->Of(*Level) : TArray<const AActor*>())
	{
		if (!Names.Contains(Actor)) // On another of these
		{
			Writer.Bring(Actor, nullptr);
		}
	}
	Left.Append(MoveTemp(Writer.Found));
	Writer.Found.Reset();
	const TArray<TPair<const AActor*, FString>> Spawns = InOrder(Writer, MoveTemp(Left));
	if (Writer.Blocks)
	{
		Writer.Blocks->SayStill(Level);
	}
	if (Writer.Links)
	{
		Writer.Links->Check(*Level);
	}
	SayTagged(Writer.Tags, Level, Names);
	const FString On = Attachments(Writer, Spawns), Joints = Writer.bPhysics ? PurrJoints::Write(Level, Names, Writer.Pointed, Writer.Bodies.bConstraints, Writer.Bodies.Own, Writer.Bodies.Ignored) : FString();
	for (const TPair<const AActor*, FString>& Spawn : Spawns)
	{
		Out += TEXT("    ") + (Writer.Pointed.Contains(Spawn.Key) ? TEXT("Entity ") + Names[Spawn.Key] + TEXT(" = ") : FString()) + Spawn.Value + TEXT(";\n");
	}
	return Out + On + Joints + (Writer.bPhysics ? Writer.Bodies.Scenery(Level, Whole) : FString()) + TEXT("}\n");
}
}

FString FPurrBuild::PlayWords()
{
	return UPurrMatch::bOptimized ? TEXT(" --dev -O3") : TEXT(" --dev");
}

bool FPurrBuild::Build(UWorld* Level)
{
	const FString Place = FPaths::ProjectIntermediateDir();
	return Build(Level, Place / TEXT("PurrSource"), Place / TEXT("PurrBlueprints"), FPaths::GetPath(UPurrMatch::LevelFile()), PlayWords());
}

bool FPurrBuild::BuildServer(UWorld* Level, const FString& Program, bool bPackaged, bool bLinux)
{
	const FString Place = FPaths::ProjectIntermediateDir() / TEXT("PurrServer") / UPurrMatch::StagedName(Level->GetOutermost()->GetName()), Whole = FPaths::ConvertRelativePathToFull(Program);
	const FString How = FString(bPackaged ? TEXT(" --release") : TEXT(" --dev")) + (bLinux ? TEXT(" ") + FPurrTarget::Find(TEXT("linux"))->Flag : FString());
	return Build(Level, Place / TEXT("Source"), Place / TEXT("Blueprints"), Place / TEXT("Built"), How, Whole) && FPurrServerAuth::Place(Whole, bPackaged, bLinux);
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
	const FPurrWhole Held(Level);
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

bool FPurrBuildRun::Start(const FString& InPurr, UWorld* InLevel, const FString& InFrom, const FString& InDrawn, const FString& InTo, const FString& InHow, const FString& InServer)
{
	Server = InServer;
	Purr = InPurr;
	Level = InLevel;
	From = InFrom;
	Drawn = InDrawn;
	To = InTo;
	How = InHow;
	if (!Blueprints.Write({ InLevel }, Drawn))
	{
		return false;
	}
	const FString Library = IPluginManager::Get().FindPlugin(TEXT("Purr"))->GetBaseDir() / TEXT("Source/Purr/Simulated"); // What is simulated C++ of the plugin's own
	const UPurrSettings& Game = *GetDefault<UPurrSettings>(); // Held to what purr takes, as DefaultGame.ini may say anything
	FString Flags = FString::Printf(TEXT(" --tick-rate %d --max-players %d --timeout %d"), FMath::Clamp(Game.TickRate, 1, 1000), FMath::Clamp(Game.MaxPlayers, 1, 65536), FMath::Clamp(Game.Timeout, 2, 3600));
	if (Game.LateJoiners != EPurrLateJoiners::Checked)
	{
		Flags += Game.LateJoiners == EPurrLateJoiners::AlwaysChecked ? TEXT(" --late-joiners always") : TEXT(" --late-joiners never");
	}
	else
	{
		Flags += FString::Printf(TEXT(" --late-joiners %d"), FMath::Clamp(Game.LateJoinLimit, 1, 3600));
	}
	if (Game.bHostMigration && Game.HostingMode == EPurrHostingMode::PlayerHosted)
	{
		Flags += TEXT(" --host-migration");
	}
	if (!Game.bPropagateOwnership)
	{
		Flags += TEXT(" --owners-alone");
	}
	if (Game.MaxRewind > 0)
	{
		Flags += FString::Printf(TEXT(" --max-rewind %f"), Game.MaxRewind);
	}
	if (Game.Prediction != EPurrPrediction::Rollback)
	{
		Flags += Game.Prediction == EPurrPrediction::Delay ? TEXT(" --prediction delay") : TEXT(" --prediction owned");
	}
	else if (Game.PredictionRange > 0) // The others take no range
	{
		Flags += FString::Printf(TEXT(" --prediction-range %f"), Game.PredictionRange);
	}
	if (!Game.bEarlyInputs)
	{
		Flags += TEXT(" --no-early-inputs");
	}
	FString Channels; // Which are kinds of object, as Project Settings > Collision has them
	for (int32 Channel = 0; FPurrBodies::Objects() >> Channel; Channel++)
	{
		Channels += FPurrBodies::Objects() >> Channel & 1 ? (Channels.IsEmpty() ? TEXT(" --object-channels ") : TEXT(",")) + FString::FromInt(Channel) : FString();
	}
	Flags += Channels;
	Flags += FString::Printf(TEXT(" --max-angular-velocity %.9g"), FMath::Min(FMath::Abs(UPhysicsSettings::Get()->MaxAngularVelocity), 1e9f));
	FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	FPaths::NormalizeDirectoryName(Project); // A \ or a / before the quote would be its own on Windows
	Lowers = FString::Printf(TEXT(" -o \"%s\" --title \"%s\" --level \"%s\" --library \"%s\" --project \"%s\" --gravity %.9g%s"), *From,FApp::GetProjectName(), *FPackageName::GetShortName(InLevel->GetOutermost()), *FPaths::ConvertRelativePathToFull(Library), *Project,
		InLevel->GetGravityZ(), *Flags);
	if (FPurrShared::HasPackages())
	{
		How += FString::Printf(TEXT(" --project-packages \"%s\""), *Project);
	}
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
		}
		if (const UPurrCharacterMovement* Movement = Actor->FindComponentByClass<UPurrCharacterMovement>(); Movement && Movement->bUseRVOAvoidance)
		{
			Asked.Add(Avoidance);
		}
	}
	return Lower();
}

bool FPurrBuildRun::Lower()
{
	FString Source = FPurrBuild::SourceFolder();
	if (!FPaths::DirectoryExists(Source)) // A project of Blueprints alone has none, and purr takes a folder that's there
	{
		Source = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrNoSource"));
		IFileManager::Get().MakeDirectory(*Source, true);
	}
	FString Words = FString::Printf(TEXT("unreal \"%s\""), *Source) + (Blueprints.HasAny() ? FString::Printf(TEXT(" \"%s\""), *Drawn) : FString()) + Lowers;
	bAgain = false;
	for (const FString& One : Asked)
	{
		Words += One == Animator ? FString(TEXT(" --animator")) : One == LifeSpan ? FString(TEXT(" --life-spans")) : One == Physics ? FString(TEXT(" --physics"))
			: One == Attached ? FString(TEXT(" --attached")) : One == LevelParents ? FString(TEXT(" --level-parents")) : One == Centered ? FString(TEXT(" --centered")) : One == Constraint ? FString(TEXT(" --constraints"))
			: One == Avoidance ? FString(TEXT(" --avoidance")) : One == Obstacles ? FString(TEXT(" --obstacles")) : One == Ways ? FString(TEXT(" --links")) : TEXT(" --library-class ") + One;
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
	const bool bDid = Program.End(Blueprints);
	if (!bLast && Program.Reads().Num()) // The lowering's, also where it refused some of it
	{
		FPurrBuild::Reads.Reset();
	}
	for (const FPurrRead& One : Program.Reads()) // ...and the library's
	{
		FPurrBuild::Reads.AddUnique(One);
	}
	if (!bDid)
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
	bRuns = Program.Start(Purr, Server.IsEmpty() ? FString::Printf(TEXT("unity \"%s\" -o \"%s\"%s"), *From, *To, *How)
		: FString::Printf(TEXT("build \"%s\" --server --embedded-clients -o \"%s\"%s"), *From, *Server, *How));
	return bRuns;
}

// Animations' poses, meshes' triangles and Landscapes' heights, those that changed alone: purr reads one again where it's
// newer. What the level hasn't any more goes
bool FPurrBuildRun::WriteFiles(const TMap<FString, TArray<uint8>>& Files) const
{
	for (const TCHAR* Folder : { TEXT("clips"), TEXT("meshes") })
	{
		TArray<FString> There;
		IFileManager::Get().FindFiles(There, *(From / Folder / TEXT("*")), true, false);
		for (const FString& One : There)
		{
			if (!Files.Contains(FString(Folder) / One))
			{
				IFileManager::Get().Delete(*(From / Folder / One), false, true, true);
			}
		}
	}
	for (const TCHAR* Name : { TEXT("animators.purrbake"), TEXT("animators.purrbake.map"), TEXT("navmeshes.purrbake"), TEXT("navmeshes.purrbake.map") })
	{
		if (!Files.Contains(Name))
		{
			IFileManager::Get().Delete(*(From / Name), false, true, true);
		}
	}
	for (const TPair<FString, TArray<uint8>>& One : Files)
	{
		const FString Path = From / One.Key;
		// Meshes and terrains are named by the 128-bit hash of their bytes, so one already there of the same size needn't be read back
		if (One.Key.StartsWith(TEXT("meshes/")) && IFileManager::Get().FileSize(*Path) == One.Value.Num())
		{
			continue;
		}
		TArray<uint8> Had;
		if (!(FFileHelper::LoadFileToArray(Had, *Path, FILEREAD_Silent) && Had == One.Value) && !FFileHelper::SaveArrayToFile(One.Value, *Path))
		{
			return false;
		}
	}
	return true;
}

bool FPurrBuildRun::WriteOthers(UWorld* World, const TArray<FString>& Fields)
{
	TArray<TUniquePtr<FPurrLevel>> Others;
	TArray<UWorld*> Worlds = { World };
	bool bMore = false;
	for (const FString& Path : LevelsNamed(Fields))
	{
		if (Path == UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()))
		{
			continue;
		}
		UWorld* const One = Others.Add_GetRef(MakeUnique<FPurrLevel>(Path))->World(); // LevelText says why one can't be loaded
		if (One)
		{
			Worlds.Add(One);
			bMore |= !Blueprints.Knows(One);
		}
	}
	if (!bMore)
	{
		return true;
	}
	bAgain = true; // Their graphs may name levels that no other does
	Blueprints = FPurrBlueprints();
	return Blueprints.Write(Worlds, Drawn);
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
	if (!WriteOthers(World, Fields))
	{
		return false;
	}
	if (bAgain)
	{
		return true;
	}
	// What it asks of Animation Blueprints, with the line that does, is for the bake alone: a match is told by its fields
	TArray<FString> Asks;
	FFileHelper::LoadFileToStringArray(Asks, *(From / TEXT("game.asks")));
	Asks.Append(Fields);
	const FPurrLevelText Text = FPurrBuild::LevelText(World, Asks, Blueprints.NamedCurves());
	// What the project's code never names isn't in the match yet, as a Purr Character Movement added to an Actor in the level
	FString Lowered;
	FFileHelper::LoadFileToString(Lowered, *(From / TEXT("game.purr")));
	for (const FString& One : Text.Needs)
	{
		const bool bHas = One == Physics || One == Attached || One == LevelParents || One == Avoidance || One == Obstacles || One == Ways ? Fields.Contains(One) : Lowered.Contains(TEXT("component ") + One + TEXT("\n"), ESearchCase::CaseSensitive);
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
	for (const FPurrSaid& One : Text.Errors)
	{
		if (!Blueprints.Say(One))
		{
			One.Log();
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
