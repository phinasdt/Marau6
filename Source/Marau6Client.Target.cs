using UnrealBuildTool;

public class Marau6ClientTarget : TargetRules
{
    public Marau6ClientTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Client;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("Marau6");
    }
}
