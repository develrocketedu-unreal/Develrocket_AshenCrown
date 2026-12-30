#include "ACMassBakeSettings.h"
#include "ACMassBakeRunner.h"
#include "ACMassEditorStats.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Widgets/Input/SCheckBox.h"
#include "Framework/Docking/TabManager.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ACMassBuilder"

namespace
{
	const FName TabId(TEXT("ACMassBuilder"));

	/** 같은 설정으로 검사와 생성을 수행하는 에디터 전용 도킹 탭 */
	class SACMassBuilder : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SACMassBuilder) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, TSharedRef<FACMassBakeRunner> InRunner)
		{
			Runner = InRunner;
			Settings.Reset(NewObject<UACMassBakeSettings>());
			Settings->LoadConfig();
			FDetailsViewArgs Args;
			Args.bAllowSearch = true;
			Args.bHideSelectionTip = true;
			Args.bShowOptions = false;
			Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
			TSharedRef<IDetailsView> Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
				.CreateDetailView(Args);
			Details->SetObject(Settings.Get());

			const auto Idle = [this]() { return !Runner->IsRunning(); };
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 10, 12, 4)
				[
					SNew(STextBlock).Text(LOCTEXT("Title", "Mass Entity Builder"))
					.Font(FAppStyle::GetFontStyle("HeadingMedium"))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 10)
				[
					SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(Settings->Describe()); })
					.ColorAndOpacity(FLinearColor(0.24f, 0.76f, 0.95f)).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 6)
				[
					SNew(SCheckBox)
					.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
					{
						bShowStats = State == ECheckBoxState::Checked;
						LastRefresh = -1.0;
						Stats->SetVisibility(bShowStats ? EVisibility::Visible : EVisibility::Collapsed);
					})
					[SNew(STextBlock).Text(LOCTEXT("PIE", "PIE 실시간 통계 (1초 간격)"))]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 4)
				[
					SAssignNew(Stats, STextBlock).AutoWrapText(true).Visibility(EVisibility::Collapsed)
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(SBox).IsEnabled_Lambda(Idle)[Details]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 10, 12, 6)
				[
					SNew(STextBlock).Text_Lambda([this]() { return Runner->GetStatus(); }).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 6)
				[
					SNew(SBox).HeightOverride(5.f)
					[
						SNew(SProgressBar).Percent_Lambda([this]() { return TOptional<float>(Runner->GetProgress()); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(12, 2, 12, 12)
				[
					SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 4))
					+ SWrapBox::Slot()
					[
						SNew(SButton).Text(LOCTEXT("Check", "입력 검사")).IsEnabled_Lambda(Idle)
						.OnClicked_Lambda([this]() { Runner->Start(*Settings, true); return FReply::Handled(); })
					]
					+ SWrapBox::Slot()
					[
						SNew(SButton).Text(LOCTEXT("Bake", "베이크 및 설정 생성")).IsEnabled_Lambda(Idle)
						.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
						.OnClicked_Lambda([this]() { Runner->Start(*Settings, false); return FReply::Handled(); })
					]
					+ SWrapBox::Slot()
					[
						SNew(SButton).Text(LOCTEXT("Browse", "결과 찾기"))
						.IsEnabled_Lambda([this]() { return Runner->HasResult(); })
						.OnClicked_Lambda([this]() { Runner->ShowResult(); return FReply::Handled(); })
					]
					+ SWrapBox::Slot()
					[
						SNew(SButton).Text(LOCTEXT("Logs", "작업 로그"))
						.IsEnabled_Lambda([this]() { return Runner->HasLog(); })
						.OnClicked_Lambda([this]() { Runner->ShowLog(); return FReply::Handled(); })
					]
				]
			];
		}

		// 현재 에디터 프로세스의 PIE 월드만 조회하고 월드 참조는 보관하지 않는 방식
		virtual void Tick(const FGeometry& Geometry, const double Now, const float DeltaSeconds) override
		{
			SCompoundWidget::Tick(Geometry, Now, DeltaSeconds);
			if (!bShowStats || Now - LastRefresh < 1.0 || !GEngine)
			{
				return;
			}
			LastRefresh = Now;
			TArray<FString> Lines;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::PIE)
				{
					FString Line = AC::Mass::Debug::GetEditorStats(Context.World());
					if (!Line.IsEmpty())
					{
						Lines.Add(MoveTemp(Line));
					}
				}
			}
			Stats->SetText(Lines.IsEmpty() ? LOCTEXT("NoPIE", "이 에디터에서 플레이를 시작하면 월드별 수치가 표시됩니다.")
				: FText::FromString(FString::Join(Lines, TEXT("\n\n"))));
		}

	private:
		bool bShowStats = false;
		double LastRefresh = -1.0;
		TSharedPtr<STextBlock> Stats;
		TStrongObjectPtr<UACMassBakeSettings> Settings;
		TSharedPtr<FACMassBakeRunner> Runner;
	};
}

class FACMassEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		Runner = MakeShared<FACMassBakeRunner>();
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabId, FOnSpawnTab::CreateRaw(this, &FACMassEditorModule::Spawn))
			.SetDisplayName(LOCTEXT("Tab", "Mass Entity Builder"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FACMassEditorModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(TabId))
		{
			Tab->RequestCloseTab();
		}
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabId);
		Runner.Reset();
	}

private:
	void RegisterMenus()
	{
		FToolMenuOwnerScoped Owner(this);
		UToolMenu* Tools = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
		Tools->FindOrAddSection(TEXT("AshenCrown"), LOCTEXT("Section", "Ashen Crown")).AddMenuEntry(
			TabId, LOCTEXT("Menu", "Mass Entity Builder"), LOCTEXT("Help", "대규모 엔티티 애니메이션과 임포스터 베이크"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(TabId); })));
	}

	TSharedRef<SDockTab> Spawn(const FSpawnTabArgs&)
	{
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)
			[SNew(SBox).MinDesiredWidth(480.f).MinDesiredHeight(540.f)[SNew(SACMassBuilder, Runner.ToSharedRef())]];
	}

	TSharedPtr<FACMassBakeRunner> Runner;
};

IMPLEMENT_MODULE(FACMassEditorModule, ACMassEditor)
#undef LOCTEXT_NAMESPACE
