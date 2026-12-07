#include "Semantic/TAOntology.h"

#include "Core/TALog.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FTAOntology::GetSourcePath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Semantic/ontology.json"));
}

TSharedPtr<const FTAOntology> FTAOntology::GetShared()
{
	static TSharedPtr<const FTAOntology> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		FString Json, Error;
		TSharedRef<FTAOntology> O = MakeShared<FTAOntology>();
		if (FFileHelper::LoadFileToString(Json, *GetSourcePath()) && O->LoadFromJson(Json, &Error))
		{
			Cached = O;
		}
		else
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("Ontology: %s is missing or invalid (%s); run Tools/MakeOntology.py"), *GetSourcePath(), *Error);
		}
	}
	return Cached;
}

namespace TAOntologyPrivate
{
	static FTAOntologyNode ReadNode(const TSharedPtr<FJsonObject>& Obj, int32 Depth)
	{
		FTAOntologyNode N;
		if (!Obj.IsValid() || Depth > 8) { return N; }
		Obj->TryGetStringField(TEXT("label"), N.Label);
		Obj->TryGetStringField(TEXT("class"), N.ClassId);
		const TArray<TSharedPtr<FJsonValue>>* Kids = nullptr;
		if (Obj->TryGetArrayField(TEXT("children"), Kids))
		{
			for (const TSharedPtr<FJsonValue>& K : *Kids)
			{
				const TSharedPtr<FJsonObject>* KO = nullptr;
				if (K.IsValid() && K->TryGetObject(KO) && KO) { N.Children.Add(ReadNode(*KO, Depth + 1)); }
			}
		}
		return N;
	}

	static int32 CountLeaves(const FTAOntologyNode& N)
	{
		int32 C = N.ClassId.IsEmpty() ? 0 : 1;
		for (const FTAOntologyNode& K : N.Children) { C += CountLeaves(K); }
		return C;
	}
}

bool FTAOntology::LoadFromJson(const FString& Json, FString* OutError)
{
	Standards.Reset(); Classes.Reset(); ClassIndex.Reset(); Tree = FTAOntologyNode(); Mappings.Reset(); MapIndex.Reset();
	auto Fail = [&](const TCHAR* Why) { if (OutError) { *OutError = Why; } return false; };
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()) { return Fail(TEXT("not valid JSON")); }

	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (Root->TryGetArrayField(TEXT("standards"), Arr))
	{
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V.IsValid() || !V->TryGetObject(O) || !O) { continue; }
			FTAOntologyStandard S;
			(*O)->TryGetStringField(TEXT("id"), S.Id);
			(*O)->TryGetStringField(TEXT("name"), S.Name);
			(*O)->TryGetStringField(TEXT("full"), S.Full);
			(*O)->TryGetStringField(TEXT("scope"), S.Scope);
			if (!S.Id.IsEmpty()) { Standards.Add(S); }
		}
	}
	if (!Root->TryGetArrayField(TEXT("classes"), Arr)) { return Fail(TEXT("no classes")); }
	for (const TSharedPtr<FJsonValue>& V : *Arr)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!V.IsValid() || !V->TryGetObject(O) || !O) { continue; }
		FTAOntologyClass C;
		(*O)->TryGetStringField(TEXT("id"), C.Id);
		(*O)->TryGetStringField(TEXT("label"), C.Label);
		(*O)->TryGetStringField(TEXT("standard"), C.Standard);
		(*O)->TryGetStringField(TEXT("parent"), C.Parent);
		if (C.Id.IsEmpty() || ClassIndex.Contains(C.Id)) { continue; } // a duplicate keeps the first
		ClassIndex.Add(C.Id, Classes.Num());
		Classes.Add(C);
	}
	const TSharedPtr<FJsonObject>* Display = nullptr;
	if (Root->TryGetObjectField(TEXT("display"), Display) && Display) { Tree = TAOntologyPrivate::ReadNode(*Display, 0); }
	if (Root->TryGetArrayField(TEXT("ifcMap"), Arr))
	{
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* O = nullptr;
			if (!V.IsValid() || !V->TryGetObject(O) || !O) { continue; }
			FTAIfcClassMapping M;
			(*O)->TryGetStringField(TEXT("ifc"), M.IfcClass);
			(*O)->TryGetStringField(TEXT("class"), M.ClassId);
			const TArray<TSharedPtr<FJsonValue>>* Tags = nullptr;
			if ((*O)->TryGetArrayField(TEXT("tags"), Tags))
			{
				for (const TSharedPtr<FJsonValue>& T : *Tags) { FString S; if (T.IsValid() && T->TryGetString(S)) { const FString N = NormaliseTag(S); if (!N.IsEmpty()) { M.Tags.AddUnique(N); } } }
			}
			if (!M.IfcClass.IsEmpty() && !MapIndex.Contains(M.IfcClass)) { MapIndex.Add(M.IfcClass, Mappings.Num()); Mappings.Add(M); }
		}
	}
	return Classes.Num() > 0;
}

const FTAOntologyClass* FTAOntology::Find(const FString& Id) const
{
	const int32* I = ClassIndex.Find(Id);
	return I ? &Classes[*I] : nullptr;
}

TArray<FString> FTAOntology::GetAncestors(const FString& Id) const
{
	TArray<FString> Out;
	FString Cur = Id;
	for (int32 Guard = 0; Guard < 32 && !Cur.IsEmpty(); ++Guard)
	{
		const FTAOntologyClass* C = Find(Cur);
		if (!C || Out.Contains(Cur)) { break; }
		Out.Add(Cur);
		Cur = C->Parent;
	}
	return Out;
}

TArray<FTAOntologyClass> FTAOntology::GetClassesOfStandard(const FString& StandardId) const
{
	TArray<FTAOntologyClass> Out;
	for (const FTAOntologyClass& C : Classes) { if (C.Standard == StandardId) { Out.Add(C); } }
	Out.Sort([](const FTAOntologyClass& A, const FTAOntologyClass& B) { return A.Label < B.Label; });
	return Out;
}

bool FTAOntology::MapIfcClass(const FString& IfcClass, FTAIfcClassMapping& Out) const
{
	const int32* I = MapIndex.Find(IfcClass);
	if (!I) { return false; }
	Out = Mappings[*I];
	return true;
}

FString FTAOntology::LocalName(const FString& ClassId)
{
	int32 Colon = INDEX_NONE;
	return ClassId.FindChar(TEXT(':'), Colon) ? ClassId.Mid(Colon + 1) : ClassId;
}

FString FTAOntology::NormaliseTag(const FString& Raw)
{
	FString Out;
	bool bPendingDash = false;
	for (const TCHAR C : Raw.ToLower())
	{
		if ((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_'))
		{
			if (bPendingDash && !Out.IsEmpty()) { Out.AppendChar(TEXT('-')); }
			bPendingDash = false;
			Out.AppendChar(C);
		}
		else if (C == TEXT('-') || C == TEXT(' ') || C == TEXT('\t')) { bPendingDash = true; }
		// anything else (punctuation, a leading '#') is dropped
	}
	if (Out.IsEmpty()) { return FString(); }
	if (Out.Len() > 40) { Out.LeftInline(40); }
	return TEXT("#") + Out;
}

int32 FTAOntology::CountDisplayLeaves() const
{
	return TAOntologyPrivate::CountLeaves(Tree);
}
