"""
Mascot expression gallery — mirrors src/state/app_state.h's app_state_t enum.

Every entry can be forced onto the physical device: the firmware now has a
debug-override hook (StateMachine::enter_debug_state(), wired through the
"dbg_state" field in /api/status) that freezes its normal state machine and
displays exactly the state named here, hiding the gauge/percentage/timer so
only the mascot shows — no more "some states can't be previewed" caveat.

Art is built as a plain 7-bit ASCII rich.text.Text (not a markup string) on
purpose: many Windows setups run this from the classic conhost console
(run.bat opens one), which encodes stdout as cp1252 and crashes outright on
box-drawing/emoji glyphs, and a literal backslash in a markup string (the
face's "\\" cheek) gets parsed by Rich as an escape sequence, swallowing the
next tag. Building a Text object sidesteps both problems entirely.
"""

from rich.text import Text

FACE_WIDTH = 15

def _face(left, right, mouth, top="", color="white"):
    """Builds a small boxed ASCII face. left/right/mouth are short glyph tokens."""
    lines = [
        top.center(FACE_WIDTH) if top else "",
        "  .-------.",
        " /         \\",
        f"|  {left:^3}{right:^3} |",
        f"|   {mouth:^5} |",
        " \\_________/",
    ]
    return Text("\n".join(lines), style=color)

# key, label, art, flavor (when this normally happens for real, just context)
_RAW = [
    ("boot", "Booting (BOOT)",
     _face("o", "o", "...", top="(BOOT)", color="white"),
     "When the device powers on."),

    ("wifi_setup", "Wi-Fi Setup",
     _face("?", "?", "...", top="(WIFI)", color="cyan"),
     "When no WiFi is saved."),

    ("connecting_wifi", "Connecting Wi-Fi",
     _face("o", "o", "~", top="(...)", color="cyan"),
     "While connecting to the network."),

    ("wifi_failed", "Wi-Fi Failed / Offline",
     _face("x", "x", "!!", top="(X)", color="red"),
     "When the connection is lost."),

    ("idle", "Idle (IDLE)",
     _face("o", "o", "u"),
     "Default resting state."),

    ("thinking", "Thinking",
     _face("o", "o", "o", top="?", color="cyan"),
     "Claude is processing."),

    ("reading", "Reading",
     _face("-", "-", "~", top="[===]", color="cyan"),
     "Claude is reading files."),

    ("working", "Writing / Working",
     _face("^", "^", "-", top="~~~", color="green"),
     "Claude is editing/writing."),

    ("compiling", "Compiling",
     _face("O", "O", "[]", top="{...}", color="yellow"),
     "Claude is running a build/tests."),

    ("answer_finished", "Answer Ready",
     _face("^", "^", "u", top="OK", color="green"),
     "Right after the answer finishes."),

    ("low_tokens", "Low Tokens (Warning)",
     _face("o", "o", "o", top="(!)", color="yellow"),
     "Session usage >= 50%."),

    ("sad", "Sad (Low Tokens)",
     _face(";", ";", "n", color="blue"),
     "Session usage >= 80%."),

    ("ending", "Running Out of Tokens",
     _face("x", "x", "n", top="!", color="red"),
     "Session usage >= 95%."),

    ("overloaded", "Overloaded (100%)",
     _face("x", "x", "###", top="!!!", color="red"),
     "Session usage at 100%."),

    ("error", "Error",
     _face("x", "x", "x", top="/!\\", color="red"),
     "When the API returns an error."),

    ("rate_limited", "Rate Limited (429)",
     _face("o", "o", "-", top="...", color="yellow"),
     "When the API returns a 429."),

    ("sleeping", "Sleeping",
     _face("-", "-", "o", top="zZz", color="blue"),
     "After ~5 min without activity."),

    ("yawning", "Yawning (waking up)",
     _face("-", "-", "O", top="~", color="blue"),
     "Transition when going to sleep/waking up."),

    ("celebration", "Celebration (Weekly Reset)",
     _face("^", "^", "D", top="*'*", color="magenta"),
     "When the weekly tokens reset."),

    ("happy", "Happy",
     _face("^", "^", "u", color="green"),
     "After Celebration/Answer Ready."),

    ("love", "Love (1st message of the day)",
     _face("<3", "<3", "u", color="magenta"),
     "On the first message of the day."),

    ("cool", "Cool (lucky trigger)",
     _face("-", "-", "-", top="B)", color="cyan"),
     "Rare trigger when plenty of tokens are left."),
]

EXPRESSIONS = [
    {"key": k, "label": label, "art": art, "flavor": flavor,
     "payload": {"dbg_state": k}}
    for k, label, art, flavor in _RAW
]

def get_expression(key):
    for expr in EXPRESSIONS:
        if expr["key"] == key:
            return expr
    return None
