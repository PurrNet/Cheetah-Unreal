#include "ArenaLook.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, PurrArena, "PurrArena");

UStaticMeshComponent* ArenaLook::AddShape(AActor* Owner, const TCHAR* Name, const TCHAR* Shape, const FVector& At, const FVector& Scale)
{
	UStaticMeshComponent* Mesh = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Mesh->SetupAttachment(Owner->GetRootComponent());
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape)));
	Mesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeLocation(At);
	Mesh->SetRelativeScale3D(Scale);
	return Mesh;
}

void ArenaLook::SetColor(UStaticMeshComponent* Mesh, const FLinearColor& Color)
{
	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
	if (!Material) Material = Mesh->CreateDynamicMaterialInstance(0);
	if (Material) Material->SetVectorParameterValue(TEXT("Color"), Color);
}

static const struct { FLinearColor Color; const TCHAR* Name; } Players[] = {
	{ FLinearColor(0.05f, 0.3f, 1), TEXT("Blue") },
	{ FLinearColor(1, 0.35f, 0.05f), TEXT("Orange") },
	{ FLinearColor(0.1f, 0.7f, 0.15f), TEXT("Green") },
	{ FLinearColor(0.5f, 0.15f, 0.9f), TEXT("Purple") },
};

FLinearColor ArenaLook::PlayerColor(int32 Number) { return Players[Number % UE_ARRAY_COUNT(Players)].Color; }
const TCHAR* ArenaLook::PlayerName(int32 Number) { return Players[Number % UE_ARRAY_COUNT(Players)].Name; }
