#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "PurrMatch.h"
#include "ArenaHud.generated.h"

class SEditableTextBox;

/** The panel in the corner: let others in, join them by their code, start over. All of it is this machine's. */
UCLASS()
class PURRARENA_API AArenaHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void Open();
	void Join(const FString& Code);
	void Leave();
	void Restart();
	/** What the panel says: the room's code, or what went wrong. */
	FString Status() const;

private:
	UFUNCTION() void Disconnected(EPurrDisconnectReason Reason, const FString& Message);
	UPurrMatch* Match() const;
	void PlayOn();

	TSharedPtr<SWidget> Panel;
	TSharedPtr<SEditableTextBox> CodeBox;
	FString Problem;
	bool bOpened = false;
};

/** No pawn of Unreal's: the match's Arena gives each player a hero. */
UCLASS()
class PURRARENA_API AArenaMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AArenaMode();
};
