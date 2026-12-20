#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrNetCatalog.h"

class FSocket;

/** purrnet.dev for the window: the account, the packages it lists, their zips. Each answer comes on the game thread. */
class PURRNETEDITOR_API FPurrNetSite : public TSharedFromThis<FPurrNetSite>
{
public:
	~FPurrNetSite();

	/** https://purrnet.dev/api, or $PURRNET_API. */
	static FString Api();

	/** The kept key of the account, empty when signed out. Outside every project, or under $PURRNET_CONFIG. */
	static FString Key();
	static FString Keep(const FString& Key); // Empty, or why it isn't kept
	static void Forget();

	/** Why is empty where it went well. */
	void Me(TFunction<void(const FString& Name, const FString& Why)> Then);
	void List(TFunction<void(TArray<FPurrNetPackage>&& Packages, const FString& Why)> Then);
	void Install(const FPurrNetCatalog& Into, const FPurrNetPackage& Package, const FPurrNetVersion& Version, TFunction<void(const FString& Why)> Then);

	/** Waits on 127.0.0.1 for the key the browser's sign-in page hands over. The page's address, empty where it can't: Then says why. */
	FString SignIn(TFunction<void(const FString& Why)> Then, float Seconds = 300);
	void Cancel();
	bool IsSigningIn() const { return Listener != nullptr; }

private:
	struct FPeer
	{
		FSocket* Socket;
		FString Text;
	};
	void Ask(const FString& Url, TFunction<void(const TArray<uint8>& Body, const FString& Why)> Then);
	bool Listen(float);
	static bool Answer(FSocket* Socket, int32 Code, const TCHAR* Reason, const TCHAR* Body);

	FSocket* Listener = nullptr;
	TArray<FPeer> Peers;
	double Until = 0;
	float Wait = 0;
	TFunction<void(const FString&)> SignedIn;
	FTSTicker::FDelegateHandle Ticker;
};
