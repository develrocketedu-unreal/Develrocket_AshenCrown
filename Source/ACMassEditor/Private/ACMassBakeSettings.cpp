#include "ACMassBakeSettings.h"

#include "Animation/AnimSequence.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "MassEntityConfigAsset.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"

namespace
{
	template<typename T>
	FString Package(const TSoftObjectPtr<T>& Value)
	{
		return Value.ToSoftObjectPath().GetLongPackageName();
	}

	bool IsIdentifier(const FString& Text)
	{
		const auto Letter = [](TCHAR C) { return (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z'); };
		if (Text.IsEmpty() || Text.Len() > 63 || !Letter(Text[0]))
		{
			return false;
		}
		for (TCHAR C : Text)
		{
			if (!(Letter(C) || (C >= '0' && C <= '9') || C == '_'))
			{
				return false;
			}
		}
		return true;
	}

	// Python 캡처 코드와 동일한 타일 배치 및 페이지 용량 계산
	struct FLayout
	{
		int32 Frames = 0;
		int32 Capacity = 0;
		int32 Pages = 0;
		int32 Size = 0;

		explicit FLayout(const UACMassBakeSettings& Settings)
		{
			Size = FCString::Atoi(*Settings.Side);
			const int32 Tile = FCString::Atoi(*Settings.Tile);
			if (!Settings.PageSizes().Contains(Settings.Side) || !Settings.TileSizes().Contains(Settings.Tile))
			{
				return;
			}
			Capacity = (Size / (16 * Tile)) * (Size / (8 * Tile));
			for (const FACBakeRow& Row : Settings.Clips)
			{
				Frames += FMath::Clamp(Row.Poses, 2, 255);
			}
			Pages = FMath::DivideAndRoundUp(Frames, Capacity);
		}
	};
}

UACMassBakeSettings::UACMassBakeSettings()
{
	const FString Root = TEXT("/Game/Developers/dnj45/Mass/");
	const FString Source = TEXT("/Game/Developers/m00nhyunw00/Characters/Mannequins/");
	AnimatedSource = FSoftObjectPath(Root + TEXT("Config/DA_Mass_Manny.DA_Mass_Manny"));
	StaticSource = FSoftObjectPath(Root + TEXT("Config/DA_Mass_Cube.DA_Mass_Cube"));
	Mesh = FSoftObjectPath(Source + TEXT("Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	Master = FSoftObjectPath(Root + TEXT("Manny/M_Manny_Mass.M_Manny_Mass"));
	for (int32 Index = 1; Index <= 2; ++Index)
	{
		const FString Asset = FString::Printf(TEXT("MI_Manny_Mass_%02d"), Index);
		Instances.Emplace(FSoftObjectPath(Root + TEXT("Manny/") + Asset + TEXT(".") + Asset));
	}
	auto Add = [&](const TCHAR* Key, const FString& Anim, int32 Count, EACBakeEnd End)
	{
		FACBakeRow& Row = Clips.AddDefaulted_GetRef();
		Row.Key = Key;
		Row.Sequence = FSoftObjectPath(Source + TEXT("Anims/Unarmed/") + Anim + TEXT(".") + FPaths::GetCleanFilename(Anim));
		Row.Poses = Count;
		Row.End = End;
	};
	Add(TEXT("Idle"), TEXT("MM_Idle"), 6, EACBakeEnd::Loop);
	Add(TEXT("Walk"), TEXT("Walk/MF_Unarmed_Walk_Fwd"), 14, EACBakeEnd::Loop);
	Add(TEXT("Jog"), TEXT("Jog/MF_Unarmed_Jog_Fwd"), 18, EACBakeEnd::Loop);
	Add(TEXT("Attack"), TEXT("Attack/MM_Attack_01"), 12, EACBakeEnd::Once);
}

FString UACMassBakeSettings::Describe() const
{
	if (Mode == EACBakeMode::StaticMesh)
	{
		return TEXT("정적 메시   /   32 × 16 시점   /   새 설정에만 원거리 LOD 추가");
	}
	const FLayout Layout(*this);
	return FString::Printf(TEXT("%d개 동작   /   %d포즈   /   장당 %d포즈   /   %d장 × 색상·노멀"),
		Clips.Num(), Layout.Frames, Layout.Capacity, Layout.Pages);
}

FString UACMassBakeSettings::Validate() const
{
	if (!IsIdentifier(NamePrefix) || !Folder.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Folder))
	{
		return TEXT("출력 폴더는 /Game 아래, 이름은 영문자로 시작하는 영문·숫자·밑줄 63자 이하로 지정하세요.");
	}
	if (Mode == EACBakeMode::StaticMesh)
	{
		return StaticSource.IsNull() || Cutover < 2.f || Cutover >= 3.f
			? TEXT("정적 메시 기본 설정과 2 이상 3 미만인 전환 LOD를 선택하세요.") : FString();
	}
	if (AnimatedSource.IsNull() || Mesh.IsNull() || Master.IsNull() || Instances.IsEmpty()
		|| Instances.ContainsByPredicate([](const auto& V) { return V.IsNull(); }))
	{
		return TEXT("기본 설정, 메시, 마스터 재질과 모든 재질 슬롯을 지정하세요.");
	}
	if (Clips.IsEmpty() || Clips.Num() > 255)
	{
		return TEXT("동작은 1개 이상 255개 이하로 지정하세요.");
	}
	TSet<FName> Keys;
	for (int32 I = 0; I < Clips.Num(); ++I)
	{
		const FACBakeRow& Row = Clips[I];
		if (Row.Sequence.IsNull() || Row.Key.IsNone() || !IsIdentifier(Row.Key.ToString())
			|| Keys.Contains(Row.Key) || Row.Poses < 2 || Row.Poses > 255)
		{
			return FString::Printf(TEXT("동작 %d의 시퀀스, 고유 키(영문 시작), 포즈 수(2~255)를 확인하세요."), I + 1);
		}
		Keys.Add(Row.Key);
	}
	const FLayout Layout(*this);
	if (Layout.Capacity <= 0 || Layout.Pages > 16 || int64(Layout.Pages) * Layout.Size * Layout.Size > 8 * 4096 * 4096)
	{
		return TEXT("페이지 크기와 타일 설정을 확인하고 포즈 수나 타일 크기를 줄이세요.");
	}
	return {};
}

TSharedRef<FJsonObject> UACMassBakeSettings::MakeJob(bool bCheck) const
{
	TSharedRef<FJsonObject> Job = MakeShared<FJsonObject>();
	Job->SetStringField(TEXT("name"), NamePrefix);
	Job->SetStringField(TEXT("folder"), Folder);
	Job->SetBoolField(TEXT("reuse"), bReuse);
	Job->SetBoolField(TEXT("check"), bCheck);
	if (Mode == EACBakeMode::StaticMesh)
	{
		Job->SetStringField(TEXT("config"), Package(StaticSource));
		Job->SetNumberField(TEXT("cutover"), Cutover);
		return Job;
	}
	Job->SetStringField(TEXT("config"), Package(AnimatedSource));
	Job->SetStringField(TEXT("mesh"), Package(Mesh));
	Job->SetStringField(TEXT("master"), Package(Master));
	Job->SetNumberField(TEXT("lod"), LOD);
	Job->SetNumberField(TEXT("diameter"), Diameter);
	Job->SetNumberField(TEXT("center_z"), CenterZ);
	Job->SetNumberField(TEXT("side"), FCString::Atoi(*Side));
	Job->SetNumberField(TEXT("tile"), FCString::Atoi(*Tile));
	Job->SetBoolField(TEXT("showcase"), bShowcase);
	TArray<TSharedPtr<FJsonValue>> MeshMaterials, Sequences, Keys, Poses, Ends;
	for (const auto& Instance : Instances)
	{
		MeshMaterials.Add(MakeShared<FJsonValueString>(Package(Instance)));
	}
	for (const FACBakeRow& Row : Clips)
	{
		Sequences.Add(MakeShared<FJsonValueString>(Package(Row.Sequence)));
		Keys.Add(MakeShared<FJsonValueString>(Row.Key.ToString()));
		Poses.Add(MakeShared<FJsonValueNumber>(Row.Poses));
		Ends.Add(MakeShared<FJsonValueString>(StaticEnum<EACBakeEnd>()->GetNameStringByValue(int64(Row.End))));
	}
	Job->SetArrayField(TEXT("instances"), MeshMaterials);
	Job->SetArrayField(TEXT("clips"), Sequences);
	Job->SetArrayField(TEXT("keys"), Keys);
	Job->SetArrayField(TEXT("poses"), Poses);
	Job->SetArrayField(TEXT("ends"), Ends);
	return Job;
}
