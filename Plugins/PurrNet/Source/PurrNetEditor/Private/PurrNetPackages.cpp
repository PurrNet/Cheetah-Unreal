#include "PurrNetPackages.h"

void FPurrNetPackages::Tell(const FString& Why)
{
	Problem = Why;
	Changed.Broadcast();
}

const FPurrNetPackage* FPurrNetPackages::Find(const FString& Id) const
{
	return Packages.FindByPredicate([&Id](const FPurrNetPackage& One) { return One.Id == Id; });
}

TArray<const FPurrNetPackage*> FPurrNetPackages::NeedsOf(const FPurrNetPackage& Package) const
{
	TArray<const FPurrNetPackage*> Out;
	for (const FString& Id : Package.Needs)
	{
		if (const FPurrNetPackage* One = Find(Id))
		{
			Out.Add(One);
		}
	}
	return Out;
}

int32 FPurrNetPackages::Updates() const
{
	int32 Count = 0;
	for (const FPurrNetPackage& One : Packages)
	{
		Count += One.bAccess && Catalog.UpdateOf(One) ? 1 : 0;
	}
	return Count;
}

void FPurrNetPackages::Refresh()
{
	if (IsWorking())
	{
		return;
	}
	bLoading = true;
	Changed.Broadcast();
	const TWeakPtr<FPurrNetPackages> Weak = AsShared();
	const FString Key = FPurrNetSite::Key();
	if (Account.IsEmpty() && !Key.IsEmpty())
	{
		Site->Me([Weak, Key](const FString& Name, const FString&) // A key that isn't good is said by the list
		{
			const TSharedPtr<FPurrNetPackages> Self = Weak.Pin();
			if (Self && FPurrNetSite::Key() == Key)
			{
				Self->Account = Name;
				Self->Changed.Broadcast();
			}
		});
	}
	Site->List([Weak](TArray<FPurrNetPackage>&& Got, const FString& Why)
	{
		if (const TSharedPtr<FPurrNetPackages> Self = Weak.Pin())
		{
			Self->bLoading = false;
			Self->Packages = MoveTemp(Got);
			Self->ListProblem = Why;
			Self->Changed.Broadcast();
		}
	});
}

void FPurrNetPackages::Install(const FPurrNetPackage& Package, const FPurrNetVersion& Version)
{
	if (IsWorking())
	{
		return;
	}
	// What it needs goes first, and what that needs before it
	TArray<FStep> Steps;
	TSet<FString> Seen = { Package.Id };
	FString Without;
	const TFunction<void(const FPurrNetPackage&)> Gather = [&](const FPurrNetPackage& Of)
	{
		for (const FPurrNetPackage* One : NeedsOf(Of))
		{
			if (Seen.Contains(One->Id) || !Catalog.Installed(*One).IsEmpty())
			{
				continue;
			}
			Seen.Add(One->Id);
			Gather(*One);
			const FPurrNetVersion* Newest = One->Newest(TEXT("release"));
			Newest = Newest ? Newest : One->Newest(TEXT("dev"));
			if (Newest)
			{
				Steps.Add({ *One, *Newest });
			}
			else
			{
				Without = FString::Printf(TEXT("%s has no released version, and %s needs it."), *One->Name, *Of.Name);
			}
		}
	};
	Gather(Package);
	if (!Without.IsEmpty())
	{
		Tell(Without);
		return;
	}
	Steps.Add({ Package, Version });
	Work(MoveTemp(Steps), {});
}

void FPurrNetPackages::UpdateAll()
{
	if (IsWorking())
	{
		return;
	}
	TArray<FStep> Steps;
	for (const FPurrNetPackage& One : Packages)
	{
		const FPurrNetVersion* To = One.bAccess ? Catalog.UpdateOf(One) : nullptr;
		if (To)
		{
			Steps.Add({ One, *To });
		}
	}
	Work(MoveTemp(Steps), {});
}

void FPurrNetPackages::Work(TArray<FStep> Steps, TArray<FPurrNetPackage> Finished)
{
	if (!Steps.Num())
	{
		End(Finished, false, FString());
		return;
	}
	const FStep Now = Steps[0];
	Steps.RemoveAt(0);
	Busy = Now.Package.Folder;
	Tell(FString());
	const TWeakPtr<FPurrNetPackages> Weak = AsShared();
	Site->Install(Catalog, Now.Package, Now.Version, [Weak, Now, Steps, Finished](const FString& Why)
	{
		const TSharedPtr<FPurrNetPackages> Self = Weak.Pin();
		if (!Self)
		{
			return;
		}
		if (!Why.IsEmpty())
		{
			Self->End(Finished, false, Why);
			return;
		}
		TArray<FPurrNetPackage> More = Finished;
		More.Add(Now.Package);
		Self->Work(Steps, MoveTemp(More));
	});
}

void FPurrNetPackages::Remove(const FPurrNetPackage& Package)
{
	if (!IsWorking())
	{
		const FString Why = Catalog.Remove(Package);
		End(Why.IsEmpty() ? TArray<FPurrNetPackage>{ Package } : TArray<FPurrNetPackage>(), true, Why);
	}
}

void FPurrNetPackages::End(const TArray<FPurrNetPackage>& Finished, bool bRemoved, const FString& Why)
{
	Busy.Reset();
	Tell(Why);
	if (Finished.Num())
	{
		Done.Broadcast(Finished, bRemoved);
	}
}

FString FPurrNetPackages::SignIn(float Seconds)
{
	Problem.Reset();
	const TWeakPtr<FPurrNetPackages> Weak = AsShared();
	const FString Page = Site->SignIn([Weak](const FString& Why)
	{
		if (const TSharedPtr<FPurrNetPackages> Self = Weak.Pin())
		{
			Self->Account.Reset();
			Self->Tell(Why);
			if (Why.IsEmpty())
			{
				Self->Refresh();
			}
		}
	}, Seconds);
	Changed.Broadcast();
	return Page;
}

void FPurrNetPackages::CancelSignIn()
{
	Site->Cancel();
	Changed.Broadcast();
}

void FPurrNetPackages::SignOut()
{
	Site->Cancel();
	FPurrNetSite::Forget();
	Account.Reset();
	Tell(FString());
	Refresh();
}

void FPurrNetPackages::PasteKey(const FString& Pasted)
{
	const FString Key = Pasted.TrimStartAndEnd();
	const FString Before = FPurrNetSite::Key();
	const FString Why = Key.IsEmpty() ? TEXT("Paste an API key first. Copy it from purrnet.dev/profile.") : FPurrNetSite::Keep(Key);
	if (!Why.IsEmpty())
	{
		Tell(Why);
		return;
	}
	const TWeakPtr<FPurrNetPackages> Weak = AsShared();
	Site->Me([Weak, Before](const FString& Name, const FString& Bad)
	{
		if (!Bad.IsEmpty())
		{
			FPurrNetSite::Forget();
			if (!Before.IsEmpty())
			{
				FPurrNetSite::Keep(Before);
			}
		}
		if (const TSharedPtr<FPurrNetPackages> Self = Weak.Pin())
		{
			Self->Account = Bad.IsEmpty() ? Name : Self->Account;
			Self->Tell(Bad.Contains(TEXT("(401)")) ? FString(TEXT("purrnet.dev didn't take this API key, so it isn't kept. Copy it again from purrnet.dev/profile.")) : Bad);
			if (Bad.IsEmpty())
			{
				Self->Refresh();
			}
		}
	});
}
