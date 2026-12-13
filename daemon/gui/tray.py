"""
System tray icon + menu. Talks only to DaemonController (never imports
the flat daemon-core modules directly) and to MainWindow for show/raise.
"""

import os

from PyQt6.QtCore import QRectF, Qt
from PyQt6.QtGui import QAction, QActionGroup, QColor, QIcon, QPainter, QPixmap
from PyQt6.QtWidgets import QApplication, QMenu, QSystemTrayIcon

from gui import i18n
from gui import paths as gui_paths
from gui import status as gui_status
from gui.controller import DaemonController

ICON_ICO = gui_paths.icon_path()
FALLBACK_PNG = os.path.join(gui_paths.imgs_dir(), "expr_idle.png")

_MODE_KEY_TO_I18N = {
    DaemonController.MODE_AUTOMATIC: "tray.mode.automatic",
    DaemonController.MODE_GALLERY: "tray.mode.gallery",
    DaemonController.MODE_CUSTOM: "tray.mode.custom",
}


def _mode_label(mode_key):
    i18n_key = _MODE_KEY_TO_I18N.get(mode_key)
    return i18n.tr(i18n_key) if i18n_key else mode_key


def _load_icon():
    if os.path.isfile(ICON_ICO):
        icon = QIcon(ICON_ICO)
        if not icon.isNull():
            return icon
    if os.path.isfile(FALLBACK_PNG):
        icon = QIcon(FALLBACK_PNG)
        if not icon.isNull():
            return icon
    return QIcon()


_DOT_COLORS = {"green": "#3fb950", "amber": "#e3a008", "grey": "#8b949e"}
_ICON_SIZE = 64


def _icon_with_dot(base, color_name):
    """The base icon with a small status dot in its bottom-right corner."""
    pixmap = base.pixmap(_ICON_SIZE, _ICON_SIZE)
    if pixmap.isNull():
        pixmap = QPixmap(_ICON_SIZE, _ICON_SIZE)
        pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    d = pixmap.width() * 0.42
    rect = QRectF(pixmap.width() - d, pixmap.height() - d, d, d)
    painter.setBrush(QColor(_DOT_COLORS[color_name]))
    painter.setPen(QColor("#0d1117"))
    painter.drawEllipse(rect)
    painter.end()
    return QIcon(pixmap)


class TrayIcon(QSystemTrayIcon):
    def __init__(self, controller: DaemonController, main_window, app: QApplication, parent=None):
        base_icon = _load_icon()
        super().__init__(_icon_with_dot(base_icon, "grey"), parent)
        self._base_icon = base_icon
        self.controller = controller
        self.main_window = main_window
        self.app = app

        # Last known state, kept so the tooltip can be re-rendered on a
        # language switch without waiting for the next poll tick.
        self._last_state = {}
        self._connected = False
        self._dot = None

        menu = QMenu()

        self._open_action = QAction(menu)
        self._open_action.triggered.connect(self._open_main_window)
        menu.addAction(self._open_action)

        menu.addSeparator()

        self._mode_menu = QMenu(menu)
        self._mode_group = QActionGroup(self._mode_menu)
        self._mode_group.setExclusive(True)
        self._mode_actions = {}
        for mode_key in _MODE_KEY_TO_I18N:
            action = QAction(self._mode_menu, checkable=True)
            action.triggered.connect(lambda _checked, m=mode_key: self._quick_switch(m))
            self._mode_group.addAction(action)
            self._mode_menu.addAction(action)
            self._mode_actions[mode_key] = action
        menu.addMenu(self._mode_menu)

        menu.addSeparator()

        self._quit_action = QAction(menu)
        self._quit_action.triggered.connect(self._quit)
        menu.addAction(self._quit_action)

        self.setContextMenu(menu)
        self.activated.connect(self._on_activated)

        controller.stateChanged.connect(self._on_state_changed)
        controller.modeChanged.connect(self._on_mode_changed)
        i18n.registry.language_changed.connect(self.retranslate_ui)

        self.retranslate_ui()
        self._on_mode_changed(controller.current_mode)

        self.show()

    # ------------------------------------------------------------------
    def retranslate_ui(self):
        self._open_action.setText(i18n.tr("tray.open"))
        self._mode_menu.setTitle(i18n.tr("tray.mode_menu"))
        for mode_key, action in self._mode_actions.items():
            action.setText(_mode_label(mode_key))
        self._quit_action.setText(i18n.tr("tray.quit"))
        # Re-render whatever tooltip variant was last shown, in the new language.
        self._refresh_tooltip()

    def _refresh_tooltip(self):
        self.setToolTip(gui_status.tooltip(self._last_state, self._connected))
        dot = gui_status.dot_color(self._connected, gui_status.overall_health(self._last_state))
        if dot != self._dot:
            self._dot = dot
            self.setIcon(_icon_with_dot(self._base_icon, dot))

    def _on_activated(self, reason):
        if reason in (QSystemTrayIcon.ActivationReason.Trigger,
                      QSystemTrayIcon.ActivationReason.DoubleClick):
            self._open_main_window()

    def _open_main_window(self):
        self.main_window.show()
        self.main_window.raise_()
        self.main_window.activateWindow()

    def _quick_switch(self, mode_key):
        if mode_key == DaemonController.MODE_AUTOMATIC:
            self.main_window.switch_to_automatic()
        elif mode_key == DaemonController.MODE_GALLERY:
            self.main_window.switch_to_gallery_tab()
        elif mode_key == DaemonController.MODE_CUSTOM:
            self.main_window.switch_to_custom_tab()

    def _on_mode_changed(self, mode_key):
        action = self._mode_actions.get(mode_key)
        if action is not None:
            action.setChecked(True)
        self._refresh_tooltip()

    def _on_state_changed(self, state):
        self._last_state = state
        self._connected = bool(state.get("device_connected"))
        self._refresh_tooltip()

    def _quit(self):
        self.controller.shutdown()
        self.hide()
        self.app.quit()
