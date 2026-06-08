#Requires -Version 5.1
<#
.SYNOPSIS
    Build llama.cpp and fetch Qwen3.5-2B GGUF for local inference.

.DESCRIPTION
    Base model (upstream): https://www.modelscope.cn/models/Qwen/Qwen3.5-2B
    Default: download pre-quantized GGUF from ModelScope (diodel/Qwen3.5-2B-Q4_K_M-GGUF).
    Optional -ConvertFromSource: download Qwen/Qwen3.5-2B safetensors, convert and quantize locally.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\scripts\setup.ps1

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\scripts\setup.ps1 -ConvertFromSource
#>

[CmdletBinding()]
param(
    [switch]$ConvertFromSource
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$ThirdParty = Join-Path $Root "third_party"
$LlamaDir = Join-Path $ThirdParty "llama.cpp"
$ModelsDir = Join-Path $Root "models"
$BuildDir = Join-Path $ThirdParty "build"
$HfModelDir = Join-Path $ModelsDir "Qwen3.5-2B"
$ModelScopeBaseUrl = "https://www.modelscope.cn/models/Qwen/Qwen3.5-2B"
$ModelScopeBaseId = "Qwen/Qwen3.5-2B"
$GgufRepoId = "diodel/Qwen3.5-2B-Q4_K_M-GGUF"
$GgufRepoUrl = "https://www.modelscope.cn/models/diodel/Qwen3.5-2B-Q4_K_M-GGUF"
$ModelFile = Join-Path $ModelsDir "Qwen3.5-2B.Q4_K_M.gguf"
$F16File = Join-Path $ModelsDir "Qwen3.5-2B-F16.gguf"
$GgufCacheDir = Join-Path $ModelsDir "ms_gguf"

function Resolve-Executable {
    param(
        [string]$Name,
        [string[]]$SearchPaths
    )
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    foreach ($path in $SearchPaths) {
        if ($path -and (Test-Path $path)) { return $path }
    }

    throw "Command not found: $Name. Install it or use Visual Studio with C++ desktop development."
}

function Find-FirstFile {
    param(
        [string]$RootPath,
        [string]$FileName,
        [string[]]$PreferRelativePaths = @()
    )
    foreach ($rel in $PreferRelativePaths) {
        $candidate = Join-Path $RootPath $rel
        if (Test-Path $candidate) { return $candidate }
    }
    return Get-ChildItem -Path $RootPath -Recurse -Filter $FileName -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
}

function Invoke-Python {
    param([string[]]$Args)
    & python @Args
    if ($LASTEXITCODE -ne 0) {
        throw "python failed (exit $LASTEXITCODE): python $($Args -join ' ')"
    }
}

function Find-CmakeExe {
    $cmd = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $standalone = Join-Path ${env:ProgramFiles} "CMake\bin\cmake.exe"
    if (Test-Path $standalone) { return $standalone }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath 2>$null
        if ($vs) {
            $bundled = Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
            if (Test-Path $bundled) { return $bundled }
        }
    }

    throw "cmake not found. Install CMake or Visual Studio with C++ CMake tools."
}

$GitExe = Resolve-Executable "git" @()
$CmakeExe = Find-CmakeExe

Write-Host "==> Checking dependencies..." -ForegroundColor Cyan
Write-Host "    cmake: $CmakeExe" -ForegroundColor DarkGray
Write-Host "    git  : $GitExe" -ForegroundColor DarkGray

if (-not (Test-Path $ModelsDir)) { New-Item -ItemType Directory -Path $ModelsDir | Out-Null }
if (-not (Test-Path $ThirdParty)) { New-Item -ItemType Directory -Path $ThirdParty | Out-Null }

Write-Host "==> Fetching llama.cpp..." -ForegroundColor Cyan
if (-not (Test-Path $LlamaDir)) {
    & $GitExe clone --depth 1 https://github.com/ggml-org/llama.cpp.git $LlamaDir
}
else {
    Push-Location $LlamaDir
    & $GitExe pull --ff-only
    Pop-Location
}

Write-Host "==> Configuring llama.cpp (Release x64)..." -ForegroundColor Cyan
$cmakeArgs = @(
    "-S", $LlamaDir,
    "-B", $BuildDir,
    "-A", "x64",
    "-DCMAKE_BUILD_TYPE=Release",
    "-DBUILD_SHARED_LIBS=ON",
    "-DLLAMA_BUILD_COMMON=ON",
    "-DLLAMA_BUILD_TOOLS=ON",
    "-DLLAMA_BUILD_TESTS=OFF",
    "-DLLAMA_BUILD_EXAMPLES=OFF",
    "-DLLAMA_BUILD_SERVER=OFF",
    "-DLLAMA_BUILD_APP=OFF"
)
& $CmakeExe @cmakeArgs

$buildTargets = @("llama")
if ($ConvertFromSource) { $buildTargets += "llama-quantize" }

Write-Host "==> Building llama.cpp targets: $($buildTargets -join ', ')..." -ForegroundColor Cyan
& $CmakeExe --build $BuildDir --config Release --parallel --target $buildTargets

$LibSrc = Find-FirstFile $BuildDir "llama.lib" @("src\Release\llama.lib")
$DllSrc = Find-FirstFile $BuildDir "llama.dll" @("bin\Release\llama.dll")
if (-not $LibSrc) { throw "llama.lib not found under $BuildDir" }
if (-not $DllSrc) { throw "llama.dll not found under $BuildDir" }

$LibDestDir = Join-Path $ThirdParty "lib\x64\Release"
$BinDestDir = Join-Path $ThirdParty "bin\x64\Release"
New-Item -ItemType Directory -Force -Path $LibDestDir | Out-Null
New-Item -ItemType Directory -Force -Path $BinDestDir | Out-Null

Copy-Item $LibSrc (Join-Path $LibDestDir "llama.lib") -Force
Copy-Item $DllSrc (Join-Path $BinDestDir "llama.dll") -Force

Get-ChildItem -Path $BuildDir -Recurse -Filter "ggml*.dll" -ErrorAction SilentlyContinue |
    ForEach-Object { Copy-Item $_.FullName $BinDestDir -Force }

if (-not (Test-Path $ModelFile)) {
    if ($ConvertFromSource) {
        Write-Host "==> Downloading Qwen/Qwen3.5-2B from ModelScope..." -ForegroundColor Cyan
        Write-Host "    $ModelScopeBaseUrl" -ForegroundColor DarkGray
        Invoke-Python @("-m", "pip", "install", "-U", "modelscope")

        $py = @"
from modelscope import snapshot_download
snapshot_download('$ModelScopeBaseId', local_dir=r'$HfModelDir')
"@
        Invoke-Python @("-c", $py)

        if (-not (Test-Path $HfModelDir)) {
            throw "ModelScope download failed: $HfModelDir"
        }

        $ConvertScript = @(
            (Join-Path $LlamaDir "convert_hf_to_gguf.py")
            (Join-Path $LlamaDir "tools\quantize\convert_hf_to_gguf.py")
        ) | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $ConvertScript) { throw "convert_hf_to_gguf.py not found in llama.cpp" }

        $Requirements = Join-Path $LlamaDir "requirements.txt"
        if (Test-Path $Requirements) {
            Invoke-Python @("-m", "pip", "install", "-r", $Requirements)
        }
        else {
            Invoke-Python @("-m", "pip", "install", "-U", "transformers>=4.51.0", "safetensors", "sentencepiece", "protobuf")
        }

        Write-Host "==> Converting safetensors to GGUF (F16)..." -ForegroundColor Cyan
        Invoke-Python @($ConvertScript, $HfModelDir, "--outfile", $F16File, "--outtype", "f16")
        if (-not (Test-Path $F16File)) { throw "GGUF conversion failed: $F16File" }

        $QuantizeExe = Find-FirstFile $BuildDir "llama-quantize.exe" @("bin\Release\llama-quantize.exe")
        if (-not $QuantizeExe) { throw "llama-quantize.exe not found; rebuild with -ConvertFromSource" }

        Write-Host "==> Quantizing to Q4_K_M..." -ForegroundColor Cyan
        & $QuantizeExe $F16File $ModelFile Q4_K_M
        if (-not (Test-Path $ModelFile)) { throw "Quantization failed: $ModelFile" }
        Remove-Item $F16File -Force -ErrorAction SilentlyContinue
    }
    else {
        Write-Host "==> Preparing Q4_K_M GGUF (ModelScope)..." -ForegroundColor Cyan
        Write-Host "    Upstream: $ModelScopeBaseUrl" -ForegroundColor DarkGray
        Write-Host "    GGUF repo: $GgufRepoUrl" -ForegroundColor DarkGray

        $cachedGguf = Get-ChildItem -Path $GgufCacheDir -Recurse -Filter "*.gguf" -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($cachedGguf) {
            Write-Host "    Using cached GGUF: $($cachedGguf.FullName)" -ForegroundColor DarkGray
            Copy-Item $cachedGguf.FullName $ModelFile -Force
        }
        else {
            Invoke-Python @("-m", "pip", "install", "-U", "modelscope")
            $env:PYTHONUNBUFFERED = "1"
            $py = @"
from modelscope import snapshot_download
import glob, os, shutil
cache = r'$GgufCacheDir'
snapshot_download('$GgufRepoId', local_dir=cache)
matches = glob.glob(os.path.join(cache, '**', '*.gguf'), recursive=True)
if not matches:
    raise SystemExit('No .gguf file in download')
src = matches[0]
dest = r'$ModelFile'
os.makedirs(os.path.dirname(dest), exist_ok=True)
if os.path.abspath(src) != os.path.abspath(dest):
    shutil.copy2(src, dest)
print(dest)
"@
            Invoke-Python @("-u", "-c", $py)
        }
        if (-not (Test-Path $ModelFile)) { throw "GGUF download failed: $ModelFile" }
    }

    Write-Host "Model ready: $ModelFile" -ForegroundColor Green
}
else {
    Write-Host "GGUF model already exists, skipping download: $ModelFile" -ForegroundColor Green
}

Write-Host ""
Write-Host "Done." -ForegroundColor Green
Write-Host "  Upstream model : $ModelScopeBaseUrl"
Write-Host "  llama.lib      : $(Join-Path $LibDestDir 'llama.lib')"
Write-Host "  llama.dll      : $(Join-Path $BinDestDir 'llama.dll')"
Write-Host "  GGUF model     : $ModelFile"
Write-Host ""
Write-Host "Next: open $Root\llm_qwen.sln, select Release | x64, build and run." -ForegroundColor Cyan


