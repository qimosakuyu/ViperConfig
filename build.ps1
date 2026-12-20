[CmdletBinding()]
param([string]$Compiler = 'tcc')

$ErrorActionPreference = 'Stop'

function Assert-PeAmd64([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 0x44 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "Not a valid PE file: $Path"
    }
    $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
    $machine = [BitConverter]::ToUInt16($bytes, $peOff + 4)
    if ($machine -ne 0x8664) {
        throw "Expected AMD64 PE (0x8664), got 0x$($machine.ToString('X4')): $Path"
    }
}

if (Test-Path -LiteralPath $Compiler -PathType Leaf) {
    $cc = (Resolve-Path -LiteralPath $Compiler).Path
} else {
    $app = Get-Command -Name $Compiler -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $app) { throw "Compiler not found: $Compiler. Add x64 tcc.exe to PATH or pass -Compiler with x64 tcc.exe or MinGW gcc.exe." }
    $cc = $app.Source
}

$name = [IO.Path]::GetFileNameWithoutExtension($cc)
if ($name -eq 'tcc') {
    $warn = @('-Wall')
    $gui = @('-Wl,-subsystem=gui')
} elseif ($name -match '(^|-)gcc(-[0-9.]+)?$') {
    $warn = @('-Wall', '-Wextra', '-Werror')
    $gui = @('-mwindows', '-Os', '-s', '-Wl,--no-insert-timestamp')
} else {
    throw "Unsupported compiler: $name. Use x64 tcc or MinGW gcc."
}

Push-Location -LiteralPath $PSScriptRoot
$runId = [Guid]::NewGuid().ToString('N')
$testExe = Join-Path ([IO.Path]::GetTempPath()) "viper-check-$runId.exe"
$candidate = Join-Path $PSScriptRoot "ViperConfig-$runId.exe"
try {
    & $cc @warn check-settings.c settings.c -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Test build failed ($LASTEXITCODE)." }
    Assert-PeAmd64 $testExe
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "Settings tests failed ($LASTEXITCODE)." }

    & $cc @warn check-transport.c -luser32 -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Transport test build failed ($LASTEXITCODE)." }
    Assert-PeAmd64 $testExe
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "Transport tests failed ($LASTEXITCODE)." }

    & $cc @warn @gui main.c settings.c transport.c -luser32 -lgdi32 -o $candidate
    if ($LASTEXITCODE -ne 0) { throw "Application build failed ($LASTEXITCODE)." }
    Assert-PeAmd64 $candidate
    foreach ($language in '--en', '--zh') {
        $test = Start-Process -FilePath $candidate -ArgumentList '--selftest', $language -PassThru -WindowStyle Hidden
        if (-not $test.WaitForExit(30000)) {
            $test.Kill()
            throw "UI selftest timed out ($language)."
        }
        if ($test.ExitCode -ne 0) { throw "UI selftest failed ($language, exit $($test.ExitCode))." }
        Write-Output "PASS --selftest $language (offline)"
    }
    $exePath = Join-Path $PSScriptRoot 'ViperConfig.exe'
    Move-Item -LiteralPath $candidate -Destination $exePath -Force
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $h = [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($exePath))).Replace('-', '')
    } finally {
        $sha.Dispose()
    }
    Write-Output "BUILT AMD64 ViperConfig.exe SHA256=$h ($((Get-Item -LiteralPath $exePath).Length) B)"
} finally {
    foreach ($file in $testExe, $candidate) {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
    Pop-Location
}
