#include "SPurrStatus.h"

#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "PurrMatch.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PurrStatus"

const FName SPurrStatus::Tab = "PurrStatus";

namespace
{
	constexpr double ReadEvery = 0.25;
	constexpr int32 MostActors = 50; // Listed for one player

	TAttribute<EVisibility> Seen(TFunction<bool()> When)
	{
		return TAttribute<EVisibility>::CreateLambda([When] { return When() ? EVisibility::Visible : EVisibility::Collapsed; });
	}

	FText Describe(const FPurrStatus& Is)
	{
		return Is.Consensus == 1 ? LOCTEXT("Opening", "Opening a Consensus room...")
			: Is.State == EPurrSessionState::Connecting ? LOCTEXT("Connecting", "Connecting...")
			: Is.State == EPurrSessionState::Offline ? LOCTEXT("Offline", "Offline")
			: Is.Consensus == 2 ? FText::Format(LOCTEXT("InRoom", "In a Consensus room as player {0}, {1} ms"), Is.Player, Is.PingMs)
			: !Is.bServer ? FText::Format(LOCTEXT("JoinedAs", "Joined as player {0}, {1} ms"), Is.Player, Is.PingMs)
			: Is.bOpen ? LOCTEXT("Hosting", "Hosting") : LOCTEXT("Alone", "Playing alone");
	}

	/** The matches that play in this editor, one for each player Play has in it. */
	TArray<TWeakObjectPtr<UPurrMatch>> Playing()
	{
		TArray<TWeakObjectPtr<UPurrMatch>> Out;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UPurrMatch* Its = Context.WorldType == EWorldType::PIE && Context.OwningGameInstance ? Context.OwningGameInstance->GetSubsystem<UPurrMatch>() : nullptr;
			if (Its && Its->IsRunning())
			{
				Out.AddUnique(Its);
			}
		}
		return Out;
	}

	/** One match's box. */
	class SPurrMatchBox : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPurrMatchBox) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, UPurrMatch* InMatch)
		{
			Match = InMatch;
			const auto Button = [this](TAttribute<FText> Name, const FText& Tip, TFunction<bool()> Can, TFunction<void(UPurrMatch&)> Does)
			{
				return SNew(SButton).Text(Name).ToolTipText(Tip).IsEnabled_Lambda([this, Can] { return Match.IsValid() && Can(); }).OnClicked_Lambda([this, Does]
				{
					if (UPurrMatch* On = Match.Get())
					{
						Does(*On);
						ReadAt = 0;
					}
					return FReply::Handled();
				});
			};
			ChildSlot
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder")).Padding(8)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).TextStyle(FAppStyle::Get(), "NormalText.Important").Text_Lambda([this] { return Said; })]
					+ SVerticalBox::Slot().AutoHeight()
					[
						// Why it's in no match, or why the one it hosts has no room
						SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return FText::FromString(Is.Message); })
						.Visibility(Seen([this] { return !Is.Message.IsEmpty() && (Is.State == EPurrSessionState::Offline || (Is.Room.IsEmpty() && Hosts())); }))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[
						SNew(SHorizontalBox).Visibility(Seen([this] { return !Is.Room.IsEmpty(); }))
						.ToolTipText(LOCTEXT("RoomTip", "The code of the room this match is in. Another player joins it by typing this here in their editor, or with UPurrMatch's Join."))
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[SNew(STextBlock).Text(LOCTEXT("Room", "Join Code"))]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[SNew(STextBlock).TextStyle(FAppStyle::Get(), "NormalText.Important").Text_Lambda([this] { return FText::FromString(Is.Room); })]
						+ SHorizontalBox::Slot().AutoWidth()[Button(LOCTEXT("Copy", "Copy"), LOCTEXT("CopyTip", "Copies the code."), [] { return true; }, [this](UPurrMatch&) { FPlatformApplicationMisc::ClipboardCopy(*Is.Room); })]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[
						SNew(SHorizontalBox).Visibility(Seen([this] { return Asks(); }))
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[SNew(STextBlock).Text(LOCTEXT("Ask", "Join Code"))]
						+ SHorizontalBox::Slot().FillWidth(1)[SNew(SEditableTextBox).HintText(LOCTEXT("AskHint", "A teammate's code"))
							.ToolTipText(LOCTEXT("AskTip", "The code of the room to join, which a teammate copies from this window.")).Text_Lambda([this] { return FText::FromString(Typed); })
							.OnTextChanged_Lambda([this](const FText& Now) { Typed = Now.ToString().TrimStartAndEnd(); })]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
						[
							Button(TAttribute<FText>::CreateLambda([this] { return Hosts() ? LOCTEXT("Stop", "Stop Hosting") : LOCTEXT("Host", "Host"); }), LOCTEXT("HostTip", "Lets other players join this match, or stops letting them."),
								[this] { return !Busy() && Is.State == EPurrSessionState::Connected && Is.bServer; }, [this](UPurrMatch& On) { Hosts() ? On.Close() : On.Open(); })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							Button(TAttribute<FText>::CreateLambda([this] { return Joined() ? LOCTEXT("Leave", "Leave") : LOCTEXT("Join", "Join"); }), LOCTEXT("JoinTip", "Joins the match of the room with this code, or leaves the one joined. With no code, and Project Settings' start flags on for the editor, it's your own test room's."),
								[this] { return Joined() || (Asks() && (!Typed.IsEmpty() || UPurrMatch::HasTestRoom())); },
								[this](UPurrMatch& On) { Joined() ? On.Leave() : Typed.IsEmpty() ? On.JoinTestRoom() : On.Join(Typed); })
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[Head([this] { return FText::Format(LOCTEXT("Players", "Players ({0})"), Is.Players.Num()); })]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(PlayersBox, SVerticalBox).Visibility(Seen([this] { return Plays(); }))]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[Head([] { return LOCTEXT("Statistics", "Statistics"); })]
					+ SVerticalBox::Slot().AutoHeight()[SAssignNew(NumbersBox, SVerticalBox).Visibility(Seen([this] { return Plays(); }))]
				]
			];
		}

		void Follow()
		{
			const UPurrMatch* On = Match.Get();
			const double Now = FPlatformTime::Seconds();
			if (!On || Now - ReadAt < ReadEvery)
			{
				return;
			}
			const FPurrStatus Was = MoveTemp(Is);
			Is = On->ReadStatus();
			const bool bSame = RatesAt > 0 && Was.Match == Is.Match; // The counts are a match's: another's first read has none before it
			const auto Rate = [&](uint64 Then, uint64 Of) { return bSame && Of > Then ? double(Of - Then) / (Now - RatesAt) : 0.0; };
			const double Up = Rate(Was.Sent, Is.Sent) / 1024, Down = Rate(Was.Received, Is.Received) / 1024, Again = Rate(Was.Again, Is.Again);
			ReadAt = RatesAt = Now;
			Said = Describe(Is);
			if (Plays())
			{
				ReadPlayers(*On);
				ReadNumbers(Up, Down, Again);
			}
		}

	private:
		struct FOwned
		{
			int32 Count = 0;
			TArray<TWeakObjectPtr<ASimulatedActor>> Actors;
			bool operator==(const FOwned&) const = default;
		};

		bool Busy() const { return Is.State == EPurrSessionState::Connecting || Is.Consensus == 1; }
		bool Plays() const { return Is.State == EPurrSessionState::Connected; }
		bool Hosts() const { return Is.bServer && Is.bOpen; }
		bool Joined() const { return Plays() && !Is.bServer && !Busy(); }
		bool Asks() const { return !Busy() && !Hosts() && !Joined() && Is.Room.IsEmpty(); }

		TSharedRef<SWidget> Head(TFunction<FText()> Name)
		{
			return SNew(STextBlock).TextStyle(FAppStyle::Get(), "NormalText.Important").Text_Lambda([Name] { return Name(); }).Visibility(Seen([this] { return Plays(); }));
		}

		// Its rows are made again only as they change, so that a press lands on what was there
		void ReadPlayers(const UPurrMatch& On)
		{
			TMap<int32, FOwned> Now;
			Actors = 0;
			for (TActorIterator<ASimulatedActor> It(On.GetGameInstance()->GetWorld()); It; ++It)
			{
				Actors++;
				if (It->OwnerId.Number > 0)
				{
					FOwned& Its = Now.FindOrAdd(It->OwnerId.Number);
					Its.Count++;
					if (Its.Actors.Num() < MostActors)
					{
						Its.Actors.Add(*It);
					}
				}
			}
			if (ShownPlayers == Is.Players && ShownPlayer == Is.Player && Owned.OrderIndependentCompareEqual(Now))
			{
				return;
			}
			ShownPlayers = Is.Players;
			ShownPlayer = Is.Player;
			Owned = MoveTemp(Now);
			PlayersBox->ClearChildren();
			for (const int32 Player : Is.Players)
			{
				const FOwned Its = Owned.FindRef(Player);
				PlayersBox->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[SNew(STextBlock).Text(FText::Format(Player == Is.Player ? LOCTEXT("Mine", "Player {0} (this machine): {1} owned") : LOCTEXT("Player", "Player {0}: {1} owned"), Player, Its.Count))];
				for (const TWeakObjectPtr<ASimulatedActor>& One : Its.Actors)
				{
					PlayersBox->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(16, 0, 0, 0)
					[
						SNew(SHyperlink).Text(FText::FromString(One->GetActorLabel())).ToolTipText(LOCTEXT("SelectTip", "Selects it, for the Outliner and Details.")).OnNavigate_Lambda([One]
						{
							if (AActor* Actor = One.Get())
							{
								GEditor->SelectNone(false, true);
								GEditor->SelectActor(Actor, true, true);
							}
						})
					];
				}
				if (Its.Count > Its.Actors.Num())
				{
					PlayersBox->AddSlot().AutoHeight().Padding(16, 0, 0, 0)[SNew(STextBlock).Text(FText::Format(LOCTEXT("More", "and {0} more"), Its.Count - Its.Actors.Num()))];
				}
			}
		}

		void ReadNumbers(double Up, double Down, double Again)
		{
			const bool bGuest = !Is.bServer;
			int32 Row = 0;
			const auto Number = [this, &Row](const FText& Name, const FText& Tip, const FString& Value)
			{
				if (!Numbers.IsValidIndex(Row))
				{
					Numbers.AddDefaulted();
					const auto Of = [this, Row] { return Numbers.IsValidIndex(Row) ? Numbers[Row] : FNumber(); };
					NumbersBox->AddSlot().AutoHeight()
					[
						SNew(SHorizontalBox).Visibility(Seen([Of] { return !Of().Value.IsEmpty(); })).ToolTipText_Lambda([Of] { return Of().Tip; })
						+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(140)[SNew(STextBlock).Text_Lambda([Of] { return Of().Name; })]]
						+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text_Lambda([Of] { return Of().Value; })]
					];
				}
				Numbers[Row++] = { Name, Tip, FText::FromString(Value) };
			};
			if (bGuest)
			{
				Number(LOCTEXT("Ping", "Ping"), LOCTEXT("PingTip", "Round trip to the host, or to the relay in a Consensus room."), FString::Printf(TEXT("%d ms"), Is.PingMs));
			}
			if (bGuest || Is.bOpen)
			{
				Number(LOCTEXT("Upload", "Upload"), LOCTEXT("UploadTip", "Sent a second."), FString::Printf(TEXT("%.1f KB/s"), Up));
				Number(LOCTEXT("Download", "Download"), LOCTEXT("DownloadTip", "Received a second."), FString::Printf(TEXT("%.1f KB/s"), Down));
			}
			Number(LOCTEXT("Tick", "Tick"), LOCTEXT("TickTip", "The match's latest tick on this machine."), FString::FromInt(Is.Tick));
			if (bGuest)
			{
				Number(LOCTEXT("Ahead", "Ticks Ahead"), LOCTEXT("AheadTip", "Ticks this machine has run past the last confirmed one."), FString::FromInt(FMath::Max(Is.Tick - Is.Confirmed, 0)));
				Number(LOCTEXT("Delay", "Input Delay"), LOCTEXT("DelayTip", "Ticks this machine's input waits before it is used."), FString::FromInt(Is.DelayTicks));
				Number(LOCTEXT("Again", "Resimulated"), LOCTEXT("AgainTip", "Ticks run again a second, after one went otherwise than guessed."), FString::Printf(TEXT("%.0f ticks/s"), Again));
				Number(LOCTEXT("Desyncs", "Desyncs"), LOCTEXT("DesyncsTip", "Times the world was sent again because it came out differently here. It should stay 0."), FString::Printf(TEXT("%u"), Is.Desyncs));
			}
			Number(LOCTEXT("Actors", "Simulated Actors"), LOCTEXT("ActorsTip", "Actors that show an entity of the match."), FString::FromInt(Actors));
			for (; Row < Numbers.Num(); Row++)
			{
				Numbers[Row] = FNumber();
			}
		}

		struct FNumber
		{
			FText Name, Tip, Value;
		};

		TWeakObjectPtr<UPurrMatch> Match;
		FPurrStatus Is;
		double ReadAt = 0, RatesAt = 0;
		FText Said;
		FString Typed;
		TSharedPtr<SVerticalBox> PlayersBox, NumbersBox;
		TArray<int32> ShownPlayers;
		int32 ShownPlayer = 0, Actors = 0;
		TMap<int32, FOwned> Owned;
		TArray<FNumber> Numbers;
	};
}

void SPurrStatusButton::Construct(const FArguments&)
{
	ChildSlot
	[
		SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").VAlign(VAlign_Center).ToolTipText(LOCTEXT("ToolbarTip", "What this machine does in the match. Opens the Cheetah Match window, to host, join and see who is in it."))
		.OnClicked_Lambda([]
		{
			FGlobalTabmanager::Get()->TryInvokeTab(SPurrStatus::Tab);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text_Lambda([this] { return Said; })
		]
	];
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Read();
		return true;
	}), ReadEvery);
	Read();
}

void SPurrStatusButton::Read()
{
	const TArray<TWeakObjectPtr<UPurrMatch>> Matches = Playing();
	SetVisibility(Matches.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	Said = Matches.IsEmpty() ? FText() : Describe(Matches[0]->ReadStatus());
}

SPurrStatusButton::~SPurrStatusButton()
{
	FTSTicker::RemoveTicker(Ticker);
}

void SPurrStatus::Construct(const FArguments&)
{
	ChildSlot.Padding(8)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Visibility(Seen([this] { return Matches.IsEmpty(); })).Text(LOCTEXT("NoPlay", "Press Play in a level with simulated Actors to see its match."))]
		+ SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Boxes, SVerticalBox)]]
	];
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Follow();
		return true;
	}));
}

SPurrStatus::~SPurrStatus()
{
	FTSTicker::RemoveTicker(Ticker);
}

void SPurrStatus::Follow()
{
	TArray<TWeakObjectPtr<UPurrMatch>> Now = Playing();
	if (Now != Matches)
	{
		Matches = MoveTemp(Now);
		Boxes->ClearChildren();
		for (const TWeakObjectPtr<UPurrMatch>& One : Matches)
		{
			Boxes->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[SNew(SPurrMatchBox, One.Get())];
		}
	}
	for (int32 i = 0; i < Boxes->NumSlots(); i++)
	{
		StaticCastSharedRef<SPurrMatchBox>(Boxes->GetChildren()->GetChildAt(i))->Follow();
	}
}

#undef LOCTEXT_NAMESPACE
