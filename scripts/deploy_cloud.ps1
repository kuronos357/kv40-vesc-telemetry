$ErrorActionPreference = "Continue"

$RootDir   = Split-Path -Parent $PSScriptRoot
$WorkerDir = Join-Path $RootDir "telemetry-worker"
$PwaDir    = Join-Path $RootDir "pit-pwa"
$PagesName = "kv40-pit-monitor"

Write-Host "=== KV-40 Cloudflare デプロイ ===" -ForegroundColor Cyan

Push-Location $WorkerDir
try {
    Write-Host "[1/4] Cloudflare 認証状態を確認中..." -ForegroundColor Yellow
    $whoamiOut = & npx.cmd wrangler whoami 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0 -or $whoamiOut -match "not authenticated") {
        Write-Host "未ログインです。ブラウザで wrangler login を完了してください..." -ForegroundColor Yellow
        & npx.cmd wrangler login
        if ($LASTEXITCODE -ne 0) {
            throw "wrangler login に失敗しました。"
        }
    } else {
        Write-Host "Cloudflare 認証済みです。" -ForegroundColor Green
    }

    Write-Host "[2/4] TypeScript 型チェックを実行中..." -ForegroundColor Yellow
    & npx.cmd tsc --noEmit
    if ($LASTEXITCODE -ne 0) {
        throw "TypeScript の型チェックに失敗しました。"
    }

    Write-Host "[3/4] Cloudflare Worker (Durable Object + SQLite) をデプロイ中..." -ForegroundColor Yellow
    & npx.cmd wrangler deploy 2>&1 | Tee-Object -Variable workerDeployLog | Out-Null
    $rc = $LASTEXITCODE
    $workerText = ($workerDeployLog | Out-String)
    Write-Host $workerText
    if ($rc -ne 0) {
        throw "Worker のデプロイに失敗しました。"
    }
    $workerUrl = ""
    if ($workerText -match "https://[^\s]+workers\.dev") {
        $workerUrl = $Matches[0].TrimEnd("/")
    }

    Write-Host "[4/4] Cloudflare Pages (Pit Monitor PWA) をデプロイ中..." -ForegroundColor Yellow
    & npx.cmd wrangler pages project create $PagesName --production-branch main 2>$null | Out-Null
    & npx.cmd wrangler pages deploy $PwaDir --project-name $PagesName --branch main --commit-dirty=true 2>&1 | Tee-Object -Variable pagesDeployLog | Out-Null
    $rc = $LASTEXITCODE
    $pagesText = ($pagesDeployLog | Out-String)
    Write-Host $pagesText
    if ($rc -ne 0) {
        throw "Pages のデプロイに失敗しました。"
    }
    $pagesUrl = "https://$PagesName.pages.dev"
    if ($pagesText -match "https://[^\s]+pages\.dev") {
        $pagesUrl = $Matches[0].TrimEnd("/")
    }

    Write-Host ""
    Write-Host "=== デプロイ完了 ===" -ForegroundColor Green
    if ($workerUrl) {
        Write-Host "Worker URL      : $workerUrl" -ForegroundColor Cyan
        Write-Host "HUD (⚙) 設定値 : $workerUrl/api/ingest" -ForegroundColor Cyan
        Write-Host "ピットPWA入力欄 : $workerUrl" -ForegroundColor Cyan
    } else {
        Write-Host "Worker URL は上記ログの *.workers.dev を確認してください (設定値: https://<worker>.workers.dev/api/ingest)" -ForegroundColor Cyan
    }
    Write-Host "ピットPWA URL   : $pagesUrl" -ForegroundColor Cyan
}
finally {
    Pop-Location
}
