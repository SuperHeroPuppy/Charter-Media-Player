$ErrorActionPreference = 'Stop'
$project = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$builds = Join-Path $project '..\Builds\Linux'
$builds = [System.IO.Path]::GetFullPath($builds)
New-Item -ItemType Directory -Force -Path $builds | Out-Null

$builderImage = docker image ls --format '{{.Repository}}:{{.Tag}}' charter-linux-builder:24.04
if ($LASTEXITCODE -ne 0) { throw 'Start Docker Desktop before building Ubuntu.' }
if ($builderImage -notcontains 'charter-linux-builder:24.04') {
    $ErrorActionPreference = 'Continue'
    docker build -t charter-linux-builder:24.04 -f (Join-Path $PSScriptRoot 'Dockerfile.ubuntu-build') $project 2>&1 | ForEach-Object { Write-Host $_.ToString() }
    $buildCode = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($buildCode -ne 0) { throw 'Docker builder image failed.' }
}

$ErrorActionPreference = 'Continue'
docker run --rm `
    --mount "type=bind,source=$project,target=/source" `
    --mount "type=bind,source=$builds,target=/out" `
    charter-linux-builder:24.04 sh /source/tools/package-ubuntu.sh 2>&1 | ForEach-Object { Write-Host $_.ToString() }
$buildCode = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($buildCode -ne 0) { throw 'Ubuntu build failed.' }
Write-Host "Ubuntu packages are in $builds"
