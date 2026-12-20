#include "PurrNetCatalog.h"

#include "Dom/JsonObject.h"
#include "FileUtilities/ZipArchiveReader.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* const Old = TEXT(".purrnet-old");

	FString Said(const FJsonObject& From, const TCHAR* Name)
	{
		FString Is;
		From.TryGetStringField(Name, Is); // Null is none
		return Is;
	}

	bool IsNumber(const FString& Part)
	{
		for (const TCHAR Letter : Part)
		{
			if (Letter < '0' || Letter > '9')
			{
				return false;
			}
		}
		return Part.Len() > 0 && Part.Len() < 10;
	}

	// 1.2.3-beta.4: its three numbers, and what is after the `-`
	bool Split(const FString& Text, int32 (&Numbers)[3], TArray<FString>& Before)
	{
		FString Core = Text, Rest, Pre;
		Core.RemoveFromStart(TEXT("v"));
		if (Core.Split(TEXT("+"), &Rest, nullptr)) Core = Rest;
		if (Core.Split(TEXT("-"), &Rest, &Pre)) Core = Rest;
		TArray<FString> Parts;
		Core.ParseIntoArray(Parts, TEXT("."), false);
		for (int32 i = 0; i < 3; i++)
		{
			if (Parts.Num() != 3 || !IsNumber(Parts[i]))
			{
				return false;
			}
			Numbers[i] = FCString::Atoi(*Parts[i]);
		}
		if (!Pre.IsEmpty()) // Nothing would be one empty part
		{
			Pre.ParseIntoArray(Before, TEXT("."), false);
		}
		return true;
	}
}

const FPurrNetVersion* FPurrNetPackage::Newest(const TCHAR* Channel) const
{
	return Versions.FindByPredicate([Channel](const FPurrNetVersion& One) { return One.Channel == Channel; });
}

int32 FPurrNetCatalog::Compare(const FString& A, const FString& B)
{
	int32 X[3], Y[3];
	TArray<FString> P, Q;
	const bool bA = Split(A, X, P), bB = Split(B, Y, Q);
	if (!bA || !bB)
	{
		return int32(bA) - int32(bB);
	}
	for (int32 i = 0; i < 3; i++)
	{
		if (X[i] != Y[i])
		{
			return X[i] > Y[i] ? 1 : -1;
		}
	}
	if (!P.Num() || !Q.Num()) // A release is newer than what came before it
	{
		return int32(!P.Num()) - int32(!Q.Num());
	}
	for (int32 i = 0; i < FMath::Min(P.Num(), Q.Num()); i++)
	{
		const bool bP = IsNumber(P[i]), bQ = IsNumber(Q[i]);
		const int32 By = bP && bQ ? FCString::Atoi(*P[i]) - FCString::Atoi(*Q[i]) : bP != bQ ? (bP ? -1 : 1) : P[i].Compare(Q[i], ESearchCase::CaseSensitive);
		if (By)
		{
			return By > 0 ? 1 : -1;
		}
	}
	return FMath::Sign(P.Num() - Q.Num());
}

bool FPurrNetCatalog::IsFolder(const FString& Name)
{
	for (const TCHAR Letter : Name)
	{
		if (Letter > 127 || !(FChar::IsAlnum(Letter) || Letter == '_' || Letter == '-'))
		{
			return false;
		}
	}
	return Name.Len() > 0 && Name.Len() <= 64;
}

FString FPurrNetCatalog::Parse(const FString& Text, TArray<FPurrNetPackage>& Out)
{
	Out.Reset();
	TSharedPtr<FJsonObject> Answer;
	const TArray<TSharedPtr<FJsonValue>>* All = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Answer) || !Answer || !Answer->TryGetArrayField(TEXT("packages"), All))
	{
		return TEXT("Couldn't read the package list from purrnet.dev. Press Refresh. If it stays, update the PurrNet plugin.");
	}
	for (const TSharedPtr<FJsonValue>& Value : *All)
	{
		const TSharedPtr<FJsonObject>* At = nullptr;
		// A site that doesn't say the engine lists none here: what it has is Unity's
		if (!Value->TryGetObject(At) || Said(**At, TEXT("engine")) != TEXT("unreal"))
		{
			continue;
		}
		const FJsonObject& From = **At;
		FPurrNetPackage One;
		bool bHidden = false;
		From.TryGetBoolField(TEXT("is_hidden"), bHidden);
		One.Folder = Said(From, TEXT("upm_package_name"));
		if (bHidden || !IsFolder(One.Folder))
		{
			continue;
		}
		One.Id = Said(From, TEXT("id"));
		One.Name = Said(From, TEXT("display_name"));
		One.Name = One.Name.IsEmpty() ? One.Folder : One.Name;
		One.Slug = Said(From, TEXT("slug"));
		One.Category = Said(From, TEXT("category"));
		One.Description = Said(From, TEXT("description"));
		One.Tier = Said(From, TEXT("required_tier"));
		From.TryGetNumberField(TEXT("display_order"), One.Order);
		From.TryGetBoolField(TEXT("is_early_access"), One.bEarly);
		From.TryGetBoolField(TEXT("has_access"), One.bAccess);
		From.TryGetStringArrayField(TEXT("dependency_ids"), One.Needs);
		const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
		if (From.TryGetArrayField(TEXT("versions"), Versions))
		{
			for (const TSharedPtr<FJsonValue>& Each : *Versions)
			{
				const TSharedPtr<FJsonObject>* Its = nullptr;
				int32 Numbers[3];
				TArray<FString> Before;
				if (Each->TryGetObject(Its) && Split(Said(**Its, TEXT("version")), Numbers, Before))
				{
					One.Versions.Add({ Said(**Its, TEXT("id")), Said(**Its, TEXT("version")), Said(**Its, TEXT("channel")), Said(**Its, TEXT("release_notes")) });
				}
			}
		}
		One.Versions.StableSort([](const FPurrNetVersion& A, const FPurrNetVersion& B) { return Compare(A.Version, B.Version) > 0; });
		Out.Add(MoveTemp(One));
	}
	Out.StableSort([](const FPurrNetPackage& A, const FPurrNetPackage& B)
	{
		return A.Category != B.Category ? A.Category < B.Category : A.Order != B.Order ? A.Order < B.Order : A.Name < B.Name;
	});
	return FString();
}

FString FPurrNetCatalog::Installed(const FPurrNetPackage& Package) const
{
	FString Text;
	TSharedPtr<FJsonObject> Is;
	const FString File = Plugins / Package.Folder / Package.Folder + TEXT(".uplugin");
	if (!FFileHelper::LoadFileToString(Text, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent))
	{
		return FString();
	}
	const FString Version = FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Is) && Is ? Said(*Is, TEXT("VersionName")) : FString();
	return Version.IsEmpty() ? TEXT("0.0.0") : Version;
}

const FPurrNetVersion* FPurrNetCatalog::UpdateOf(const FPurrNetPackage& Package) const
{
	const FString Has = Installed(Package);
	const bool bDev = Has.Contains(TEXT("-"));
	const FPurrNetVersion* To = Has.IsEmpty() ? nullptr : Package.Newest(bDev ? TEXT("dev") : TEXT("release"));
	if (bDev && !To)
	{
		To = Package.Newest(TEXT("release"));
	}
	return To && Compare(To->Version, Has) > 0 ? To : nullptr;
}

FString FPurrNetCatalog::Install(const FString& Zip, const FPurrNetPackage& Package) const
{
	const FZipArchiveReader Archive(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Zip));
	if (!Archive.IsValid())
	{
		return TEXT("The download isn't a zip Unreal can open. Try again.");
	}
	// Every file is the plugin's own, or nothing is touched
	const FString Root = Package.Folder + TEXT("/");
	TArray<TPair<FString, TArray<uint8>>> Whole;
	TSet<FString> Kept;
	for (const FString& Name : Archive.GetFileNames())
	{
		if (Name.EndsWith(TEXT("/")))
		{
			continue;
		}
		TArray<FString> Parts;
		Name.ParseIntoArray(Parts, TEXT("/"), false);
		const bool bOut = !Name.StartsWith(Root, ESearchCase::CaseSensitive) || Name.Contains(TEXT("\\")) || Name.Contains(TEXT(":")) || Parts.Contains(TEXT("..")) || Parts.Contains(TEXT(".")) || Parts.Contains(TEXT(""));
		if (bOut)
		{
			return FString::Printf(TEXT("\"%s\" in the zip isn't inside %s. Nothing was installed. Report this to PurrNet."), *Name, *Root);
		}
		TArray<uint8> Bytes;
		if (!Archive.TryReadFile(Name, Bytes))
		{
			return FString::Printf(TEXT("\"%s\" in the zip is damaged. Nothing was installed. Try again."), *Name);
		}
		Kept.Add(Plugins / Name);
		Whole.Emplace(Name, MoveTemp(Bytes));
	}
	const FString Own = Root + Package.Folder + TEXT(".uplugin");
	if (!Kept.Contains(Plugins / Own))
	{
		return FString::Printf(TEXT("The zip has no %s. Nothing was installed. Report this to PurrNet."), *Own);
	}
	// What says its version goes last, so one that stopped half way isn't taken for whole
	Whole.StableSort([&Own](const TPair<FString, TArray<uint8>>& A, const TPair<FString, TArray<uint8>>& B) { return A.Key != Own && B.Key == Own; });
	for (const TPair<FString, TArray<uint8>>& File : Whole)
	{
		const FString Why = Put(Plugins / File.Key, File.Value);
		if (!Why.IsEmpty())
		{
			return Why;
		}
	}
	DropAllBut(Plugins / Package.Folder, Kept); // The old version's, and what was compiled of it
	return FString();
}

FString FPurrNetCatalog::Remove(const FPurrNetPackage& Package) const
{
	if (!IsFolder(Package.Folder))
	{
		return FString::Printf(TEXT("\"%s\" isn't a plugin's folder."), *Package.Folder);
	}
	const FString Own = Plugins / Package.Folder / Package.Folder + TEXT(".uplugin");
	DropAllBut(Plugins / Package.Folder, {});
	return IFileManager::Get().FileExists(*Own) ? FString::Printf(TEXT("Couldn't remove %s. Check that no other program has it open, and remove it again."), *Own) : FString();
}

FString FPurrNetCatalog::Put(const FString& Path, const TArray<uint8>& Bytes) const
{
	IFileManager& Files = IFileManager::Get();
	if (!FFileHelper::SaveArrayToFile(Bytes, *Path, &Files, FILEWRITE_Silent))
	{
		// Windows lets a loaded library be renamed, not written
		Files.Delete(*(Path + Old), false, true, true);
		if (!Files.Move(*(Path + Old), *Path, true, true, false, true) || !FFileHelper::SaveArrayToFile(Bytes, *Path))
		{
			return FString::Printf(TEXT("Couldn't write %s. Check that the disk has room and no other program has it open, and install again."), *Path);
		}
	}
	return FString();
}

void FPurrNetCatalog::Drop(const FString& Path)
{
	IFileManager& Files = IFileManager::Get();
	if (!Files.Delete(*Path, false, true, true))
	{
		Files.Delete(*(Path + Old), false, true, true);
		Files.Move(*(Path + Old), *Path, true, true, false, true);
	}
}

void FPurrNetCatalog::DropAllBut(const FString& Folder, const TSet<FString>& Kept) const
{
	IFileManager& Files = IFileManager::Get();
	TArray<FString> Found;
	Files.FindFilesRecursive(Found, *Folder, TEXT("*"), true, false);
	for (const FString& File : Found)
	{
		if (!Kept.Contains(File) && !File.EndsWith(Old))
		{
			Drop(File);
		}
	}
	TArray<FString> Folders;
	Files.FindFilesRecursive(Folders, *Folder, TEXT("*"), false, true);
	Folders.Add(Folder);
	Folders.Sort([](const FString& A, const FString& B) { return A.Len() > B.Len(); });
	for (const FString& Empty : Folders)
	{
		Files.DeleteDirectory(*Empty, false, false); // Only where nothing is in it
	}
}

void FPurrNetCatalog::CleanOld() const
{
	TArray<FString> Found;
	IFileManager::Get().FindFilesRecursive(Found, *Plugins, *(FString(TEXT("*")) + Old), true, false);
	for (const FString& File : Found)
	{
		IFileManager::Get().Delete(*File, false, true, true);
	}
	for (const FString& File : Found) // A removed plugin's folder goes with the last of it
	{
		for (FString Folder = FPaths::GetPath(File); Folder.Len() > Plugins.Len() && IFileManager::Get().DeleteDirectory(*Folder, false, false); Folder = FPaths::GetPath(Folder)) {}
	}
}
