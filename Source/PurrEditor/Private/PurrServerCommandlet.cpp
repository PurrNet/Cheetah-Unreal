#include "PurrServerCommandlet.h"

#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrModule.h"

int32 UPurrServerCommandlet::Main(const FString& Words)
{
	FString Map, Out;
	FParse::Value(*Words, TEXT("Map="), Map);
	FParse::Value(*Words, TEXT("Out="), Out);
	if (Map.IsEmpty() || Out.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("A dedicated server is of one level, and goes somewhere: -run=PurrServer -Map=/Game/Maps/Arena -Out=Builds/arena-server [-Play] [-Linux]"));
		return 1;
	}
	if (!Map.StartsWith(TEXT("/")))
	{
		FString Found;
		FPackageName::SearchForPackageOnDisk(Map + FPackageName::GetMapPackageExtension(), &Found);
		Map = Found.IsEmpty() ? Map : Found;
	}
	const FPurrLevel Level(Map);
	if (!Level.World())
	{
		UE_LOG(LogPurr, Error, TEXT("The project has no level %s. Give -Map its path, as /Game/Maps/Arena."), *Map);
		return 1;
	}
	if (!FPurrBuild::IsWanted(Level.World()))
	{
		UE_LOG(LogPurr, Error, TEXT("%s has no simulated Actor, so there's no match to build a server of. Give -Map the level that has them."), *Map);
		return 1;
	}
	Out.RemoveFromEnd(TEXT(".exe"));
	return FPurrBuild::BuildServer(Level.World(), FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Out) ? FPaths::LaunchDir() / Out : Out), !FParse::Param(*Words, TEXT("Play")), FParse::Param(*Words, TEXT("Linux"))) ? 0 : 1;
}
