# Run after Scripts\Build.cmd package. Keep the audio device enabled for CycleBoss.
param([switch]$PointerOnly,[switch]$DragOnly,[switch]$StashOnly,[switch]$KeywordOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'Builds\Windows\SLATRO.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the Windows package first.' }
$run = [Guid]::NewGuid().ToString('N')
$proof = Join-Path $root "Preview\Loop\$run"
$profile = Join-Path $root "Intermediate\SLATROCycleProof\$run"
[IO.Directory]::CreateDirectory($profile) | Out-Null
[IO.Directory]::CreateDirectory($proof) | Out-Null
Write-Output "SLATRO proofs $proof"
function Invoke-SlatroProof([string]$mode, [int]$height) {
    $width = if ($height -eq 720) {1280} else {1920}
    $dest = Join-Path $proof "$mode-$height"
    [IO.Directory]::CreateDirectory($dest) | Out-Null
    $options = @('-windowed', "-ResX=$width", "-ResY=$height", '-ForceRes', '-RenderOffscreen',
        '-d3d11', '-unattended', '-NoSplash', '-NoCrashDialog', ('-UserDir="' + $profile + '"'))
    if ($mode -eq 'ScoreProof') { $options += @('-SlatroTest', '-SlatroScoreProof', '-nosound') }
    elseif ($mode -eq 'BayProof') { $options += @('-SlatroTest', '-SlatroBayProof', '-nosound') }
    else { $options += @('-SlatroSessionQA', "-SessionMode=$mode") }
    if ($mode -in 'PointerProof','DragWrite','DragRead','StashWrite','StashRead','KeywordsWrite','KeywordsRead') {
        # Use a native window. The null window in the offscreen renderer always reports fullscreen.
        $options = @($options | Where-Object { $_ -ne '-RenderOffscreen' })
        if ($height -eq 1080) { $options[0] = '-fullscreen' }
    }
    $start = Get-Date
    $process = Start-Process -FilePath $exe -WorkingDirectory (Split-Path -Parent $exe) -ArgumentList $options -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode) { throw "$mode exited with code $($process.ExitCode)" }
    $files = @(Get-ChildItem -LiteralPath "$profile\Saved\Screenshots" -Filter '*.png' -File | Where-Object { $_.LastWriteTime -ge $start })
    $files | Copy-Item -Destination $dest
    if ($files.Name -notcontains "${mode}Pass.png" -or $files.Name -contains "${mode}Fail.png" -or
       ($mode -eq 'ScoreProof' -and $files.Name -notcontains 'ScoreRetry.png')) { throw "$mode $height failed. See $dest" }
    if ($mode -eq 'PointerProof') {
        $actual = @($files.Name | Where-Object { $_ -match '^Pointer(Windowed|Borderless|Fullscreen)\.png$' })
        if ($actual.Count -ne 1 -or (($height -eq 720) -ne ($actual[0] -eq 'PointerWindowed.png'))) {
            throw "Unexpected window mode $actual for $height"
        }
        Write-Output "Native window $actual"
    }
    Write-Output "PASS $mode $height"
}
if ($KeywordOnly) {
    foreach ($height in 720,1080) {
        Invoke-SlatroProof 'KeywordsWrite' $height
        Invoke-SlatroProof 'KeywordsRead' $height
    }
    return
}
if ($StashOnly) {
    foreach ($height in 720,1080) {
        Invoke-SlatroProof 'StashWrite' $height
        Invoke-SlatroProof 'StashRead' $height
    }
    return
}
if ($DragOnly) {
    foreach ($height in 720,1080) {
        Invoke-SlatroProof 'DragWrite' $height
        Invoke-SlatroProof 'DragRead' $height
    }
    return
}
if ($PointerOnly) {
    foreach ($height in 720,1080) { Invoke-SlatroProof 'PointerProof' $height }
    return
}
# The four sessions share only this run's QA slots. Each opens a new game process.
foreach ($mode in 'CycleBoss','CycleEvents','CycleOver','CycleCheck') { Invoke-SlatroProof $mode 720 }
foreach ($height in 720,1080) {
    foreach ($mode in 'ScoreProof','BayProof','StreakWrite','StreakRead','WildWrite','WildRead','GearForge','GearWrite','GearRead','DriveWrite','DriveRead','EnergyWrite','EnergyRead','StationProof','StationWrite','StationRead') { Invoke-SlatroProof $mode $height }
}
# Reopen the same run before buying, after buying and after leaving the shop.
foreach ($height in 720,1080) {
    foreach ($mode in 'MapForkWrite','MapForkRead','MapStart','MapBuy','MapLeave','MapResume','CircuitExpansion','CircuitBoss','CircuitEvents','CircuitRestore',
                       'RunFirst','RunSecond','RunFinal','RunEndless','RapidProof','RapidRead') {
        Invoke-SlatroProof $mode $height
    }
}
