#include "Simulated.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Curves/CurveBase.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Hash/CityHash.h"
#include "InputAction.h"
#include "PurrAssets.h"
#include "PurrCurves.h"
#include "PurrCuts.h"
#include "PurrGiven.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrWheel.h"
#include "WorldPartition/ActorInstanceGuids.h"

void Purr::OnlySimulated(const TCHAR* What)
{
	UE_LOG(LogPurr, Error, TEXT("%s is for simulated code: call it from a SIMULATE, ON or COMMAND method, or what they call, not from Tick, BeginPlay or a constructor."), What);
}

bool FMatchTask::IsRunning() const
{
	Purr::OnlySimulated(TEXT("FMatchTask::IsRunning"));
	return false;
}

void FMatchTask::Cancel()
{
	Purr::OnlySimulated(TEXT("FMatchTask::Cancel"));
}

bool FMatchMesh::IsValid() const
{
	const int32 Count = Vertices.Num();
	const auto Fits = [Count](int32 Of) { return !Of || Of == Count; };
	return Indices.Num() % 3 == 0 && Fits(Normals.Num()) && Fits(Tangents.Num()) && Fits(UVs.Num())
		&& !Indices.ContainsByPredicate([Count](int32 Index) { return Index < 0 || Index >= Count; })
		&& !Vertices.ContainsByPredicate([](const FVector& Point) { return Point.ContainsNaN(); });
}

TArray<int32> FMatchMesh::GetTriangles() const
{
	TArray<int32> Out = Indices;
	for (int32 i = 0; i + 2 < Out.Num(); i += 3)
	{
		Swap(Out[i + 1], Out[i + 2]);
	}
	return Out;
}

TArray<FVector> FPurrWay::Points(bool bGoes) const
{
	TArray<FVector> Out;
	for (const FVector& Corner : Route.Corners)
	{
		if (!bGoes) break;
		const FVector At = GroundRotation.RotateVector(Corner) + GroundPosition;
		Out.Emplace(At.X * 100, At.Z * 100, At.Y * 100);
	}
	for (const FPurrLeg& Leg : Route.Ahead)
	{
		for (const FVector& Corner : Leg.Corners)
		{
			if (!bGoes) break;
			const FVector At = Leg.Rotation.RotateVector(Corner) + Leg.Position;
			Out.Emplace(At.X * 100, At.Z * 100, At.Y * 100);
		}
	}
	return Out;
}

void Purr::PackActor(FArgument& To, const ASimulatedActor* Actor)
{
	const uint64 Key[2] = { Actor ? Actor->Birth : 0, Actor ? Actor->Lineage : 0 };
	To.Add(Key);
}

void Purr::PackActor(FArgument& To, const AActor* Actor)
{
	const ASimulatedActor* Own = Cast<ASimulatedActor>(Actor);
	if (Own || !Actor)
	{
		PackActor(To, Own);
		return;
	}
	const UGameInstance* Game = Actor->GetGameInstance();
	const UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	const FPurrEntity Is = Match ? Match->GetEntityOf(Actor) : FPurrEntity{};
	if (!Is.Birth && !Is.Lineage)
	{
		UE_LOG(LogPurr, Error, TEXT("The match has no %s, so it's sent as none: its class isn't simulated, and no UPROPERTY that simulated code reads is set to it in the level. Set one to it, or derive its class from ASimulatedActor."), *Actor->GetActorNameOrLabel());
	}
	const uint64 Key[2] = { Is.Birth, Is.Lineage };
	To.Add(Key);
}

void Purr::PackActor(FArgument& To, const USimulatedComponent* Part)
{
	PackActor(To, ActorOf(Part));
}

void Purr::PackActor(FArgument& To, const UPurrWheelComponent* Wheel)
{
	const uint64 Key[2] = { Wheel ? Wheel->Birth : 0, Wheel ? Wheel->Lineage : 0 };
	To.Add(Key);
}

static void PackAsset(Purr::FArgument& To, const UObject* Asset)
{
	int32 Number;
	if (!FPurrAssets::Number(Asset, Number))
	{
		UE_LOG(LogPurr, Error, TEXT("The match has no %s, so it's sent as none. The match has the %s saved in the project's Content as it was built: pick one of those, or build the match again if it's new."), *Asset->GetName(), Asset->IsA<UCurveBase>() ? TEXT("curves") : Asset->IsA<UDataTable>() ? TEXT("Data Tables") : TEXT("data assets"));
	}
	To.Add(Number);
}

void Purr::PackActor(FArgument& To, const UDataAsset* Asset)
{
	PackAsset(To, Asset);
}

void Purr::PackActor(FArgument& To, const UDataTable* Table)
{
	PackAsset(To, Table);
}

void Purr::PackActor(FArgument& To, const UCurveBase* Curve)
{
	PackAsset(To, Curve);
}

void Purr::PackCurve(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay)
{
	int32 Number;
	if (!FPurrAssets::Number(Struct, Value, Number) && bSay)
	{
		const UCurveBase* Its = FPurrCurve(Struct, Value).Object;
		UE_LOG(LogPurr, Error, TEXT("The match has no curve like this %s%s, so it's sent as none. The match has the curves saved in the project's Content and drawn in Details as it was built: send one of those, or a number that says which."),
			*Struct.GetStructCPPName(), Its ? *(TEXT(", ") + Its->GetName()) : TEXT(""));
	}
	To.Add(Number);
}

void Purr::PackObject(FArgument& To, const UClass* Type, const UObject* Object)
{
	if (const UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(Object))
	{
		PackActor(To, Wheel);
	}
	else if (IsAsset(Type))
	{
		PackAsset(To, Object);
	}
	else if (const AActor* Actor = Cast<AActor>(Object))
	{
		PackActor(To, Actor);
	}
	else PackActor(To, ActorOf(Object));
}

void Purr::PackInterface(FArgument& To, const UObject* Is)
{
	PackActor(To, ActorOf(Is));
}

void Purr::PackArea(FArgument& To, const UClass* Area)
{
	int32 Number;
	if (!FPurrAssets::Area(Area, Number))
	{
		UE_LOG(LogPurr, Error, TEXT("The match has no ground or link of the area %s, so it's sent as none."), *Area->GetName());
	}
	To.Add(Number);
}

static bool IsArea(const FProperty& Type)
{
	const FClassProperty* Class = CastField<FClassProperty>(&Type);
	return Class && Class->MetaClass && Class->MetaClass->IsChildOf(UNavAreaBase::StaticClass());
}

bool Purr::IsSimulated(const UClass* Class)
{
	return Class && (Class->IsChildOf(ASimulatedActor::StaticClass()) || Class->IsChildOf(USimulatedComponent::StaticClass()));
}

bool Purr::IsAsset(const UClass* Class)
{
	return Class && (Class->IsChildOf(UCurveBase::StaticClass()) || Class->IsChildOf(UDataTable::StaticClass()) || (Class->IsChildOf(UDataAsset::StaticClass()) && !Class->IsChildOf(UInputAction::StaticClass()))); // One of those is what a player does
}

bool Purr::IsPointedAt(const UClass* Class)
{
	return IsSimulated(Class) || IsAsset(Class) || (Class && (Class->IsChildOf(UPurrWheelComponent::StaticClass()) || Class->IsChildOf(AActor::StaticClass())));
}

UObject* Purr::AsInterface(ASimulatedActor* Actor, const UClass* Interface)
{
	if (!Actor || !Interface || Actor->GetClass()->ImplementsInterface(Interface))
	{
		return Interface ? Actor : nullptr;
	}
	for (UActorComponent* Part : Actor->GetComponents())
	{
		if (Part && Part->IsA<USimulatedComponent>() && Part->GetClass()->ImplementsInterface(Interface))
		{
			return Part;
		}
	}
	return nullptr;
}

void Purr::SetInterface(const FInterfaceProperty& Type, void* To, UObject* Is)
{
	FScriptInterface Value;
	Value.SetObject(Is);
	Value.SetInterface(Is ? Is->GetInterfaceAddress(Type.InterfaceClass) : nullptr); // Null where a Blueprint implements it
	Type.SetPropertyValue(To, Value);
}

const ASimulatedActor* Purr::ActorOf(const UObject* Object)
{
	const USimulatedComponent* Part = Cast<USimulatedComponent>(Object);
	return Part ? Part->GetOwner() : Cast<ASimulatedActor>(Object);
}

void Purr::PackText(FArgument& To, FName Name)
{
	PackText(To, NameText(Name));
}

void Purr::PackText(FArgument& To, const FString& Text)
{
	const FTCHARToUTF8 Bytes(*Text, Text.Len());
	To.Kind = FArgument::Text;
	To.Bytes.Append(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
	To.Size = uint32(Bytes.Length());
}

bool Purr::IsMath(const UScriptStruct* Struct)
{
	static const TSet<FName> Known = { NAME_Vector, NAME_Vector2D, NAME_Vector4, NAME_IntPoint, NAME_IntVector, NAME_Rotator, NAME_Quat };
	return Struct == FPlayerID::StaticStruct() || FPurrCurve::IsOne(Struct) || (Struct && Known.Contains(Struct->GetFName()));
}

// Those of Unreal's own link that the match has, in its order (compiler/unreal/links.inc)
static const FName LinkFields[] = { "Left", "Right", "LeftProjectHeight", "MaxFallDownLength", "SnapRadius", "SnapHeight", "bUseSnapHeight", "Direction", "SupportedAgents", "AreaClass" };

// Whether a list in a command can have such items: text and lists in one have no bound its count could set
static bool IsItem(const FProperty& Type)
{
	if (const FStructProperty* Link = CastField<FStructProperty>(&Type); Link && Link->Struct == FNavigationLink::StaticStruct()) return true;
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Type); Struct && !Purr::IsMath(Struct->Struct))
	{
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
		{
			if (!IsItem(**It)) return false;
		}
	}
	return !Type.IsA<FStrProperty>() && !Type.IsA<FNameProperty>() && !Type.IsA<FArrayProperty>();
}

bool Purr::IsSent(const FProperty& Type)
{
	if (Type.ArrayDim != 1) return false;
	if (Type.IsA<FInterfaceProperty>() || IsArea(Type)) return true;
	if (const FObjectProperty* Object = CastField<FObjectProperty>(&Type)) return IsPointedAt(Object->PropertyClass);
	if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type)) return IsItem(*Array->Inner) && IsSent(*Array->Inner);
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Type))
	{
		if (IsMath(Struct->Struct) || Struct->Struct == FNavigationLink::StaticStruct() || IsLoose(*Struct->Struct)) return true; // What of one the match has is purr's to say, as it lowers the command
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
		{
			if (!IsSent(**It)) return false;
		}
		return true;
	}
	return Type.IsA<FBoolProperty>() || Type.IsA<FEnumProperty>() || Type.IsA<FByteProperty>() || Type.IsA<FIntProperty>() || Type.IsA<FInt64Property>()
		|| Type.IsA<FFloatProperty>() || Type.IsA<FDoubleProperty>() || Type.IsA<FStrProperty>() || Type.IsA<FNameProperty>();
}

bool Purr::PackStruct(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay)
{
	if (Struct.GetFName() == NAME_LinearColor) // Purr's own Color there, no struct
	{
		To.Add(*static_cast<const FLinearColor*>(Value));
		return true;
	}
	To.Kind = FArgument::Struct;
	To.Bytes.Reset();
	To.Parts.Reset(); // Keeping its memory: an input is set each frame
	if (&Struct == FNavigationLink::StaticStruct())
	{
		for (const FName& Name : LinkFields)
		{
			const FProperty* Field = Struct.FindPropertyByName(Name);
			PackValue(To.Parts.AddDefaulted_GetRef(), *Field, Field->ContainerPtrToValuePtr<void>(Value), bSay);
		}
		To.Count = uint32(To.Parts.Num());
		return true;
	}
	TArray<const UStruct*, TInlineAllocator<4>> Of; // The one it derives from first, as the match has their fields
	for (const UStruct* Each = &Struct; Each; Each = Each->GetSuperStruct()) Of.Insert(Each, 0);
	for (const UStruct* Each : Of)
	{
		for (TFieldIterator<FProperty> It(Each, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			if (IsLeft(*Each, **It)) continue;
			if (It->ArrayDim == 1 && PackValue(To.Parts.AddDefaulted_GetRef(), **It, It->ContainerPtrToValuePtr<void>(Value), bSay)) continue;
			UE_CLOG(bSay, LogPurr, Error, TEXT("A command can't take %s's %s, a %s. It takes numbers, bool, enums, FString, FName, vectors, rotators, players, simulated Actors, structs of those, and a TArray of all of them but text: send the rest as commands of their own."),
				*Struct.GetStructCPPName(), *It->GetName(), *It->GetCPPType());
			To.Parts.Reset();
			return false;
		}
	}
	To.Count = uint32(To.Parts.Num());
	return true;
}

bool Purr::PackStructs(FArgument& To, const UScriptStruct& Struct, const void* Items, int32 Count, int32 Stride)
{
	To = FArgument();
	To.Kind = FArgument::List;
	if (Struct.GetFName() == NAME_LinearColor)
	{
		for (int32 i = 0; i < Count; i++) To.Add(static_cast<const FLinearColor*>(Items)[i]);
		To.Count = uint32(Count);
		return true;
	}
	To.Parts.Reserve(Count);
	for (int32 i = 0; i < Count; i++)
	{
		if (!PackStruct(To.Parts.AddDefaulted_GetRef(), Struct, static_cast<const uint8*>(Items) + SIZE_T(i) * Stride))
		{
			To.Parts.Reset();
			return false;
		}
	}
	To.Count = uint32(Count);
	return true;
}

void Purr::SendCommand(const ASimulatedActor& To, const ANSICHAR* Method, TConstArrayView<FArgument> Arguments)
{
	// `...Named<void __cdecl AHero::Restart(...)>(void)` or `... [Method = &AHero::Restart]`
	FString Name = ANSI_TO_TCHAR(Method);
	const int32 From = FMath::Max(Name.Find(TEXT("Named<")), Name.Find(TEXT("Method = ")));
	int32 End = From;
	while (End < Name.Len() && !(Name[End] == ':' && Name[End + 1] == ':' && Name[FMath::Max(End - 1, 0)] != ' ')) End++;
	int32 Begin = End;
	while (Begin > 0 && (FChar::IsAlnum(Name[Begin - 1]) || Name[Begin - 1] == '_')) Begin--;
	int32 Last = End + 2;
	while (Last < Name.Len() && (FChar::IsAlnum(Name[Last]) || Name[Last] == '_')) Last++;
	SendNamed(To, Name.Mid(Begin, End - Begin) + TEXT("_") + Name.Mid(End + 2, Last - End - 2), Arguments);
}

bool Purr::PackValue(FArgument& To, const FProperty& Type, const void* Value, bool bSay)
{
	const FEnumProperty* Enum = CastField<FEnumProperty>(&Type);
	const FByteProperty* Byte = CastField<FByteProperty>(&Type);
	if (const FBoolProperty* Bool = CastField<FBoolProperty>(&Type)) To.Add(uint8(Bool->GetPropertyValue(Value)));
	else if (Enum) To.Add(int32(Enum->GetUnderlyingProperty()->GetSignedIntPropertyValue(Value)));
	else if (Byte && Byte->Enum) To.Add(int32(Byte->GetPropertyValue(Value)));
	else if (Byte) To.Add(Byte->GetPropertyValue(Value));
	else if (const FIntProperty* Int = CastField<FIntProperty>(&Type)) To.Add(Int->GetPropertyValue(Value));
	else if (const FInt64Property* Long = CastField<FInt64Property>(&Type)) To.Add(Long->GetPropertyValue(Value));
	else if (const FFloatProperty* Float = CastField<FFloatProperty>(&Type)) To.Add(Float->GetPropertyValue(Value));
	else if (const FDoubleProperty* Double = CastField<FDoubleProperty>(&Type)) To.Add(Double->GetPropertyValue(Value));
	else if (const FStrProperty* Text = CastField<FStrProperty>(&Type)) PackText(To, Text->GetPropertyValue(Value));
	else if (const FNameProperty* Named = CastField<FNameProperty>(&Type)) PackText(To, NameText(*Named, Value));
	else if (const FObjectProperty* Object = CastField<FObjectProperty>(&Type); Object && IsPointedAt(Object->PropertyClass))
	{
		PackObject(To, Object->PropertyClass, Object->GetObjectPropertyValue(Value));
	}
	else if (IsArea(Type)) PackArea(To, Cast<UClass>(CastFieldChecked<FClassProperty>(&Type)->GetObjectPropertyValue(Value)));
	else if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(&Type)) PackInterface(To, Interface->GetPropertyValue(Value).GetObject());
	else if (const FStructProperty* Struct = CastField<FStructProperty>(&Type))
	{
		const FName Name = Struct->Struct->GetFName();
		if (Name == NAME_Vector) Pack(To, *static_cast<const FVector*>(Value));
		else if (Name == NAME_Vector2D) Pack(To, *static_cast<const FVector2D*>(Value));
		else if (Name == NAME_Vector4) Pack(To, *static_cast<const FVector4*>(Value));
		else if (Name == NAME_IntPoint) Pack(To, *static_cast<const FIntPoint*>(Value));
		else if (Name == NAME_IntVector) Pack(To, *static_cast<const FIntVector*>(Value));
		else if (Name == NAME_Rotator) Pack(To, *static_cast<const FRotator*>(Value));
		else if (Name == NAME_Quat) Pack(To, *static_cast<const FQuat*>(Value));
		else if (Struct->Struct == FPlayerID::StaticStruct()) Pack(To, *static_cast<const FPlayerID*>(Value));
		else if (Struct->Struct == FNavAvoidanceMask::StaticStruct()) Pack(To, *static_cast<const FNavAvoidanceMask*>(Value));
		else if (Struct->Struct == FNavAgentSelector::StaticStruct()) Pack(To, *static_cast<const FNavAgentSelector*>(Value));
		else if (FPurrCurve::IsOne(Struct->Struct)) PackCurve(To, *Struct->Struct, Value, bSay);
		else return PackStruct(To, *Struct->Struct, Value, bSay);
	}
	else if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type); Array && IsItem(*Array->Inner))
	{
		// A list of the project's structs: each item laid out by the match
		if (const FStructProperty* Inner = CastField<FStructProperty>(Array->Inner); Inner && !IsMath(Inner->Struct) && Inner->Struct != FNavAvoidanceMask::StaticStruct() && Inner->Struct != FNavAgentSelector::StaticStruct())
		{
			FScriptArrayHelper Items(Array, Value);
			return PackStructs(To, *Inner->Struct, Items.Num() ? Items.GetRawPtr(0) : nullptr, Items.Num(), Inner->GetElementSize());
		}
		FScriptArrayHelper Items(Array, Value);
		for (int32 i = 0; i < Items.Num(); i++)
		{
			if (!PackValue(To, *Array->Inner, Items.GetRawPtr(i)))
			{
				return false;
			}
		}
		To.Kind = FArgument::List;
		To.Count = uint32(Items.Num());
	}
	else return false;
	return true;
}

void Purr::SendNamed(const ASimulatedActor& To, const FString& Name, TConstArrayView<FArgument> Arguments)
{
	const UGameInstance* Game = To.GetGameInstance();
	UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	FString Why = TEXT("no match is running.");
	if (Match && Match->IsRunning())
	{
		FPurrEntity Entity;
		Entity.Birth = To.Birth;
		Entity.Lineage = To.Lineage;
		if (Match->GetActor(Entity) != &To)
		{
			Why = TEXT("the match has no such Actor now.");
		}
		else if (Match->Command(Entity, Name, Arguments, Why))
		{
			return;
		}
	}
	UE_LOG(LogPurr, Error, TEXT("Can't send %s to %s: %s"), *Name, *To.GetActorNameOrLabel(), *Why);
}

void Purr::SendNamed(const USimulatedComponent* Of, const TCHAR* Name, TConstArrayView<FArgument> Arguments)
{
	if (const ASimulatedActor* To = Of ? Of->GetOwner() : nullptr)
	{
		SendNamed(*To, Name, Arguments);
		return;
	}
	if (Of)
	{
		UE_LOG(LogPurr, Error, TEXT("Can't send %s: %s is on no simulated Actor. Call it on the one an ASimulatedActor of the running match has."), Name, *Of->GetName());
		return;
	}
	UPurrMatch* Match = RunningMatch(nullptr);
	FString Why = TEXT("no match is running.");
	if (!Match || !Match->IsRunning() || !Match->Command(FPurrEntity(), Name, Arguments, Why))
	{
		UE_LOG(LogPurr, Error, TEXT("Can't send %s: %s"), Name, *Why);
	}
}

// Unreal's own way to tell the Actors of two instances of a level apart: a guid of the Actor and of the instances it's in
static FGuid InstanceGuid(const AActor& Actor)
{
	const FActorInstanceGuid Its = FActorInstanceGuid::GetActorGuids(Actor);
	return Its.ActorGuid.IsValid() && Its.ActorInstanceGuid != Its.ActorGuid ? Its.ActorInstanceGuid : FGuid();
}

#if WITH_EDITOR
bool ASimulatedActor::IsComponentRelevantForNavigation(UActorComponent* Component) const
{
	return Super::IsComponentRelevantForNavigation(Component) && !(Component && Purr::IsLeftOut(*this, *Component));
}
#endif

// A packaged game has it no longer than until the Actor is registered (AActor::PostRegisterAllComponents)
void ASimulatedActor::PostRegisterAllComponents()
{
#if !WITH_EDITOR
	if (HasAnyFlags(RF_WasLoaded) && !Instance.IsValid()) Instance = InstanceGuid(*this);
#endif
	Super::PostRegisterAllComponents();
}

bool Purr::IsInInstance(const AActor& Actor)
{
	const ASimulatedActor* One = WITH_EDITOR ? nullptr : Cast<ASimulatedActor>(&Actor);
	return (One ? One->Instance : InstanceGuid(Actor)).IsValid();
}

uint64 Purr::LevelActorKey(const ASimulatedActor& Actor)
{
	const FGuid In = WITH_EDITOR ? InstanceGuid(Actor) : Actor.Instance;
	const FTCHARToUTF8 Name(*(In.IsValid() ? In.ToString() : Actor.GetName()));
	return CityHash64(Name.Get(), uint32(Name.Length())) >> 1; // Purr's long has a sign
}

uint64 Purr::PlainActorKey(uint64 By, const AActor& Actor)
{
	const FVector At = PlainPlace(Actor);
	const FTCHARToUTF8 Name(*(FString::Printf(TEXT("%llu/%s"), By, *Actor.GetName()) + (By ? FString() : FString::Printf(TEXT("/%.3f,%.3f,%.3f"), At.X, At.Y, At.Z))));
	return CityHash64(Name.Get(), uint32(Name.Length())) >> 1;
}

FVector Purr::PlainPlace(const AActor& Actor)
{
	return Actor.GetRootComponent() ? Actor.GetRootComponent()->GetRelativeLocation() : FVector::ZeroVector;
}

ASimulatedActor::ASimulatedActor()
{
	// The match gives it a place, so it has one to give it to. A class that sets its own root replaces this
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Place")));
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false; // The match has it wherever this machine's player is
#endif
}

#if WITH_EDITOR
static bool CanEditInPlay(const ASimulatedActor& Actor, const UObject& Of, const FProperty* Property)
{
	const UWorld* World = Property ? Actor.GetWorld() : nullptr;
	const UGameInstance* Game = World && World->IsPlayInEditor() ? World->GetGameInstance() : nullptr;
	const UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	return !Match || Match->CanEdit(Of, *Property);
}

bool ASimulatedActor::CanEditChange(const FProperty* InProperty) const
{
	return Super::CanEditChange(InProperty) && CanEditInPlay(*this, *this, InProperty);
}

bool ASimulatedActor::CanEditChangeComponent(const UActorComponent* Component, const FProperty* InProperty) const
{
	return Super::CanEditChangeComponent(Component, InProperty) && Component && CanEditInPlay(*this, *Component, InProperty);
}
#endif

// What the event being sent takes, as its nodes add it
static TArray<Purr::FArgument> Drawn;

static void AddDrawn(FFrame& Stack)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FProperty>(nullptr);
	const FProperty* Type = Stack.MostRecentProperty;
	const void* Value = Stack.MostRecentPropertyAddress;
	P_FINISH;
	if (Type && Value)
	{
		Purr::PackValue(Drawn.AddDefaulted_GetRef(), *Type, Value); // The node refused what it can't take
	}
}

static void SendDrawn(const UObject& Of, FName Command)
{
	const TArray<Purr::FArgument> Arguments = MoveTemp(Drawn);
	Drawn.Reset();
	const UFunction* Event = Of.FindFunction(Command); // Of the class that has it, which may be one this derives from
	if (const ASimulatedActor* To = Purr::ActorOf(&Of))
	{
		Purr::SendNamed(*To, Purr::CodeName(*(Event ? Event->GetOwnerClass() : Of.GetClass())) + TEXT("_") + Purr::CodeName(Command.ToString()), Arguments);
	}
}

bool FAudience::Contains(FPlayerID Player) const
{
	return Purr::Outside<bool>(TEXT("FAudience::Contains"));
}

bool FAudience::operator==(const FAudience& Other) const
{
	return Purr::Outside<bool>(TEXT("Comparing an FAudience"));
}

USimulatedComponent* ASimulatedActor::K2_TryGetComponent(TSubclassOf<USimulatedComponent> ComponentClass) const
{
	USimulatedComponent* Part = Cast<USimulatedComponent>(FindComponentByClass(ComponentClass));
	return Part && !Part->bUnseen ? Part : nullptr;
}

// Its class's Initial Life Span is the match's, which ends it there: Unreal's BeginPlay would by this machine's clock
void ASimulatedActor::SetLifeSpan(float)
{
	if (HasActorBegunPlay())
	{
		Purr::OnlySimulated(TEXT("SetLifeSpan"));
	}
}

// The match has its own collision. With Unreal's off (Project Settings) what the class gives its components goes, and what
// code gives one from BeginPlay on stays. The editor's Actors keep theirs: the match's shapes are made from it
void ASimulatedActor::LeaveCollision()
{
	const UWorld* World = GetWorld();
	if (GetDefault<UPurrSettings>()->bUnrealCollision || !World || !World->IsGameWorld())
	{
		return;
	}
	TInlineComponentArray<UPrimitiveComponent*> Parts(this);
	for (UPrimitiveComponent* One : Parts)
	{
		One->BodyInstance.SetCollisionEnabled(ECollisionEnabled::NoCollision, false);
		if (One->IsPhysicsStateCreated() && !One->bAlwaysCreatePhysicsState)
		{
			One->DestroyPhysicsState();
		}
	}
}

// Before any of them has a body in Unreal's physics
void ASimulatedActor::PreRegisterAllComponents()
{
	Super::PreRegisterAllComponents();
	if (!bRegistered) // One at rest (PurrUnseen.cpp) registers them again
	{
		bRegistered = true;
		LeaveCollision();
	}
}

void ASimulatedActor::PreInitializeComponents()
{
	if (Arrive)
	{
		Arrive();
		Arrive = nullptr;
	}
	LeaveCollision(); // Of a Blueprint's components, which are made and registered after the class's own
	Super::PreInitializeComponents();
}

// As it begins to play, which has it tick, and which may be after the match first shows it: a game mode can wait
void ASimulatedActor::RegisterActorTickFunctions(bool bRegister)
{
	Super::RegisterActorTickFunctions(bRegister);
	if (bRegister && bIdle)
	{
		SetActorTickEnabled(false);
	}
}

void ASimulatedActor::AddToDrawnCommand(const int32& Value)
{
	checkNoEntry(); // By its thunk alone
}

DEFINE_FUNCTION(ASimulatedActor::execAddToDrawnCommand)
{
	AddDrawn(Stack);
}

void ASimulatedActor::SendDrawnCommand(FName Command)
{
	SendDrawn(*this, Command);
}

USimulatedComponent::USimulatedComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void USimulatedComponent::RegisterComponentTickFunctions(bool bRegister)
{
	Super::RegisterComponentTickFunctions(bRegister);
	if (bRegister && bIdle)
	{
		SetComponentTickEnabled(false);
	}
}

void USimulatedComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner())
	{
		UE_LOG(LogPurr, Error, TEXT("%s is on %s, which isn't a simulated Actor, so the match doesn't have it. Make the Actor's class derive from ASimulatedActor, in a Blueprint by Reparent Blueprint."),
			*GetName(), *GetNameSafe(Super::GetOwner()));
	}
}

void USimulatedComponent::AddToDrawnCommand(const int32& Value)
{
	checkNoEntry(); // By its thunk alone
}

DEFINE_FUNCTION(USimulatedComponent::execAddToDrawnCommand)
{
	AddDrawn(Stack);
}

void USimulatedComponent::SendDrawnCommand(FName Command)
{
	SendDrawn(*this, Command);
}
