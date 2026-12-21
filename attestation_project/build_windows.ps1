param(
    [string]$OpenSSLRoot = "C:/Program Files/OpenSSL-Win64"
)

$ErrorActionPreference = "Stop"

Write-Host "Configuring Student Attestation application..."
cmake -S . -B build-windows -A x64 -DOPENSSL_ROOT_DIR="$OpenSSLRoot" -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed" }

Write-Host "Building..."
cmake --build build-windows --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

Write-Host "Running automated tests..."
ctest --test-dir build-windows -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Tests failed" }

Write-Host "Build and tests completed. Executable: build-windows/Release/attestation_app.exe"
Write-Host "Run the demo with: .\build-windows\Release\attestation_app.exe --demo"
Write-Host "Run the interactive application with: .\build-windows\Release\attestation_app.exe"
