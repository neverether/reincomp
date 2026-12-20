param([ValidateSet('global','jp')][string]$Region,[string]$Run='candidate')
$ErrorActionPreference='Stop'
$env:PYTHONUTF8="1"
$R=(Resolve-Path "$PSScriptRoot/..").Path
if ($Region -eq 'jp'){
 $source="$R/japanese/Nier Reincarnation JP.exe"
 if((Get-Content "$R/log/jp-native.log" -Tail 1) -ne 'DONE'){ throw "JP build incomplete" }
 $sha=(Get-Content "$R/log/jp-native.sha256" -First 1).Split(' ')[0]
 $layout='.bunker-player-jp'
} else {
 $source="$R/releases/@VERSION@/Nier Reincarnation.exe"
 $sha=(Get-Content "$R/releases/@VERSION@/report.json" -Raw|ConvertFrom-Json).exe.sha256
 $layout='.bunker-player'
}
& "$R/src/prepare-windows.ps1" -Region $Region -Source $source -SHA $sha -RunName $Run
$slot="$R/private-tests/$Region/$Run"
$db="$slot/$layout/data/server/game.db"
if(!(Test-Path $db)){throw "QA checkpoint not ready"}
# Pair the session with a pre-existing QA profile and check the active announcement list.
if($Region -in 'global','jp'){
 python -B -X utf8 "$R/src/first-win.py" $Region $Run Bootstrap
 if($LASTEXITCODE){throw 'First Windows login failed'}
 $number=python -B -c "import sqlite3,sys;print(sqlite3.connect(sys.argv[1]).execute('select count(*) from users').fetchone()[0])" "$db"
 if($number -eq '2'){
   python -B "$R/src/pair-win.py" $Region $Run
   if($LASTEXITCODE){throw "Could not pair local test user"}
 }elseif($number -ne '1'){throw "Unexpected number of QA players"}
 python -B "$R/src/seen-news.py" $Region $Run
 if($LASTEXITCODE){throw "Could not set up returning player"}
}
# Test a menu on the copied QA save before checking the Portal Cage.
python -B -X utf8 "$R/src/play-windows.py" $Region $Run Quest
if($LASTEXITCODE){throw 'Quest screen test failed'}
python -B -X utf8 "$R/src/test-profile.py" $db
if($LASTEXITCODE){throw 'Portal test profile failed'}
python -B -X utf8 "$R/src/play-windows.py" $Region $Run Portal
if($LASTEXITCODE){throw 'Portal gameplay test failed'}
if((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $sha){throw 'Source EXE changed'}
"Gameplay checked $Region $sha"