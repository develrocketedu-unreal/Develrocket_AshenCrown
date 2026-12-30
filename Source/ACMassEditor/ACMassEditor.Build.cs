using UnrealBuildTool;

// 런타임과 전용 서버에서 제외하는 Mass 베이크 도구 전용 모듈
public class ACMassEditor : ModuleRules
{
	public ACMassEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "Slate", "SlateCore", "ToolMenus", "UnrealEd",
			"PropertyEditor", "AssetRegistry", "ContentBrowser", "Json", "MassSpawner", "Project_AshenCrown"
		});
	}
}
