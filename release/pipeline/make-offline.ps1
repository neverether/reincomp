param([ValidateSet("global","jp")][string]$Region)
$ErrorActionPreference='Stop'
$R=(Resolve-Path "$PSScriptRoot/..").Path
$D="$R/reincomp";$B="@BUNKER_REPO@";$root="$R/releases/@VERSION@";$h="$R/log"
$site='@DRIVE@/@RUN@/preview-full/bunker'
$go='@GO@'
Set-Location $D
$env:GOWORK='off'
$env:GOTOOLCHAIN='local'
$env:GOMAXPROCS='3'
$env:PYTHONDONTWRITEBYTECODE='1'
$opts=@("--regions",$Region,"--go",$go,"--cache","$R/cache","--out","$R/offline","--site",$site,"--notices",(Get-Item "$root/work/bunker-notices-*.zip").FullName,"--bunker",$B)
if($Region -eq "jp"){
  $opts+=@("--jp-lock","$R/candidate/jp.lock.json","--jp-kit",(Get-Item "$R/candidate/bunker-windows-jp-browser-*.zip").FullName,"--jp-linux-runtime",(Get-Item "$R/japanese/linux/reincomp-linux-jp-x86_64-@VERSION@.tar.gz").FullName)
  $suf="-jp"
}else{
  $opts+=@("--kit",(Get-Item "$root/publish/bunker-windows-browser-*.zip").FullName,"--linux-runtime",(Get-Item "$root/linux/reincomp-linux-x86_64-@VERSION@.tar.gz").FullName)
  $suf=""
}
if (!(Test-Path -LiteralPath "$site/desktop-inputs.js")) {throw 'Build the local Bunker site first'}
if(Test-Path "$R/offline/reincomp-builder$suf-@VERSION@.zip"){throw "Existing $Region builder"}
python -Bu build/offline_builder/package.py @opts *> "$h/pkg-$Region.log"
Get-Content "$h/pkg-$Region.log" -Tail 5
if($LASTEXITCODE){throw "Builder packaging failed"}
