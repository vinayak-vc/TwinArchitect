#include "Core/TASecretStore.h"
#include "Core/TALog.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wincrypt.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	/** Set by tests only: redirects the secrets file so a test never reads, overwrites or clears the user's real keys. */
	FString GSecretsFilePathOverride;
}

void UTASecretStore::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadFromDisk();
	// A redirected (test) secrets file starts from exactly what the test put in it: no .env keys leak in.
	if (GSecretsFilePathOverride.IsEmpty())
	{
		BootstrapFromDotEnv();
	}
}

void UTASecretStore::SetSecretsFilePathOverride(const FString& Path)
{
	GSecretsFilePathOverride = Path;
}

FString UTASecretStore::GetSecretsFilePath()
{
	if (!GSecretsFilePathOverride.IsEmpty())
	{
		return GSecretsFilePathOverride;
	}
	return FPaths::ProjectSavedDir() / TEXT("Secure") / TEXT("secrets.bin");
}

FString UTASecretStore::SecretKeyName(ETASecretId Id)
{
	switch (Id)
	{
	case ETASecretId::ClaudeApiKey:    return TEXT("ClaudeApiKey");
	case ETASecretId::MailSocketToken: return TEXT("MailSocketToken");
	case ETASecretId::ArcGisApiKey:    return TEXT("ArcGisApiKey");
	case ETASecretId::OpenAiApiKey:    return TEXT("OpenAiApiKey");
	case ETASecretId::CityLayerKey:    return TEXT("CityLayerKey");
	default:                           return TEXT("Unknown");
	}
}

FString UTASecretStore::Get(ETASecretId Id) const
{
	if (const FString* Found = Secrets.Find(Id))
	{
		return *Found;
	}
	return FString();
}

void UTASecretStore::Set(ETASecretId Id, const FString& Value)
{
	if (Value.IsEmpty())
	{
		Clear(Id);
		return;
	}
	Secrets.Add(Id, Value);
	SaveToDisk();
}

void UTASecretStore::Clear(ETASecretId Id)
{
	if (Secrets.Remove(Id) > 0)
	{
		SaveToDisk();
	}
}

bool UTASecretStore::Has(ETASecretId Id) const
{
	const FString* Found = Secrets.Find(Id);
	return Found != nullptr && !Found->IsEmpty();
}

FString UTASecretStore::Mask(ETASecretId Id) const
{
	return MaskString(Get(Id));
}

bool UTASecretStore::IsMailSocketTokenDefault() const
{
	return Get(ETASecretId::MailSocketToken) == TEXT("mailbox-socket-secret-token");
}

FString UTASecretStore::MaskString(const FString& Secret)
{
	if (Secret.IsEmpty())
	{
		return FString();
	}
	const int32 TailLen = FMath::Min(4, Secret.Len());
	return FString(TEXT("••••")) + Secret.Right(TailLen);
}

TMap<FString, FString> UTASecretStore::ParseEnvContent(const FString& EnvText)
{
	TMap<FString, FString> Result;
	TArray<FString> Lines;
	EnvText.ParseIntoArrayLines(Lines, true);

	for (FString Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
		{
			continue;
		}

		int32 EqIdx = INDEX_NONE;
		if (!Line.FindChar(TEXT('='), EqIdx) || EqIdx <= 0)
		{
			continue;
		}

		FString Key = Line.Left(EqIdx).TrimStartAndEnd();
		FString Val = Line.Mid(EqIdx + 1).TrimStartAndEnd();

		if (Val.Len() >= 2)
		{
			const bool bDoubleQuoted = Val.StartsWith(TEXT("\"")) && Val.EndsWith(TEXT("\""));
			const bool bSingleQuoted = Val.StartsWith(TEXT("'")) && Val.EndsWith(TEXT("'"));
			if (bDoubleQuoted || bSingleQuoted)
			{
				Val = Val.Mid(1, Val.Len() - 2);
			}
		}

		if (!Key.IsEmpty())
		{
			Result.Add(Key, Val);
		}
	}

	return Result;
}

bool UTASecretStore::ProtectBytes(const TArray<uint8>& PlainBytes, TArray<uint8>& OutEncrypted)
{
#if PLATFORM_WINDOWS
	if (PlainBytes.Num() == 0)
	{
		OutEncrypted.Reset();
		return true;
	}

	DATA_BLOB InBlob;
	InBlob.pbData = const_cast<BYTE*>(PlainBytes.GetData());
	InBlob.cbData = static_cast<DWORD>(PlainBytes.Num());

	DATA_BLOB OutBlob;
	if (!CryptProtectData(&InBlob, L"TwinArchitectSecrets", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &OutBlob))
	{
		return false;
	}

	OutEncrypted.SetNumUninitialized(OutBlob.cbData);
	FMemory::Memcpy(OutEncrypted.GetData(), OutBlob.pbData, OutBlob.cbData);
	LocalFree(OutBlob.pbData);
	return true;
#else
	OutEncrypted = PlainBytes;
	return true;
#endif
}

bool UTASecretStore::UnprotectBytes(const TArray<uint8>& EncryptedBytes, TArray<uint8>& OutPlain)
{
#if PLATFORM_WINDOWS
	if (EncryptedBytes.Num() == 0)
	{
		OutPlain.Reset();
		return true;
	}

	DATA_BLOB InBlob;
	InBlob.pbData = const_cast<BYTE*>(EncryptedBytes.GetData());
	InBlob.cbData = static_cast<DWORD>(EncryptedBytes.Num());

	DATA_BLOB OutBlob;
	if (!CryptUnprotectData(&InBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &OutBlob))
	{
		return false;
	}

	OutPlain.SetNumUninitialized(OutBlob.cbData);
	FMemory::Memcpy(OutPlain.GetData(), OutBlob.pbData, OutBlob.cbData);
	LocalFree(OutBlob.pbData);
	return true;
#else
	OutPlain = EncryptedBytes;
	return true;
#endif
}

void UTASecretStore::LoadFromDisk()
{
	const FString FilePath = GetSecretsFilePath();
	if (!FPaths::FileExists(FilePath))
	{
		return;
	}

	TArray<uint8> Encrypted;
	if (!FFileHelper::LoadFileToArray(Encrypted, *FilePath))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Could not read secrets file."));
		return;
	}

	TArray<uint8> Plain;
	if (!UnprotectBytes(Encrypted, Plain))
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Could not decrypt secrets file."));
		return;
	}

	FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Plain.GetData()), Plain.Num());
	FString JsonStr(Converter.Length(), Converter.Get());

	TSharedPtr<FJsonObject> RootObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid())
	{
		UE_LOG(LogTwinArchitect, Warning, TEXT("Secrets file JSON invalid."));
		return;
	}

	auto ReadId = [&](ETASecretId Id)
	{
		FString Val;
		if (RootObj->TryGetStringField(SecretKeyName(Id), Val) && !Val.IsEmpty())
		{
			Secrets.Add(Id, Val);
		}
	};

	ReadId(ETASecretId::ClaudeApiKey);
	ReadId(ETASecretId::MailSocketToken);
	ReadId(ETASecretId::ArcGisApiKey);
	ReadId(ETASecretId::OpenAiApiKey); // BT-58: this one was never read back, so an OpenAI key vanished on restart.
	ReadId(ETASecretId::CityLayerKey);
}

void UTASecretStore::SaveToDisk() const
{
	TSharedRef<FJsonObject> RootObj = MakeShared<FJsonObject>();
	for (const TPair<ETASecretId, FString>& Pair : Secrets)
	{
		if (!Pair.Value.IsEmpty())
		{
			RootObj->SetStringField(SecretKeyName(Pair.Key), Pair.Value);
		}
	}

	FString JsonStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
	if (!FJsonSerializer::Serialize(RootObj, Writer))
	{
		return;
	}

	FTCHARToUTF8 Utf8(*JsonStr);
	TArray<uint8> PlainBytes;
	PlainBytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());

	TArray<uint8> Encrypted;
	if (!ProtectBytes(PlainBytes, Encrypted))
	{
		UE_LOG(LogTwinArchitect, Error, TEXT("Failed to DPAPI-protect secrets."));
		return;
	}

	const FString FilePath = GetSecretsFilePath();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	FFileHelper::SaveArrayToFile(Encrypted, *FilePath);
}

TArray<FString> UTASecretStore::GetEnvNamesFor(ETASecretId Id)
{
	switch (Id)
	{
	case ETASecretId::ArcGisApiKey: return { TEXT("ARCGIS_API_KEY") };
	case ETASecretId::ClaudeApiKey: return { TEXT("ANTHROPIC_API_KEY") };
	case ETASecretId::MailSocketToken: return { TEXT("MAILSOCKET_TOKEN"), TEXT("MAILBOX_API_KEY") };
	case ETASecretId::OpenAiApiKey: return { TEXT("OPENAI_API_KEY") };
	default: return {};
	}
}

void UTASecretStore::BootstrapFromDotEnv()
{
	const FString EnvPath = FPaths::ProjectDir() / TEXT(".env");
	if (!FPaths::FileExists(EnvPath))
	{
		return;
	}

	FString EnvText;
	if (!FFileHelper::LoadFileToString(EnvText, *EnvPath))
	{
		return;
	}

	const TMap<FString, FString> Parsed = ParseEnvContent(EnvText);
	bool bAnyAdded = false;

	for (const ETASecretId Id : { ETASecretId::ArcGisApiKey, ETASecretId::ClaudeApiKey, ETASecretId::MailSocketToken, ETASecretId::OpenAiApiKey })
	{
		if (Has(Id)) { continue; }
		for (const FString& EnvKey : GetEnvNamesFor(Id))
		{
			const FString* Val = Parsed.Find(EnvKey);
			if (Val && !Val->IsEmpty())
			{
				Secrets.Add(Id, *Val);
				bAnyAdded = true;
				break;
			}
		}
	}

	if (bAnyAdded)
	{
		SaveToDisk();
		UE_LOG(LogTwinArchitect, Log, TEXT("Bootstrapped missing secrets from .env into DPAPI store."));
	}
}
