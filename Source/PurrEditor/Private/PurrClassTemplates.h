#pragma once

#include "ClassTemplateEditorSubsystem.h"
#include "PurrClassTemplates.generated.h"

/** What Tools > New C++ Class writes for a class of the match's, from the plugin's Templates (notes/unreal/new-class.md). */
UCLASS(Abstract)
class UPurrClassTemplate : public UClassTemplate
{
	GENERATED_BODY()

public:
	virtual FString GetDirectory() const override;
};

UCLASS()
class UPurrActorTemplate : public UPurrClassTemplate
{
	GENERATED_BODY()

public:
	UPurrActorTemplate();
};

UCLASS()
class UPurrComponentTemplate : public UPurrClassTemplate
{
	GENERATED_BODY()

public:
	UPurrComponentTemplate();
};
