#pragma once

#include "CoreMinimal.h"

class AActor;
class UStaticMeshComponent;

/** How the arena looks: Unreal's own basic shapes, in a color each. Nothing here is the match's. */
namespace ArenaLook
{
	/** A basic shape on an Actor's root, for its constructor. It's only seen: the root is what collides. */
	UStaticMeshComponent* AddShape(AActor* Owner, const TCHAR* Name, const TCHAR* Shape, const FVector& At, const FVector& Scale);
	void SetColor(UStaticMeshComponent* Mesh, const FLinearColor& Color);
	FLinearColor PlayerColor(int32 Number);
	const TCHAR* PlayerName(int32 Number);
}
