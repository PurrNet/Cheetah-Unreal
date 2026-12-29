#include "PurrActionLimits.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Misc/EngineVersionComparison.h"
#include "PurrNames.h"
#include "UObject/UnrealType.h"

namespace
{
	// Whether each part of a value no further from 0 than 1 is so after them. A class of the project's own may do anything
	bool Keeps(const TArray<TObjectPtr<UInputModifier>>& Modifiers)
	{
		static const UClass* const Known[] = { UInputModifierNegate::StaticClass(), UInputModifierSwizzleAxis::StaticClass(), UInputModifierDeadZone::StaticClass(), UInputModifierToWorldSpace::StaticClass() };
		for (const UInputModifier* Modifier : Modifiers)
		{
			const UInputModifierScalar* Scale = ExactCast<UInputModifierScalar>(Modifier);
			if (Modifier && !(Scale ? Scale->Scalar.GetAbsMax() <= 1 : MakeArrayView(Known).Contains(Modifier->GetClass())))
			{
				return false;
			}
		}
		return true;
	}

	// Whether a key says at most 1: any button, and a gamepad's sticks and triggers. The mouse, a finger, a gesture and a
	// device's motion say more
	bool Bounded(const FKey& Key)
	{
		return !Key.IsTouch() && !Key.IsGesture() && (Key.IsDigital() || (Key.IsGamepadKey() && !Key.IsAxis3D()));
	}
}

// `action	AHero	MoveAction	AHero_MoveAction` for a property, `asset	/Game/Input/IA_Move.IA_Move	Asset_IA_Move_1234` for one by its path
FPurrActionLimits::FPurrActionLimits(const TArray<FString>& Fields)
{
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		Line.ParseIntoArray(Words, TEXT("\t"));
		if (Words.Num() == 4 && Words[0] == TEXT("action"))
		{
			Reads.Add({ Words[1], Words[2], Words[3] });
		}
		else if (Words.Num() == 3 && Words[0] == TEXT("asset"))
		{
			FRead& Read = Reads.Add_GetRef({ FString(), FString(), Words[2] });
			if (const UInputAction* Asset = LoadObject<UInputAction>(nullptr, *Words[1], nullptr, LOAD_NoWarn | LOAD_Quiet)) // The match says one that isn't there
			{
				Read.Assets.Add(TStrongObjectPtr<const UInputAction>(Asset));
			}
		}
	}
}

void FPurrActionLimits::Take(const UObject* Of)
{
	if (!Of || Reads.IsEmpty())
	{
		return;
	}
	const UClass* Class = Of->GetClass();
	const TArray<TPair<int32, const FObjectProperty*>>* Has = Holds.Find(Class);
	if (!Has)
	{
		TArray<TPair<int32, const FObjectProperty*>> Found;
		for (TFieldIterator<FObjectProperty> Property(Class); Property; ++Property)
		{
			if (!Property->PropertyClass->IsChildOf(UInputAction::StaticClass()) || !Property->GetOwnerClass())
			{
				continue;
			}
			const FString Name = Purr::CodeName(**Property), Owner = Purr::CodeName(*Property->GetOwnerClass());
			for (int32 i = 0; i < Reads.Num(); i++)
			{
				if (Reads[i].Property == Name && Reads[i].Class == Owner)
				{
					Found.Emplace(i, *Property);
				}
			}
		}
		Has = &Holds.Add(Class, MoveTemp(Found));
	}
	for (const TPair<int32, const FObjectProperty*>& One : *Has)
	{
		if (const UInputAction* Asset = Cast<UInputAction>(One.Value->GetObjectPropertyValue_InContainer(Of)))
		{
			Reads[One.Key].Assets.Add(TStrongObjectPtr<const UInputAction>(Asset));
		}
	}
}

FString FPurrActionLimits::Text() const
{
	if (Reads.IsEmpty())
	{
		return FString();
	}
	TMap<const UInputAction*, bool> Mapped; // Those some key is mapped to, and whether all of them are bounded
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Contexts;
	// Those found so far may be some: a build asked for as the editor opens would then differ from the next
	if (Registry.IsSearchAllAssets())
	{
		Registry.WaitForCompletion();
	}
	else
	{
		Registry.SearchAllAssets(true); // A commandlet hasn't asked for them
	}
	Registry.GetAssetsByClass(UInputMappingContext::StaticClass()->GetClassPathName(), Contexts, true);
	for (const FAssetData& One : Contexts)
	{
		if (const UInputMappingContext* Context = Cast<UInputMappingContext>(One.GetAsset()))
		{
			const auto Take = [&Mapped](const FEnhancedActionKeyMapping& Mapping)
			{
				if (Mapping.Action)
				{
					bool& bAll = Mapped.FindOrAdd(Mapping.Action, true);
					bAll &= Bounded(Mapping.Key) && Keeps(Mapping.Modifiers);
				}
			};
#if UE_VERSION_OLDER_THAN(5, 7, 0)
			for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings()) Take(Mapping);
#else
			Context->ForEachKeyMapping(Take);
#endif
		}
	}
	FString Out = TEXT("// How far each Input Action's value goes: 1 where every key mapped to it is a button, a stick or a trigger\nnamespace UnrealActionLimits\n{\n");
	for (const FRead& Read : Reads)
	{
		bool bOne = Read.Assets.Num() > 0;
		for (const TStrongObjectPtr<const UInputAction>& Asset : Read.Assets)
		{
			const bool* Is = Mapped.Find(Asset.Get());
			// Cumulative adds up its keys, and one with none is mapped by code
			bOne &= Is && *Is && Asset->AccumulationBehavior == EInputActionAccumulationBehavior::TakeHighestAbsoluteValue && Keeps(Asset->Modifiers);
		}
		Out += FString::Printf(TEXT("    const float %s = %s;\n"), *Read.Field, bOne ? TEXT("1.0") : TEXT("340282346638528859811704183484516925440.0"));
	}
	return Out + TEXT("}\n");
}
