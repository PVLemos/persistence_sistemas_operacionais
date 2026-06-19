$ErrorActionPreference = "Stop"

$cc = Get-Command gcc -ErrorAction SilentlyContinue
if (-not $cc) {
    throw "gcc nao encontrado no PATH. Instale MinGW/MSYS2 ou use o comando de compilacao equivalente do seu compilador C."
}

& gcc -std=c11 -Wall -Wextra -pedantic -o vsfs.exe src/vsfs.c
& gcc -std=c11 -Wall -Wextra -pedantic -o raid1.exe src/raid1.c

Write-Host "Build concluido: vsfs.exe e raid1.exe"

