"""
Lightweight, dependency-free i18n layer for the ClawdIO GUI.

Deliberately NOT built on Qt's Linguist toolchain (QTranslator + .ts/.qm
files): that requires external build tools (pylupdate6/lrelease) that may
not be installed on a contributor's machine or in CI, and compiled .qm
files are an extra artifact that's easy to forget to regenerate. Instead
this is a plain dict of {key: {"en": ..., "pt": ..., "nl": ...}} plus a tiny
pyqtSignal-based registry, since every other widget in this codebase
already wires up signals/slots — it's the natural fit here too.

Usage:
    from gui import i18n
    label = QLabel(i18n.tr("nav.dashboard"))
    ...
    i18n.registry.language_changed.connect(self.retranslate_ui)

Keys are dotted/hierarchical and descriptive (English words), NOT the
Portuguese text itself, so English-reading contributors don't have to
puzzle over Portuguese key names later.
"""

from PyQt6.QtCore import QObject, pyqtSignal

import device_settings

# Adding a language: add its code here and an entry for it to every STRINGS key
# (tests/test_i18n.py enforces this). English is the default and the fallback.
SUPPORTED_LANGUAGES = device_settings.SUPPORTED_LANGUAGES
DEFAULT_LANGUAGE = "en"

# ----------------------------------------------------------------------
# STRINGS: every user-visible string in the app, keyed hierarchically.
# ----------------------------------------------------------------------
STRINGS = {
    # ---- App-wide / shared -------------------------------------------------
    "app.already_running.title": {"pt": "ClawdIO", "en": "ClawdIO", "nl": "ClawdIO"},
    "app.already_running.text": {
        "pt": "ClawdIO já está rodando.",
        "en": "ClawdIO is already running.",
        "nl": "ClawdIO draait al.",
    },

    # ---- Nav list ------------------------------------------------------
    "nav.dashboard": {"pt": "Dashboard", "en": "Dashboard", "nl": "Dashboard"},
    "nav.gallery": {"pt": "Galeria", "en": "Gallery", "nl": "Galerij"},
    "nav.custom": {"pt": "Personalizado", "en": "Custom", "nl": "Aangepast"},
    "nav.settings": {"pt": "Configurações", "en": "Settings", "nl": "Instellingen"},

    # ---- Window title ----------------------------------------------------
    "window.title": {"pt": "ClawdIO", "en": "ClawdIO", "nl": "ClawdIO"},

    # ---- Dashboard page ------------------------------------------------
    "dashboard.mode_banner": {"pt": "Modo: {mode}", "en": "Mode: {mode}", "nl": "Modus: {mode}"},
    "dashboard.mode.automatic": {"pt": "Automático", "en": "Automatic", "nl": "Automatisch"},
    "dashboard.mode.gallery": {"pt": "Galeria de Expressões", "en": "Expression Gallery", "nl": "Expressiegalerij"},
    "dashboard.mode.custom": {"pt": "Personalizado", "en": "Custom", "nl": "Aangepast"},
    "dashboard.btn_automatic": {"pt": "Automático", "en": "Automatic", "nl": "Automatisch"},
    "dashboard.btn_gallery": {"pt": "Galeria", "en": "Gallery", "nl": "Galerij"},
    "dashboard.btn_custom": {"pt": "Personalizado", "en": "Custom", "nl": "Aangepast"},
    "dashboard.activity_label": {"pt": "Atividade: {act}", "en": "Activity: {act}", "nl": "Activiteit: {act}"},
    "dashboard.source": {"pt": "Fonte: {src} - {health}", "en": "Source: {src} - {health}", "nl": "Bron: {src} - {health}"},
    "dashboard.source.unknown": {"pt": "ainda sem dados", "en": "no data yet", "nl": "nog geen gegevens"},
    "dashboard.source.oauth": {"pt": "API de uso", "en": "usage endpoint", "nl": "gebruiks-endpoint"},
    "dashboard.source.msg": {"pt": "cabeçalhos de mensagem (alternativa)", "en": "message headers (fallback)", "nl": "berichtheaders (terugval)"},
    "dashboard.source.jsonl_estimate": {"pt": "estimativa local", "en": "local estimate", "nl": "lokale schatting"},
    "dashboard.health.ok": {"pt": "ok", "en": "ok", "nl": "ok"},
    "dashboard.health.deg": {"pt": "degradado", "en": "degraded", "nl": "verminderd"},
    "dashboard.health.down": {"pt": "fora do ar", "en": "down", "nl": "uitgevallen"},
    "dashboard.device.connected": {"pt": "Dispositivo: conectado", "en": "Device: connected", "nl": "Apparaat: verbonden"},
    "dashboard.device.disconnected": {"pt": "Dispositivo: não conectado", "en": "Device: not connected", "nl": "Apparaat: niet verbonden"},
    "tray.accounts": {"pt": "Contas: {list}", "en": "Accounts: {list}", "nl": "Accounts: {list}"},
    "tray.accounts.one": {"pt": "Conta: {health}", "en": "Account: {health}", "nl": "Account: {health}"},
    "tray.accounts.item": {"pt": "{label}: {health}", "en": "{label}: {health}", "nl": "{label}: {health}"},
    "settings.account_n": {"pt": "Conta {n}", "en": "Account {n}", "nl": "Account {n}"},
    "login.ok": {"pt": "login ok", "en": "login ok", "nl": "login ok"},
    "login.needed": {"pt": "login necessário", "en": "login needed", "nl": "inloggen nodig"},
    "login.stale": {"pt": "sem dados", "en": "no data", "nl": "geen gegevens"},
    "login.hint.default": {
        "pt": "Execute `claude login` (pasta de configuração {dir}).",
        "en": "Run `claude login` (config folder {dir}).",
        "nl": "Voer `claude login` uit (configuratiemap {dir}).",
    },
    "login.hint.dir": {
        "pt": "Execute `claude login` com CLAUDE_CONFIG_DIR={dir} (pasta de configuração {dir}).",
        "en": "Run `claude login` with CLAUDE_CONFIG_DIR={dir} (config folder {dir}).",
        "nl": "Voer `claude login` uit met CLAUDE_CONFIG_DIR={dir} (configuratiemap {dir}).",
    },
    "dashboard.gauge.session": {"pt": "Sessão (5h)", "en": "Session (5h)", "nl": "Sessie (5u)"},
    "dashboard.gauge.week": {"pt": "Semana (7d)", "en": "Week (7d)", "nl": "Week (7d)"},
    "dashboard.gauge.reset": {"pt": "Reset: {value}", "en": "Reset: {value}", "nl": "Reset: {value}"},
    "dashboard.gauge.reset_now": {"pt": "agora", "en": "now", "nl": "nu"},
    "dashboard.gauge.reset_dash": {"pt": "-", "en": "-", "nl": "-"},
    "dashboard.gauge.no_data": {"pt": "Sem dados", "en": "No data", "nl": "Geen gegevens"},
    "dashboard.conn.http": {
        "pt": "Servidor: http://{ip}:{port}/api/status",
        "en": "Server: http://{ip}:{port}/api/status",
        "nl": "Server: http://{ip}:{port}/api/status",
    },
    "dashboard.conn.udp": {
        "pt": "Descoberta UDP: porta {port}",
        "en": "UDP discovery: port {port}",
        "nl": "UDP-ontdekking: poort {port}",
    },
    "dashboard.setup.title": {
        "pt": "Configurar um dispositivo novo",
        "en": "Set up a new device",
        "nl": "Een nieuw apparaat instellen",
    },
    "dashboard.setup.steps": {
        "pt": "1. Ligue o dispositivo: sem credenciais WiFi, ele cria a rede ClawdIO-Setup.\n"
              "2. Conecte-se a ela pelo celular ou PC.\n"
              "3. Escolha sua rede WiFi e digite a senha.\n"
              "4. O dispositivo encontra este PC sozinho ({ip}:{port}).",
        "en": "1. Power on the device: with no WiFi credentials it creates the ClawdIO-Setup network.\n"
              "2. Connect to it with your phone or PC.\n"
              "3. Pick your WiFi network and enter the password.\n"
              "4. The device finds this PC by itself ({ip}:{port}).",
        "nl": "1. Zet het apparaat aan: zonder WiFi-gegevens maakt het het netwerk ClawdIO-Setup aan.\n"
              "2. Verbind ermee met je telefoon of pc.\n"
              "3. Kies je WiFi-netwerk en voer het wachtwoord in.\n"
              "4. Het apparaat vindt deze pc vanzelf ({ip}:{port}).",
    },
    "dashboard.mascot.idle_label": {"pt": "Ocioso", "en": "Idle", "nl": "Inactief"},

    # ---- Gallery page ----------------------------------------------------
    "gallery.title": {"pt": "Galeria de Expressões", "en": "Expression Gallery", "nl": "Expressiegalerij"},
    "gallery.btn_automatic": {"pt": "Automático", "en": "Automatic", "nl": "Automatisch"},
    "gallery.btn_automatic.tooltip": {
        "pt": "Destrava e volta ao Modo Automático",
        "en": "Unlocks and returns to Automatic Mode",
        "nl": "Ontgrendelt en keert terug naar de automatische modus",
    },
    "gallery.send_button": {"pt": "Enviar", "en": "Send", "nl": "Verstuur"},

    # ---- Custom page -------------------------------------------------------
    "custom.title": {"pt": "Modo Personalizado", "en": "Custom Mode", "nl": "Aangepaste modus"},
    "custom.fix_section": {
        "pt": "Fixar uma única expressão",
        "en": "Pin a single expression",
        "nl": "Eén expressie vastzetten",
    },
    "custom.fix_button": {"pt": "Fixar", "en": "Pin", "nl": "Vastzetten"},
    "custom.loop_section": {
        "pt": "Montar um loop configurável",
        "en": "Build a configurable loop",
        "nl": "Een instelbare lus samenstellen",
    },
    "custom.add_button": {"pt": "Adicionar >>", "en": "Add >>", "nl": "Toevoegen >>"},
    "custom.remove_button": {"pt": "<< Remover", "en": "<< Remove", "nl": "<< Verwijderen"},
    "custom.clear_button": {"pt": "Limpar", "en": "Clear", "nl": "Wissen"},
    "custom.interval_label": {
        "pt": "Intervalo (segundos):",
        "en": "Interval (seconds):",
        "nl": "Interval (seconden):",
    },
    "custom.interval_warning": {
        "pt": "Aviso: o dispositivo consulta o servidor a cada 2-5s (mais devagar "
              "dormindo) — intervalos menores podem pular expressões.",
        "en": "Warning: the device polls the server every 2-5s (slower while "
              "sleeping) — shorter intervals may skip expressions.",
        "nl": "Let op: het apparaat vraagt de server elke 2-5s op (trager tijdens slaap) — kortere intervallen kunnen expressies overslaan.",
    },
    "custom.start_loop_button": {"pt": "Iniciar loop", "en": "Start loop", "nl": "Lus starten"},
    "custom.stop_loop_button": {"pt": "Parar loop", "en": "Stop loop", "nl": "Lus stoppen"},
    "custom.unlock_button": {"pt": "Destravar", "en": "Unlock", "nl": "Ontgrendelen"},
    "custom.unlock_button.tooltip": {
        "pt": "Volta o controle para o firmware, sem iniciar o modo automático.",
        "en": "Returns control to the firmware, without starting automatic mode.",
        "nl": "Geeft de besturing terug aan de firmware, zonder de automatische modus te starten.",
    },
    "custom.empty_loop.title": {"pt": "Loop vazio", "en": "Empty loop", "nl": "Lege lus"},
    "custom.empty_loop.text": {
        "pt": "Adicione ao menos uma expressão à sequência.",
        "en": "Add at least one expression to the sequence.",
        "nl": "Voeg minstens één expressie toe aan de reeks.",
    },

    # ---- Settings page ---------------------------------------------------
    "settings.title": {"pt": "Configurações", "en": "Settings", "nl": "Instellingen"},
    "settings.language_label": {"pt": "Idioma:", "en": "Language:", "nl": "Taal:"},
    "settings.device_language_label": {"pt": "Idioma do dispositivo:", "en": "Device language:", "nl": "Taal van het apparaat:"},
    "settings.device_language.own": {
        "pt": "Usar a configuração do dispositivo",
        "en": "Use the Device's own setting",
        "nl": "Instelling van het apparaat gebruiken",
    },
    "settings.language.pt": {"pt": "Português", "en": "Português", "nl": "Português"},
    "settings.language.en": {"pt": "English", "en": "English", "nl": "English"},
    "settings.language.nl": {"pt": "Nederlands", "en": "Nederlands", "nl": "Nederlands"},
    "settings.port_label": {"pt": "Porta HTTP:", "en": "HTTP port:", "nl": "HTTP-poort:"},
    "settings.port_notice": {
        "pt": "Reinicie o ClawdIO para aplicar a nova porta.",
        "en": "Restart ClawdIO to apply the new port.",
        "nl": "Herstart ClawdIO om de nieuwe poort toe te passen.",
    },
    "settings.accounts_help": {
        "pt": "Contas Claude (máx. 2): rótulo (8 caracteres no dispositivo) e pasta de configuração. "
              "Deixe a segunda linha vazia para usar uma conta só.",
        "en": "Claude accounts (max 2): label (8 characters on the device) and config folder. "
              "Leave the second row empty to use a single account.",
        "nl": "Claude-accounts (max. 2): label (8 tekens op het apparaat) en configuratiemap. Laat de tweede rij leeg om één account te gebruiken.",
    },
    "settings.account_label_ph": {"pt": "Rótulo", "en": "Label", "nl": "Label"},
    "settings.account_dir_ph_1": {"pt": "~/.claude (padrão)", "en": "~/.claude (default)", "nl": "~/.claude (standaard)"},
    "settings.account_dir_ph_2": {"pt": "ex.: ~/.claude-work", "en": "e.g. ~/.claude-work", "nl": "bijv. ~/.claude-work"},
    "settings.poll_interval_label": {
        "pt": "Intervalo de consulta à API (segundos):",
        "en": "API polling interval (seconds):",
        "nl": "API-pollinginterval (seconden):",
    },
    "settings.token_thresholds_title": {
        "pt": "Limites de uso de tokens",
        "en": "Token usage thresholds",
        "nl": "Drempels voor tokengebruik",
    },
    "settings.token_thresholds_help": {
        "pt": "Definem em que % de uso da sessão o mascote começa a avisar. "
              "Cada limite é ajustado automaticamente para não ultrapassar o próximo.",
        "en": "Control at what session usage % the mascot starts warning you. "
              "Each threshold auto-adjusts so it never overtakes the next one.",
        "nl": "Bepalen bij welk sessiegebruik (%) de mascotte begint te waarschuwen. Elke drempel past zich automatisch aan zodat hij de volgende nooit inhaalt.",
    },
    "settings.token_warning_label": {
        "pt": "Aviso (Tokens Baixos) a partir de (%):",
        "en": "Warning (Low Tokens) from (%):",
        "nl": "Waarschuwing (weinig tokens) vanaf (%):",
    },
    "settings.token_low_label": {
        "pt": "Triste a partir de (%):",
        "en": "Sad from (%):",
        "nl": "Verdrietig vanaf (%):",
    },
    "settings.token_critical_label": {
        "pt": "Acabando a partir de (%):",
        "en": "Ending from (%):",
        "nl": "Bijna op vanaf (%):",
    },
    "settings.token_reset": {
        "pt": "Repor valores predefinidos",
        "en": "Reset to default",
        "nl": "Standaardwaarden herstellen",
    },
    "settings.token_unset": {
        "pt": "Não definido (usa o padrão do dispositivo)",
        "en": "Unset (use the Device default)",
        "nl": "Niet ingesteld (standaard van het apparaat)",
    },
    "settings.threshold.warning": {"pt": "Aviso", "en": "Warning", "nl": "Waarschuwing"},
    "settings.threshold.low": {"pt": "Triste", "en": "Sad", "nl": "Verdrietig"},
    "settings.threshold.critical": {"pt": "Acabando", "en": "Ending", "nl": "Bijna op"},
    "settings.invalid.language": {
        "pt": "Idioma do dispositivo desconhecido: {language}.",
        "en": "Unknown Device language: {language}.",
        "nl": "Onbekende apparaattaal: {language}.",
    },
    "settings.invalid.range": {
        "pt": "O limite \"{name}\" tem de estar entre {lo} e {hi}. Nada foi guardado.",
        "en": "The \"{name}\" threshold must be between {lo} and {hi}. Nothing was saved.",
        "nl": "De drempel \"{name}\" moet tussen {lo} en {hi} liggen. Niets is opgeslagen.",
    },
    "settings.invalid.order": {
        "pt": "O limite \"{a}\" tem de ser inferior ao limite \"{b}\". Nada foi guardado.",
        "en": "The \"{a}\" threshold must be lower than the \"{b}\" threshold. Nothing was saved.",
        "nl": "De drempel \"{a}\" moet lager zijn dan de drempel \"{b}\". Niets is opgeslagen.",
    },
    "settings.invalid.usb_port": {
        "pt": "Nome de porta USB inválido: {port}. Nada foi guardado.",
        "en": "Invalid USB port name: {port}. Nothing was saved.",
        "nl": "Ongeldige USB-poortnaam: {port}. Niets is opgeslagen.",
    },
    "settings.usb_title": {"pt": "Transporte USB", "en": "USB transport", "nl": "USB-transport"},
    "settings.usb_help": {
        "pt": "Envia o estado ao dispositivo por um cabo USB, sem precisar de rede. "
              "O dispositivo também tem de estar em modo USB.",
        "en": "Sends status to the device over a USB cable, with no network needed. "
              "The device must be in USB mode too.",
        "nl": "Stuurt de status via een USB-kabel naar het apparaat, zonder netwerk. "
              "Het apparaat moet ook in USB-modus staan.",
    },
    "settings.usb_enable": {
        "pt": "Enviar o estado por USB", "en": "Send status over USB", "nl": "Status via USB sturen",
    },
    "settings.usb_port_label": {"pt": "Porta:", "en": "Port:", "nl": "Poort:"},
    "settings.usb_auto": {
        "pt": "Detectar automaticamente", "en": "Auto-detect", "nl": "Automatisch detecteren",
    },
    "settings.usb_refresh": {"pt": "Atualizar", "en": "Refresh", "nl": "Vernieuwen"},
    "settings.autostart_label": {
        "pt": "Iniciar com o Windows",
        "en": "Start with Windows",
        "nl": "Starten met Windows",
    },
    "settings.tray_label": {
        "pt": "Minimizar para a bandeja ao fechar",
        "en": "Minimize to tray on close",
        "nl": "Naar het systeemvak minimaliseren bij sluiten",
    },
    "settings.about_title": {"pt": "Sobre", "en": "About", "nl": "Over"},
    "settings.about_text": {
        "pt": "ClawdIO é o painel de controle de um mascote de mesa (ESP32 + tela "
              "redonda) que reflete o uso do Claude Code em tempo real. Este app "
              "substitui o painel de terminal por uma interface gráfica, mas usa "
              "exatamente o mesmo motor por baixo: o mesmo servidor HTTP local, a "
              "mesma descoberta UDP e a mesma lógica de estado.",
        "en": "ClawdIO is the control panel for a desk mascot (ESP32 + round "
              "screen) that reflects Claude Code usage in real time. This app "
              "replaces the terminal dashboard with a graphical interface, but "
              "uses exactly the same engine underneath: the same local HTTP "
              "server, the same UDP discovery, and the same state logic.",
        "nl": "ClawdIO is het bedieningspaneel van een bureaumascotte (ESP32 + rond scherm) dat het gebruik van Claude Code in realtime weergeeft. Deze app vervangt het terminaldashboard door een grafische interface, maar gebruikt precies dezelfde motor eronder: dezelfde lokale HTTP-server, dezelfde UDP-ontdekking en dezelfde statuslogica.",
    },
    "settings.autostart_failed.title": {
        "pt": "Não foi possível alterar",
        "en": "Could not change setting",
        "nl": "Wijzigen niet gelukt",
    },
    "settings.autostart_failed.text": {
        "pt": "Não foi possível atualizar a entrada de inicialização automática "
              "do Windows no registro. Tente novamente ou execute o ClawdIO "
              "como administrador uma vez.",
        "en": "Could not update the Windows autostart entry in the registry. "
              "Try again or run ClawdIO as administrator once.",
        "nl": "De automatische opstartinstelling van Windows kon niet worden bijgewerkt in het register. Probeer het opnieuw of start ClawdIO één keer als administrator.",
    },

    # ---- Tray icon ---------------------------------------------------------
    "tray.tooltip.default": {"pt": "ClawdIO", "en": "ClawdIO", "nl": "ClawdIO"},
    "tray.tooltip.with_mode": {
        "pt": "ClawdIO — {mode}",
        "en": "ClawdIO — {mode}",
        "nl": "ClawdIO — {mode}",
    },
    "tray.tooltip.with_mode_activity": {
        "pt": "ClawdIO — {mode} — {activity}",
        "en": "ClawdIO — {mode} — {activity}",
        "nl": "ClawdIO — {mode} — {activity}",
    },
    "tray.open": {"pt": "Abrir ClawdIO", "en": "Open ClawdIO", "nl": "ClawdIO openen"},
    "tray.mode_menu": {"pt": "Modo", "en": "Mode", "nl": "Modus"},
    "tray.mode.automatic": {"pt": "Automático", "en": "Automatic", "nl": "Automatisch"},
    "tray.mode.gallery": {"pt": "Galeria", "en": "Gallery", "nl": "Galerij"},
    "tray.mode.custom": {"pt": "Personalizado", "en": "Custom", "nl": "Aangepast"},
    "tray.quit": {"pt": "Sair", "en": "Quit", "nl": "Afsluiten"},
    "tray.minimized_notice.title": {"pt": "ClawdIO", "en": "ClawdIO", "nl": "ClawdIO"},
    "tray.minimized_notice.text": {
        "pt": "ClawdIO continua rodando na bandeja.",
        "en": "ClawdIO keeps running in the tray.",
        "nl": "ClawdIO blijft draaien in het systeemvak.",
    },

    # ---- Expression labels (mirrors daemon/expressions.py's `label` field,
    # keyed by expression key; expressions.py itself is out of scope/unchanged) --
    "expr.boot": {"pt": "Inicializando (BOOT)", "en": "Booting (BOOT)", "nl": "Opstarten (BOOT)"},
    "expr.wifi_setup": {"pt": "Configurar WiFi", "en": "Wi-Fi Setup", "nl": "WiFi instellen"},
    "expr.connecting_wifi": {"pt": "Conectando WiFi", "en": "Connecting Wi-Fi", "nl": "WiFi verbinden"},
    "expr.wifi_failed": {"pt": "WiFi Falhou / Offline", "en": "Wi-Fi Failed / Offline", "nl": "WiFi mislukt / offline"},
    "expr.idle": {"pt": "Ocioso (IDLE)", "en": "Idle (IDLE)", "nl": "Inactief (IDLE)"},
    "expr.thinking": {"pt": "Pensando", "en": "Thinking", "nl": "Denken"},
    "expr.reading": {"pt": "Lendo", "en": "Reading", "nl": "Lezen"},
    "expr.working": {"pt": "Escrevendo / Trabalhando", "en": "Writing / Working", "nl": "Schrijven / werken"},
    "expr.compiling": {"pt": "Compilando", "en": "Compiling", "nl": "Compileren"},
    "expr.answer_finished": {"pt": "Resposta Pronta", "en": "Answer Ready", "nl": "Antwoord klaar"},
    "expr.low_tokens": {"pt": "Tokens Baixos (Aviso)", "en": "Low Tokens (Warning)", "nl": "Weinig tokens (waarschuwing)"},
    "expr.sad": {"pt": "Triste (Tokens Baixos)", "en": "Sad (Low Tokens)", "nl": "Verdrietig (weinig tokens)"},
    "expr.ending": {"pt": "Acabando os Tokens", "en": "Running Out of Tokens", "nl": "Tokens raken op"},
    "expr.overloaded": {"pt": "Sobrecarregado (100%)", "en": "Overloaded (100%)", "nl": "Overbelast (100%)"},
    "expr.error": {"pt": "Erro", "en": "Error", "nl": "Fout"},
    "expr.rate_limited": {"pt": "Rate Limited (429)", "en": "Rate Limited (429)", "nl": "Rate Limited (429)"},
    "expr.sleeping": {"pt": "Dormindo", "en": "Sleeping", "nl": "Slapen"},
    "expr.yawning": {"pt": "Bocejando (acordando)", "en": "Yawning (waking up)", "nl": "Gapen (wakker worden)"},
    "expr.celebration": {"pt": "Comemoração (Reset Semanal)", "en": "Celebration (Weekly Reset)", "nl": "Feest (wekelijkse reset)"},
    "expr.happy": {"pt": "Feliz", "en": "Happy", "nl": "Blij"},
    "expr.love": {"pt": "Carinho (1a msg do dia)", "en": "Love (1st message of the day)", "nl": "Liefde (eerste bericht van de dag)"},
    "expr.cool": {"pt": "Estiloso (sorte)", "en": "Cool (lucky trigger)", "nl": "Stoer (geluksmoment)"},
}


class _I18nRegistry(QObject):
    """Singleton holding the current language + the language_changed signal."""

    language_changed = pyqtSignal(str)

    def __init__(self):
        super().__init__()
        self.current_language = DEFAULT_LANGUAGE

    def set_language(self, code):
        code = code if code in SUPPORTED_LANGUAGES else DEFAULT_LANGUAGE
        if code == self.current_language:
            return
        self.current_language = code
        self.language_changed.emit(code)


registry = _I18nRegistry()


def set_language(code):
    """Updates the current language and fires i18n.registry.language_changed
    for every widget that connected to it. Does nothing (no signal fired) if
    `code` is already the current language."""
    registry.set_language(code)


def get_language():
    return registry.current_language


def tr(key, **kwargs):
    """Looks up STRINGS[key][current_language], falling back to English if the
    key exists but has no entry for the current language, and to the raw key
    wrapped as "[missing:key]" if the key doesn't exist at all. Never raises
    on a lookup — this is UI text, a missing translation should be visibly
    obvious but not fatal. Supports str.format(**kwargs) interpolation."""
    entry = STRINGS.get(key)
    if entry is None:
        return f"[missing:{key}]"
    text = entry.get(registry.current_language)
    if text is None:
        text = entry.get(DEFAULT_LANGUAGE, f"[missing:{key}]")
    if kwargs:
        try:
            return text.format(**kwargs)
        except (KeyError, IndexError):
            return text
    return text


def tr_expr_label(expr):
    """Translates an expression dict's label via expr.<key>, falling back to
    the raw expressions.py label if no expr.<key> translation exists (so
    nothing ever goes blank for a key we didn't anticipate)."""
    key = f"expr.{expr['key']}"
    if key not in STRINGS:
        return expr["label"]
    return tr(key)
