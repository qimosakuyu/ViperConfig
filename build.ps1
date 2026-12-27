[CmdletBinding()]
param([string]$Compiler = 'tcc')

$ErrorActionPreference = 'Stop'

function Assert-PeAmd64([string]$Path, [switch]$RequireHardening) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 0x44 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "Not a valid PE file: $Path"
    }
    $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($peOff -lt 0 -or ($peOff + 6) -gt $bytes.Length -or
        $bytes[$peOff] -ne 0x50 -or $bytes[$peOff + 1] -ne 0x45 -or
        $bytes[$peOff + 2] -ne 0x00 -or $bytes[$peOff + 3] -ne 0x00) {
        throw "Invalid PE header signature/offset: $Path"
    }
    $machine = [BitConverter]::ToUInt16($bytes, $peOff + 4)
    if ($machine -ne 0x8664) {
        throw "Expected AMD64 PE (0x8664), got 0x$($machine.ToString('X4')): $Path"
    }
    if ($RequireHardening) {
        $optOff = $peOff + 24
        if (($optOff + 72) -gt $bytes.Length) {
            throw "Truncated PE optional header: $Path"
        }
        $magic = [BitConverter]::ToUInt16($bytes, $optOff)
        $dllChars = [BitConverter]::ToUInt16($bytes, $optOff + 70)
        if ($magic -ne 0x020B -or (($dllChars -band 0x0160) -ne 0x0160)) {
            throw "Expected PE32+ ASLR/HighEntropy/DEP (0x0160), got magic=0x$($magic.ToString('X4')) dllChars=0x$($dllChars.ToString('X4')): $Path"
        }
    }
}

function Set-PeIcon([string]$ExePath, [string]$IcoPath) {
    if (-not ('PeIconUpdater' -as [type])) {
        Add-Type -TypeDefinition @"
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class PeIconUpdater {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr BeginUpdateResource(string pFileName, bool bDeleteExistingResources);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool UpdateResource(IntPtr hUpdate, IntPtr lpType, IntPtr lpName, ushort wLanguage, byte[] lpData, uint cbData);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool EndUpdateResource(IntPtr hUpdate, bool fDiscard);

    public static int Embed(string exePath, string icoPath) {
        byte[] ico = File.ReadAllBytes(icoPath);
        if (ico.Length < 6) throw new Exception("ICO too small");
        ushort reserved = BitConverter.ToUInt16(ico, 0);
        ushort icoType = BitConverter.ToUInt16(ico, 2);
        ushort count = BitConverter.ToUInt16(ico, 4);
        if (reserved != 0 || icoType != 1 || count < 1) throw new Exception("Invalid ICO header");

        IntPtr h = BeginUpdateResource(exePath, true);
        if (h == IntPtr.Zero) throw new Exception("BeginUpdateResource failed: " + Marshal.GetLastWin32Error());
        bool committed = false;
        try {
            using (var ms = new MemoryStream())
            using (var bw = new BinaryWriter(ms)) {
                bw.Write((ushort)0);
                bw.Write((ushort)1);
                bw.Write(count);
                for (int i = 0; i < count; i++) {
                    int off = 6 + i * 16;
                    byte w = ico[off], ht = ico[off + 1], cc = ico[off + 2];
                    ushort planes = BitConverter.ToUInt16(ico, off + 4);
                    ushort bpp = BitConverter.ToUInt16(ico, off + 6);
                    uint size = BitConverter.ToUInt32(ico, off + 8);
                    uint imgOff = BitConverter.ToUInt32(ico, off + 12);
                    byte[] img = new byte[size];
                    Buffer.BlockCopy(ico, (int)imgOff, img, 0, (int)size);
                    ushort id = (ushort)(i + 1);
                    if (!UpdateResource(h, (IntPtr)3, (IntPtr)id, 0, img, size))
                        throw new Exception("UpdateResource RT_ICON failed: " + Marshal.GetLastWin32Error());
                    bw.Write(w); bw.Write(ht); bw.Write(cc); bw.Write((byte)0);
                    bw.Write((ushort)(planes == 0 ? 1 : planes));
                    bw.Write((ushort)(bpp == 0 ? 32 : bpp));
                    bw.Write(size);
                    bw.Write(id);
                }
                byte[] grp = ms.ToArray();
                if (!UpdateResource(h, (IntPtr)14, (IntPtr)1, 0, grp, (uint)grp.Length))
                    throw new Exception("UpdateResource RT_GROUP_ICON failed: " + Marshal.GetLastWin32Error());
            }
            if (!EndUpdateResource(h, false))
                throw new Exception("EndUpdateResource failed: " + Marshal.GetLastWin32Error());
            committed = true;
            return count;
        } finally {
            if (!committed) EndUpdateResource(h, true);
        }
    }
}
"@
    }
    return [PeIconUpdater]::Embed($ExePath, $IcoPath)
}

if (Test-Path -LiteralPath $Compiler -PathType Leaf) {
    $cc = (Resolve-Path -LiteralPath $Compiler).Path
} else {
    $app = Get-Command -Name $Compiler -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $app -and $Compiler -eq 'tcc') { $app = Get-Command -Name 'zig' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $app) { throw "Compiler not found: $Compiler. Add x64 tcc.exe/gcc.exe/zig.exe to PATH or pass -Compiler." }
    $cc = $app.Source
}

$name = [IO.Path]::GetFileNameWithoutExtension($cc)
$prefix = @()
if ($name -eq 'tcc') {
    $warn = @('-Wall')
    $gui = @('-Wl,-subsystem=gui')
} elseif ($name -eq 'zig') {
    $prefix = @('cc', '-target', 'x86_64-windows-gnu')
    $warn = @('-Wall', '-Wextra', '-Werror')
    $gui = @('-Os', '-s', '-static', '-Wl,--subsystem,windows', '-Wl,--dynamicbase', '-Wl,--high-entropy-va', '-Wl,--nxcompat')
} elseif ($name -match '(^|-)gcc(-[0-9.]+)?$') {
    $warn = @('-Wall', '-Wextra', '-Werror')
    $gui = @('-mwindows', '-Os', '-s', '-Wl,--no-insert-timestamp', '-Wl,--dynamicbase,--nxcompat,--high-entropy-va')
} else {
    throw "Unsupported compiler: $name. Use x64 tcc, MinGW gcc, or zig."
}

Push-Location -LiteralPath $PSScriptRoot
$runId = [Guid]::NewGuid().ToString('N')
$testExe = Join-Path ([IO.Path]::GetTempPath()) "viper-check-$runId.exe"
$candidate = Join-Path $PSScriptRoot "ViperConfig-$runId.exe"
try {
    & $cc @prefix @warn check-settings.c settings.c -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Test build failed ($LASTEXITCODE)." }
    Assert-PeAmd64 $testExe
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "Settings tests failed ($LASTEXITCODE)." }

    & $cc @prefix @warn check-transport.c -luser32 -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Transport test build failed ($LASTEXITCODE)." }
    Assert-PeAmd64 $testExe
    & $testExe
    if ($LASTEXITCODE -ne 0) { throw "Transport tests failed ($LASTEXITCODE)." }

    & $cc @prefix @warn @gui main.c settings.c transport.c -luser32 -lgdi32 -o $candidate
    if ($LASTEXITCODE -ne 0) { throw "Application build failed ($LASTEXITCODE)." }
    if ($name -ne 'tcc') { Assert-PeAmd64 $candidate -RequireHardening } else { Assert-PeAmd64 $candidate }
    $icoPath = Join-Path $PSScriptRoot 'assets\razerconfig.ico'
    if (Test-Path -LiteralPath $icoPath -PathType Leaf) { $fr = Set-PeIcon $candidate $icoPath; Write-Output "EMBEDDED ICON assets\razerconfig.ico ($fr frames)" }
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
    $running = Get-Process -Name 'ViperConfig' -ErrorAction SilentlyContinue
    if ($running) {
        throw "ViperConfig.exe is currently running (PID $($running.Id -join ', ')). Close it before replacing the executable."
    }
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
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file -Force -ErrorAction SilentlyContinue }
    }
    Pop-Location
}
