// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Project_AshenCrown : ModuleRules
{
	public Project_AshenCrown(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			// Core
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",

			// Enhanced Input
			"EnhancedInput",

			// Gameplay Ability System
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			
			"AIModule",         // AIController, Blackboard, Behavior Tree
			"NavigationSystem", // NavMesh 경로 탐색
		});

		// Module-relative include paths
		PrivateIncludePaths.Add(ModuleDirectory);
	}
}