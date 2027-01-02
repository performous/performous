Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$skillPath = Join-Path (Resolve-Path (Join-Path $PSScriptRoot "../..")) ".github/skills/performous-remote/SKILL.md"
$skill = Get-Content -LiteralPath $skillPath -Raw

$requiredStrings = @(
	"name: performous-remote",
	"performous_get_state",
	"performous_search_songs",
	"performous_start_song",
	"HTML-Oberfläche",
	"Song-IDs ausschließlich"
)
foreach ($required in $requiredStrings) {
	if (-not $skill.Contains($required)) {
		throw "Skill is missing required guidance: $required"
	}
}

if (-not $skill.StartsWith("---") -or ($skill -split "---").Count -lt 3) {
	throw "Skill is missing valid YAML frontmatter delimiters."
}

Write-Host "Performous Copilot skill tests passed."
