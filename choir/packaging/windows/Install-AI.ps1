# Sardine Choir: installs the AI part for the current Windows user. No administrator rights needed.
# Everything goes to %LOCALAPPDATA%\SardineChoir. Delete that folder to remove it (the recordings and takes are in it too). Running this again repairs or updates it.
param([switch]$NoCheck)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$base = Join-Path $env:LOCALAPPDATA 'SardineChoir'
$hf = 'https://huggingface.co'
$seedCommit = '51383efd921027683c89e5348211d93ff12ac2a8'
# newer curl also retries when the server hangs up
$curlArgs = @('-fSL', '--retry', '5')
if ((& curl.exe --help all) -match '--retry-all-errors') { $curlArgs += '--retry-all-errors' }
$ai = @("$PSScriptRoot\ai", "$PSScriptRoot\..\..\ai") | Where-Object { Test-Path "$_\sardine_ai.py" } | Select-Object -First 1      # the zip, or the source tree
if (-not $ai) { Write-Host '[錯誤] 找不到 ai 資料夾。請先把 zip 完整解壓縮。' -ForegroundColor Red; exit 1 }

function Stop-Install($text) { Write-Host "[錯誤] $text" -ForegroundColor Red; exit 1 }
function Invoke-Tool($what, $exe, $arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { Stop-Install "$what 失敗（代碼 $LASTEXITCODE）。請確認網路後再執行一次，已下載的部分會保留。" }
}
function Get-Model($url, $target, $sha) {
    $path = Join-Path $base "models\$target"
    if ((Test-Path $path) -and (Get-FileHash $path -Algorithm SHA256).Hash -eq $sha) { Write-Host "  已有 $target"; return }
    New-Item -ItemType Directory -Force -Path (Split-Path $path) | Out-Null
    Write-Host "  下載 $target"
    Invoke-Tool "下載 $target" 'curl.exe' ($curlArgs + @('--no-progress-meter', '-C', '-', '-o', "$path.part", $url))
    if ((Get-FileHash "$path.part" -Algorithm SHA256).Hash -ne $sha) { Remove-Item "$path.part"; Stop-Install "$target 的內容不對，已刪掉。請再執行一次。" }
    Move-Item -Force "$path.part" $path
}

New-Item -ItemType Directory -Force -Path $base | Out-Null
$drive = Get-PSDrive -Name $base.Substring(0, 1)
if (-not (Test-Path "$base\env\Scripts\python.exe") -and $drive.Free -lt 14GB) { Stop-Install "$($drive.Name): 至少要有 14 GB 空間。" }

Write-Host '1/5 準備 Python'
$py = "$base\env\Scripts\python.exe"
if (-not (Test-Path $py)) {
    $found = $null
    $candidates = @("$env:LOCALAPPDATA\Python\bin\python.exe", "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe", "$env:LOCALAPPDATA\Programs\Python\Python311\python.exe",
                    "$env:ProgramFiles\Python312\python.exe", "$env:ProgramFiles\Python311\python.exe") + @(Get-Command python -All -ErrorAction SilentlyContinue | ForEach-Object Source)
    foreach ($c in $candidates) {
        if (-not $c -or $c -like '*WindowsApps*' -or -not (Test-Path $c)) { continue }
        $v = & $c -c "import sys, struct; print('%d.%d.%d' % (sys.version_info[0], sys.version_info[1], struct.calcsize('P')))"
        if ($v -in '3.10.8', '3.11.8', '3.12.8') { $found = $c; break }
    }
    if (-not $found) { Stop-Install '找不到 64 位元的 Python 3.10 到 3.12。請先從 https://www.python.org/downloads/release/python-31210/ 安裝，再執行一次。' }
    Invoke-Tool '建立 Python 環境' $found @('-m', 'venv', "$base\env")
}

Write-Host '2/5 安裝 PyTorch 和其他套件（約 3.5 GB，需要一段時間）'
$gpu = @(Get-CimInstance Win32_VideoController | Where-Object Name -like '*NVIDIA*').Count -gt 0
$index = if ($gpu) { 'https://download.pytorch.org/whl/cu128' } else { 'https://download.pytorch.org/whl/cpu' }
if (-not $gpu) { Write-Host '  找不到 NVIDIA 顯示卡，會改用處理器，生成會慢很多。' -ForegroundColor Yellow }
Invoke-Tool '安裝 PyTorch' $py @('-m', 'pip', 'install', '--disable-pip-version-check', '-q', 'torch==2.8.0', 'torchaudio==2.8.0', '--index-url', $index)
Invoke-Tool '安裝套件' $py @('-m', 'pip', 'install', '--disable-pip-version-check', '-q', '-r', "$ai\requirements.txt")

Write-Host '3/5 下載換聲程式 Seed-VC'
if (-not (Test-Path "$base\seed-vc\$seedCommit.txt")) {
    $zip = "$base\seed-vc.zip"
    Invoke-Tool '下載 Seed-VC' 'curl.exe' ($curlArgs + @('--no-progress-meter', '-o', $zip, "https://github.com/Plachtaa/seed-vc/archive/$seedCommit.zip"))
    if (Test-Path "$base\seed-vc") { Remove-Item -Recurse -Force "$base\seed-vc" }
    Expand-Archive -Force $zip "$base\unzip"
    Move-Item "$base\unzip\seed-vc-$seedCommit" "$base\seed-vc"
    Remove-Item -Recurse -Force "$base\unzip"; Remove-Item $zip
    Set-Content "$base\seed-vc\$seedCommit.txt" 'ok'
}

Write-Host '4/5 下載 AI 模型（約 2.5 GB）'
Get-Model "$hf/Plachta/Seed-VC/resolve/257283f9f41585055e8f858fba4fd044e5caed6e/DiT_seed_v2_uvit_whisper_base_f0_44k_bigvgan_pruned_ft_ema_v2.pth" 'dit44.pth' '42aef93ffe65857c840d270252fa040f7ba04514945ec460f3ac1ac2a96de684'
Get-Model "$hf/Plachta/Seed-VC/resolve/257283f9f41585055e8f858fba4fd044e5caed6e/config_dit_mel_seed_uvit_whisper_base_f0_44k.yml" 'dit44.yml' 'ff86f343b08c2def405f075022eeb10dafba23c4eda36d151010f4ca6d7a1a0a'
Get-Model "$hf/lj1995/VoiceConversionWebUI/resolve/e6d0c1a17da07c33557852f9dfa2bd44cc75737d/rmvpe.pt" 'rmvpe.pt' '6d62215f4306e3ca278246188607209f09af3dc77ed4232efdd069798c4ec193'
Get-Model "$hf/funasr/campplus/resolve/4fabf087b172c8d3c2e461a824025321bfab0240/campplus_cn_common.bin" 'campplus.bin' '3388cf5fd3493c9ac9c69851d8e7a8badcfb4f3dc631020c4961371646d5ada8'
$v = "$hf/nvidia/bigvgan_v2_44khz_128band_512x/resolve/95a9d1dcb12906c03edd938d77b9333d6ded7dfb"
Get-Model "$v/config.json" 'bigvgan\config.json' '65b7f487bfaf15256056a75f6667ef5f640214c981922a111927873705ea4ddb'
Get-Model "$v/bigvgan_generator.pt" 'bigvgan\bigvgan_generator.pt' 'd9fe7ec6bd0b44ed9d66973d5012d8181c1570b01e5c72df51973e241dccd357'
$w = "$hf/openai/whisper-small/resolve/973afd24965f72e36ca33b3055d56a652f456b4d"
Get-Model "$w/config.json" 'whisper\config.json' 'e6a2b489da1b5aed65a8eb8d1e7466fa867ad5643a8bc138ba708bd56b2875c4'
Get-Model "$w/preprocessor_config.json" 'whisper\preprocessor_config.json' '9b5cd03a36fbb8a627c64d98a5b5b126ead95a77720723944487311f0110b666'
Get-Model "$w/model.safetensors" 'whisper\model.safetensors' '1d7734884874f1a1513ed9aa760a4f8e97aaa02fd6d93a3a85d27b2ae9ca596b'

Write-Host '5/5 安裝生成程式'
New-Item -ItemType Directory -Force -Path "$base\app" | Out-Null
Copy-Item -Recurse -Force "$ai\*" "$base\app"
if (-not $NoCheck) {
    Write-Host '測試一次（2 個人唱 6 秒）...'
    Invoke-Tool '測試' $py @("$base\app\sardine_ai.py", '--check')
}
Write-Host '完成。回到錄音軟體就可以用了。' -ForegroundColor Green
