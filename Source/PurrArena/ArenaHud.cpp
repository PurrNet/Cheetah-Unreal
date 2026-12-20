#include "ArenaHud.h"

#include "Arena.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

AArenaMode::AArenaMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = AArenaHud::StaticClass();
}

UPurrMatch* AArenaHud::Match() const
{
	return GetGameInstance()->GetSubsystem<UPurrMatch>();
}

void AArenaHud::BeginPlay()
{
	Super::BeginPlay();
	Match()->OnDisconnected.AddDynamic(this, &AArenaHud::Disconnected);
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	if (!Viewport || !PlayerOwner) return; // Played with no window

	PlayerOwner->SetShowMouseCursor(true);
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	PlayerOwner->SetInputMode(Mode);

	const auto Button = [this](const TCHAR* Text, TFunction<void()> Do)
	{
		return SNew(SButton).IsFocusable(false).HAlign(HAlign_Center).Text(FText::FromString(Text)).OnClicked_Lambda([this, Do = MoveTemp(Do)]
		{
			Do();
			PlayOn();
			return FReply::Handled();
		});
	};
	const FMargin Gap(0, 4);
	Panel = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(16)
	[
		SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder")).Padding(12)
		[
			SNew(SBox).WidthOverride(280)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return FText::FromString(Status()); }) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ Button(TEXT("Open to others"), [this] { Open(); }) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ Button(TEXT("Copy the room code"), [this]
				{
					if (!Match()->GetRoom().IsEmpty()) FPlatformApplicationMisc::ClipboardCopy(*Match()->GetRoom());
				}) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ SAssignNew(CodeBox, SEditableTextBox).HintText(FText::FromString(TEXT("A friend's room code"))) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ Button(TEXT("Join"), [this] { Join(CodeBox->GetText().ToString()); }) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ Button(TEXT("Leave"), [this] { Leave(); }) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(Gap)[ Button(TEXT("Restart"), [this] { Restart(); }) ]
			]
		]
	];
	Viewport->AddViewportWidgetContent(Panel.ToSharedRef());
}

void AArenaHud::EndPlay(const EEndPlayReason::Type Reason)
{
	UGameViewportClient* Viewport = GetWorld()->GetGameViewport();
	if (Panel && Viewport) Viewport->RemoveViewportWidgetContent(Panel.ToSharedRef());
	Panel.Reset();
	CodeBox.Reset();
	Super::EndPlay(Reason);
}

/** The keys go back to the game, not to the code that was typed. */
void AArenaHud::PlayOn()
{
	FSlateApplication::Get().SetAllUserFocusToGameViewport();
}

void AArenaHud::Open()
{
	Problem.Reset();
	bOpened = Match()->Open();
	if (!bOpened) Problem = TEXT("Only the player who runs the match can open it.");
}

void AArenaHud::Join(const FString& Code)
{
	Problem.Reset();
	if (Code.TrimStartAndEnd().IsEmpty()) Problem = TEXT("Paste a friend's room code first.");
	else if (Match()->Join(Code.TrimStartAndEnd())) bOpened = false;
}

void AArenaHud::Leave()
{
	Problem.Reset();
	bOpened = false;
	Match()->Leave();
}

void AArenaHud::Restart()
{
	for (AArena* Arena : TActorRange<AArena>(GetWorld())) Arena->SendCommand<&AArena::Restart>();
}

void AArenaHud::Disconnected(EPurrDisconnectReason Reason, const FString& Message)
{
	bOpened = false;
	if (Reason != EPurrDisconnectReason::Left) Problem = Message;
}

FString AArenaHud::Status() const
{
	if (!Problem.IsEmpty()) return Problem;
	const FString Room = Match()->GetRoom();
	if (!Room.IsEmpty()) return TEXT("Room ") + Room;
	if (bOpened) return TEXT("Opening a room...");
	switch (Match()->GetState())
	{
	case EPurrSessionState::Connecting: return TEXT("Connecting...");
	case EPurrSessionState::Connected: return TEXT("WASD to move, Space to shoot");
	default: return TEXT("In no match. Join a friend, or press Play again.");
	}
}
