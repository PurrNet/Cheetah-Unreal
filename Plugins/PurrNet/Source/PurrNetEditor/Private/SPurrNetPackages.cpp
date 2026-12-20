#include "SPurrNetPackages.h"

#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformProcess.h"
#include "Internationalization/Regex.h"
#include "PurrNetStyle.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PurrNet"

namespace
{
	const FLinearColor Have(0.13f, 0.6f, 0.13f), Newer(1.0f, 0.54f, 0.06f), Newest(0.13f, 0.45f, 1.0f);

	FText Say(const FString& Text)
	{
		return FText::FromString(Text);
	}

	TSharedRef<STextBlock> Line(const FString& Text, const FSlateColor& Color = FSlateColor::UseForeground())
	{
		return SNew(STextBlock).Text(Say(Text)).ColorAndOpacity(Color).AutoWrapText(true);
	}

	TSharedRef<STextBlock> Heading(const FString& Text, int32 Size)
	{
		return SNew(STextBlock).Text(Say(Text)).Font(FCoreStyle::GetDefaultFontStyle("Bold", Size));
	}

	TSharedRef<SWidget> Web(const FString& Text, const FString& Url)
	{
		return SNew(SHyperlink).Text(Say(Text)).OnNavigate_Lambda([Url] { FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); });
	}

	TSharedRef<SWidget> Badge(const FString& Text, const FLinearColor& Color)
	{
		return SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).BorderBackgroundColor(Color.CopyWithNewOpacity(0.25f)).Padding(FMargin(6, 2))
			[SNew(STextBlock).Text(Say(Text))];
	}

	TSharedRef<SButton> Press(const FString& Text, TFunction<void()> Does, bool bCan = true)
	{
		return SNew(SButton).Text(Say(Text)).VAlign(VAlign_Center).IsEnabled(bCan).OnClicked_Lambda([Does = MoveTemp(Does)]
		{
			Does();
			return FReply::Handled();
		});
	}
}

void SPurrNetPackages::Construct(const FArguments&, const TSharedRef<FPurrNetPackages>& InModel)
{
	Model = InModel;
	Model->Changed.AddSP(this, &SPurrNetPackages::Show);
	const auto SignIn = [this]
	{
		Model->PasteKey(KeyBox->GetText().ToString());
		AskKey(false);
	};
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Header")).Padding(FMargin(8, 6))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SImage).Image(FPurrNetStyle::Logo())]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8, 0)[Heading(TEXT("PurrNet Packages"), 13)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SAssignNew(AccountRow, SHorizontalBox)]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Panel")).Padding(8).Visibility_Lambda([this] { return bAskKey ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SAssignNew(KeyBox, SEditableTextBox).IsPassword(true).HintText(LOCTEXT("KeyHint", "The API key from your purrnet.dev profile"))
					.OnTextCommitted_Lambda([SignIn](const FText&, ETextCommit::Type How)
					{
						if (How == ETextCommit::OnEnter)
						{
							SignIn();
						}
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)[Press(TEXT("Sign In"), SignIn)]
				+ SHorizontalBox::Slot().AutoWidth()[Press(TEXT("Cancel"), [this] { AskKey(false); })]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)[Web(TEXT("Get the API key"), TEXT("https://purrnet.dev/profile"))]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Panel")).Padding(8).Visibility_Lambda([this] { return Model->Problem.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
			[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Newer).Text_Lambda([this] { return Say(Model->Problem); })]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SSplitter)
			+ SSplitter::Slot().Value(0.32f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4)
				[
					SNew(SSearchBox).OnTextChanged_Lambda([this](const FText& Text)
					{
						Search = Text.ToString();
						ShowList();
					})
				]
				+ SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(List, SVerticalBox)]]
			]
			+ SSplitter::Slot().Value(0.68f)[SNew(SScrollBox) + SScrollBox::Slot().Padding(12)[SAssignNew(Picked, SVerticalBox)]]
		]
	];
	Show();
}

void SPurrNetPackages::Pick(const FString& Id)
{
	PickedId = Id;
	Show();
}

void SPurrNetPackages::AskKey(bool bAsk)
{
	bAskKey = bAsk;
	KeyBox->SetText(FText()); // A key isn't left standing
}

void SPurrNetPackages::Show()
{
	ShowAccount();
	ShowList();
	ShowPicked();
}

void SPurrNetPackages::ShowAccount()
{
	AccountRow->ClearChildren();
	const auto Add = [this](TSharedRef<SWidget> Widget) { AccountRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(3, 0)[Widget]; };
	FPurrNetPackages* Own = Model.Get();
	if (Model->IsSigningIn())
	{
		Add(SNew(STextBlock).Text(LOCTEXT("Finish", "Finish signing in in your browser...")));
		Add(Press(TEXT("Cancel"), [Own] { Own->CancelSignIn(); }));
	}
	else if (!FPurrNetSite::Key().IsEmpty())
	{
		Add(SNew(STextBlock).Text(Say(Model->Account)));
		Add(Press(TEXT("Sign Out"), [Own] { Own->SignOut(); }, !Model->IsWorking()));
	}
	else
	{
		Add(Press(TEXT("Sign In"), [Own]
		{
			const FString Page = Own->SignIn();
			if (!Page.IsEmpty())
			{
				FPlatformProcess::LaunchURL(*Page, nullptr, nullptr);
			}
		}));
		Add(Press(TEXT("Paste API Key"), [this] { AskKey(true); }));
	}
	if (const int32 Updates = Model->Updates())
	{
		Add(Press(FString::Printf(TEXT("Update All (%d)"), Updates), [Own] { Own->UpdateAll(); }, !Model->IsWorking()));
	}
	Add(Press(TEXT("Refresh"), [Own] { Own->Refresh(); }, !Model->IsWorking()));
}

void SPurrNetPackages::ShowList()
{
	List->ClearChildren();
	FString Category;
	bool bFirst = true;
	for (const FPurrNetPackage& One : Model->Packages)
	{
		if (!Search.IsEmpty() && !One.Name.Contains(Search) && !One.Description.Contains(Search) && !One.Folder.Contains(Search))
		{
			continue;
		}
		if (bFirst || One.Category != Category)
		{
			bFirst = false;
			Category = One.Category;
			List->AddSlot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush("Brushes.Header")).Padding(FMargin(8, 4))
				[Line(Category.IsEmpty() ? FString(TEXT("OTHER")) : Category.ToUpper(), FSlateColor::UseSubduedForeground())]
			];
		}
		const FString Has = Model->Catalog.Installed(One);
		const bool bUpdate = Model->Catalog.UpdateOf(One) != nullptr;
		const FString State = Model->Busy == One.Folder ? FString(TEXT("...")) : bUpdate ? FString(TEXT("UPDATE")) : !Has.IsEmpty() ? TEXT("v") + Has : FString(One.bEarly ? TEXT("EARLY") : TEXT(""));
		List->AddSlot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FAppStyle::GetBrush(One.Id == PickedId ? "Brushes.Select" : "Brushes.Recessed")).Padding(0)
			[
				SNew(SButton).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(FMargin(10, 5)).OnClicked_Lambda([this, Id = One.Id]
				{
					Pick(Id);
					return FReply::Handled();
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(Say(One.Name))]
					+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Text(Say(State)).ColorAndOpacity(!Has.IsEmpty() && !bUpdate ? Have : Newer)]
				]
			]
		];
	}
}

void SPurrNetPackages::ShowPicked()
{
	Picked->ClearChildren();
	const auto Add = [this](TSharedRef<SWidget> Widget, EHorizontalAlignment Align = HAlign_Fill) { Picked->AddSlot().AutoHeight().HAlign(Align).Padding(0, 0, 0, 8)[Widget]; };
	const FSlateColor Quiet = FSlateColor::UseSubduedForeground();
	if (Model->bLoading)
	{
		Add(Line(TEXT("Loading packages..."), Quiet));
		return;
	}
	if (!Model->ListProblem.IsEmpty())
	{
		Add(Line(Model->ListProblem, Newer));
		Add(Press(TEXT("Retry"), [Own = Model.Get()] { Own->Refresh(); }), HAlign_Left);
		return;
	}
	const FPurrNetPackage* One = Model->Find(PickedId);
	if (!One)
	{
		Add(Line(Model->Packages.Num() ? TEXT("Select a package to view details.") : TEXT("No packages available."), Quiet));
		return;
	}
	const FString Has = Model->Catalog.Installed(*One);
	const FPurrNetVersion* Update = Model->Catalog.UpdateOf(*One);
	const FPurrNetVersion* Release = One->Newest(TEXT("release"));
	const FPurrNetVersion* Latest = Release ? Release : One->Newest(TEXT("dev"));

	const TSharedRef<SHorizontalBox> Title = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1)[Heading(One->Name, 15)];
	const auto Mark = [&Title](const FString& Text, const FLinearColor& Color) { Title->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)[Badge(Text, Color)]; };
	if (One->bEarly)
	{
		Mark(TEXT("EARLY ACCESS"), Newer);
	}
	if (Update)
	{
		Mark(TEXT("UPDATE"), Newer);
	}
	if (!Has.IsEmpty())
	{
		Mark(TEXT("v") + Has, Have);
	}
	else if (Latest)
	{
		Mark(TEXT("v") + Latest->Version, Newest);
	}
	Add(Title);
	if (!One->Description.IsEmpty())
	{
		Add(Line(One->Description));
	}
	const FString Page = TEXT("purrnet.dev/packages/") + One->Slug;
	if (!One->Slug.IsEmpty())
	{
		Add(Web(Page, TEXT("https://") + Page), HAlign_Left);
	}
	FString Facts = TEXT("Folder: Plugins/") + One->Folder;
	Facts += Has.IsEmpty() ? FString() : TEXT("\nInstalled: v") + Has;
	Facts += Latest ? TEXT("\nLatest: v") + Latest->Version : FString();
	const TCHAR* Before = TEXT("\nNeeds: ");
	for (const FPurrNetPackage* Each : Model->NeedsOf(*One))
	{
		Facts += Before + Each->Name + (Model->Catalog.Installed(*Each).IsEmpty() ? TEXT(" (installed with it)") : TEXT(" (installed)"));
		Before = TEXT(", ");
	}
	Add(Line(Facts, Quiet));
	Add(SNew(SSeparator));

	if (!One->bAccess)
	{
		Add(Line(TEXT("This package needs the ") + One->Tier + (FPurrNetSite::Key().IsEmpty() ? TEXT(" membership. Sign in with an account that has it, or see ")
			: TEXT(" membership, which your account doesn't have. See ")) + Page + TEXT("."), Newer));
	}
	else if (!Latest)
	{
		Add(Line(TEXT("This package has no released version yet."), Quiet));
	}
	else
	{
		for (const TCHAR* Name : { TEXT("release"), TEXT("dev") })
		{
			if (One->Newest(Name))
			{
				Add(Channel(*One, Name, Has), HAlign_Left);
			}
		}
	}
	if (!Has.IsEmpty()) // Also where the membership is gone
	{
		Add(Press(TEXT("Remove Package"), [Own = Model.Get(), Package = *One] { Own->Remove(Package); }, !Model->IsWorking()), HAlign_Left);
	}
	const FPurrNetVersion* Told = Update ? Update : Latest;
	if (Told && !Told->Notes.IsEmpty())
	{
		Add(SNew(SSeparator));
		Add(Heading(FString::Printf(TEXT("Release Notes (v%s)"), *Told->Version), 11));
		Add(Line(Plain(Told->Notes)));
	}
}

// Install, Update to or Switch to a channel's version, and the list to pick another of them
TSharedRef<SWidget> SPurrNetPackages::Channel(const FPurrNetPackage& Package, const TCHAR* Name, const FString& Has)
{
	const FString Key = Package.Id + TEXT(" ") + Name;
	const FString* Wanted = Chosen.Find(Key);
	TArray<FString> Versions;
	const FPurrNetVersion* Picks = nullptr;
	for (const FPurrNetVersion& One : Package.Versions)
	{
		if (One.Channel == Name)
		{
			Versions.Add(One.Version);
			Picks = !Picks || (Wanted && *Wanted == One.Version) ? &One : Picks;
		}
	}
	const int32 By = Has.IsEmpty() ? 1 : FPurrNetCatalog::Compare(Picks->Version, Has);
	const TCHAR* Verb = Has.IsEmpty() ? TEXT("Install") : By > 0 ? TEXT("Update to") : TEXT("Switch to");
	const TCHAR* Label = FCString::Strcmp(Name, TEXT("dev")) ? TEXT("Release") : TEXT("Dev");
	const FString Text = Model->Busy == Package.Folder ? FString(TEXT("Installing...")) : By == 0 ? FString(TEXT("Installed")) : FString::Printf(TEXT("%s %s v%s"), Verb, Label, *Picks->Version);
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).MinDesiredWidth(200)
			[Press(Text, [Own = Model.Get(), Package, Version = *Picks] { Own->Install(Package, Version); }, !Model->IsWorking() && By != 0)]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
		[
			SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(Say(TEXT("v") + Picks->Version))].OnGetMenuContent_Lambda([this, Key, Versions]
			{
				FMenuBuilder Menu(true, nullptr);
				for (const FString& One : Versions)
				{
					Menu.AddMenuEntry(Say(TEXT("v") + One), FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateSPLambda(this, [this, Key, One]
					{
						Chosen.Add(Key, One);
						ShowPicked();
					})));
				}
				return Menu.MakeWidget(nullptr, 400);
			})
		];
}

FString SPurrNetPackages::Plain(const FString& Markdown)
{
	TArray<FString> Lines;
	Markdown.Replace(TEXT("\r"), TEXT("")).ParseIntoArray(Lines, TEXT("\n"));
	FString Out;
	for (FString Text : Lines)
	{
		const bool bHeading = Text.StartsWith(TEXT("#"));
		while (Text.RemoveFromStart(TEXT("#"))) {}
		Text.TrimStartAndEndInline();
		if (Text.RemoveFromStart(TEXT("* ")) || Text.RemoveFromStart(TEXT("- ")))
		{
			Text = TEXT("  •  ") + Text;
		}
		Text.ReplaceInline(TEXT("**"), TEXT(""));
		// [words](link): the words
		FString Read;
		int32 At = 0;
		static const FRegexPattern Links(TEXT("\\[([^\\]]+)\\]\\([^)]*\\)"));
		FRegexMatcher Find(Links, Text);
		while (Find.FindNext())
		{
			Read += Text.Mid(At, Find.GetMatchBeginning() - At) + Find.GetCaptureGroup(1);
			At = Find.GetMatchEnding();
		}
		Out += (Out.IsEmpty() ? TEXT("") : bHeading ? TEXT("\n\n") : TEXT("\n")) + Read + Text.Mid(At);
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
