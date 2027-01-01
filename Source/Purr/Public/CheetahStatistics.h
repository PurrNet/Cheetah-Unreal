#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "CheetahStatistics.generated.h"

class STextBlock;
class SWidget;

/** The corner of the screen the statistics are drawn in, or None. */
UENUM(BlueprintType)
enum class ECheetahPlacement : uint8
{
	None,
	TopLeft,
	TopRight,
	BottomLeft,
	BottomRight,
};

/** Shows the match's ping, bandwidth and resimulated ticks on the screen. Its values are there for a game's own UI too. */
UCLASS(ClassGroup = (Purr), meta = (BlueprintSpawnableComponent, DisplayName = "Cheetah Statistics"), HideCategories = (Activation, AssetUserData, Collision, Cooking, Tags, Sockets, ComponentTick, Variable, Navigation, Replication, ComponentReplication))
class PURR_API UCheetahStatisticsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCheetahStatisticsComponent();

	/** Seconds between updates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics", meta = (ClampMin = 0.05, ClampMax = 1, Units = "s"))
	float CheckInterval = 0.33f;

	/** The corner of the screen. With None, nothing is drawn, and the values can still be read from code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	ECheetahPlacement Placement = ECheetahPlacement::TopLeft;

	/** Round trip to the host. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	bool bShowPing = true;

	/** Data sent and received per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	bool bShowUsage = true;

	/** Ticks run again per second after a wrong guess, and times the world had to be sent again because it came out differently here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	bool bShowResimulation = true;

	/** Drawn in Play in the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	bool bInEditor = true;

	/** Drawn in a packaged game. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	bool bInBuilds = true;

	/** How big the text is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics", meta = (ClampMin = 1))
	int32 FontSize = 13;

	/** The color of the text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Statistics")
	FLinearColor TextColor = FLinearColor::White;

	/** Round trip to the host in milliseconds, 0 on the host. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Statistics")
	int32 GetPing() const { return Ping; }

	/** KB sent a second. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Statistics")
	float GetUpload() const { return Upload; }

	/** KB received a second. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Statistics")
	float GetDownload() const { return Download; }

	/** Predicted ticks run again a second, after one went otherwise than guessed. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Statistics")
	float GetResimulated() const { return Resimulated; }

	/** Times in this match the host sent the world again because it came out differently here (a desync). */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Statistics")
	int32 GetDesyncs() const { return Desyncs; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void Look();
	void Draw(const FString& Text);

	int32 Ping = 0, Desyncs = 0;
	float Upload = 0, Download = 0, Resimulated = 0;
	double LookedAt = 0;
	ECheetahPlacement Drawn = ECheetahPlacement::None; // Where Shown is
	TSharedPtr<SWidget> Shown;
	TSharedPtr<STextBlock> Words;
};
