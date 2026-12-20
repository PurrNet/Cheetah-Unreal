#pragma once

#include "CoreMinimal.h"
#include "PurrNetPackages.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class SHorizontalBox;
class SVerticalBox;

/** PurrNet Packages, laid out as Unity's window of that name (notes/unreal/packages-window.md). */
class PURRNETEDITOR_API SPurrNetPackages : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPurrNetPackages) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const TSharedRef<FPurrNetPackages>& InModel);

	void Pick(const FString& Id);
	void AskKey(bool bAsk);

	/** Release notes as GitHub has them, as plain lines. */
	static FString Plain(const FString& Markdown);

private:
	void Show();
	void ShowAccount();
	void ShowList();
	void ShowPicked();
	TSharedRef<SWidget> Channel(const FPurrNetPackage& Package, const TCHAR* Name, const FString& Has);

	TSharedPtr<FPurrNetPackages> Model;
	TSharedPtr<SVerticalBox> List, Picked;
	TSharedPtr<SHorizontalBox> AccountRow;
	TSharedPtr<SEditableTextBox> KeyBox;
	TMap<FString, FString> Chosen; // The version picked in a channel's list, by package and channel
	FString Search, PickedId;
	bool bAskKey = false;
};
