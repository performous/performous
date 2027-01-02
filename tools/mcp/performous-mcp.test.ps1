Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "performous-mcp.ps1") -ListenUrl "http://127.0.0.1:8090/mcp/" -PerformousUrl "http://127.0.0.1:1"

function Assert-Equal {
	param($Actual, $Expected, [string] $Message)
	if ($Actual -ne $Expected) {
		throw "$Message Expected '$Expected', got '$Actual'."
	}
}

$initialize = Invoke-JsonRpcRequest @{
	jsonrpc = "2.0"
	id = 1
	method = "initialize"
	params = @{}
}
Assert-Equal $initialize.result.protocolVersion "2025-06-18" "Protocol version"

$toolList = Invoke-JsonRpcRequest @{
	jsonrpc = "2.0"
	id = 2
	method = "tools/list"
	params = @{}
}
$names = @($toolList.result.tools | ForEach-Object name)
if (-not ($names -contains "performous_get_state")) {
	throw "State tool is missing."
}
if (-not ($names -contains "performous_start_song")) {
	throw "Song start tool is missing."
}
if (-not ($names -contains "performous_take_screenshot")) {
	throw "Screenshot tool is missing."
}

$notification = Invoke-JsonRpcRequest @{
	jsonrpc = "2.0"
	method = "notifications/initialized"
}
if ($null -ne $notification) {
	throw "Notifications must not return JSON-RPC responses."
}

$unknown = Invoke-JsonRpcRequest @{
	jsonrpc = "2.0"
	id = 3
	method = "unknown/method"
	params = @{}
}
Assert-Equal $unknown.error.code -32601 "Unknown method"

$actionAttributes = (Get-Command Invoke-RemoteCommand).Parameters["Action"].Attributes
if (-not ($actionAttributes | Where-Object { $_ -is [System.Management.Automation.AllowEmptyStringAttribute] })) {
	throw "Search commands must be able to use an empty action."
}

$png = [byte[]](137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 0)
$pngPath = Join-Path ([IO.Path]::GetTempPath()) ("performous-mcp-" + [guid]::NewGuid() + ".png")
try {
	[IO.File]::WriteAllBytes($pngPath, $png)
	$imageResult = New-McpScreenshotResult @{ sequence = 1; path = $pngPath }
	Assert-Equal $imageResult.content[0].type "text" "Screenshot metadata type"
	Assert-Equal $imageResult.content[1].type "image" "Screenshot image type"
	Assert-Equal $imageResult.content[1].mimeType "image/png" "Screenshot MIME type"
	Assert-Equal $imageResult.content[1].data ([Convert]::ToBase64String($png)) "Screenshot base64"
}
finally {
	Remove-Item -LiteralPath $pngPath -Force -ErrorAction SilentlyContinue
}

$smallBody = [Text.Encoding]::UTF8.GetBytes('{"jsonrpc":"2.0"}')
$smallStream = [IO.MemoryStream]::new($smallBody)
$smallResult = Read-BoundedRequestBody -Stream $smallStream -ContentLength -1 -Limit 64 -TimeoutMilliseconds 1000
if (-not $smallResult.ok -or $smallResult.body -ne '{"jsonrpc":"2.0"}') {
	throw "Bounded request reader rejected a valid body."
}

$oversizedBody = [byte[]]::new(65)
$oversizedStream = [IO.MemoryStream]::new($oversizedBody)
$oversizedResult = Read-BoundedRequestBody -Stream $oversizedStream -ContentLength -1 -Limit 64 -TimeoutMilliseconds 1000
Assert-Equal $oversizedResult.status 413 "Unknown-length oversized body"

$declaredOversizedStream = [IO.MemoryStream]::new([byte[]]::new(1))
$declaredOversizedResult = Read-BoundedRequestBody -Stream $declaredOversizedStream -ContentLength 65 -Limit 64 -TimeoutMilliseconds 1000
Assert-Equal $declaredOversizedResult.status 413 "Declared oversized body"

Write-Host "PowerShell MCP protocol tests passed."
