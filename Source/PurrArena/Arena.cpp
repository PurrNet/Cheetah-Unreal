#include "Arena.h"

#include "Hero.h"

void AArena::Join(FPlayerID Player)
{
	const FVector At = Corner(Joined);
	AHero* Hero = Match::Spawn<AHero>(At, FVector(-At.X, -At.Y, 0).Rotation());
	Hero->Number = Joined;
	Hero->Home = At;
	Hero->GiveOwnership(Player);
	Joined++;
}

void AArena::Leave(FPlayerID Player)
{
	for (AHero* Hero : Match::FindAll<AHero>())
	{
		if (Hero->OwnerId == Player) Hero->Destroy();
	}
}

void AArena::Restart(FPlayerID Sender)
{
	Match::Send(FRestarted{});
}

FVector AArena::Corner(int32 Index) const
{
	const float X = Index % 4 < 2 ? -500 : 500;
	const float Y = Index % 2 == 0 ? -900 : 900;
	return FVector(X, Y, 101);
}
