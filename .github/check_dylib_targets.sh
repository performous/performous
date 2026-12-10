#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 <folder_path> <macos_version>" >&2
  echo "Example: $0 /path/to/libs 14.0" >&2
  exit 2
}

if [[ $# -ne 2 ]]; then
  usage
fi

TARGET_DIR="$1"
EXPECTED_VERSION="$2"

if [[ ! -d "$TARGET_DIR" ]]; then
  echo "ERROR: Directory does not exist: $TARGET_DIR" >&2
  exit 2
fi

if [[ ! "$EXPECTED_VERSION" =~ ^[0-9]+\.[0-9]+$ ]]; then
  echo "ERROR: macOS version must be in x.y format (e.g., 14.0), got: $EXPECTED_VERSION" >&2
  exit 2
fi

if ! command -v otool >/dev/null 2>&1; then
  echo "ERROR: 'otool' not found. Install Xcode Command Line Tools (xcode-select --install)." >&2
  exit 2
fi

has_errors=0
found_any=0

while IFS= read -r -d '' dylib; do
  found_any=1

  if ! otool_output=$(otool -arch all -l "$dylib" 2>&1); then
    echo "ERROR: $dylib - failed to inspect with otool: $otool_output" >&2
    has_errors=1
    continue
  fi

  targets=$(awk '
    /\(architecture [^)]+\):$/ {
      sub(/.*\(architecture /, "")
      sub(/\):$/, "")
      arch = $0
      cmd = ""
      next
    }
    $1 == "Load" && $2 == "command" {
      cmd = ""
      next
    }
    $1 == "cmd" {
      cmd = $2
      next
    }
    cmd == "LC_BUILD_VERSION" && $1 == "minos" {
      print (arch != "" ? arch : "default") " " $2
      cmd = ""
      next
    }
    cmd == "LC_VERSION_MIN_MACOSX" && $1 == "version" {
      print (arch != "" ? arch : "default") " " $2
      cmd = ""
      next
    }
  ' <<< "$otool_output")

  if [[ -z "$targets" ]]; then
    echo "ERROR: $dylib - expected deployment target $EXPECTED_VERSION, actual: none found" >&2
    has_errors=1
    continue
  fi

  while IFS=' ' read -r arch actual; do
    [[ -z "$actual" ]] && continue
    if [[ "$actual" != "$EXPECTED_VERSION" ]]; then
      if [[ "$arch" == "default" ]]; then
        echo "ERROR: $dylib - expected deployment target $EXPECTED_VERSION, actual: $actual" >&2
      else
        echo "ERROR: $dylib ($arch) - expected deployment target $EXPECTED_VERSION, actual: $actual" >&2
      fi
      has_errors=1
    fi
  done <<< "$targets"
done < <(find "$TARGET_DIR" -type f -name "*.dylib" -print0)

if [[ "$found_any" -eq 0 ]]; then
  echo "No .dylib files found in: $TARGET_DIR" >&2
fi

exit "$has_errors"
