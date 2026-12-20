#include "Bullet.h"

#include "ArenaLook.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Crate.h"
#include "Hero.h"
#include "Target.h"

ABullet::ABullet()
{
	USphereComponent* Ball = CreateDefaultSubobject<USphereComponent>(TEXT("Ball"));
	Ball->InitSphereRadius(15);
	Ball->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	RootComponent = Ball;
	ArenaLook::AddShape(this, TEXT("Mesh"), TEXT("Sphere"), FVector::ZeroVector, FVector(0.3));
}

void ABullet::Fly()
{
	AddActorWorldOffset(GetActorForwardVector() * Speed * Match::DeltaTime());
	Life--;
	if (Life <= 0) Destroy();
}

void ABullet::Hit(const FTouched& Touch)
{
	AHero* Hero = Cast<AHero>(Touch.Other);
	if (bSpent || (Hero && Hero == Shooter)) return;
	if (Cast<ABullet>(Touch.Other)) return;
	if (Hero) Hero->Send(FDamaged{.Amount = 1, .From = Shooter});
	if (ATarget* Target = Cast<ATarget>(Touch.Other)) Target->Send(FDamaged{.Amount = 1, .From = Shooter});
	if (ACrate* Crate = Cast<ACrate>(Touch.Other)) Crate->Body->AddImpulse(GetActorForwardVector() * Push, true);
	bSpent = true;
	Destroy();
}

void ABullet::BeginPlay()
{
	Super::BeginPlay();
	ArenaLook::SetColor(FindComponentByClass<UStaticMeshComponent>(), FLinearColor(1, 0.7f, 0.05f));
}
