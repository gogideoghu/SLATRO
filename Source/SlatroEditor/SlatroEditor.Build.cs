using UnrealBuildTool;

public class SlatroEditor : ModuleRules
{
    public SlatroEditor(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SLATRO", "AssetRegistry", "UnrealEd", "ImageCore", "ImageWrapper", "MaterialEditor", "UMGEditor", "UMG", "Kismet", "BlueprintGraph", "Slate", "SlateCore", "Niagara", "MetasoundEngine", "MetasoundGenerator", "MetasoundFrontend", "MetasoundGraphCore", "MetasoundEditor", "AudioExtensions", "SignalProcessing", "EditorSubsystem", "MeshDescription", "StaticMeshDescription", "MeshConversion" });
    }
}

