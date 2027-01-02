---
name: performous-remote
description: Steuerung einer lokalen Performous-Instanz über den Performous-MCP-Server. Verwenden bei Songauswahl, Playlist-, Navigations-, Wiedergabe- oder Lautstärkeaufgaben; niemals die Weboberfläche scrapen oder Song-IDs raten.
---

# Performous remote

Verwende ausschließlich die Tools des `performous`-MCP-Servers, wenn eine laufende
Performous-Instanz gesteuert oder abgefragt werden soll. Die HTML-Oberfläche ist
für Menschen gedacht; KI-Aktionen müssen den JSON-basierten MCP-Weg verwenden.

## Voraussetzungen

1. Performous muss mit aktiviertem Remote-Zugriff laufen. Lokal genügt
   `game/remote_control_access = Localhost`.
2. Der MCP-Server muss über `http://127.0.0.1:8090/mcp/` erreichbar sein.
3. Falls er nicht läuft, führe die lokale VS-Code-Aufgabe **Performous MCP
   server** aus. Sie startet:

   ```powershell
   pwsh ./tools/mcp/performous-mcp.ps1
   ```

4. Fehlt die Registrierung, verwende:

   ```powershell
   pwsh ./tools/mcp/install.ps1
   ```

## Workflow

1. Beginne eine neue Aufgabe mit `performous_get_state`.
   - Prüfe `screen`, `paused`, `search`, `capabilities`, `songs`, `playlist`
      und `stateVersion`.
   - Wenn die Verbindung fehlschlägt, melde klar, dass Performous oder der
      MCP-Adapter nicht erreichbar ist. Falls die Ursache unbekannt ist, bitte
      nicht pauschal um neue Konfiguration.
2. Verwende Song-IDs ausschließlich aus `performous_get_state` oder
   `performous_search_songs`.
3. Für eine Suche:
   - rufe `performous_search_songs` mit dem exakten Suchtext auf
   - wähle anhand von Titel, Interpret, Sprache und ID
   - unterscheide bei ähnlichen Treffern eindeutig, bevor ein Song mutierend
      gestartet oder eingereiht wird
4. Erfülle Aktionen mit dem speziellsten Tool:
   - `performous_queue_song` zum Hinzufügen
   - `performous_start_song` zum sofortigen Start
   - `performous_playlist_action` für Mischen oder Leeren
   - `performous_playlist_remove` für einen konkreten, nullbasierten Index
   - `performous_control_playback` für Pause, Fortsetzen oder Abbrechen
   - `performous_adjust_volume` für Lautstärke
   - `performous_open_screen` für sichere Hauptansichten
   - `performous_take_screenshot` für eine verifizierte PNG-Aufnahme, die direkt
      als MCP-Bildinhalt zurückgegeben wird
   - `performous_navigate` nur für reguläre Menübewegungen
5. Lies nach jeder mutierenden Aktion `performous_get_state` erneut, um den
   tatsächlichen Zustand statt nur die HTTP-Annahme zu bestätigen.

## Sicherheits- und Fehlerregeln

- Rufe keine Performous-API aus dem Skill mit `curl`, Browser-Code, HTML-Parsing
  oder geratenen Song-IDs auf.
- Behandle `playlist_action: clear` und `control_playback: abort` als
  destruktive Aktionen und führe sie nur bei eindeutigem Benutzerauftrag aus.
- Bestätige vor Lautstärkeänderungen nicht zusätzlich, wenn der Auftrag sie
  ausdrücklich nennt.
- Starte einen Song nur, wenn der gewünschte Treffer eindeutig ist. Bei mehreren
  gleichnamigen Treffern frage nach Künstler, Sprache oder ID.
- Bei veraltetem Zustand wiederhole zuerst `performous_get_state`; dann sende den
  gewünschten Befehl mit dem aktuellen Zustand erneut.
- Gib interne Dateipfade, Stacktraces oder Netzwerkdetails nicht in der
  Benutzerantwort aus.

## Gute Beispiele

- „Welche Lieder sind gerade geladen?“ →
  `performous_get_state`, dann eine knappe Zusammenfassung.
- „Suche Queen und stelle Bohemian Rhapsody in die Warteschlange.“ →
  suchen, eindeutige Song-ID wählen, `performous_queue_song`, Zustand prüfen.
- „Pausiere das Lied.“ →
  `performous_get_state`, dann `performous_control_playback` mit `pause`,
  Zustand prüfen.
- „Gehe im Menü einen Schritt nach unten und bestätige.“ →
  `performous_navigate` mit `down`, danach `start`; jeweils nicht raten, welcher
  Menüeintrag aktiv war, wenn der Status keine Auswahlinformation enthält.

## Ergebnisformat

Melde bei Erfolg kurz die ausgeführte Aktion und den anschließend beobachteten
Zustand. Bei Fehlern nenne den fachlichen Blocker, zum Beispiel „MCP-Server nicht
erreichbar“, „Performous nicht erreichbar“ oder „mehrere passende Songs“.
Wenn ein Screenshot angefordert wurde, verwende den direkt gelieferten
Bildinhalt und nicht nur den lokalen Dateipfad als Ergebnisnachweis.
