# The Daemon never refreshes the OAuth token; it only reads Claude Code's credentials

The **Daemon** reads the access token from Claude Code's own credential files and never refreshes it or writes it back. Claude Code owns that login. Refreshing the token from a second program rotates the refresh token, which can sign Claude Code out or make the two programs fight over the credential file. When the token expires, the **Account** becomes **Login required** (a 401 costs nothing, so the Daemon checks again after a short hold) until Claude Code refreshes the token itself or the user runs `claude login`.

## Considered Options

- Refresh the token in the Daemon: the Device would show **Usage** without waiting for Claude Code, but at the risk of breaking the user's actual Claude Code login.
