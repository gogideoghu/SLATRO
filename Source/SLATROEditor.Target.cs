using UnrealBuildTool;

public class SLATROEditorTarget : TargetRules
{
    public SLATROEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.AddRange(new[] { "SLATRO", "SlatroEditor" });
    }
}
