#include "Simulated.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/GameInstance.h"
#include "Hash/CityHash.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrWheel.h"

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

void Purr::PackActor(FArgument& To, const ASimulatedActor* Actor)
{
	const uint64 Key[2] = { Actor ? Actor->Birth : 0, Actor ? Actor->Lineage : 0 };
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

void Purr::PackObject(FArgument& To, const UObject* Object)
{
	if (const UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(Object))
	{
		PackActor(To, Wheel);
	}
	else PackActor(To, ActorOf(Object));
}

bool Purr::IsSimulated(const UClass* Class)
{
	return Class && (Class->IsChildOf(ASimulatedActor::StaticClass()) || Class->IsChildOf(USimulatedComponent::StaticClass()));
}

bool Purr::IsPointedAt(const UClass* Class)
{
	return IsSimulated(Class) || (Class && Class->IsChildOf(UPurrWheelComponent::StaticClass()));
}

const ASimulatedActor* Purr::ActorOf(const UObject* Object)
{
	const USimulatedComponent* Part = Cast<USimulatedComponent>(Object);
	return Part ? Part->GetOwner() : Cast<ASimulatedActor>(Object);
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
	return Struct == FPlayerID::StaticStruct() || (Struct && Known.Contains(Struct->GetFName()));
}

bool Purr::PackStruct(FArgument& To, const UScriptStruct& Struct, const void* Value, bool bSay)
{
	To = FArgument();
	To.Kind = FArgument::Struct;
	const FProperty* Wrong = nullptr;
	if (Struct.GetSuperStruct())
	{
		UE_CLOG(bSay, LogPurr, Error, TEXT("A command can't take %s from Unreal yet, as it derives from %s. Give it a struct that derives from none."), *Struct.GetName(),
			*Struct.GetSuperStruct()->GetName());
		return false;
	}
	for (TFieldIterator<FProperty> It(&Struct); It && !Wrong; ++It)
	{
		FArgument One;
		if (!PackValue(One, **It, It->ContainerPtrToValuePtr<void>(Value), bSay) || One.Kind == FArgument::Text || One.Kind == FArgument::List)
		{
			Wrong = *It;
			break;
		}
		To.Bytes.Append(One.Bytes);
		if (One.Kind == FArgument::Struct) To.Parts.Append(One.Parts);
		else To.Parts.Add(uint32(One.Bytes.Num()));
	}
	if (Wrong)
	{
		UE_CLOG(bSay, LogPurr, Error, TEXT("A command can't take %s's %s, a %s, inside a struct from Unreal yet. Give the command it as a value of its own."), *Struct.GetName(),
			*Wrong->GetName(), *Wrong->GetCPPType());
		To.Bytes.Reset();
		To.Parts.Reset();
	}
	To.Count = uint32(To.Parts.Num());
	To.Size = uint32(To.Bytes.Num());
	return !Wrong;
}

bool Purr::PackStructs(FArgument& To, const UScriptStruct& Struct, const void* Items, int32 Count, int32 Stride)
{
	FArgument All;
	for (int32 i = 0; i < Count; i++)
	{
		FArgument One;
		if (!PackStruct(One, Struct, static_cast<const uint8*>(Items) + SIZE_T(i) * Stride))
		{
			To = FArgument();
			To.Kind = FArgument::List;
			return false;
		}
		All.Bytes.Append(One.Bytes);
		All.Parts.Append(One.Parts);
	}
	All.Kind = FArgument::List;
	All.Count = uint32(Count);
	All.Size = uint32(All.Parts.Num());
	if (All.Parts.IsEmpty())
	{
		All.Parts.Add(0); // Still a list of structs: the parts are there, if none
		All.Size = 0;
	}
	To = MoveTemp(All);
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
	else if (const FObjectProperty* Object = CastField<FObjectProperty>(&Type); Object && IsPointedAt(Object->PropertyClass))
	{
		PackObject(To, Object->GetObjectPropertyValue(Value));
	}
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
		else return PackStruct(To, *Struct->Struct, Value, bSay);
	}
	else if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type); Array && !Array->Inner->IsA<FStrProperty>())
	{
		// A list of the project's structs: each item laid out by the match
		if (const FStructProperty* Inner = CastField<FStructProperty>(Array->Inner); Inner && !IsMath(Inner->Struct))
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
	FString Why = TEXT("no match is running");
	if (Match && Match->IsRunning())
	{
		FPurrEntity Entity;
		Entity.Birth = To.Birth;
		Entity.Lineage = To.Lineage;
		if (Match->GetActor(Entity) != &To)
		{
			Why = TEXT("the match has no such Actor now");
		}
		else if (Match->Command(Entity, Name, Arguments, Why))
		{
			return;
		}
	}
	UE_LOG(LogPurr, Error, TEXT("Can't send %s to %s: %s."), *Name, *To.GetActorNameOrLabel(), *Why);
}

uint64 Purr::LevelActorKey(const AActor& Actor)
{
	const FTCHARToUTF8 Name(*Actor.GetName());
	return CityHash64(Name.Get(), uint32(Name.Length())) >> 1; // Purr's long has a sign
}

ASimulatedActor::ASimulatedActor()
{
	// The match gives it a place, so it has one to give it to. A class that sets its own root replaces this
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Place")));
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);
}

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
