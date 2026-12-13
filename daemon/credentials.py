import os
import json

def get_claude_token(config_dir=None):
    """
    Tries to find the Claude Code access token from standard credential locations.

    With `config_dir` (a CLAUDE_CONFIG_DIR-style folder, for a second account)
    only that folder's .credentials.json is consulted: falling back to the
    standard locations would silently serve another account's token.
    """
    if config_dir:
        candidates = [os.path.join(os.path.expanduser(config_dir), ".credentials.json")]
    else:
        home = os.path.expanduser("~")
        candidates = [
            os.path.join(home, ".claude", ".credentials.json")
        ]

        # Windows specific paths
        localappdata = os.environ.get("LOCALAPPDATA")
        if localappdata:
            candidates.append(os.path.join(localappdata, "Claude", ".credentials.json"))

        appdata = os.environ.get("APPDATA")
        if appdata:
            candidates.append(os.path.join(appdata, "Claude", ".credentials.json"))

    for path in candidates:
        if not os.path.exists(path):
            continue
            
        try:
            with open(path, "r", encoding="utf-8") as f:
                data = json.load(f)
            # Only the claudeAiOauth block is ours. Other blocks (MCP plugins,
            # other services) hold tokens that must never go to Anthropic.
            block = data.get("claudeAiOauth") if isinstance(data, dict) else None
            token = block.get("accessToken") if isinstance(block, dict) else None
            if isinstance(token, str) and token:
                return token
        except Exception as e:
            # Never format the exception: parse errors can quote file content.
            print(f"Error reading {path}: {type(e).__name__}")

    return None
