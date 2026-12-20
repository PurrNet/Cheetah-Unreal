#include "Hero.h"

#include "ArenaLook.h"
#include "Bullet.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"

AHero::AHero()
{
	PrimaryActorTick.bCanEverTick = true;

	UCapsuleComponent* Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(50, 100);
	Capsule->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootComponent = Capsule;

	Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body"));
	Body->bLockXRotation = Body->bLockYRotation = Body->bLockZRotation = true;

	Mesh = ArenaLook::AddShape(this, TEXT("Mesh"), TEXT("Cylinder"), FVector::ZeroVector, FVector(0.9, 0.9, 1.9));
	Nose = ArenaLook::AddShape(this, TEXT("Nose"), TEXT("Cube"), FVector(55, 0, 35), FVector(0.5, 0.2, 0.2));
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(60);
}

void AHero::Step()
{
	FVector Way = FVector(0, 0, 0);
	if (Input::IsKeyDown(EKeys::W) || Input::IsKeyDown(EKeys::Up)) Way.X += 1;
	if (Input::IsKeyDown(EKeys::S) || Input::IsKeyDown(EKeys::Down)) Way.X -= 1;
	if (Input::IsKeyDown(EKeys::D) || Input::IsKeyDown(EKeys::Right)) Way.Y += 1;
	if (Input::IsKeyDown(EKeys::A) || Input::IsKeyDown(EKeys::Left)) Way.Y -= 1;
	Way = Way.GetSafeNormal();
	Body->SetPhysicsLinearVelocity(FVector(Way.X * Speed, Way.Y * Speed, Body->GetPhysicsLinearVelocity().Z));
	if (!Way.IsZero()) SetActorRotation(Way.Rotation());

	if (Reload > 0) Reload--;
	if (Reload == 0 && (Input::IsKeyDown(EKeys::SpaceBar) || Input::IsKeyDown(EKeys::LeftMouseButton)))
	{
		ABullet* Bullet = Match::Spawn<ABullet>(GetActorLocation() + GetActorForwardVector() * 90, GetActorQuat());
		Bullet->Shooter = this;
		Reload = 8;
	}
}

void AHero::Hurt(const FDamaged& D)
{
	Hp -= D.Amount;
	if (Hp > 0) return;
	if (D.From) D.From->Send(FScored{.Points = 1});
	Hp = 3;
	SetActorLocation(Home);
}

void AHero::AddScore(const FScored& S)
{
	Score += S.Points;
}

void AHero::Reset()
{
	Hp = 3;
	Score = 0;
	SetActorLocation(Home);
}

void AHero::ShowHit(const FDamaged& D)
{
	Flash = 0.25f;
	HitsSeen++;
}

void AHero::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Flash = FMath::Max(Flash - DeltaSeconds, 0.0f);
	const FLinearColor Color = ArenaLook::PlayerColor(Number);
	ArenaLook::SetColor(Mesh, Flash > 0 ? FLinearColor(1, 0.1f, 0.05f) : Hp > 1 ? Color : FMath::Lerp(Color, FLinearColor::White, 0.6f));
	ArenaLook::SetColor(Nose, FLinearColor(0.05f, 0.05f, 0.05f));
	Label->SetText(FText::FromString(FString::Printf(TEXT("%s%s  %d"), IsOwner() ? TEXT("you  ") : TEXT(""), ArenaLook::PlayerName(Number), Score)));
	// Over its head and to the camera, whichever way the player turned
	Label->SetWorldLocationAndRotation(GetActorLocation() + FVector(0, 0, 170), FRotator(55, 180, 0));
}
