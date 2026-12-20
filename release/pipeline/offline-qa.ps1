param([ValidateSet("global","jp")][string]$Region,[ValidateSet("official","trial")][string]$Mode,[string]$Archive,[string]$ExeHash)
$ErrorActionPreference="Stop"
$R=(Resolve-Path "$PSScriptRoot/..").Path
$h="$R/log"
if($ExeHash -notmatch '^[0-9a-f]{64}$'){throw 'Tested one-file EXE SHA-256 is required'}
$zip=(Get-Item -LiteralPath $Archive)
$tools="$R/private-tests/tools-$Mode-$Region"
if(!(Test-Path $tools)){
  python -B "$PSScriptRoot/unzip-qa.py" $Region $Mode "$($zip.FullName)"
  if($LASTEXITCODE){throw "Offline archive integrity checks failed"}
}
$base=Join-Path $tools $zip.BaseName
$exe=Join-Path $base "reincomp-builder.exe"
$master= (Get-Item "@PREV@/inputs/$Region/*.bin.e").FullName
$chrome='@CHROME@'
if(!(Test-Path $chrome)){throw 'Missing Chrome'}
foreach($platform in @('windows','linux')){
 $label="offline-$Mode-$Region-$platform"
 $out="$R/private-tests/$label"
 if(Test-Path -LiteralPath "$h/$label-ok.json"){throw "The $label test was already recorded"}
 $flags=@("-apk", "@PREV@/inputs/$Region/game.apk","-master", $master, "-platform", $platform,"-browser",('"' + $chrome + '"'),"-out",$out)
 $proc=Start-Process -FilePath $exe -WorkingDirectory $base -ArgumentList $flags -WindowStyle Hidden -PassThru -RedirectStandardOutput "$h/$label.log" -RedirectStandardError "$h/$label.err"
 if(!$proc.WaitForExit(900000)){throw "Check builder session $($proc.Id) for $label"}
 if($proc.ExitCode){Get-Content "$h/$label.err" -Tail 3;throw "Offline $platform build failed"}
 [string[]]$parts=if($platform -eq 'windows'){@((Get-Item "$out/*.exe").FullName,(Get-Item "$out/*.pak").FullName)}else{(Get-Item "$out/*.tar").FullName}
 $stats= @"
import hashlib,sys,json,pathlib
paths=[pathlib.Path(f) for f in sys.argv[1:]]
assert len(paths) in (1,2) and len(set(paths))==len(paths)
h=hashlib.sha256()
for file in paths:
 with file.open('rb') as reader:
  while part:=reader.read(2**21): h.update(part)
print(json.dumps(dict(sha=h.hexdigest(),files=[i.name for i in paths],total=sum(p.stat().st_size for p in paths))))
"@ | python -B - @parts
 if($LASTEXITCODE){throw "Failed to digest $label"}
 if($platform -eq 'windows' -and ($stats|ConvertFrom-Json).sha -ne $ExeHash){throw "The $label EXE and PAK do not equal the tested single file build"}
 [IO.File]::WriteAllText("$h/$label-ok.json",$stats)
 "$label $stats"
}
