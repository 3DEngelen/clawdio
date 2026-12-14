"""
ClawdIO - interactive control panel for the daemon.

Three modes:
  1) Automatic   - the usual daemon.py (local JSONL + real Anthropic API polling).
  2) Gallery     - browse all 22 mascot expressions and send any of them to the
                   device right away ('e'). All of them can be forced, no exceptions -
                   the firmware has a debug-override hook that locks the chosen state
                   and hides the gauge/percentage/timer, leaving only the mascot.
  3) Custom      - pin a single expression, or build a configurable loop of several.

A forced expression stays locked until you send 'a'/"Unlock" or go back to
Automatic Mode - like a desk ornament you decide when to change.

The HTTP server (/api/status) and UDP discovery stay up the whole time,
regardless of mode - only what feeds the shared state changes.

The CLI is English only; the GUI (gui/i18n.py) is translated.
"""

import os
import sys
import time
import socket
import threading

try:
    from rich.console import Console, Group
    from rich.panel import Panel
    from rich.table import Table
    from rich.live import Live
    from rich.align import Align
    from rich.text import Text
    from rich.prompt import Prompt, IntPrompt
    from rich import box
except ImportError:
    print("Missing dependency 'rich'. Run: pip install -r requirements.txt")
    sys.exit(1)

from dotenv import load_dotenv

import ports
import device_settings
import serial_sender

import status_payload
from ports import DISCOVERY_PORT
import daemon as daemon_core
from jsonl_watcher import JsonlWatcher
from accounts import load_accounts
from expressions import EXPRESSIONS

console = Console()
LOCAL_IP = "127.0.0.1"

def _local_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"

def _clear():
    console.clear()

def _header(subtitle, port):
    info = (
        f"[dim]Server:[/dim] http://{LOCAL_IP}:{port}/api/status"
        f"   [dim]UDP discovery:[/dim] port {DISCOVERY_PORT}"
    )
    console.print(Panel(Align.center(info), title=f"[bold]ClawdIO - {subtitle}[/bold]",
                         border_style="blue", box=box.ROUNDED))
    console.print()

def _send_expression(expr):
    # The firmware's debug-override hook (StateMachine::enter_debug_state)
    # forces the exact state and hides gauge/%/timer on its own — nothing
    # else to merge in here.
    status_payload.default.set_mode_override(expr["state"])

def _unlock():
    """Hands control back to the firmware's own state machine."""
    status_payload.default.clear_mode_override()

def _art_panel(expr, index=None, total=None):
    title = expr["label"]
    if index is not None:
        title = f"[{index}/{total}] {title}"
    return Panel(expr["art"], title=title, border_style="magenta", box=box.ROUNDED, width=30)

_SOURCE_NAMES = {"oauth": "usage endpoint", "msg": "message headers (fallback)",
                 "jsonl_estimate": "local estimate"}
_HEALTH_STYLE = {"ok": "green", "deg": "yellow", "down": "red"}
_HEALTH_NAMES = {"ok": "ok", "deg": "degraded", "down": "down"}

def source_status_lines(state):
    """One (markup) line per account describing the usage source and its health,
    or [] before the first fetch has produced anything. Pure, so it can be tested."""
    lines = []
    accounts = [("", state)]
    if isinstance(state.get("a2"), dict):
        accounts = [(state.get("lbl") or "1", state), (state["a2"].get("lbl") or "2", state["a2"])]
    for label, acc in accounts:
        hs, src = acc.get("hs"), acc.get("src")
        if hs not in _HEALTH_NAMES:
            continue
        health = _HEALTH_NAMES.get(hs, "unknown")
        style = _HEALTH_STYLE.get(hs, "dim")
        text = f"Source: {_SOURCE_NAMES.get(src, src or 'no data yet')} - [{style}]{health}[/{style}]"
        if hs == "down" and state is acc and acc.get("err"):
            text += f" ({acc['err']})"
        lines.append(f"[bold]{label}[/bold]  {text}" if label else text)
    return lines

def run_automatic_mode(port):
    _unlock()  # release any expression forced from the gallery/custom modes
    _clear()
    _header("Automatic Mode", port)
    console.print("[green]Running on real usage: local activity (JSONL) + Anthropic API polling.[/green]")
    console.print("[dim]Ctrl+C to go back to the menu.[/dim]\n")

    poll_interval = int(os.environ.get("CLAWDIO_POLL_INTERVAL", device_settings.DEFAULT_POLL_INTERVAL))
    accounts = load_accounts()  # CLAWDIO_ACCOUNTS="Label=dir;Label2=dir2" (max 2)
    watcher = JsonlWatcher(accounts[0].projects_dir)
    watcher.start()
    stop = threading.Event()
    worker = threading.Thread(
        target=daemon_core.run_automatic, daemon=True, name="clawdio-poller",
        args=(poll_interval, watcher), kwargs={"stop_event": stop, "accounts": accounts})
    worker.start()
    last = None
    try:
        while worker.is_alive():
            lines = source_status_lines(status_payload.default.snapshot())
            if lines != last:
                last = lines
                for line in lines:
                    console.print(line)
            time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        worker.join(timeout=3)
        watcher.stop()

def gallery_mode(port):
    idx = 0
    total = len(EXPRESSIONS)
    while True:
        _clear()
        _header("Expression Gallery", port)
        expr = EXPRESSIONS[idx]
        console.print(Align.center(_art_panel(expr, idx + 1, total)))
        console.print()
        console.print(Align.center(f"[dim]Normally: {expr['flavor']}[/dim]"))
        console.print()
        console.print(Align.center(
            "[bold]n[/bold]=next  [bold]p[/bold]=previous  [bold]e[/bold]=send  [bold]a[/bold]=automatic  "
            "[bold]q[/bold]=back  (or type a number from the list)"
        ))
        cmd = Prompt.ask(">", default="n").strip().lower()
        if cmd == "q":
            return
        elif cmd == "n":
            idx = (idx + 1) % total
        elif cmd == "p":
            idx = (idx - 1) % total
        elif cmd == "e":
            _send_expression(expr)
            console.print(f"[green]Sent to the device:[/green] {expr['label']}")
            time.sleep(1)
        elif cmd == "a":
            _unlock()
            console.print("[green]Unlocked - the device is reacting on its own again.[/green]")
            time.sleep(1.2)
        elif cmd.isdigit():
            i = int(cmd) - 1
            if 0 <= i < total:
                idx = i

def _pick_expression_table(port, title):
    _clear()
    _header(title, port)
    table = Table(box=box.SIMPLE)
    table.add_column("#", style="bold cyan")
    table.add_column("Expression")
    for i, e in enumerate(EXPRESSIONS, 1):
        table.add_row(str(i), e["label"])
    console.print(table)
    return EXPRESSIONS

def fix_single_expression(port):
    choices = _pick_expression_table(port, "Pin an Expression")
    choice = Prompt.ask("Pick a number (or [bold]q[/bold] to go back)", default="q")
    if choice.strip().lower() == "q":
        return
    if not choice.isdigit() or not (1 <= int(choice) <= len(choices)):
        console.print("[red]Invalid number.[/red]")
        time.sleep(1.2)
        return
    expr = choices[int(choice) - 1]
    _send_expression(expr)
    _clear()
    _header("Expression Pinned", port)
    console.print(Align.center(_art_panel(expr)))
    console.print()
    console.print(Align.center(f"[green]OK - \"{expr['label']}\" pinned on the device.[/green]"))
    console.print(Align.center("[dim]It stays like this until you pick another mode.[/dim]"))
    Prompt.ask("\n[dim]Press Enter to go back to the menu[/dim]", default="")

def configurable_loop(port):
    choices = _pick_expression_table(port, "Build a Loop")
    seq_raw = Prompt.ask("Sequence (comma-separated numbers, e.g. 2,5,1)")
    try:
        picks = [int(x.strip()) - 1 for x in seq_raw.split(",") if x.strip()]
        sequence = [choices[i] for i in picks if 0 <= i < len(choices)]
    except ValueError:
        sequence = []
    if not sequence:
        console.print("[red]No valid expression selected.[/red]")
        time.sleep(1.5)
        return

    interval = IntPrompt.ask("Interval between switches (seconds)", default=5)
    if interval < 3:
        console.print("[yellow]Warning:[/yellow] the device polls the server every 2-5s "
                       "(slower while sleeping) - shorter intervals may skip expressions.")
        time.sleep(2)

    console.print("\n[dim]Loop running - Ctrl+C to go back to the menu.[/dim]")
    time.sleep(1)
    step = 0
    try:
        with Live(console=console, refresh_per_second=4, screen=False) as live:
            while True:
                expr = sequence[step % len(sequence)]
                _send_expression(expr)
                start = time.time()
                while True:
                    elapsed = time.time() - start
                    remaining = max(0.0, interval - elapsed)
                    status = Text(f"{expr['label']}  - next in {remaining:0.1f}s", style="bold")
                    body = Group(expr["art"], Text(""), status)
                    live.update(Panel(body, title=f"Loop ({step % len(sequence) + 1}/{len(sequence)})",
                                       border_style="magenta", box=box.ROUNDED, width=34))
                    if remaining <= 0:
                        break
                    time.sleep(0.2)
                step += 1
    except KeyboardInterrupt:
        return

def custom_menu(port):
    while True:
        _clear()
        _header("Custom Mode", port)
        table = Table(show_header=False, box=box.SIMPLE)
        table.add_row("[bold cyan]1[/bold cyan]", "Pin a single expression")
        table.add_row("[bold cyan]2[/bold cyan]", "Build a configurable loop")
        table.add_row("[bold cyan]3[/bold cyan]", "Unlock (back to automatic)")
        table.add_row("[bold cyan]0[/bold cyan]", "Back")
        console.print(table)
        choice = Prompt.ask("Choose", choices=["0", "1", "2", "3"], default="0", show_choices=False)
        if choice == "1":
            fix_single_expression(port)
        elif choice == "2":
            configurable_loop(port)
        elif choice == "3":
            _unlock()
            console.print("[green]Unlocked - the device is reacting on its own again.[/green]")
            time.sleep(1.2)
        else:
            return

def main_menu(port):
    while True:
        _clear()
        _header("Main Menu", port)
        table = Table(show_header=False, box=box.SIMPLE, padding=(0, 2))
        table.add_row("[bold cyan]1[/bold cyan]", "Automatic Mode", "real usage (JSONL + Anthropic API)")
        table.add_row("[bold cyan]2[/bold cyan]", "Expression Gallery", "browse and try each one on the device")
        table.add_row("[bold cyan]3[/bold cyan]", "Custom Mode", "pin 1 expression or build a loop")
        table.add_row("[bold cyan]0[/bold cyan]", "Quit", "")
        console.print(table)
        choice = Prompt.ask("Choose", choices=["0", "1", "2", "3"], default="0", show_choices=False)
        if choice == "1":
            run_automatic_mode(port)
        elif choice == "2":
            gallery_mode(port)
        elif choice == "3":
            custom_menu(port)
        else:
            return

_REASON_TEXT = {
    device_settings.REASON_LANGUAGE: "Unknown Device language {language!r}.",
    device_settings.REASON_RANGE: "The {name} Threshold must be between {lo} and {hi}.",
    device_settings.REASON_ORDER: "The {a} Threshold must be lower than the {b} Threshold.",
}


def device_settings_lines(settings):
    """The Device settings as text, with the verdict of the shared validate()."""
    def shown(v):
        return "unset (the Device's own default)" if v is None else str(v)
    lines = [f"Language:  {shown(settings.language)}"]
    lines += [f"Threshold {name}: {shown(getattr(settings, name))}"
              for name in device_settings.THRESHOLD_RANGES]
    verdict = device_settings.validate(settings)
    if verdict.ok:
        lines.append("Valid.")
    else:
        lines += [f"Invalid: {_REASON_TEXT[r.key].format(**r.params)}" for r in verdict.reasons]
    return lines


def main():
    if "--settings" in sys.argv[1:]:
        # The CLI daemon always runs on the defaults; the GUI's saved choices live in its own store.
        for line in device_settings_lines(device_settings.defaults()):
            print(line)
        return
    load_dotenv()
    port = ports.configured_port()

    global LOCAL_IP
    LOCAL_IP = _local_ip()

    daemon_core.bootstrap(port)

    usb = serial_sender.parse_usb_args(sys.argv[1:])
    if usb is not None:
        serial_sender.start_serial_sender(port_name=usb or None)

    console.print(f"[bold green]ClawdIO started[/bold green] - http://{LOCAL_IP}:{port}")
    if usb is not None:
        console.print(f"[dim]USB serial sender on: {usb or 'auto-detecting the Core2 (CH9102)'}[/dim]")
    time.sleep(0.6)

    main_menu(port)
    console.print("\n[bold]See you![/bold]")

if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        console.print("\n[bold]Shutting down...[/bold]")
