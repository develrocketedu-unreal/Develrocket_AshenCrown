#include "ACMassBakeRunner.h"

#include "ACMassBakeSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "Dom/JsonObject.h"
#include "IContentBrowserSingleton.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

namespace
{
	const TCHAR* WorkerLog = TEXT("Bake.log");

	// 현재 에디터에서만 바뀐 입력을 외부 프로세스가 이전 버전으로 읽는 상황 방지
	bool IsUnsaved(const FString& PackageName)
	{
		const UPackage* Package = FindPackage(nullptr, *PackageName);
		return Package && Package->IsDirty();
	}
}

FACMassBakeRunner::~FACMassBakeRunner()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	if (Process.IsValid())
	{
		// 저장 도중 작업자를 강제 종료하지 않고 에디터 측 핸들만 해제
		FPlatformProcess::CloseProc(Process);
	}
}

void FACMassBakeRunner::Start(UACMassBakeSettings& Settings, const bool bCheck)
{
	if (IsRunning())
	{
		return;
	}
	ResultPackage.Reset();
	Directory.Reset();
	Progress = 0.f;
	const FString Error = Settings.Validate();
	if (!Error.IsEmpty())
	{
		Status = FText::FromString(Error);
		return;
	}
	const TSharedRef<FJsonObject> Job = Settings.MakeJob(bCheck);
	for (const TCHAR* Field : {TEXT("config"), TEXT("mesh"), TEXT("master")})
	{
		FString Path;
		if (Job->TryGetStringField(Field, Path) && IsUnsaved(Path))
		{
			Status = FText::FromString(TEXT("변경된 입력 에셋을 먼저 저장하세요. ") + Path);
			return;
		}
	}
	for (const TCHAR* Field : {TEXT("clips"), TEXT("instances")})
	{
		const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
		if (Job->TryGetArrayField(Field, Inputs))
		{
			for (const auto& Input : *Inputs)
			{
				if (IsUnsaved(Input->AsString()))
				{
					Status = FText::FromString(TEXT("변경된 입력 에셋을 먼저 저장하세요. ") + Input->AsString());
					return;
				}
			}
		}
	}

	// 사용자가 고른 에셋 경로나 이름 대신 생성한 GUID만 명령행 인수로 전달
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Worker = FPaths::Combine(FPlatformProcess::BaseDir(), TEXT("UnrealEditor-Cmd.exe"));
	const FString Script = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Scripts") /
		(Settings.Mode == EACBakeMode::Animated ? TEXT("Build-MassAnimation.py") : TEXT("Build-MassImpostor.py")));
	if (!FPaths::FileExists(Worker) || !FPaths::FileExists(Script))
	{
		Status = FText::FromString(TEXT("Win64 UnrealEditor-Cmd.exe 및 프로젝트 Scripts 폴더를 확인하세요."));
		return;
	}
	const FString Target = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MassBuilder") / Id);
	FString Data;
	if (!IFileManager::Get().MakeDirectory(*Target, true)
		|| !FJsonSerializer::Serialize(Job, TJsonWriterFactory<>::Create(&Data))
		|| !FFileHelper::SaveStringToFile(Data, *(Target / TEXT("input.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Status = FText::FromString(TEXT("Saved/MassBuilder 작업 파일을 저장할 수 없습니다."));
		return;
	}
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
	const FString Args = FString::Printf(
		TEXT("\"%s\" -run=pythonscript -script=\"%s --job=%s\" -abslog=\"%s\" ")
		TEXT("-EnablePlugins=AnimToTexture,PythonScriptPlugin,EditorScriptingUtilities ")
		TEXT("-AllowCommandletRendering -RenderOffscreen -unattended -NoSplash -NoLiveCoding -nop4 -nosound -NoAutoSave -NoCrashDialog -NoTrace"),
		*Project, *Script, *Id, *(Target / WorkerLog));
	Process = FPlatformProcess::CreateProc(*Worker, *Args, false, true, true, nullptr, 0, nullptr, nullptr);
	if (!Process.IsValid())
	{
		Status = FText::FromString(TEXT("베이크 프로세스를 시작하지 못했습니다."));
		return;
	}
	Settings.SaveConfig();
	Directory = Target;
	Status = FText::FromString(TEXT("별도 프로세스에서 저장된 입력을 검사하고 있습니다."));
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FACMassBakeRunner::Poll), 0.35f);
}

bool FACMassBakeRunner::Poll(float DeltaTime)
{
	const bool bRunning = FPlatformProcess::IsProcRunning(Process);
	FString Data, State, Message;
	TSharedPtr<FJsonObject> Info;
	if (FFileHelper::LoadFileToString(Data, *(Directory / TEXT("status.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data), Info) && Info)
	{
		Info->TryGetStringField(TEXT("state"), State);
		if (Info->TryGetStringField(TEXT("message"), Message))
		{
			Status = FText::FromString(Message);
		}
		Progress = FMath::Clamp(float(Info->GetNumberField(TEXT("progress"))), 0.f, 1.f);
	}
	if (bRunning)
	{
		return true;
	}

	int32 ExitCode = -1;
	FPlatformProcess::GetProcReturnCode(Process, &ExitCode);
	FPlatformProcess::CloseProc(Process);
	const TArray<TSharedPtr<FJsonValue>>* Assets = nullptr;
	if (ExitCode == 0 && (State == TEXT("Done") || State == TEXT("Cached"))
		&& Info->TryGetArrayField(TEXT("assets"), Assets))
	{
		ScanOutputs(*Assets);
	}
	else if (ExitCode != 0 || State != TEXT("Checked"))
	{
		Progress = 0.f;
		Status = FText::FromString(State == TEXT("Failed") ? TEXT("실패 · ") + Message :
			FString::Printf(TEXT("명령릿 종료 코드 %d · 작업 로그를 확인하세요."), ExitCode));
	}
	UE_LOG(LogTemp, Display, TEXT("ACMassBuilder %s %s"), *State, *Status.ToString());
	return false;
}

void FACMassBakeRunner::ScanOutputs(const TArray<TSharedPtr<FJsonValue>>& Assets)
{
	TArray<FString> Files;
	for (const auto& Entry : Assets)
	{
		const FString Package = Entry->AsString();
		if (!Package.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Package))
		{
			continue;
		}
		Files.Add(FPackageName::LongPackageNameToFilename(Package, FPackageName::GetAssetPackageExtension()));
		if (FPackageName::GetShortName(Package).StartsWith(TEXT("DA_Mass_")))
		{
			ResultPackage = Package;
		}
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanFilesSynchronous(Files, true);
}

void FACMassBakeRunner::ShowResult() const
{
	if (HasResult())
	{
		const FString Path = ResultPackage + TEXT(".") + FPackageName::GetShortName(ResultPackage);
		const FAssetData Asset = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"))
			.Get().GetAssetByObjectPath(FSoftObjectPath(Path));
		if (Asset.IsValid())
		{
			FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get()
				.SyncBrowserToAssets(TArray<FAssetData>{Asset});
		}
	}
}

void FACMassBakeRunner::ShowLog() const
{
	FPlatformProcess::ExploreFolder(*(Directory / WorkerLog));
}
