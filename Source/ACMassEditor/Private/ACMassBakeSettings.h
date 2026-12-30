#pragma once

#include "CoreMinimal.h"
#include "ACMassBakeSettings.generated.h"

class UAnimSequence;
class UMassEntityConfigAsset;
class UMaterial;
class UMaterialInstanceConstant;
class USkeletalMesh;
class FJsonObject;

UENUM()
enum class EACBakeMode : uint8
{
	Animated UMETA(DisplayName = "애니메이션 · VAT + 임포스터"),
	StaticMesh UMETA(DisplayName = "정적 메시 · 임포스터")
};

UENUM()
enum class EACBakeEnd : uint8
{
	Once UMETA(DisplayName = "한 번 재생 후 복귀"),
	Loop UMETA(DisplayName = "반복 재생"),
	Hold UMETA(DisplayName = "마지막 포즈 유지")
};

/** 배열 순서와 별개로 전투 코드가 이름으로 찾는 동작 한 개의 베이크 입력 */
USTRUCT()
struct FACBakeRow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Clip", meta = (DisplayName = "동작 키"))
	FName Key;

	UPROPERTY(EditAnywhere, Category = "Clip", meta = (DisplayName = "원본 시퀀스 (30fps)"))
	TSoftObjectPtr<UAnimSequence> Sequence;

	UPROPERTY(EditAnywhere, Category = "Clip", meta = (DisplayName = "임포스터 포즈 수", ClampMin = "2", ClampMax = "255"))
	int32 Poses = 12;

	UPROPERTY(EditAnywhere, Category = "Clip", meta = (DisplayName = "종료 방식"))
	EACBakeEnd End = EACBakeEnd::Once;
};

/** 개인별 입력은 Saved에만 보관. 작업 중인 월드 및 기존 원본 설정과 분리 */
UCLASS(Config=EditorPerProjectUserSettings)
class UACMassBakeSettings : public UObject
{
	GENERATED_BODY()
public:
	UACMassBakeSettings();

	UPROPERTY(Config, EditAnywhere, Category = "01 출력", meta = (DisplayName = "베이크 유형"))
	EACBakeMode Mode = EACBakeMode::Animated;

	UPROPERTY(Config, EditAnywhere, Category = "01 출력", meta = (DisplayName = "출력 이름", ToolTip = "영문 시작, 영문·숫자·밑줄만 허용. 기존 에셋은 덮어쓰지 않음"))
	FString NamePrefix = TEXT("MannyV3");

	UPROPERTY(Config, EditAnywhere, Category = "01 출력", meta = (DisplayName = "출력 폴더", ToolTip = "애니메이션 설정은 출력 폴더와 같은 깊이의 Config 폴더에 생성"))
	FString Folder = TEXT("/Game/Mass/Baked");

	UPROPERTY(Config, EditAnywhere, Category = "01 출력", meta = (DisplayName = "같은 입력의 이전 결과 재사용"))
	bool bReuse = true;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "애니메이션 기본 설정", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	TSoftObjectPtr<UMassEntityConfigAsset> AnimatedSource;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "정적 메시 기본 설정", EditCondition = "Mode == EACBakeMode::StaticMesh", EditConditionHides))
	TSoftObjectPtr<UMassEntityConfigAsset> StaticSource;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "전환 LOD", EditCondition = "Mode == EACBakeMode::StaticMesh", EditConditionHides, ClampMin = "2", ClampMax = "2.99"))
	float Cutover = 2.08f;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "스켈레탈 메시", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	TSoftObjectPtr<USkeletalMesh> Mesh;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "메시 LOD", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides, ClampMin = "0"))
	int32 LOD = 2;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "마스터 재질", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	TSoftObjectPtr<UMaterial> Master;

	UPROPERTY(Config, EditAnywhere, Category = "02 원본", meta = (DisplayName = "슬롯 순서별 재질", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	TArray<TSoftObjectPtr<UMaterialInstanceConstant>> Instances;

	UPROPERTY(Config, EditAnywhere, Category = "03 동작", meta = (DisplayName = "동작 목록", TitleProperty = "Key", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	TArray<FACBakeRow> Clips;

	UPROPERTY(Config, EditAnywhere, Category = "03 동작", meta = (DisplayName = "시연용 자동 분배 (Showcase)", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	bool bShowcase = false;

	UPROPERTY(Config, EditAnywhere, Category = "04 캡처", meta = (DisplayName = "페이지 해상도", GetOptions = "PageSizes", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	FString Side = TEXT("4096");

	UPROPERTY(Config, EditAnywhere, Category = "04 캡처", meta = (DisplayName = "시점당 픽셀", GetOptions = "TileSizes", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	FString Tile = TEXT("48");

	UPROPERTY(Config, EditAnywhere, Category = "04 캡처", meta = (DisplayName = "촬영 지름 (cm)", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides, ClampMin = "1", ClampMax = "10000"))
	float Diameter = 304.f;

	UPROPERTY(Config, EditAnywhere, Category = "04 캡처", meta = (DisplayName = "촬영 중심 Z (cm)", EditCondition = "Mode == EACBakeMode::Animated", EditConditionHides))
	float CenterZ = 86.f;

	UFUNCTION()
	TArray<FString> PageSizes() const { return {TEXT("1024"), TEXT("2048"), TEXT("4096")}; }

	UFUNCTION()
	TArray<FString> TileSizes() const { return {TEXT("32"), TEXT("48"), TEXT("64")}; }

	FString Describe() const;
	FString Validate() const;
	TSharedRef<FJsonObject> MakeJob(bool bCheck) const;
};
