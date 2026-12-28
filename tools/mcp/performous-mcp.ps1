#!/usr/bin/env pwsh

[CmdletBinding()]
param(
	[string] $ListenUrl = "http://127.0.0.1:8090/mcp/",
	[uri] $PerformousUrl = "http://127.0.0.1:8010",
	[string] $BearerToken = $env:PERFORMOUS_MCP_BEARER_TOKEN,
	[int] $PerformousTimeoutSeconds = 5,
	[int] $RequestBodyLimitBytes = 64KB,
	[int] $RequestReadTimeoutMilliseconds = 5000
)

$ErrorActionPreference = "Stop"
$script:ProtocolVersion = "2025-06-18"

function ConvertTo-JsonBody {
	param([Parameter(Mandatory)] $Value)
	return $Value | ConvertTo-Json -Depth 20 -Compress
}

function New-JsonRpcError {
	param(
		[Parameter(Mandatory)][int] $Code,
		[Parameter(Mandatory)][string] $Message,
		$Data
	)
	$errorObject = [ordered]@{
		code = $Code
		message = $Message
	}
	if ($null -ne $Data) {
		$errorObject.data = $Data
	}
	return $errorObject
}

function Test-ObjectProperty {
	param(
		[Parameter(Mandatory)] $Object,
		[Parameter(Mandatory)][string] $Name
	)
	if ($Object -is [System.Collections.IDictionary]) {
		return $Object.Contains($Name)
	}
	return $Object.PSObject.Properties.Match($Name).Count -gt 0
}

function Get-ObjectProperty {
	param(
		[Parameter(Mandatory)] $Object,
		[Parameter(Mandatory)][string] $Name
	)
	if ($Object -is [System.Collections.IDictionary]) {
		return $Object[$Name]
	}
	return $Object.$Name
}

function New-McpTextResult {
	param(
		[Parameter(Mandatory)] $Value,
		[bool] $IsError = $false
	)
	return [ordered]@{
		content = @(
			[ordered]@{
				type = "text"
				text = if ($Value -is [string]) { $Value } else { ConvertTo-JsonBody $Value }
			}
		)
		isError = $IsError
	}
}

function New-McpScreenshotResult {
	param([Parameter(Mandatory)] $Screenshot)
	$path = [string] $Screenshot.path
	if ([string]::IsNullOrWhiteSpace($path)) {
		throw "Performous returned an empty screenshot path"
	}
	$file = Get-Item -LiteralPath $path -ErrorAction Stop
	if ($file.Extension -ne ".png") {
		throw "Performous screenshot is not a PNG file: $($file.Name)"
	}
	if ($file.Length -le 0 -or $file.Length -gt 20MB) {
		throw "Performous screenshot has an unsupported size: $($file.Length) bytes"
	}
	$data = [Convert]::ToBase64String([IO.File]::ReadAllBytes($file.FullName))
	return [ordered]@{
		content = @(
			[ordered]@{
				type = "text"
				text = ConvertTo-JsonBody ([ordered]@{
					sequence = [uint64] $Screenshot.sequence
					path = $file.FullName
					size = $file.Length
					mimeType = "image/png"
				})
			},
			[ordered]@{
				type = "image"
				data = $data
				mimeType = "image/png"
			}
		)
		isError = $false
	}
}

function New-PerformousUri {
	param([Parameter(Mandatory)][string] $Path)
	return [uri]::new($PerformousUrl, $Path)
}

function Invoke-PerformousGet {
	param([Parameter(Mandatory)][string] $Path)
	return Invoke-RestMethod -Method Get -Uri (New-PerformousUri $Path) -TimeoutSec $PerformousTimeoutSeconds
}

function Invoke-RemoteCommand {
	param(
		[Parameter(Mandatory)][string] $Type,
		[Parameter(Mandatory)][AllowEmptyString()][string] $Action,
		$Value,
		$Index
	)
	$state = Invoke-PerformousGet "/remote/v1/status"
	$body = [ordered]@{
		type = $Type
		action = $Action
		stateVersion = [uint64] $state.stateVersion
	}
	if ($null -ne $Value) {
		$body.value = [string] $Value
	}
	if ($null -ne $Index) {
		$body.index = [uint64] $Index
	}
	try {
		return Invoke-RestMethod `
			-Method Post `
			-Uri (New-PerformousUri "/remote/v1/command") `
			-ContentType "application/json" `
			-Body (ConvertTo-JsonBody $body) `
			-TimeoutSec $PerformousTimeoutSeconds
	}
	catch {
		$message = $_.Exception.Message
		if ($_.ErrorDetails.Message) {
			$message = $_.ErrorDetails.Message
		}
		throw "Performous rejected the command: $message"
	}
}

function Wait-ForPerformousState {
	param([string] $ExpectedSearch)
	$deadline = [DateTime]::UtcNow.AddSeconds($PerformousTimeoutSeconds)
	do {
		$state = Invoke-PerformousGet "/remote/v1/status"
		if ($null -eq $ExpectedSearch -or [string] $state.search -eq $ExpectedSearch) {
			return $state
		}
		Start-Sleep -Milliseconds 100
	} while ([DateTime]::UtcNow -lt $deadline)
	throw "Timed out waiting for Performous state"
}

function Wait-ForPerformousScreenshot {
	param([Parameter(Mandatory)][uint64] $AfterSequence)
	$deadline = [DateTime]::UtcNow.AddSeconds($PerformousTimeoutSeconds)
	do {
		$state = Invoke-PerformousGet "/remote/v1/status"
		if ([uint64] $state.screenshot.sequence -gt $AfterSequence) {
			return $state.screenshot
		}
		Start-Sleep -Milliseconds 100
	} while ([DateTime]::UtcNow -lt $deadline)
	throw "Timed out waiting for Performous to create a screenshot"
}

function Get-McpTools {
	$stringSchema = [ordered]@{
		type = "string"
	}
	$navigationActions = @("up", "down", "left", "right", "start", "cancel", "pause", "home", "end")
	$playbackActions = @("pause", "resume", "abort")
	$volumeActions = @("up", "down")

	return @(
		@{
			name = "performous_get_state"
			description = "Read the current Performous screen, capabilities, search, songs, playlist, and playback state."
			inputSchema = [ordered]@{ type = "object"; properties = [ordered]@{}; additionalProperties = $false }
		},
		@{
			name = "performous_search_songs"
			description = "Filter the Performous song database and return the matching paged window."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					query = [ordered]@{ type = "string"; description = "Search text or an empty string to clear the filter." }
				}
				required = @("query")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_navigate"
			description = "Send a normal Performous menu navigation action."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					action = [ordered]@{ type = "string"; enum = $navigationActions }
				}
				required = @("action")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_control_playback"
			description = "Pause, resume, or abort current playback."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					action = [ordered]@{ type = "string"; enum = $playbackActions }
				}
				required = @("action")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_adjust_volume"
			description = "Increase or decrease the volume appropriate for the active screen."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					action = [ordered]@{ type = "string"; enum = $volumeActions }
				}
				required = @("action")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_queue_song"
			description = "Add a song ID returned by state or search to the playlist."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{ songId = $stringSchema }
				required = @("songId")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_start_song"
			description = "Start a song ID returned by state or search immediately."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{ songId = $stringSchema }
				required = @("songId")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_playlist_remove"
			description = "Remove a zero-based playlist entry."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{ index = [ordered]@{ type = "integer"; minimum = 0 } }
				required = @("index")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_playlist_action"
			description = "Shuffle or clear the current playlist."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					action = [ordered]@{ type = "string"; enum = @("shuffle", "clear") }
				}
				required = @("action")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_open_screen"
			description = "Open a safe top-level Performous screen."
			inputSchema = [ordered]@{
				type = "object"
				properties = [ordered]@{
					screen = [ordered]@{ type = "string"; enum = @("intro", "songs", "playlist") }
				}
				required = @("screen")
				additionalProperties = $false
			}
		},
		@{
			name = "performous_take_screenshot"
			description = "Request a Performous screenshot, wait until it is saved, and return the PNG image directly."
			inputSchema = [ordered]@{ type = "object"; properties = [ordered]@{}; additionalProperties = $false }
		}
	)
}

function Invoke-McpTool {
	param(
		[Parameter(Mandatory)][string] $Name,
		[Parameter(Mandatory)] $Arguments
	)

	switch ($Name) {
		"performous_get_state" {
			return New-McpTextResult (Invoke-PerformousGet "/remote/v1/status")
		}
		"performous_search_songs" {
			$query = [string] $Arguments.query
			Invoke-RemoteCommand -Type "search" -Action "" -Value $query | Out-Null
			$state = Wait-ForPerformousState -ExpectedSearch $query
			return New-McpTextResult ([ordered]@{
				search = $state.search
				total = $state.songCount
				songs = $state.songs
				stateVersion = $state.stateVersion
			})
		}
		"performous_navigate" {
			$result = Invoke-RemoteCommand -Type "navigate" -Action ([string] $Arguments.action)
			return New-McpTextResult $result
		}
		"performous_control_playback" {
			$result = Invoke-RemoteCommand -Type "playback" -Action ([string] $Arguments.action)
			return New-McpTextResult $result
		}
		"performous_adjust_volume" {
			$result = Invoke-RemoteCommand -Type "volume" -Action ([string] $Arguments.action)
			return New-McpTextResult $result
		}
		"performous_queue_song" {
			$result = Invoke-RemoteCommand -Type "song" -Action "queue" -Value ([string] $Arguments.songId)
			return New-McpTextResult $result
		}
		"performous_start_song" {
			$result = Invoke-RemoteCommand -Type "song" -Action "start" -Value ([string] $Arguments.songId)
			return New-McpTextResult $result
		}
		"performous_playlist_remove" {
			$result = Invoke-RemoteCommand -Type "playlist" -Action "remove" -Index ([uint64] $Arguments.index)
			return New-McpTextResult $result
		}
		"performous_playlist_action" {
			$result = Invoke-RemoteCommand -Type "playlist" -Action ([string] $Arguments.action)
			return New-McpTextResult $result
		}
		"performous_open_screen" {
			$result = Invoke-RemoteCommand -Type "screen" -Action ([string] $Arguments.screen)
			return New-McpTextResult $result
		}
		"performous_take_screenshot" {
			$state = Invoke-PerformousGet "/remote/v1/status"
			$sequence = [uint64] $state.screenshot.sequence
			Invoke-RemoteCommand -Type "screenshot" -Action "capture" | Out-Null
			return New-McpScreenshotResult (Wait-ForPerformousScreenshot -AfterSequence $sequence)
		}
		default {
			throw [System.ArgumentException]::new("Unknown tool: $Name")
		}
	}
}

function Invoke-JsonRpcRequest {
	param([Parameter(Mandatory)] $Request)

	$id = if (Test-ObjectProperty $Request "id") { Get-ObjectProperty $Request "id" } else { $null }
	$method = [string] (Get-ObjectProperty $Request "method")
	$hasId = $null -ne $id
	try {
		switch ($method) {
			"initialize" {
				if (-not $hasId) { throw "initialize requires a request id" }
				return [ordered]@{
					jsonrpc = "2.0"
					id = $id
					result = [ordered]@{
						protocolVersion = $script:ProtocolVersion
						capabilities = [ordered]@{ tools = [ordered]@{ listChanged = $false } }
						serverInfo = [ordered]@{ name = "performous-mcp"; version = "1.0.0" }
						instructions = "Use song IDs returned by state or search. Mutating tools control the live Performous session."
					}
				}
			}
			"ping" {
				return [ordered]@{ jsonrpc = "2.0"; id = $id; result = [ordered]@{} }
			}
			"tools/list" {
				return [ordered]@{ jsonrpc = "2.0"; id = $id; result = [ordered]@{ tools = Get-McpTools } }
			}
			"tools/call" {
				$params = Get-ObjectProperty $Request "params"
				$arguments = if (Test-ObjectProperty $params "arguments") {
					Get-ObjectProperty $params "arguments"
				} else {
					[pscustomobject]@{}
				}
				return [ordered]@{
					jsonrpc = "2.0"
					id = $id
					result = Invoke-McpTool -Name ([string] (Get-ObjectProperty $params "name")) -Arguments $arguments
				}
			}
			"notifications/initialized" {
				return $null
			}
			"notifications/cancelled" {
				return $null
			}
			default {
				throw [System.InvalidOperationException]::new("Method not found: $method")
			}
		}
	}
	catch {
		if (-not $hasId) { return $null }
		$code = if ($_.Exception -is [System.ArgumentException]) { -32602 } elseif ($_.Exception -is [System.InvalidOperationException]) { -32601 } else { -32603 }
		return [ordered]@{
			jsonrpc = "2.0"
			id = $id
			error = New-JsonRpcError -Code $code -Message $_.Exception.Message
		}
	}
}

function Send-HttpResponse {
	param(
		[Parameter(Mandatory)] [System.Net.HttpListenerContext] $Context,
		[int] $StatusCode = 200,
		[string] $Body = "",
		[string] $ContentType = "application/json"
	)
	$bytes = [Text.Encoding]::UTF8.GetBytes($Body)
	$Context.Response.StatusCode = $StatusCode
	$Context.Response.ContentType = $ContentType
	$Context.Response.ContentLength64 = $bytes.Length
	$Context.Response.Headers["Cache-Control"] = "no-store"
	$Context.Response.OutputStream.Write($bytes, 0, $bytes.Length)
	$Context.Response.Close()
}

function Read-BoundedRequestBody {
	param(
		[Parameter(Mandatory)] [IO.Stream] $Stream,
		[long] $ContentLength = -1,
		[int] $Limit = $RequestBodyLimitBytes,
		[int] $TimeoutMilliseconds = $RequestReadTimeoutMilliseconds
	)
	if ($Limit -le 0 || $TimeoutMilliseconds -le 0) {
		throw [ArgumentException]::new("Body limit and timeout must be positive")
	}
	if ($ContentLength -gt $Limit) {
		$Stream.Dispose()
		return [ordered]@{ ok = $false; status = 413; error = "Request body exceeds $Limit bytes" }
	}

	$memory = [IO.MemoryStream]::new()
	$deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMilliseconds)
	$buffer = [byte[]]::new(8192)
	try {
		while ($true) {
			$remainingBytes = $Limit + 1 - [int] $memory.Length
			$readSize = [Math]::Min($buffer.Length, $remainingBytes)
			$readTask = $Stream.ReadAsync($buffer, 0, $readSize)
			$remainingTime = [Math]::Max(1, [int] ($deadline - [DateTime]::UtcNow).TotalMilliseconds)
			if (-not $readTask.Wait($remainingTime)) {
				$Stream.Dispose()
				return [ordered]@{ ok = $false; status = 408; error = "Request body read timed out" }
			}
			$read = $readTask.GetAwaiter().GetResult()
			if ($read -eq 0) { break }
			$memory.Write($buffer, 0, $read)
			if ($memory.Length -gt $Limit) {
				$Stream.Dispose()
				return [ordered]@{ ok = $false; status = 413; error = "Request body exceeds $Limit bytes" }
			}
		}
		$utf8 = [Text.UTF8Encoding]::new($false, $true)
		return [ordered]@{ ok = $true; body = $utf8.GetString($memory.ToArray()) }
	}
	catch [IO.IOException] {
		$Stream.Dispose()
		return [ordered]@{ ok = $false; status = 408; error = "Request body read failed or timed out" }
	}
	catch [Text.DecoderFallbackException] {
		return [ordered]@{ ok = $false; status = 400; error = "Request body must be UTF-8" }
	}
	finally {
		$memory.Dispose()
	}
}

function Test-Authorization {
	param([Parameter(Mandatory)] [System.Net.HttpListenerRequest] $Request)
	if ([string]::IsNullOrWhiteSpace($BearerToken)) { return $true }
	return $Request.Headers["Authorization"] -eq "Bearer $BearerToken"
}

function Test-RequestOrigin {
	param([Parameter(Mandatory)] [System.Net.HttpListenerRequest] $Request)
	$origin = $Request.Headers["Origin"]
	if ([string]::IsNullOrWhiteSpace($origin)) { return $true }
	$expected = ([uri] $ListenUrl).Authority
	try {
		return ([uri] $origin).Authority -eq $expected
	}
	catch {
		return $false
	}
}

function Start-McpServer {
	$listener = [System.Net.HttpListener]::new()
	$listener.Prefixes.Add($ListenUrl)
	$listener.Start()
	try {
		Write-Host "Performous MCP listening on $ListenUrl (upstream $PerformousUrl)"
		while ($listener.IsListening) {
			$context = $listener.GetContext()
			try {
				if ($context.Request.Url.AbsolutePath.TrimEnd("/") -ne ([uri] $ListenUrl).AbsolutePath.TrimEnd("/")) {
					Send-HttpResponse -Context $context -StatusCode 404 -Body (ConvertTo-JsonBody @{ error = "Not found" })
					continue
				}
				if (-not (Test-Authorization $context.Request)) {
					$context.Response.Headers["WWW-Authenticate"] = "Bearer"
					Send-HttpResponse -Context $context -StatusCode 401 -Body (ConvertTo-JsonBody @{ error = "Unauthorized" })
					continue
				}
				if (-not (Test-RequestOrigin $context.Request)) {
					Send-HttpResponse -Context $context -StatusCode 403 -Body (ConvertTo-JsonBody @{ error = "Origin is not allowed" })
					continue
				}
				switch ($context.Request.HttpMethod) {
					"POST" {
						$contentType = [string] $context.Request.ContentType
						if (-not $contentType.StartsWith("application/json", [StringComparison]::OrdinalIgnoreCase)) {
							Send-HttpResponse -Context $context -StatusCode 415 -Body (ConvertTo-JsonBody @{ error = "Content-Type must be application/json" })
							continue
						}
						$bodyResult = Read-BoundedRequestBody `
							-Stream $context.Request.InputStream `
							-ContentLength $context.Request.ContentLength64
						if (-not $bodyResult.ok) {
							$context.Response.KeepAlive = $false
							Send-HttpResponse -Context $context -StatusCode $bodyResult.status -Body (ConvertTo-JsonBody @{
								error = $bodyResult.error
							})
							continue
						}
						$rawBody = [string] $bodyResult.body
						try {
							$request = $rawBody | ConvertFrom-Json -Depth 40
							$response = Invoke-JsonRpcRequest $request
							if ($null -eq $response) {
								Send-HttpResponse -Context $context -StatusCode 202
							} else {
								Send-HttpResponse -Context $context -Body (ConvertTo-JsonBody $response)
							}
						}
						catch {
							$errorResponse = [ordered]@{
								jsonrpc = "2.0"
								id = $null
								error = New-JsonRpcError -Code -32700 -Message "Parse error" -Data $_.Exception.Message
							}
							Send-HttpResponse -Context $context -StatusCode 400 -Body (ConvertTo-JsonBody $errorResponse)
						}
					}
					"GET" {
						Send-HttpResponse -Context $context -StatusCode 405 -Body (ConvertTo-JsonBody @{ error = "Use POST for Streamable HTTP requests" })
					}
					"DELETE" {
						Send-HttpResponse -Context $context -StatusCode 204
					}
					"OPTIONS" {
						$context.Response.Headers["Allow"] = "POST, DELETE, OPTIONS"
						Send-HttpResponse -Context $context -StatusCode 204
					}
					default {
						Send-HttpResponse -Context $context -StatusCode 405 -Body (ConvertTo-JsonBody @{ error = "Method not allowed" })
					}
				}
			}
			catch {
				Write-Error $_
				if ($context.Response.OutputStream.CanWrite) {
					Send-HttpResponse -Context $context -StatusCode 500 -Body (ConvertTo-JsonBody @{ error = "Internal server error" })
				}
			}
		}
	}
	finally {
		$listener.Close()
	}
}

if ($MyInvocation.InvocationName -ne ".") {
	Start-McpServer
}
