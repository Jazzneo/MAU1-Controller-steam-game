#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
#
# Remove the patch from the game folder.
#
#   ./uninstall.sh              find the game and remove the patch
#   ./uninstall.sh /path/to/game
#
# The work is done by install.sh, so both always agree about what "uninstall"
# means; this is the name people look for.
#
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

exec bash "$here/install.sh" --uninstall "$@"
