param([ValidateSet("global","jp")][string]$Region,[string]$Source,[string]$SHA,[string]$RunName="release")
$ErrorActionPreference='Stop'
$R=(Resolve-Path "$PSScriptRoot/..").Path
$jp=$Region -eq 'jp'
$version=if($jp){'.bunker-player-jp'}else{'.bunker-player'}
$inputName=if($jp){'Nier Reincarnation JP.exe'}else{'Nier Reincarnation.exe'}
$slot=[IO.Path]::GetFullPath("$R/private-tests/$Region/$RunName")
if($RunName -notmatch '^[A-Za-z0-9-]+$' -or (Test-Path -LiteralPath $slot)){throw 'A fresh test directory is required'}
if($SHA -notmatch '^[0-9a-f]{64}$' -or (Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash -ne $SHA){throw 'Build differs from release digest'}
New-Item -ItemType Directory -Path $slot |Out-Null
$exe=Join-Path $slot $inputName
Copy-Item -LiteralPath $Source -Destination $exe
if((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $SHA){throw 'Invalid copy'}
$p=Start-Process -FilePath $exe -ArgumentList '-prepare' -WorkingDirectory $slot -WindowStyle Hidden -PassThru -RedirectStandardOutput "$slot/prepare.out" -RedirectStandardError "$slot/prepare.err"
if(!$p.WaitForExit(420000)){throw "Preparation is still running in $slot"}
if($p.ExitCode){Get-Content "$slot/prepare.err" -Tail 6;throw "Preparation failed with code $($p.ExitCode)"}
$root=Join-Path $slot $version
$data=Join-Path $root 'data'
foreach($f in @('data/import-master.bin.e','game/WindowsPlayer.exe','game/GameAssembly.dll','game/GuestRuntime.dll','server/bunker-server.exe','pods/VERSION')){
 if(!(Test-Path -LiteralPath (Join-Path $root $f))){throw "Missing $f"}
}
if((Get-Content "$root/pods/VERSION" -First 1) -notmatch '@BUNKER_RE@'){throw 'Unexpected Bunker version'}
$profile=Get-Content -Raw "$R/reincomp/game/regions.json" |ConvertFrom-Json|ForEach-Object {$_.$Region}
$actual=(Get-FileHash "$data/import-master.bin.e").Hash

$expectedKit=if($jp){"$R/japanese/work-jp/site/windows-jp"}else{[IO.Path]::Combine((Split-Path -Parent $Source),'work','site','windows')}
python -B "$R/src/tableQA.py" $Region "$expectedKit" "$data"
if ($LASTEXITCODE) {throw 'Packaged master table mismatch'}
$metadata=(Get-Content -Raw "$expectedKit/game-plan.json"|ConvertFrom-Json).metadata
if((Get-FileHash "$root/game/WindowsPlayer_Data/Managed/Metadata/global-metadata.dat").Hash -ne $metadata.patchedSHA256){throw 'Unexpected player metadata'}
New-Item -ItemType Directory -Force -Path "$data/assets/assets/release","$data/server" |Out-Null
Copy-Item "$data/import-master.bin.e" -Destination "$data/assets/assets/release/20240404193219.bin.e"
$lib=(Resolve-Path -LiteralPath "$R/../resources/revisions").Path
if(!(Test-Path "$lib/0/list.bin")){throw 'Missing isolated test resources'}
$rev="$data/assets/assets/revisions"
if(!(Test-Path -LiteralPath $rev)){New-Item -ItemType Junction -Path $rev -Target $lib|Out-Null}
if((Get-Item -LiteralPath $rev).Target -ne $lib){throw 'Check resource mount'}
if(Test-Path "$data/server/game.db"){throw 'Expected an empty profile'}
Copy-Item -LiteralPath '@DRIVE@/deps/menu-checkpoint.db' -Destination "$data/server/game.db"
$port=if($jp){39290}else{38690}
[IO.File]::WriteAllText("$data/launcher.json",(@{updates=$false;autoInstall=$false;newDesign=$true;theme='dark';assetPort=$port}|ConvertTo-Json))
python -B "$PSScriptRoot/restore-win.py" $Region $slot
if($LASTEXITCODE){throw "Could not restore isolated checkpoint"}
# The game data a first start downloads and converts is kept on the release drive, so a test
# starts with it in place. Delete cache/test-data to test the first-start downloads again.
$kept="$R/../cache/test-data/$Region"
if(Test-Path "$kept/octo"){
 foreach($pair in @(@("$kept/octo","$data/storage/files/octo"),@("$kept/desktop-bundles-v2","$data/desktop-bundles-v2"))){
  robocopy $pair[0] $pair[1] /E /MT:16 /NFL /NDL /NJH /NJS /NP |Out-Null
  if($LASTEXITCODE -ge 8){throw "Could not copy the kept game data"}
 }
 $global:LASTEXITCODE=0
 "Started from the kept game data in $kept"
}
[IO.File]::WriteAllText("$slot/source.sha256",$SHA)
"Prepared $Region game in $slot"
Get-ChildItem $slot -File -Filter 'Nier*'|ForEach-Object{"$($_.Name) $($_.Length)"}
