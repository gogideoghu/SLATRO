# Run from a dedicated hub checkout. Never update, reset or reuse a gameplay checkout.
[CmdletBinding()]
param([string]$ProjectPool, [string]$ToolchainRoot, [switch]$UseBuiltTargets)
$ErrorActionPreference='Stop'
$hub=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$data=Join-Path $hub 'Builds\ReviewData'
if (!$ProjectPool){$ProjectPool=Join-Path $data 'Projects'}
if ($ToolchainRoot){$env:UE_SDKS_ROOT=(Resolve-Path $ToolchainRoot).Path}
elseif(Test-Path "$hub\.SDK\HostWin64\Win64\VS2026"){$env:UE_SDKS_ROOT="$hub\.SDK"}
$ue=if($env:UE_ROOT){$env:UE_ROOT}else{"$env:ProgramFiles\Epic Games\UE_5.9"}
$engine=Get-Content "$ue\Engine\Build\Build.version" -Raw | ConvertFrom-Json
if($engine.MajorVersion -ne 5 -or $engine.MinorVersion -ne 9 -or $engine.Changelist -ne 61469031){throw 'Requires the archived UE 5.9 build (CL 61469031).'}
$git=(Get-Command git.exe -CommandType Application | Select-Object -First 1).Source
if (!(git -C $hub config --get filter.slatro-ue-config.clean)){
    git -C $hub config --local filter.slatro-ue-config.clean "sed '/^SecurityToken=/d'"
    if ($LASTEXITCODE){throw 'Git filter setup failed'}
}
function Build-ReviewEditor([string]$dir){
    & "$ue\Engine\Build\BatchFiles\Build.bat" SLATROEditor Win64 Development "-Project=$dir\SLATRO.uproject" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4 '-CompilerVersion=14.50.35739' '-WindowsSdkVersion=10.0.26100.0'
    if($LASTEXITCODE){throw "Editor build failed for $dir"}
}
function Assert-ReviewTree([string]$dir,[string]$sha) {
    if(!(Test-Path "$dir\.git" -PathType Leaf)){throw "Expected a detached worktree at $dir"}
    $head=git -C $dir rev-parse HEAD
    if($LASTEXITCODE -or $head -ne $sha){throw "Unexpected HEAD at $dir"}
    $branch=git -C $dir branch --show-current
    if($LASTEXITCODE -or $branch){throw "Use a detached snapshot for $dir"}
    $changes=git -C $dir status --porcelain --untracked-files=normal
    if($LASTEXITCODE -or $changes){throw "Preserving local changes at $dir. Choose another project pool."}
    if((Get-Content "$dir\SLATRO.uproject" -Raw|ConvertFrom-Json).EngineAssociation -ne '5.9'){throw 'Unexpected engine association'}
}
[IO.Directory]::CreateDirectory($ProjectPool)|Out-Null
[IO.Directory]::CreateDirectory("$data\Images")|Out-Null
$ProjectPool=(Resolve-Path $ProjectPool).Path
$targets=@()
$versions=Get-Content "$hub\Plugins\SlatroReview\Versions.json" -Raw -Encoding UTF8 | ConvertFrom-Json
foreach($v in $versions){
    if($v.id -notmatch '^[a-zA-Z]+$' -or $v.sha -notmatch '^[a-f0-9]{40}$'){throw 'Invalid version entry'}
    $dir=Join-Path $ProjectPool $v.id
    if(!(Test-Path -LiteralPath $dir)){
        git -C $hub worktree add --detach $dir $v.sha
        if($LASTEXITCODE){throw "Fetch missing SLATRO history first. $($v.sha)"}
    }
    Assert-ReviewTree $dir $v.sha
    if(!$UseBuiltTargets){Build-ReviewEditor $dir}
    $moduleInfo=Get-Content "$dir\Binaries\Win64\UnrealEditor.modules" -Raw | ConvertFrom-Json
    if($moduleInfo.BuildId -ne '61469031' -or $moduleInfo.Modules.SLATRO -ne 'UnrealEditor-SLATRO.dll' -or
        $moduleInfo.Modules.SlatroEditor -ne 'UnrealEditor-SlatroEditor.dll'){throw "Wrong editor modules at $dir"}
    $image="$data\Images\$($v.sha).png"
    if(!(Test-Path $image)){
        $profile="$data\Capture\$($v.id)-$([guid]::NewGuid())"
        $arguments=@(('"'+$dir+'\SLATRO.uproject"'),'-game','-SlatroTest','-SlatroScoreProof','-windowed','-ResX=1280','-ResY=720','-ForceRes','-RenderOffscreen','-unattended','-nop4','-d3d11','-NoLiveCoding','-DisablePlugins=AndroidFileServer','-nosound','-NoSplash',('"-UserDir='+$profile+'"'),'-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False')
        $p=Start-Process "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -WorkingDirectory $dir -ArgumentList $arguments -WindowStyle Hidden -PassThru -Wait
        if($p.ExitCode -or !(Test-Path "$profile\Saved\Screenshots\ScoreProofPass.png")){throw "No verified ScoreReady for $dir"}
        Copy-Item -LiteralPath "$profile\Saved\Screenshots\ScoreReady.png" -Destination $image
    }
    Assert-ReviewTree $dir $v.sha
    $targets+=[ordered]@{id=$v.id;sha=$v.sha;dir=$dir;game=(Get-FileHash "$dir\Binaries\Win64\UnrealEditor-SLATRO.dll" -Algorithm SHA1).Hash;editor=(Get-FileHash "$dir\Binaries\Win64\UnrealEditor-SlatroEditor.dll" -Algorithm SHA1).Hash;image=(Get-FileHash $image -Algorithm SHA1).Hash}
}
$index=[ordered]@{git=$git;targets=$targets}
[IO.File]::WriteAllText("$data\Targets.json",($index|ConvertTo-Json -Depth 4))
Build-ReviewEditor $hub
Write-Output "Ready. Launch the review shortcut at $hub"
