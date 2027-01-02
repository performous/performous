#!/usr/bin/env pwsh

[CmdletBinding(SupportsShouldProcess)]
param(
	[string] $WorkspaceRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path,
	[uri] $McpUrl = "http://127.0.0.1:8090/mcp/",
	[uri] $PerformousUrl = "http://127.0.0.1:8010",
	[string] $ServerName = "performous",
	[switch] $StartServer
)

$ErrorActionPreference = "Stop"

function Read-JsonObject {
	param([Parameter(Mandatory)][string] $Path)
	if (-not (Test-Path -LiteralPath $Path)) {
		return [ordered]@{}
	}
	$content = Get-Content -LiteralPath $Path -Raw
	$withoutComments = $content -replace '(?m)^\s*//.*$', ''
	try {
		return $withoutComments | ConvertFrom-Json -AsHashtable
	}
	catch {
		throw "Cannot update '$Path': it is not valid JSON/JSONC. $($_.Exception.Message)"
	}
}

function Write-JsonObject {
	param(
		[Parameter(Mandatory)][string] $Path,
		[Parameter(Mandatory)][System.Collections.IDictionary] $Value
	)
	$directory = Split-Path -Parent $Path
	New-Item -ItemType Directory -Force -Path $directory | Out-Null
	$Value | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $Path -Encoding utf8
}

function Set-ServerConfiguration {
	param([Parameter(Mandatory)][System.Collections.IDictionary] $Configuration)
	if (-not $Configuration.Contains("servers")) {
		$Configuration["servers"] = [ordered]@{}
	}
	$Configuration["servers"][$ServerName] = [ordered]@{
		type = "http"
		url = $McpUrl.AbsoluteUri
	}
}

function Set-McpStartTask {
	param([Parameter(Mandatory)][System.Collections.IDictionary] $Configuration)
	if (-not $Configuration.Contains("version")) {
		$Configuration["version"] = "2.0.0"
	}
	if (-not $Configuration.Contains("tasks")) {
		$Configuration["tasks"] = @()
	}

	$taskLabel = "Performous MCP server"
	$tasks = @($Configuration["tasks"] | Where-Object { $_.label -ne $taskLabel })
	$tasks += [ordered]@{
		label = $taskLabel
		type = "process"
		command = "pwsh"
		args = @(
			"-NoLogo",
			"-NoProfile",
			"-File",
			"`${workspaceFolder}/tools/mcp/performous-mcp.ps1",
			"-ListenUrl",
			$McpUrl.AbsoluteUri,
			"-PerformousUrl",
			$PerformousUrl.AbsoluteUri
		)
		isBackground = $true
		problemMatcher = @()
	}
	$Configuration["tasks"] = $tasks
}

function New-McpProcessStartInfo {
	param(
		[Parameter(Mandatory)][string] $ScriptPath,
		[Parameter(Mandatory)][string] $ListenAddress,
		[Parameter(Mandatory)][string] $RemoteAddress
	)
	$startInfo = [Diagnostics.ProcessStartInfo]::new()
	$startInfo.FileName = "pwsh"
	$startInfo.UseShellExecute = $false
	$startInfo.ArgumentList.Add("-NoLogo")
	$startInfo.ArgumentList.Add("-NoProfile")
	$startInfo.ArgumentList.Add("-File")
	$startInfo.ArgumentList.Add($ScriptPath)
	$startInfo.ArgumentList.Add("-ListenUrl")
	$startInfo.ArgumentList.Add($ListenAddress)
	$startInfo.ArgumentList.Add("-PerformousUrl")
	$startInfo.ArgumentList.Add($RemoteAddress)
	return $startInfo
}

function Install-PerformousMcp {
	[CmdletBinding(SupportsShouldProcess)]
	param()

	$mcpScript = Join-Path $PSScriptRoot "performous-mcp.ps1"
	if (-not (Test-Path -LiteralPath $mcpScript)) {
		throw "Performous MCP server not found: $mcpScript"
	}
	$workspace = (Resolve-Path -LiteralPath $WorkspaceRoot).Path
	$vscodePath = Join-Path $workspace ".vscode"
	$mcpPath = Join-Path $vscodePath "mcp.json"
	$tasksPath = Join-Path $vscodePath "tasks.json"

	$mcpConfiguration = Read-JsonObject $mcpPath
	Set-ServerConfiguration $mcpConfiguration
	$taskConfiguration = Read-JsonObject $tasksPath
	Set-McpStartTask $taskConfiguration

	if ($PSCmdlet.ShouldProcess($mcpPath, "Register MCP server '$ServerName' for GitHub Copilot")) {
		Write-JsonObject $mcpPath $mcpConfiguration
	}
	if ($PSCmdlet.ShouldProcess($tasksPath, "Add or update the Performous MCP server task")) {
		Write-JsonObject $tasksPath $taskConfiguration
	}

	Write-Host "Registered '$ServerName' in $mcpPath"
	Write-Host "Start the server with the VS Code task 'Performous MCP server'."
	Write-Host "Performous must expose $PerformousUrl and remote control access must be enabled."

	if ($StartServer -and $PSCmdlet.ShouldProcess($McpUrl.AbsoluteUri, "Start Performous MCP server")) {
		$startInfo = New-McpProcessStartInfo `
			-ScriptPath $mcpScript `
			-ListenAddress $McpUrl.AbsoluteUri `
			-RemoteAddress $PerformousUrl.AbsoluteUri
		$null = [Diagnostics.Process]::Start($startInfo)
		Write-Host "Started Performous MCP server at $($McpUrl.AbsoluteUri)"
	}
}

if ($MyInvocation.InvocationName -ne ".") {
	Install-PerformousMcp
}
