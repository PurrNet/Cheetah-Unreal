#include "Target.h"

#include "ArenaLook.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Hero.h"

ATarget::ATarget()
{
	PrimaryActorTick.bCanEverTick = true;
	USphereComponent* Ball = CreateDefaultSubobject<USphereComponent>(TEXT("Ball"));
	Ball->InitSphereRadius(60);
	Ball->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootComponent = Ball;
	Mesh = ArenaLook::AddShape(this, TEXT("Mesh"), TEXT("Sphere"), FVector::ZeroVector, FVector(1.2));
}

void ATarget::Setup()
{
	Home = GetActorLocation();
}

void ATarget::Slide()
{
	if (bDown) return;
	Clock += Match::DeltaTime();
	SetActorLocation(Home + FVector(0, FMath::Sin(Clock * Pace) * Sway, 0));
}

void ATarget::Hurt(const FDamaged& D)
{
	if (bDown) return;
	Hp -= D.Amount;
	if (Hp > 0) return;
	if (D.From) D.From->Send(FScored{.Points = 1});
	bDown = true;
	SetActorLocation(Home - FVector(0, 0, 500));
	Rising = RiseLater();
}

FMatchTask ATarget::RiseLater()
{
	co_await Match::Wait(3);
	Rise();
}

void ATarget::Rise()
{
	bDown = false;
	Hp = 3;
	Clock = 0;
	SetActorLocation(Home);
}

void ATarget::Reset()
{
	Rising.Cancel();
	Rise();
}

void ATarget::ShowHit(const FDamaged& D)
{
	Flash = 0.2f;
}

void ATarget::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Flash = FMath::Max(Flash - DeltaSeconds, 0.0f);
	ArenaLook::SetColor(Mesh, Flash > 0 ? FLinearColor(1, 1, 0.2f) : Hp >= 3 ? FLinearColor(0.9f, 0.9f, 0.9f) : Hp == 2 ? FLinearColor(1, 0.5f, 0.1f) : FLinearColor(1, 0.1f, 0.05f));
}
