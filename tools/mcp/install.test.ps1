Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "install.ps1") `
	-WorkspaceRoot (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path

$temporaryRoot = Join-Path ([IO.Path]::GetTempPath()) ("performous-mcp-install-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $temporaryRoot | Out-Null
try {
	$vscodePath = Join-Path $temporaryRoot ".vscode"
	New-Item -ItemType Directory -Path $vscodePath | Out-Null
	@'
{
	"servers": {
		"existing": {
			"type": "http",
			"url": "http://127.0.0.1:9000/mcp/"
		}
	}
}
'@ | Set-Content -LiteralPath (Join-Path $vscodePath "mcp.json")

	$WorkspaceRoot = $temporaryRoot
	Install-PerformousMcp

	$mcp = Get-Content -LiteralPath (Join-Path $vscodePath "mcp.json") -Raw | ConvertFrom-Json
	if ($mcp.servers.performous.url -ne "http://127.0.0.1:8090/mcp/") {
		throw "Performous MCP URL was not installed."
	}
	if ($mcp.servers.existing.url -ne "http://127.0.0.1:9000/mcp/") {
		throw "Existing MCP server was overwritten."
	}

	$tasks = Get-Content -LiteralPath (Join-Path $vscodePath "tasks.json") -Raw | ConvertFrom-Json
	$task = @($tasks.tasks | Where-Object label -eq "Performous MCP server")
	if ($task.Count -ne 1) {
		throw "Expected exactly one Performous MCP task."
	}
	if ($task[0].command -ne "pwsh") {
		throw "MCP task uses the wrong PowerShell executable."
	}
	if ($task[0].args -notcontains "`${workspaceFolder}/tools/mcp/performous-mcp.ps1") {
		throw "MCP task does not use the workspace-relative server path."
	}

	$scriptWithSpaces = Join-Path $temporaryRoot "directory with spaces/performous-mcp.ps1"
	$startInfo = New-McpProcessStartInfo `
		-ScriptPath $scriptWithSpaces `
		-ListenAddress "http://127.0.0.1:8090/mcp/" `
		-RemoteAddress "http://127.0.0.1:8010"
	$expected = @(
		"-NoLogo",
		"-NoProfile",
		"-File",
		$scriptWithSpaces,
		"-ListenUrl",
		"http://127.0.0.1:8090/mcp/",
		"-PerformousUrl",
		"http://127.0.0.1:8010"
	)
	if ($startInfo.ArgumentList.Count -ne $expected.Count) {
		throw "ProcessStartInfo did not preserve every MCP argument."
	}
	for ($index = 0; $index -lt $expected.Count; ++$index) {
		if ($startInfo.ArgumentList[$index] -ne $expected[$index]) {
			throw "ProcessStartInfo changed argument $index."
		}
	}
}
finally {
	Remove-Item -LiteralPath $temporaryRoot -Recurse -Force
}

Write-Host "MCP installer tests passed."
