#pragma once

#include "CoreMinimal.h"
#include "PurrNetCatalog.h"
#include "PurrNetSite.h"

/** The PurrNet Packages window without its looks: what it lists, who is signed in, and each of its buttons. */
class PURRNETEDITOR_API FPurrNetPackages : public TSharedFromThis<FPurrNetPackages>
{
public:
	explicit FPurrNetPackages(const FString& Plugins) : Catalog(Plugins) {}

	void Refresh();
	void Install(const FPurrNetPackage& Package, const FPurrNetVersion& Version); // With what it needs
	void Remove(const FPurrNetPackage& Package);
	void UpdateAll();
	int32 Updates() const;

	FString SignIn(float Seconds = 300); // The page to open, empty where it can't be
	void PasteKey(const FString& Pasted); // Kept only if purrnet.dev takes it
	void CancelSignIn();
	void SignOut();
	bool IsSigningIn() const { return Site->IsSigningIn(); }
	bool IsWorking() const { return bLoading || !Busy.IsEmpty(); }

	const FPurrNetPackage* Find(const FString& Id) const;
	TArray<const FPurrNetPackage*> NeedsOf(const FPurrNetPackage& Package) const;

	FPurrNetCatalog Catalog;
	TArray<FPurrNetPackage> Packages;
	FString ListProblem; // Why there's no list
	FString Problem;     // Why the last thing pressed didn't work
	FString Account;
	FString Busy; // The folder of what is being put in place
	bool bLoading = false;

	FSimpleMulticastDelegate Changed;
	/** Plugins put in or taken out, which Unreal has to open again for. */
	TMulticastDelegate<void(const TArray<FPurrNetPackage>&, bool bRemoved)> Done;

private:
	struct FStep
	{
		FPurrNetPackage Package;
		FPurrNetVersion Version;
	};
	void Work(TArray<FStep> Steps, TArray<FPurrNetPackage> Finished);
	void End(const TArray<FPurrNetPackage>& Finished, bool bRemoved, const FString& Why);
	void Tell(const FString& Why);

	TSharedRef<FPurrNetSite> Site = MakeShared<FPurrNetSite>();
};
