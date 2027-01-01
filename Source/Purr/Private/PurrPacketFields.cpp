#include "PurrPacketFields.h"

#include "GameFramework/Actor.h"
#include "PurrAssets.h"
#include "PurrCurves.h"
#include "PurrMatch.h"
#include "PurrNames.h"
#include "PurrWheel.h"
#include "Simulated.h"
#include "UObject/PropertyOptional.h"

namespace
{
	bool IsSent(const FProperty& Field)
	{
		return !Field.HasAnyPropertyFlags(CPF_Transient | CPF_RepSkip) && !Field.IsEditorOnlyProperty();
	}

	// A struct Unreal's code names as its own, whose bytes aren't its UPROPERTYs one by one. None for any other
	enum class EMath : uint8 { None, Vector, Vector2D, Vector4, Quat, Rotator, Player, Entity, Curve };
	EMath MathOf(const UScriptStruct* Struct)
	{
		return Struct == TBaseStructure<FVector>::Get() ? EMath::Vector : Struct == TBaseStructure<FVector2D>::Get() ? EMath::Vector2D
			: Struct == TBaseStructure<FVector4>::Get() ? EMath::Vector4 : Struct == TBaseStructure<FQuat>::Get() ? EMath::Quat
			: Struct == TBaseStructure<FRotator>::Get() ? EMath::Rotator
			: Struct == FPlayerID::StaticStruct() ? EMath::Player : Struct == FPurrEntity::StaticStruct() ? EMath::Entity
			: FPurrCurve::IsOne(Struct) ? EMath::Curve : EMath::None;
	}

	enum class EPoints : uint8 { Nothing, Asset, Entity };
	EPoints PointsTo(const FProperty& Type)
	{
		if (Type.IsA<FInterfaceProperty>()) return EPoints::Entity;
		const FObjectPropertyBase* Object = Type.IsA<FClassProperty>() || !(Type.IsA<FObjectProperty>() || Type.IsA<FWeakObjectProperty>()) ? nullptr : CastField<FObjectPropertyBase>(&Type);
		return !Object || !Purr::IsPointedAt(Object->PropertyClass) ? EPoints::Nothing : Purr::IsAsset(Object->PropertyClass) ? EPoints::Asset : EPoints::Entity;
	}

	struct FShape
	{
		FString& Why;

		FString No(const FString& Where, const FProperty& Type) const
		{
			Why = FString::Printf(TEXT("%s is a %s, which a packet can't hold. %s"), *Where, *Type.GetCPPType(), Type.IsA<FTextProperty>()
				? TEXT("An FText is in this machine's own language: send an FString.")
				: TEXT("Use numbers, bool, enums, FString, FName, vectors, rotators, players, simulated Actors, and a TArray, TSet, TMap, TOptional or USTRUCT of those. A UPROPERTY(Transient) isn't sent."));
			return FString();
		}

		// Of one value: a member that is an array of a fixed length has several
		FString Value(const FString& Where, const FProperty& Type) const
		{
			if (const FEnumProperty* Enum = CastField<FEnumProperty>(&Type)) return Value(Where, *Enum->GetUnderlyingProperty());
			if (Type.IsA<FBoolProperty>()) return TEXT("bool");
			if (const FNumericProperty* Number = CastField<FNumericProperty>(&Type))
			{
				const bool bSigned = Type.IsA<FInt8Property>() || Type.IsA<FInt16Property>() || Type.IsA<FIntProperty>() || Type.IsA<FInt64Property>();
				return FString::Printf(TEXT("%c%d"), Number->IsFloatingPoint() ? 'f' : bSigned ? 'i' : 'u', Type.GetElementSize() * 8);
			}
			if (Type.IsA<FStrProperty>()) return TEXT("text");
			if (Type.IsA<FNameProperty>()) return TEXT("name");
			if (const FStructProperty* Struct = CastField<FStructProperty>(&Type))
			{
				static const TCHAR* const Names[] = { TEXT(""), TEXT("vec3"), TEXT("vec2"), TEXT("vec4"), TEXT("quat"), TEXT("rot"), TEXT("player"), TEXT("entity"), TEXT("curve") };
				const EMath Math = MathOf(Struct->Struct);
				return Math == EMath::None ? Fields(Where, *Struct->Struct, true) : FString(Names[int32(Math)]);
			}
			if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type)) return Of(Where + TEXT("'s items"), TEXT("list"), *Array->Inner);
			if (const FSetProperty* Set = CastField<FSetProperty>(&Type)) return Of(Where + TEXT("'s items"), TEXT("set"), *Set->ElementProp);
			if (const FOptionalProperty* Optional = CastField<FOptionalProperty>(&Type)) return Of(Where, TEXT("maybe"), *Optional->GetValueProperty());
			if (const FMapProperty* Map = CastField<FMapProperty>(&Type))
			{
				const FString Key = Of(Where + TEXT("'s keys"), TEXT("map"), *Map->KeyProp);
				return Key.IsEmpty() ? Key : Of(Where + TEXT("'s values"), *Key, *Map->ValueProp);
			}
			const EPoints Points = PointsTo(Type);
			return Points == EPoints::Nothing ? No(Where, Type) : Points == EPoints::Asset ? TEXT("asset") : TEXT("actor");
		}

		FString Of(const FString& Where, const TCHAR* What, const FProperty& Inner) const
		{
			const FString Its = Value(Where, Inner);
			return Its.IsEmpty() ? Its : FString::Printf(TEXT("%s(%s)"), What, *Its);
		}

		// In small letters, as Unreal tells no names apart by theirs and a packaged game may have them otherwise than the editor
		FString Fields(const FString& Where, const UScriptStruct& Struct, bool bWithin) const
		{
			FString All = TEXT("{");
			int32 Count = 0;
			for (TFieldIterator<FProperty> It(&Struct); It; ++It)
			{
				if (!IsSent(**It)) continue;
				const FString Its = Value(FString::Printf(TEXT("%s.%s"), *Where, *It->GetAuthoredName()), **It);
				if (Its.IsEmpty()) return FString();
				All += FString::Printf(TEXT("%s%s:%s"), Count++ ? TEXT(",") : TEXT(""), *It->GetName().ToLower(), *Its);
				if (It->ArrayDim > 1) All += FString::Printf(TEXT("*%d"), It->ArrayDim);
			}
			if (bWithin && !Count)
			{
				Why = FString::Printf(TEXT("%s is a %s, which has no UPROPERTY that is sent, so nothing of it would be. Mark what it has with UPROPERTY(), or take it out."), *Where, *Struct.GetStructCPPName());
				return FString();
			}
			return All + TEXT("}");
		}
	};

	struct FWriter
	{
		const UPurrMatch& Match;
		TArray<uint8>& Out;
		FString& Why;

		void Bytes(const void* From, int32 Size) { Out.Append(static_cast<const uint8*>(From), Size); }

		template <typename T>
		void Add(const T& Value) { Bytes(&Value, sizeof(T)); }

		// A small number in few bytes: 7 bits in each, the last without its top bit
		void Count(uint32 Number)
		{
			for (; Number >= 0x80u; Number >>= 7) Out.Add(uint8(Number | 0x80u));
			Out.Add(uint8(Number));
		}

		void Float(float Value)
		{
			if (!FMath::IsFinite(Value)) No(TEXT("has a number that is NaN or infinite"));
			Add(Value);
		}

		void Text(const FString& Value)
		{
			const FTCHARToUTF8 Its(*Value, Value.Len());
			Count(uint32(Its.Length()));
			Bytes(Its.Get(), Its.Length());
		}

		void No(const FString& What)
		{
			if (Why.IsEmpty()) Why = What;
		}

		void Entity(const FPurrEntity& Is)
		{
			Add(Is.Birth);
			Add(Is.Lineage);
		}

		void Object(const UObject* Is)
		{
			FPurrEntity Its;
			const AActor* Plain = Cast<AActor>(Is);
			if (Plain && !Plain->IsA<ASimulatedActor>())
			{
				Its = Match.GetEntityOf(Plain);
			}
			else if (Is)
			{
				Purr::FArgument Key;
				Purr::PackObject(Key, Is->GetClass(), Is);
				if (Key.Bytes.Num() == 2 * sizeof(uint64))
				{
					FMemory::Memcpy(&Its.Birth, Key.Bytes.GetData(), sizeof(uint64));
					FMemory::Memcpy(&Its.Lineage, Key.Bytes.GetData() + sizeof(uint64), sizeof(uint64));
				}
				const ASimulatedActor* Of = Purr::ActorOf(Is);
				if (Of && Match.GetActor(Its) != Of) Its = FPurrEntity();
			}
			if (Is && !Its.Birth && !Its.Lineage) No(FString::Printf(TEXT("has %s, which isn't in the match"), Plain ? *Plain->GetActorNameOrLabel() : *Is->GetName()));
			Entity(Its);
		}

		void Asset(bool bKnown, int32 Number, const FString& Name)
		{
			if (!bKnown) No(FString::Printf(TEXT("has %s, which the match hasn't: it has the data assets, Data Tables and curves saved in the project's Content as it was built"), *Name));
			Count(uint32(FMath::Max(Number, 0)));
		}

		void Value(const FProperty& Type, const void* From)
		{
			if (const FEnumProperty* Enum = CastField<FEnumProperty>(&Type)) Value(*Enum->GetUnderlyingProperty(), From);
			else if (const FBoolProperty* Bool = CastField<FBoolProperty>(&Type)) Add(uint8(Bool->GetPropertyValue(From)));
			else if (const FNumericProperty* Number = CastField<FNumericProperty>(&Type))
			{
				if (Number->IsFloatingPoint() && !FMath::IsFinite(Number->GetFloatingPointPropertyValue(From))) No(TEXT("has a number that is NaN or infinite"));
				Bytes(From, Type.GetElementSize());
			}
			else if (const FStrProperty* Words = CastField<FStrProperty>(&Type)) Text(Words->GetPropertyValue(From));
			else if (const FNameProperty* Named = CastField<FNameProperty>(&Type)) Text(Purr::NameText(*Named, From));
			else if (const FStructProperty* Struct = CastField<FStructProperty>(&Type)) Math(*Struct->Struct, From);
			else if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type))
			{
				FScriptArrayHelper Items(Array, From);
				Count(uint32(Items.Num()));
				if (Array->Inner->IsA<FByteProperty>()) // A voice's sound
				{
					if (Items.Num()) Bytes(Items.GetRawPtr(0), Items.Num());
					return;
				}
				for (int32 i = 0; i < Items.Num(); i++) Value(*Array->Inner, Items.GetRawPtr(i));
			}
			else if (const FSetProperty* Set = CastField<FSetProperty>(&Type))
			{
				FScriptSetHelper Items(Set, From);
				Count(uint32(Items.Num()));
				for (FScriptSetHelper::FIterator It(Items); It; ++It) Value(*Set->ElementProp, Items.GetElementPtr(It));
			}
			else if (const FMapProperty* Map = CastField<FMapProperty>(&Type))
			{
				FScriptMapHelper Items(Map, From);
				Count(uint32(Items.Num()));
				for (FScriptMapHelper::FIterator It(Items); It; ++It)
				{
					Value(*Map->KeyProp, Items.GetKeyPtr(It));
					Value(*Map->ValueProp, Items.GetValuePtr(It));
				}
			}
			else if (const FOptionalProperty* Optional = CastField<FOptionalProperty>(&Type))
			{
				const bool bSet = Optional->IsSet(From);
				Add(uint8(bSet));
				if (bSet) Value(*Optional->GetValueProperty(), Optional->GetValuePointerForRead(From));
			}
			else if (const FInterfaceProperty* Interface = CastField<FInterfaceProperty>(&Type)) Object(Interface->GetPropertyValue(From).GetObject());
			else if (const FObjectPropertyBase* Pointer = CastField<FObjectPropertyBase>(&Type))
			{
				const UObject* Is = Pointer->GetObjectPropertyValue(From);
				if (PointsTo(Type) != EPoints::Asset)
				{
					Object(Is);
					return;
				}
				int32 Row = 0;
				const bool bKnown = FPurrAssets::Number(Is, Row);
				Asset(bKnown, Row, GetNameSafe(Is));
			}
		}

		void Math(const UScriptStruct& Struct, const void* From)
		{
			auto Floats = [this](std::initializer_list<double> All) { for (const double One : All) Float(float(One)); };
			int32 Row = 0;
			switch (MathOf(&Struct))
			{
			case EMath::Vector: if (const FVector& V = *static_cast<const FVector*>(From); true) Floats({ V.X, V.Y, V.Z }); break;
			case EMath::Vector2D: if (const FVector2D& V = *static_cast<const FVector2D*>(From); true) Floats({ V.X, V.Y }); break;
			case EMath::Vector4: if (const FVector4& V = *static_cast<const FVector4*>(From); true) Floats({ V.X, V.Y, V.Z, V.W }); break;
			case EMath::Quat: if (const FQuat& Q = *static_cast<const FQuat*>(From); true) Floats({ Q.X, Q.Y, Q.Z, Q.W }); break;
			case EMath::Rotator: if (const FRotator& R = *static_cast<const FRotator*>(From); true) Floats({ R.Pitch, R.Yaw, R.Roll }); break;
			case EMath::Player: Count(uint32(FMath::Max(static_cast<const FPlayerID*>(From)->Number, 0))); break;
			case EMath::Entity: Entity(*static_cast<const FPurrEntity*>(From)); break;
			case EMath::Curve:
			{
				const bool bKnown = FPurrAssets::Number(Struct, From, Row);
				Asset(bKnown, Row, TEXT("a curve"));
				break;
			}
			case EMath::None: Fields(Struct, From); break;
			}
		}

		void Fields(const UScriptStruct& Struct, const void* From)
		{
			for (TFieldIterator<FProperty> It(&Struct); It; ++It)
			{
				for (int32 i = 0; IsSent(**It) && i < It->ArrayDim; i++) Value(**It, It->ContainerPtrToValuePtr<void>(From, i));
			}
		}
	};

	// What a value is read into before it's put in a set or a map, which has to have it whole
	struct FApart
	{
		const FProperty& Type;
		void* At;
		explicit FApart(const FProperty& InType) : Type(InType), At(InType.AllocateAndInitializeValue()) {}
		FApart(const FApart&) = delete;
		~FApart() { Type.DestroyAndFreeValue(At); }
	};

	struct FReader
	{
		const UPurrMatch& Match;
		const uint8* At;
		const uint8* End;
		bool bWrong = false;

		int32 Left() const { return bWrong ? 0 : int32(End - At); }

		const uint8* Bytes(int32 Size)
		{
			if (Size > Left())
			{
				bWrong = true;
				return nullptr;
			}
			const uint8* From = At;
			At += Size;
			return From;
		}

		template <typename T>
		T Take()
		{
			T Value{};
			if (const uint8* From = Bytes(sizeof(T))) FMemory::Memcpy(&Value, From, sizeof(T));
			return Value;
		}

		uint32 Count()
		{
			uint32 Number = 0;
			for (int32 Shift = 0; Shift < 32; Shift += 7)
			{
				const uint32 Part = Take<uint8>();
				if (Shift == 28 && Part > 15u) break;
				Number |= (Part & 0x7Fu) << Shift;
				if (Part < 0x80u) return Number;
			}
			bWrong = true;
			return 0;
		}

		// How many items come: each takes a byte at least, or nobody wrote them
		int32 Items()
		{
			const uint32 Number = Count();
			bWrong |= Number > uint32(Left());
			return bWrong ? 0 : int32(Number);
		}

		float Float()
		{
			const float Value = Take<float>();
			bWrong |= !FMath::IsFinite(Value);
			return bWrong ? 0 : Value;
		}

		FString Text()
		{
			const int32 Size = Items();
			const uint8* From = Bytes(Size);
			const FUTF8ToTCHAR Its(reinterpret_cast<const ANSICHAR*>(From), From ? Size : 0);
			return FString::ConstructFromPtrSize(Its.Get(), Its.Length());
		}

		FPurrEntity Entity()
		{
			FPurrEntity Is;
			Is.Birth = Take<uint64>();
			Is.Lineage = Take<uint64>();
			return Is;
		}

		void Value(const FProperty& Type, void* To)
		{
			if (const FEnumProperty* Enum = CastField<FEnumProperty>(&Type)) Value(*Enum->GetUnderlyingProperty(), To);
			else if (const FBoolProperty* Bool = CastField<FBoolProperty>(&Type)) Bool->SetPropertyValue(To, Take<uint8>() != 0);
			else if (const FNumericProperty* Number = CastField<FNumericProperty>(&Type))
			{
				if (const uint8* From = Bytes(Type.GetElementSize())) FMemory::Memcpy(To, From, Type.GetElementSize());
				if (Number->IsFloatingPoint() && !FMath::IsFinite(Number->GetFloatingPointPropertyValue(To)))
				{
					bWrong = true;
					Number->SetFloatingPointPropertyValue(To, 0);
				}
			}
			else if (const FStrProperty* Words = CastField<FStrProperty>(&Type)) Words->SetPropertyValue(To, Text());
			else if (const FNameProperty* Named = CastField<FNameProperty>(&Type)) Named->SetPropertyValue(To, Purr::NameOf(Text()));
			else if (const FStructProperty* Struct = CastField<FStructProperty>(&Type)) Math(*Struct->Struct, To);
			else if (const FArrayProperty* Array = CastField<FArrayProperty>(&Type))
			{
				const int32 Number_ = Items();
				FScriptArrayHelper All(Array, To);
				All.EmptyAndAddValues(Number_);
				if (Array->Inner->IsA<FByteProperty>())
				{
					const uint8* From = Bytes(Number_);
					if (From && Number_) FMemory::Memcpy(All.GetRawPtr(0), From, Number_);
					return;
				}
				for (int32 i = 0; i < Number_ && !bWrong; i++) Value(*Array->Inner, All.GetRawPtr(i));
			}
			else if (const FSetProperty* Set = CastField<FSetProperty>(&Type))
			{
				FScriptSetHelper All(Set, To);
				All.EmptyElements();
				for (int32 i = Items(); i > 0 && !bWrong; i--)
				{
					const FApart Item(*Set->ElementProp);
					Value(Item.Type, Item.At);
					All.AddElement(Item.At);
				}
			}
			else if (const FMapProperty* Map = CastField<FMapProperty>(&Type))
			{
				FScriptMapHelper All(Map, To);
				All.EmptyValues();
				for (int32 i = Items(); i > 0 && !bWrong; i--)
				{
					const FApart Key(*Map->KeyProp), Item(*Map->ValueProp);
					Value(Key.Type, Key.At);
					Value(Item.Type, Item.At);
					All.AddPair(Key.At, Item.At);
				}
			}
			else if (const FOptionalProperty* Optional = CastField<FOptionalProperty>(&Type))
			{
				if (Take<uint8>()) Value(*Optional->GetValueProperty(), Optional->MarkSetAndGetInitializedValuePointerToReplace(To));
				else Optional->MarkUnset(To);
			}
			else if (PointsTo(Type) == EPoints::Asset)
			{
				const FObjectPropertyBase* Pointer = CastFieldChecked<FObjectPropertyBase>(&Type);
				Pointer->SetObjectPropertyValue(To, FPurrAssets::Find(Pointer->PropertyClass, int32(Count())));
			}
			else Match.PointAt(Type, To, Entity());
		}

		void Math(const UScriptStruct& Struct, void* To)
		{
			float F[4] = {};
			auto Floats = [this, &F](int32 Number) { for (int32 i = 0; i < Number; i++) F[i] = Float(); };
			switch (MathOf(&Struct))
			{
			case EMath::Vector: Floats(3); *static_cast<FVector*>(To) = FVector(F[0], F[1], F[2]); break;
			case EMath::Vector2D: Floats(2); *static_cast<FVector2D*>(To) = FVector2D(F[0], F[1]); break;
			case EMath::Vector4: Floats(4); *static_cast<FVector4*>(To) = FVector4(F[0], F[1], F[2], F[3]); break;
			case EMath::Quat: Floats(4); *static_cast<FQuat*>(To) = FQuat(F[0], F[1], F[2], F[3]); break;
			case EMath::Rotator: Floats(3); *static_cast<FRotator*>(To) = FRotator(F[0], F[1], F[2]); break;
			case EMath::Player: static_cast<FPlayerID*>(To)->Number = int32(Count() & MAX_int32); break;
			case EMath::Entity: *static_cast<FPurrEntity*>(To) = Entity(); break;
			case EMath::Curve: FPurrAssets::Draw(Struct, To, int32(Count())); break;
			case EMath::None: Fields(Struct, To); break;
			}
		}

		void Fields(const UScriptStruct& Struct, void* To)
		{
			for (TFieldIterator<FProperty> It(&Struct); It && !bWrong; ++It)
			{
				for (int32 i = 0; IsSent(**It) && i < It->ArrayDim; i++) Value(**It, It->ContainerPtrToValuePtr<void>(To, i));
			}
		}
	};
}

FString FPurrPacketFields::ShapeOf(const UScriptStruct& Struct, FString& Why)
{
	return FShape{ Why }.Fields(Struct.IsNative() ? Struct.GetStructCPPName() : Struct.GetName(), Struct, false);
}

bool FPurrPacketFields::Write(const UPurrMatch& Match, const UScriptStruct& Struct, const void* From, TArray<uint8>& To, FString& Why)
{
	FWriter{ Match, To, Why }.Fields(Struct, From);
	return Why.IsEmpty();
}

bool FPurrPacketFields::Read(const UPurrMatch& Match, const UScriptStruct& Struct, void* To, TConstArrayView<uint8> From)
{
	FReader In{ Match, From.GetData(), From.GetData() + From.Num() };
	In.Fields(Struct, To);
	return !In.bWrong && In.At == In.End;
}
