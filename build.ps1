# Builds KaiCards.nro with the kaireader-devkit Docker image (KaiReader's: the
# KaiRadio image plus MuPDF, from mupdf/Dockerfile).
#   .\build.ps1           build the .nro
#   .\build.ps1 test      run the host tests (kaicards-host image, tests/Dockerfile.host)
#   .\build.ps1 preview   render the screens to tests\preview\build\shots\*.png
#   .\build.ps1 clean     remove build output
param([ValidateSet('nro', 'test', 'preview', 'clean')][string]$Target = 'nro')

$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$devkit = 'kaireader-devkit'
$host_image = 'kaicards-host'

foreach ($image in @($devkit, $host_image)) {
    docker image inspect $image *> $null
    if ($LASTEXITCODE -ne 0) {
        throw "Docker image '$image' not found. Build it with: docker build -t $devkit mupdf; docker build -t $host_image -f tests/Dockerfile.host tests (it starts from kaireader-host)"
    }
}

$mount = "${project}:/build/kaicards"
switch ($Target) {
    'nro'     { docker run --rm -v $mount -w /build/kaicards $devkit make -j8 }
    'test'    { docker run --rm --security-opt seccomp=unconfined -v $mount -w /build/kaicards/tests $host_image make coverage }
    'preview' { docker run --rm -v $mount -w /build/kaicards/tests/preview $host_image make }
    'clean'   { docker run --rm -v $mount -w /build/kaicards $devkit sh -c 'make clean && rm -rf tests/build tests/preview/build' }
}
if ($LASTEXITCODE -ne 0) { throw "Build failed (exit code $LASTEXITCODE)." }
