# Performous remote control

The remote control is an independent HTTP interface for controlling Performous
from a browser in the same trusted local network. It is separate from the
existing song-browser/playlist webserver: it has its own configuration, port,
API routes and static assets.

## Enable the remote control

Build Performous with `cpp-httplib` support, then configure:

```text
game/remote_control_access = Localhost | All connections
game/remote_control_port = 8010
game/remote_control_fallback_port = 8011
```

`Disabled` is the default. A restart is required. Open the configured host and
port in a browser, for example `http://192.168.1.20:8010/`.

`All connections` trusts every device that can reach the port. Do not expose the
port to the internet or through a public reverse proxy.

When `All connections` is enabled, use a numeric LAN URL such as
`http://192.168.1.20:8010/`. Unknown DNS hostnames are rejected before routing to
protect against DNS rebinding. To use an exact local hostname, add it to
`game/remote_control_allowed_hosts`; wildcards and suffix matching are not
supported. The request Host must still use the active primary or fallback port.

## API

All status and command data uses versioned routes below `/remote/v1/`.

- `GET /remote/v1/status` returns the active screen, capabilities, visible songs,
  playlist, pause state and a monotonic `stateVersion`.
- `GET /remote/v1/capabilities` returns actions currently advertised by
  Performous.
- `POST /remote/v1/command` accepts one JSON command.

Example:

```http
POST /remote/v1/command
Content-Type: application/json

{"type":"navigate","action":"down","stateVersion":42}
```

Supported command types are:

- `navigate`: `up`, `down`, `left`, `right`, `start`, `cancel`, `pause`,
  `home`, `end`
- `volume`: `up`, `down`
- `playback`: `pause`, `resume`, `abort`
- `screen`: `intro`, `songs`, `playlist`
- `song`: `select`, `queue`, `start` with a song `value`
- `playlist`: `remove` with `index`, or `shuffle`, `clear`
- `search`: a filter string in `value`
- `screenshot`: `capture`

Requests larger than 8 KiB, unknown enum values and more than 30 commands per
client per second are rejected. A stale `stateVersion` returns HTTP 409 and the
client should fetch the latest status before retrying.

## Threading model

Remote HTTP handlers only validate and enqueue commands. The main game loop
processes commands, publishes a copied state snapshot and translates navigation
to the same `input::NavEvent` path used by local controllers. HTTP handlers never
mutate `Game`, screens, `Audio`, `Songs` or `PlayList` directly.

The existing `RequestHandler` and its playlist API are not used by this feature
and remain independently configurable.

## PowerShell MCP server

The optional adapter in `tools/mcp/performous-mcp.ps1` exposes the Performous JSON
API as a Streamable HTTP MCP server. It never parses or renders the HTML remote
interface.

Start Performous with remote control enabled, then run:

```powershell
pwsh ./tools/mcp/performous-mcp.ps1 `
  -ListenUrl http://127.0.0.1:8090/mcp/ `
  -PerformousUrl http://127.0.0.1:8010
```

Configure the MCP client with the URL `http://127.0.0.1:8090/mcp/`. Available
tools include state discovery, song search, immediate song start, queue
management, navigation, playback, volume, screenshots and safe top-level screen
changes. The screenshot tool returns the PNG directly as MCP image content,
limited to 20 MiB, with path and sequence metadata in an accompanying text
content item.
MCP clients should always use IDs returned by `performous_get_state` or
`performous_search_songs`; they must not infer song IDs.

The adapter is loopback-only by default. To require a bearer token:

```powershell
$env:PERFORMOUS_MCP_BEARER_TOKEN = "<long-random-secret>"
pwsh ./tools/mcp/performous-mcp.ps1
```

Changing `ListenUrl` to a non-loopback address exposes mutating control tools.
Only do this on a trusted network and with a bearer token plus a TLS reverse
proxy. The adapter itself intentionally does not terminate TLS.

The MCP listener rejects JSON request bodies larger than 64 KiB, including
chunked requests. Body reads time out after five seconds. These limits are
configurable with `-RequestBodyLimitBytes` and
`-RequestReadTimeoutMilliseconds`.

## Install in GitHub Copilot

From the repository root, run:

```powershell
pwsh ./tools/mcp/install.ps1
```

The installer creates repository-local `.vscode/mcp.json` and `.vscode/tasks.json`
entries. Existing MCP servers and VS Code tasks are retained. Restart or reload
GitHub Copilot after installation, then run the `Performous MCP server` task
before using the `performous` MCP server.

To start the adapter immediately as part of installation:

```powershell
pwsh ./tools/mcp/install.ps1 -StartServer
```

Use `-McpUrl` and `-PerformousUrl` to install non-default local endpoints. The
generated files are repository-local and already excluded by the repository's
`.gitignore`.

## GitHub Copilot skill

The repository-local skill `.github/skills/performous-remote/SKILL.md` teaches
GitHub Copilot when and how to use the `performous` MCP server. It enforces
structured tool use, IDs returned by Performous, state verification after
mutating commands and explicit handling for destructive actions. It does not
parse or automate the remote HTML.
