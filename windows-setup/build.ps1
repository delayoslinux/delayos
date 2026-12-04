# Builds DelayOS-Setup.exe (DelayOS 설치 도우미) from source. docs/ko/windows-setup.md
#
#   powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1                 tests + self-contained exe (no .NET needed on the PC)
#   powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1 -Variant small  framework-dependent exe (~1 MB, needs the .NET 8 Desktop Runtime)
#   -Out <dir>      output folder (default windows-setup\out). Keep it short: Windows refuses to start
#                   programs whose path is longer than 260 characters.
#   -Screenshots    also render every wizard page of the demo to <Out>\screenshots
#
# Needs the .NET 8 SDK (global.json). The script never installs anything; NuGet restores the .NET
# runtime packs from nuget.org on the first build.
#
# Code signing (optional, no keys in the repository). After the build, when one of these is set:
#   DELAYOS_SIGN_CERT_THUMBPRINT  certificate in the Windows certificate store (signtool /sha1)
#   DELAYOS_SIGN_PFX + DELAYOS_SIGN_PFX_PASSWORD  a .pfx file (CI secret written to a temp file)
#   DELAYOS_SIGN_COMMAND          any command; {file} is replaced by the exe path (cloud HSM, Azure Trusted Signing, ...)
#   DELAYOS_SIGN_TIMESTAMP_URL    RFC 3161 time stamp server (default http://timestamp.digicert.com)
param(
    [ValidateSet('selfcontained', 'small')][string]$Variant = 'selfcontained',
    [string]$Out = (Join-Path $PSScriptRoot 'out'),
    [switch]$SkipTests,
    [switch]$Screenshots
)
$ErrorActionPreference = 'Stop'
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
$env:DOTNET_NOLOGO = '1'
$env:DELAYOS_REPRO = '1'

if (-not (Get-Command dotnet -ErrorAction SilentlyContinue)) {
    throw '.NET 8 SDK가 없습니다. https://dotnet.microsoft.com/download/dotnet/8.0 에서 SDK를 설치한 뒤 다시 실행하세요.'
}
Push-Location $PSScriptRoot
try {
    $sdk = (& dotnet --version)
    Write-Host "dotnet SDK $sdk"
    New-Item -ItemType Directory -Force $Out | Out-Null
    # clean intermediate files first: a clean build is bit-for-bit reproducible (same SDK, same source)
    Remove-Item -Recurse -Force DelayOS.Setup\bin, DelayOS.Setup\obj -ErrorAction SilentlyContinue

    if (-not $SkipTests) {
        $t = Join-Path $Out 'tests'
        & dotnet build DelayOS.Setup.Tests -c Release -o $t --nologo -v quiet
        if ($LASTEXITCODE) { throw 'tests: build failed' }
        & dotnet (Join-Path $t 'DelayOS.Setup.Tests.dll')
        if ($LASTEXITCODE) { throw 'tests failed' }
    }

    $pub = @('publish', 'DelayOS.Setup', '-c', 'Release', '-o', $Out, '--nologo', '-p:ContinuousIntegrationBuild=true')
    if ($Variant -eq 'small') { $pub += @('-p:SelfContained=false', '-p:EnableCompressionInSingleFile=false') }
    & dotnet @pub
    if ($LASTEXITCODE) { throw 'publish failed' }
    $exe = Join-Path $Out 'DelayOS-Setup.exe'
    Get-ChildItem $Out -Filter *.pdb -ErrorAction SilentlyContinue | Remove-Item -Force

    # ---- optional signing
    $ts = if ($env:DELAYOS_SIGN_TIMESTAMP_URL) { $env:DELAYOS_SIGN_TIMESTAMP_URL } else { 'http://timestamp.digicert.com' }
    function Find-SignTool {
        $c = Get-Command signtool.exe -ErrorAction SilentlyContinue
        if ($c) { return $c.Source }
        $k = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1
        if ($k) { return $k.FullName }
        throw 'signtool.exe가 없습니다 (Windows SDK).'
    }
    if ($env:DELAYOS_SIGN_COMMAND) {
        $cmd = $env:DELAYOS_SIGN_COMMAND.Replace('{file}', "`"$exe`"")
        Write-Host "signing: $cmd"
        & cmd.exe /c $cmd
        if ($LASTEXITCODE) { throw 'signing command failed' }
    } elseif ($env:DELAYOS_SIGN_CERT_THUMBPRINT) {
        & (Find-SignTool) sign /sha1 $env:DELAYOS_SIGN_CERT_THUMBPRINT /fd sha256 /tr $ts /td sha256 /d 'DelayOS 설치 도우미' $exe
        if ($LASTEXITCODE) { throw 'signtool failed' }
    } elseif ($env:DELAYOS_SIGN_PFX) {
        & (Find-SignTool) sign /f $env:DELAYOS_SIGN_PFX /p $env:DELAYOS_SIGN_PFX_PASSWORD /fd sha256 /tr $ts /td sha256 /d 'DelayOS 설치 도우미' $exe
        if ($LASTEXITCODE) { throw 'signtool failed' }
    } else {
        Write-Host '서명하지 않았습니다 (DELAYOS_SIGN_* 없음). Windows SmartScreen이 경고합니다: docs/ko/windows-setup.md'
    }

    $h = (Get-FileHash -Algorithm SHA256 $exe).Hash.ToLowerInvariant()
    "$h  DelayOS-Setup.exe" | Set-Content -Encoding ascii (Join-Path $Out 'DelayOS-Setup.exe.sha256')
    Write-Host ("{0}  {1:N1} MB  sha256 {2}" -f $exe, ((Get-Item $exe).Length / 1MB), $h)

    if ($Screenshots) {
        $dir = Join-Path $Out 'screenshots'
        $env:__COMPAT_LAYER = 'RunAsInvoker'   # demo only: render without the UAC prompt; changes nothing
        $p = Start-Process -FilePath $exe -ArgumentList @('--screenshots', "`"$dir`"") -PassThru -Wait
        Remove-Item Env:__COMPAT_LAYER
        if ($p.ExitCode) { throw "screenshots failed ($($p.ExitCode))" }
        Write-Host "screenshots: $dir"
    }
} finally { Pop-Location }
