#include "AI/TASpecValidator.h"
#include "Core/TALog.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	template <typename T>
	void ClampField(T& Val, T MinVal, T MaxVal, const TCHAR* Name, TArray<FString>& OutWarnings)
	{
		if (Val < MinVal || Val > MaxVal)
		{
			OutWarnings.Add(FString::Printf(TEXT("%s clamped"), Name));
			Val = FMath::Clamp(Val, MinVal, MaxVal);
		}
	}

	bool ParseFormString(const FString& Str, ETABuildingForm& OutForm)
	{
		const UEnum* Enum = StaticEnum<ETABuildingForm>();
		const int64 Val = Enum->GetValueByNameString(Str, EGetByNameFlags::CaseSensitive);
		if (Val != INDEX_NONE)
		{
			OutForm = static_cast<ETABuildingForm>(Val);
			return true;
		}
		for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
		{
			if (Enum->GetNameStringByIndex(i).Equals(Str, ESearchCase::IgnoreCase))
			{
				OutForm = static_cast<ETABuildingForm>(Enum->GetValueByIndex(i));
				return true;
			}
		}
		return false;
	}

	bool ParseFacadeString(const FString& Str, ETAFacadePreset& OutFacade)
	{
		const UEnum* Enum = StaticEnum<ETAFacadePreset>();
		for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
		{
			if (Enum->GetNameStringByIndex(i).Equals(Str, ESearchCase::IgnoreCase))
			{
				OutFacade = static_cast<ETAFacadePreset>(Enum->GetValueByIndex(i));
				return true;
			}
		}
		return false;
	}
}

FString UTASpecValidator::FormToString(ETABuildingForm Form)
{
	return StaticEnum<ETABuildingForm>()->GetNameStringByValue(static_cast<int64>(Form));
}

FString UTASpecValidator::FacadeToString(ETAFacadePreset Facade)
{
	return StaticEnum<ETAFacadePreset>()->GetNameStringByValue(static_cast<int64>(Facade));
}

void UTASpecValidator::Clamp(FTABuildingSpec& Spec, TArray<FString>& OutWarnings)
{
	ClampField(Spec.Floors, 1, 150, TEXT("Floors"), OutWarnings);
	ClampField(Spec.FloorHeight, 3.0f, 6.0f, TEXT("FloorHeight"), OutWarnings);
	ClampField(Spec.FootprintWidth, 8.f, 200.f, TEXT("FootprintWidth"), OutWarnings);
	ClampField(Spec.FootprintDepth, 8.f, 200.f, TEXT("FootprintDepth"), OutWarnings);
	ClampField(Spec.PodiumFloors, 0, 10, TEXT("PodiumFloors"), OutWarnings);
	if (Spec.PodiumFloors >= Spec.Floors)
	{
		Spec.PodiumFloors = FMath::Max(0, Spec.Floors - 1);
		OutWarnings.Add(TEXT("PodiumFloors clamped below Floors"));
	}
	ClampField(Spec.PodiumScale, 1.0f, 3.0f, TEXT("PodiumScale"), OutWarnings);
	ClampField(Spec.TowerCount, 1, 3, TEXT("TowerCount"), OutWarnings);
	if (Spec.Form == ETABuildingForm::Twin && Spec.TowerCount != 2)
	{
		Spec.TowerCount = 2;
		OutWarnings.Add(TEXT("Twin forces TowerCount = 2"));
	}
	ClampField(Spec.TowerSpacing, 0.f, 100.f, TEXT("TowerSpacing"), OutWarnings);
	ClampField(Spec.TaperRatio, 0.2f, 1.0f, TEXT("TaperRatio"), OutWarnings);
	ClampField(Spec.TwistDegrees, 0.f, 360.f, TEXT("TwistDegrees"), OutWarnings);
	ClampField(Spec.SetbackEvery, 1, 50, TEXT("SetbackEvery"), OutWarnings);
	ClampField(Spec.SetbackStep, 0.5f, 20.f, TEXT("SetbackStep"), OutWarnings);
	ClampField(Spec.BulgeAmount, 0.f, 0.6f, TEXT("BulgeAmount"), OutWarnings);
	ClampField(Spec.LeanDegrees, 0.f, 20.f, TEXT("LeanDegrees"), OutWarnings);
	ClampField(Spec.CrystalFacets, 5, 64, TEXT("CrystalFacets"), OutWarnings);

	TSet<int32> UniqueGardens;
	for (int32 F : Spec.SkyGardenFloors)
	{
		if (F >= 1 && F <= Spec.Floors - 1)
		{
			UniqueGardens.Add(F);
		}
	}
	Spec.SkyGardenFloors = UniqueGardens.Array();
	Spec.SkyGardenFloors.Sort();

	const int32 HeightM = FMath::RoundToInt(Spec.Floors * Spec.FloorHeight);
	Spec.Summary = FString::Printf(TEXT("%s · %d fl · %d m"), *FormToString(Spec.Form), Spec.Floors, HeightM);

	for (const FString& W : OutWarnings)
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("SpecValidator: %s"), *W);
	}
}

bool UTASpecValidator::SpecFromJson(const FString& JsonString, FTABuildingSpec& OutSpec, FString& OutError)
{
	TSharedPtr<FJsonObject> Obj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		OutError = TEXT("Invalid JSON object");
		return false;
	}

	FTABuildingSpec Spec;
	FString FormStr;
	if (Obj->TryGetStringField(TEXT("form"), FormStr))
	{
		if (!ParseFormString(FormStr, Spec.Form))
		{
			OutError = FString::Printf(TEXT("Unknown form: %s"), *FormStr);
			return false;
		}
	}

	FString FacadeStr;
	if (Obj->TryGetStringField(TEXT("facade"), FacadeStr))
	{
		if (!ParseFacadeString(FacadeStr, Spec.Facade))
		{
			OutError = FString::Printf(TEXT("Unknown facade: %s"), *FacadeStr);
			return false;
		}
	}

	Obj->TryGetNumberField(TEXT("floors"), Spec.Floors);
	Obj->TryGetNumberField(TEXT("floorHeight"), Spec.FloorHeight);
	Obj->TryGetNumberField(TEXT("footprintWidth"), Spec.FootprintWidth);
	Obj->TryGetNumberField(TEXT("footprintDepth"), Spec.FootprintDepth);
	Obj->TryGetNumberField(TEXT("podiumFloors"), Spec.PodiumFloors);
	Obj->TryGetNumberField(TEXT("podiumScale"), Spec.PodiumScale);
	Obj->TryGetNumberField(TEXT("towerCount"), Spec.TowerCount);
	Obj->TryGetNumberField(TEXT("towerSpacing"), Spec.TowerSpacing);
	Obj->TryGetNumberField(TEXT("taperRatio"), Spec.TaperRatio);
	Obj->TryGetNumberField(TEXT("twistDegrees"), Spec.TwistDegrees);
	Obj->TryGetNumberField(TEXT("setbackEvery"), Spec.SetbackEvery);
	Obj->TryGetNumberField(TEXT("setbackStep"), Spec.SetbackStep);
	Obj->TryGetNumberField(TEXT("bulgeAmount"), Spec.BulgeAmount);
	Obj->TryGetNumberField(TEXT("leanDegrees"), Spec.LeanDegrees);
	Obj->TryGetNumberField(TEXT("crystalFacets"), Spec.CrystalFacets);
	Obj->TryGetBoolField(TEXT("helipad"), Spec.bHelipad);
	Obj->TryGetNumberField(TEXT("rotationDeg"), Spec.RotationDeg);
	Obj->TryGetStringField(TEXT("summary"), Spec.Summary);

	const TArray<TSharedPtr<FJsonValue>>* GardensArr = nullptr;
	if (Obj->TryGetArrayField(TEXT("skyGardenFloors"), GardensArr) && GardensArr)
	{
		Spec.SkyGardenFloors.Reset();
		for (const TSharedPtr<FJsonValue>& Val : *GardensArr)
		{
			int32 FloorIdx = 0;
			if (Val.IsValid() && Val->TryGetNumber(FloorIdx))
			{
				Spec.SkyGardenFloors.Add(FloorIdx);
			}
		}
	}

	TArray<FString> Warnings;
	Clamp(Spec, Warnings);
	OutSpec = MoveTemp(Spec);
	return true;
}

TSharedPtr<FJsonObject> UTASpecValidator::LoadSpecSchema()
{
	FString SchemaText;
	const FString SchemaPath = FPaths::ProjectContentDir() / TEXT("AI/BuildingSpec.schema.json");
	if (!FFileHelper::LoadFileToString(SchemaText, *SchemaPath))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("SpecValidator: BuildingSpec.schema.json not found"));
		return nullptr;
	}
	TSharedPtr<FJsonObject> Schema;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SchemaText);
	if (!FJsonSerializer::Deserialize(Reader, Schema) || !Schema.IsValid())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("SpecValidator: BuildingSpec.schema.json is not valid JSON"));
		return nullptr;
	}
	return Schema;
}

const TCHAR* UTASpecValidator::GetSpecSystemPrompt()
{
	return TEXT("You convert an architect's short description of a building into a building specification for a 3D massing tool. Return only the JSON object required by the output schema. Read the prompt for: number of storeys (floors), building form, tower count, podium, sky gardens, helipad, facade material, footprint size and any twist, taper, setback, lean or bulge. If formHint is not \"Auto\", use that form unless the prompt clearly contradicts it. If a value is not mentioned, choose a realistic default for a modern mixed-use tower: floorHeight 4.6, footprint about 30 × 26 m, podiumFloors 3 when a podium fits, two sky gardens spread up the tower for 15+ floors. If a building image is attached, match its form, proportions and facade. If a 2D plan is attached, match its footprint shape and size. \"summary\" is \"<Form> · <floors> fl · <round(floors × floorHeight)> m\".");
}

bool UTASpecValidator::SpecToJson(const FTABuildingSpec& Spec, FString& OutJsonString)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("form"), FormToString(Spec.Form));
	Obj->SetNumberField(TEXT("floors"), Spec.Floors);
	Obj->SetNumberField(TEXT("floorHeight"), Spec.FloorHeight);
	Obj->SetNumberField(TEXT("footprintWidth"), Spec.FootprintWidth);
	Obj->SetNumberField(TEXT("footprintDepth"), Spec.FootprintDepth);
	Obj->SetNumberField(TEXT("podiumFloors"), Spec.PodiumFloors);
	Obj->SetNumberField(TEXT("podiumScale"), Spec.PodiumScale);
	Obj->SetNumberField(TEXT("towerCount"), Spec.TowerCount);
	Obj->SetNumberField(TEXT("towerSpacing"), Spec.TowerSpacing);
	Obj->SetNumberField(TEXT("taperRatio"), Spec.TaperRatio);
	Obj->SetNumberField(TEXT("twistDegrees"), Spec.TwistDegrees);
	Obj->SetNumberField(TEXT("setbackEvery"), Spec.SetbackEvery);
	Obj->SetNumberField(TEXT("setbackStep"), Spec.SetbackStep);
	Obj->SetNumberField(TEXT("bulgeAmount"), Spec.BulgeAmount);
	Obj->SetNumberField(TEXT("leanDegrees"), Spec.LeanDegrees);
	Obj->SetNumberField(TEXT("crystalFacets"), Spec.CrystalFacets);

	TArray<TSharedPtr<FJsonValue>> Gardens;
	for (int32 F : Spec.SkyGardenFloors)
	{
		Gardens.Add(MakeShared<FJsonValueNumber>(F));
	}
	Obj->SetArrayField(TEXT("skyGardenFloors"), Gardens);
	Obj->SetBoolField(TEXT("helipad"), Spec.bHelipad);
	Obj->SetNumberField(TEXT("rotationDeg"), Spec.RotationDeg);
	Obj->SetStringField(TEXT("facade"), FacadeToString(Spec.Facade));
	Obj->SetStringField(TEXT("summary"), Spec.Summary);

	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJsonString);
	return FJsonSerializer::Serialize(Obj, Writer);
}
