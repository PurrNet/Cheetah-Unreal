#include "Crate.h"

#include "ArenaLook.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"

ACrate::ACrate()
{
	UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetBoxExtent(FVector(50));
	Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootComponent = Box;
	Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body"));
	ArenaLook::AddShape(this, TEXT("Mesh"), TEXT("Cube"), FVector::ZeroVector, FVector(1));
}

void ACrate::Setup()
{
	Home = GetActorLocation();
	Facing = GetActorQuat();
}

void ACrate::Reset()
{
	SetActorLocationAndRotation(Home, Facing);
	Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
}

void ACrate::BeginPlay()
{
	Super::BeginPlay();
	ArenaLook::SetColor(FindComponentByClass<UStaticMeshComponent>(), FLinearColor(0.35f, 0.17f, 0.06f));
}
