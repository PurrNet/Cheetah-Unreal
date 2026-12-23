#include "PurrPlayerSpawner.h"

#include "Components/ArrowComponent.h"
#include "Components/BillboardComponent.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"

// Its look in a level, a Player Start's. What it does is the match's, in the header
APurrPlayerSpawner::APurrPlayerSpawner()
{
#if WITH_EDITORONLY_DATA
	if (UArrowComponent* Arrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow")))
	{
		Arrow->ArrowColor = FColor(255, 140, 0);
		Arrow->bTreatAsASprite = true;
		Arrow->bIsScreenSizeScaled = true;
		Arrow->SetupAttachment(GetRootComponent());
	}
	UBillboardComponent* Sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite"));
	if (Sprite && !IsRunningCommandlet())
	{
		static ConstructorHelpers::FObjectFinderOptional<UTexture2D> Picture(TEXT("/Engine/EditorResources/S_Player"));
		Sprite->Sprite = Picture.Get();
		Sprite->SetRelativeScale3D(FVector(0.5f));
		Sprite->SetupAttachment(GetRootComponent());
	}
#endif
}
