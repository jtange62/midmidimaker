# Downloads JUCE 8.0.9, ONNX Runtime 1.20.1 (Windows x64), and Spotify Basic Pitch nmp.onnx
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
Push-Location $root

try {
    New-Item -ItemType Directory -Force -Path "third_party", "assets" | Out-Null

    if (-not (Test-Path "third_party\JUCE\CMakeLists.txt")) {
        Write-Host "Cloning JUCE 8.0.9..." -ForegroundColor Cyan
        git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git third_party/JUCE
    } else {
        Write-Host "JUCE already present." -ForegroundColor Green
    }

    if (-not (Test-Path "third_party\onnxruntime\lib\onnxruntime.dll")) {
        Write-Host "Downloading ONNX Runtime 1.20.1 (Windows x64)..." -ForegroundColor Cyan
        $nupkg = Join-Path $root "third_party\onnxruntime.nupkg"
        curl.exe -L -f -o $nupkg https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime/1.20.1

        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [System.IO.Compression.ZipFile]::OpenRead($nupkg)
        $outDir = Join-Path $root "third_party\onnxruntime"
        New-Item -ItemType Directory -Force -Path "$outDir\include", "$outDir\lib" | Out-Null

        foreach ($e in $zip.Entries) {
            if ($e.FullName -like 'build/native/include/*' -and $e.Name) {
                [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, "$outDir\include\$($e.Name)", $true)
            } elseif ($e.FullName -like 'runtimes/win-x64/native/*' -and $e.Name) {
                [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, "$outDir\lib\$($e.Name)", $true)
            }
        }
        $zip.Dispose()
        Remove-Item $nupkg -Force
    } else {
        Write-Host "ONNX Runtime already present." -ForegroundColor Green
    }

    if (-not (Test-Path "assets\nmp.onnx")) {
        Write-Host "Downloading Spotify Basic Pitch nmp.onnx..." -ForegroundColor Cyan
        curl.exe -L -f -o assets/nmp.onnx https://raw.githubusercontent.com/spotify/basic-pitch/main/basic_pitch/saved_models/icassp_2022/nmp.onnx
    } else {
        Write-Host "Basic Pitch model (assets/nmp.onnx) already present." -ForegroundColor Green
    }

    Write-Host "All dependencies ready!" -ForegroundColor Green
}
finally {
    Pop-Location
}
