#!/usr/bin/env python3
"""Desktop test player for a HUB75 receiver. Queue and controls are session-only."""
import sys
from ipaddress import IPv4Address
from pathlib import Path

from PyQt5.QtCore import Qt, QSize, QTimer, QRect, QStandardPaths
from PyQt5.QtGui import QColor, QFont, QIcon, QImage, QPainter, QPixmap, QKeySequence
from PyQt5.QtWidgets import (
    QApplication, QAbstractItemView, QCheckBox, QComboBox, QFileDialog, QFrame, QHBoxLayout,
    QLabel, QLineEdit, QListWidget, QListWidgetItem, QPushButton, QShortcut, QSlider,
    QSpinBox, QSplitter, QStyle, QStyledItemDelegate, QVBoxLayout, QWidget,
)

from player_engine import MODES, Playback, SIZE

GREEN = "#64e1bb"
WHITE = "#ecf1f6"
DIM = "#99a9bb"
ICONS = {
    "play": "M6 4L19 12 6 20Z", "pause": "M6 4H10V20H6ZM14 4H18V20H14Z",
    "stop": "M5 5H19V19H5Z", "next": "M5 5L16 12 5 19ZM17 5H19V19H17Z",
    "previous": "M19 5L8 12 19 19ZM5 5H7V19H5Z",
    "up": "M5 15L12 8 19 15", "down": "M5 9L12 16 19 9",
    "add": "M12 4V20M4 12H20", "remove": "M6 6L18 18M6 18L18 6",
    "volume": "M3 9H7L12 5V19L7 15H3ZM16 9Q19 12 16 15M19 6Q25 12 19 18",
    "mute": "M3 9H7L12 5V19L7 15H3ZM16 9L22 15M22 9L16 15",
    "loop": "M18 3L21 6 18 9M21 6H8Q3 6 3 11M6 21L3 18 6 15M3 18H16Q21 18 21 13",
}


def icon(name, color=WHITE):
    fill = color if name in ("play", "pause", "stop", "previous", "next") else "none"
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 24 24">'
           f'<path d="{ICONS[name]}" fill="{fill}" stroke="{color}" stroke-width="1.8" '
           'stroke-linejoin="round" stroke-linecap="round"/></svg>')
    image = QPixmap()
    image.loadFromData(svg.encode(), "SVG")
    return QIcon(image)


def button(name, tip, action, text="", kind=""):
    b = QPushButton(text)
    b.setToolTip(tip)
    b.setAccessibleName(tip)
    b.setObjectName(kind)
    if name:
        b.setIcon(icon(name, "#101b20" if kind == "primary" else WHITE))
    b.setIconSize(QSize(19, 19))
    b.clicked.connect(action)
    b.setFocusPolicy(Qt.NoFocus)
    return b


def label(text, kind=""):
    widget = QLabel(text)
    widget.setTextFormat(Qt.PlainText)
    widget.setObjectName(kind)
    return widget


def row(parent, spacing=8):
    layout = QHBoxLayout()
    layout.setSpacing(spacing)
    parent.addLayout(layout)
    return layout


class Slider(QSlider):
    def mousePressEvent(self, event):
        if event.button() == Qt.LeftButton:
            self.setSliderDown(True)
            self.mouseMoveEvent(event)
        else:
            super().mousePressEvent(event)

    def mouseMoveEvent(self, event):
        if self.isSliderDown():
            self.setSliderPosition(QStyle.sliderValueFromPosition(
                self.minimum(), self.maximum(), event.x() - 6, self.width() - 12))

    def mouseReleaseEvent(self, event):
        self.setSliderDown(False)


def slider(maximum, value):
    control = Slider(Qt.Horizontal)
    control.setRange(0, maximum)
    control.setValue(value)
    control.setFocusPolicy(Qt.NoFocus)
    return control


def clock(seconds):
    minutes, seconds = divmod(int(seconds), 60)
    return f"{minutes // 60}:{minutes % 60:02}:{seconds:02}" if minutes >= 60 else f"{minutes:02}:{seconds:02}"


class Preview(QWidget):
    def __init__(self):
        super().__init__()
        self.setMinimumSize(384, 192)
        self.frame = None
        self.prompt = "Drop videos here or add files"

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor("#070a0e"))
        w, h = SIZE
        scale = min(self.width() / w, self.height() / h)
        width, height = round(w * scale), round(h * scale)
        r = QRect((self.width()-width)//2, (self.height()-height)//2, width, height)
        if self.frame:
            image = QImage(self.frame, w, h, w * 3, QImage.Format_RGB888)
            painter.drawImage(r, image)
        else:
            painter.setPen(QColor("#233039"))
            for y in range(h):
                for x in range(w):
                    painter.drawPoint(round(r.x()+(x+.5)*scale), round(r.y()+(y+.5)*scale))
            painter.setPen(QColor(DIM))
            painter.drawText(r, Qt.AlignCenter, self.prompt)


class TrackDelegate(QStyledItemDelegate):
    def sizeHint(self, option, index):
        return QSize(120, 56)

    def paint(self, painter, option, index):
        painter.save()
        r = option.rect.adjusted(1, 2, -1, -2)
        active = index.data(Qt.UserRole)
        if option.state & QStyle.State_Selected or active:
            painter.setBrush(QColor("#1b3937" if active else "#293443"))
            painter.setPen(Qt.NoPen)
            painter.drawRoundedRect(r, 6, 6)
        path = Path(index.data())
        painter.setPen(QColor(GREEN if active else DIM))
        painter.drawText(r.adjusted(10, 0, 0, 0), Qt.AlignVCenter, f"{index.row()+1:02}")
        painter.setFont(QFont("Lato", 10, QFont.Bold))
        painter.setPen(QColor(GREEN if active else WHITE))
        text = painter.fontMetrics().elidedText(path.stem, Qt.ElideMiddle, r.width()-53)
        painter.drawText(r.left()+40, r.top()+22, text)
        painter.setFont(QFont("Lato", 9))
        painter.setPen(QColor(DIM))
        painter.drawText(r.left()+40, r.top()+41, path.suffix[1:].upper())
        painter.restore()


class Player(QWidget):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("HUB75  ·  Video player")
        self.resize(1040, 650)
        self.setAcceptDrops(True)
        self.engine = Playback()
        self.engine.ended.connect(self.advance)
        self.engine.failed.connect(self.failure)
        self.current = None
        self.duration = 0
        self.folder = QStandardPaths.writableLocation(QStandardPaths.MoviesLocation)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(22, 18, 22, 16)
        layout.setSpacing(16)
        header = row(layout, 12)
        header.addWidget(label("HUB75", "brand"))
        header.addWidget(label("Video player", "heading"))
        header.addStretch()
        header.addWidget(label("Receiver", "dim"))
        self.host = QLineEdit("192.168.1.142")
        self.host.setFixedWidth(144)
        self.host.setToolTip("Panel IPv4 address")
        header.addWidget(self.host)
        header.addWidget(label("Start universe", "dim"))
        self.first = QSpinBox()
        self.first.setRange(1, 63987)
        self.first.setButtonSymbols(QSpinBox.NoButtons)
        self.first.setFixedWidth(76)
        header.addWidget(self.first)
        self.send = QCheckBox("Send to panel")
        self.send.setChecked(True)
        self.send.toggled.connect(self.configure)
        header.addWidget(self.send)

        split = QSplitter()
        split.setChildrenCollapsible(False)
        layout.addWidget(split, 1)
        stage = QWidget()
        split.addWidget(stage)
        left = QVBoxLayout(stage)
        left.setContentsMargins(0, 0, 16, 0)
        left.setSpacing(12)
        self.preview = Preview()
        left.addWidget(self.preview, 1)
        info = row(left)
        self.title = label("No video selected", "heading")
        self.title.setMinimumWidth(0)
        self.title.setSizePolicy(self.title.sizePolicy().Ignored, self.title.sizePolicy().Preferred)
        info.addWidget(self.title, 1)
        self.details = label("64 × 32", "dim")
        info.addWidget(self.details)
        timeline = row(left, 12)
        self.elapsed = label("00:00", "time")
        self.total = label("00:00", "time")
        self.seek = slider(10000, 0)
        self.seek.setEnabled(False)
        self.seek.sliderReleased.connect(self.seek_to)
        self.seek.actionTriggered.connect(self.seek_step)
        timeline.addWidget(self.elapsed)
        timeline.addWidget(self.seek, 1)
        timeline.addWidget(self.total)
        transport = row(left)
        self.back = button("previous", "Previous", lambda: self.skip(-1))
        self.play = button("play", "Play or pause (Space)", self.toggle, kind="primary")
        self.play.setFixedSize(48, 44)
        self.forward = button("next", "Next", self.advance)
        self.stop_btn = button("stop", "Stop and clear panel", self.stop)
        for b in (self.back, self.play, self.forward, self.stop_btn):
            transport.addWidget(b)
        transport.addStretch()
        self.mute = button("volume", "Mute local audio", self.audio)
        self.mute.setCheckable(True)
        self.volume = slider(100, 50)
        self.volume.setToolTip("Local audio volume")
        self.volume.setMaximumWidth(135)
        self.volume.valueChanged.connect(self.audio)
        transport.addWidget(self.mute)
        transport.addWidget(self.volume)
        self.percent = label("50%", "dim")
        self.percent.setFixedWidth(44)
        transport.addWidget(self.percent)
        levels = row(left, 12)
        levels.addWidget(label("Aspect", "dim"))
        self.aspect = QComboBox()
        self.aspect.addItems(MODES)
        self.aspect.setCurrentText(self.engine.mode)
        self.aspect.setToolTip("Default crops to fill. H fit matches width. V fit matches height. "
                               "Scale stretches to the panel and allows zoom.")
        levels.addWidget(self.aspect)
        self.scale = QSpinBox()
        self.scale.setRange(25, 300)
        self.scale.setSuffix("%")
        self.scale.setValue(100)
        self.scale.setSingleStep(5)
        self.scale.setToolTip("Zoom around the center of the panel")
        self.scale.setVisible(False)
        levels.addWidget(self.scale)
        self.aspect.currentTextChanged.connect(self.framing)
        self.scale.valueChanged.connect(self.framing)
        levels.addSpacing(6)
        levels.addWidget(label("Panel level", "dim"))
        self.level = slider(100, 35)
        self.level.setToolTip("Scale outgoing RGB values before the receiver brightness limit")
        self.level.valueChanged.connect(self.brightness)
        levels.addWidget(self.level)
        self.level_text = label("35%", "dim")
        self.level_text.setFixedWidth(44)
        levels.addWidget(self.level_text)

        side = QFrame()
        side.setObjectName("side")
        side.setMinimumWidth(305)
        split.addWidget(side)
        split.setSizes([660, 340])
        right = QVBoxLayout(side)
        right.setContentsMargins(14, 15, 14, 12)
        heading = row(right)
        self.count = label("Queue", "heading")
        heading.addWidget(self.count)
        heading.addStretch()
        heading.addWidget(button("add", "Add videos (Ctrl+O)", self.choose, " Add files", "primary"))
        self.queue = QListWidget()
        self.queue.setItemDelegate(TrackDelegate(self.queue))
        self.queue.setDragDropMode(QAbstractItemView.InternalMove)
        self.queue.setDefaultDropAction(Qt.MoveAction)
        self.queue.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        self.queue.itemActivated.connect(self.start)
        self.queue.currentRowChanged.connect(self.buttons)
        self.queue.model().rowsMoved.connect(self.buttons)
        right.addWidget(self.queue, 1)
        actions = row(right, 4)
        self.up = button("up", "Move up", lambda: self.move_track(-1))
        self.down = button("down", "Move down", lambda: self.move_track(1))
        self.remove = button("remove", "Remove selected (Delete)", self.delete)
        self.clear = button(None, "Clear queue and stop", self.clear_all, "Clear")
        self.loop = button("loop", "Repeat queue", self.buttons, " Repeat")
        self.loop.setCheckable(True)
        for b in (self.up, self.down, self.remove, self.clear):
            actions.addWidget(b)
        actions.addStretch()
        actions.addWidget(self.loop)
        self.status = label("Ready", "dim")
        self.status.setMinimumWidth(0)
        self.status.setWordWrap(True)
        layout.addWidget(self.status)
        for key, fn in (("Ctrl+O", self.choose), ("Space", self.toggle), ("Delete", self.delete),
                        ("Ctrl+Right", self.advance), ("Ctrl+Left", lambda: self.skip(-1))):
            QShortcut(QKeySequence(key), self.queue if key == "Delete" else self, fn,
                      context=Qt.WidgetShortcut if key == "Delete" else Qt.WindowShortcut)
        self.tick = QTimer(self)
        self.tick.timeout.connect(self.refresh)
        self.engine.frame_ready.connect(self.update_preview)
        self.buttons()

    def choose(self):
        files, _ = QFileDialog.getOpenFileNames(self, "Add videos", self.folder,
            "Videos (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.ts *.mpg *.mpeg *.wmv);;All files (*)")
        self.add(files)

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls():
            event.acceptProposedAction()

    def dropEvent(self, event):
        self.add([u.toLocalFile() for u in event.mimeData().urls()])
        event.acceptProposedAction()

    def add(self, files):
        first = self.queue.count()
        for file in files:
            path = Path(file)
            if path.is_file():
                item = QListWidgetItem(str(path.absolute()))
                item.setToolTip(item.text())
                self.queue.addItem(item)
                self.folder = str(path.parent)
        if self.queue.count() > first and self.queue.currentRow() < 0:
            self.queue.setCurrentRow(first)
        self.buttons()

    def buttons(self, *_):
        n, i = self.queue.count(), self.queue.currentRow()
        self.count.setText(f"Queue  ·  {n}")
        if not self.current:
            self.preview.prompt = "Press Space to play" if n else "Drop videos here or add files"
            self.preview.update()
            self.title.setText(Path(self.queue.item(i).text()).name if i >= 0 else "No video selected")
        self.up.setEnabled(i > 0)
        self.down.setEnabled(0 <= i < n - 1)
        self.remove.setEnabled(i >= 0)
        self.clear.setEnabled(n > 0)
        self.back.setEnabled(n > 0)
        self.forward.setEnabled(n > 0)
        self.stop_btn.setEnabled(self.current is not None)

    def move_track(self, step):
        i = self.queue.currentRow()
        if 0 <= i+step < self.queue.count():
            item = self.queue.takeItem(i)
            self.queue.insertItem(i+step, item)
            self.queue.setCurrentRow(i+step)
            self.buttons()

    def delete(self):
        i = self.queue.currentRow()
        if i >= 0:
            if self.current is self.queue.item(i):
                self.stop()
            self.queue.takeItem(i)
            self.buttons()

    def clear_all(self):
        self.stop()
        self.queue.clear()
        self.buttons()

    def configure(self):
        out = self.engine.output
        if self.send.isChecked():
            try:
                host = IPv4Address(self.host.text().strip())
                if host.is_multicast or host.is_unspecified or int(host) == 0xffffffff:
                    raise ValueError()
            except ValueError:
                self.send.setChecked(False)
                self.status.setText("Enter a unicast IPv4 address or leave Send to panel off.")
                return False
            out.target = (str(host), self.first.value())
        else:
            out.target = None
        out.wake.set()
        for field in (self.host, self.first):
            field.setEnabled(not (self.current and self.send.isChecked()))
        return True

    def audio(self):
        self.engine.set_audio(self.volume.value()/100, self.mute.isChecked())
        self.percent.setText(f"{self.volume.value()}%")
        self.mute.setIcon(icon("mute" if self.mute.isChecked() else "volume"))

    def framing(self):
        mode = self.aspect.currentText()
        self.scale.setVisible(mode == "Scale")
        self.engine.set_framing(mode, self.scale.value())

    def brightness(self):
        self.engine.output.brightness(self.level.value())
        self.level_text.setText(f"{self.level.value()}%")

    def start(self, item):
        if not item or not self.configure():
            return
        if self.current:
            self.current.setData(Qt.UserRole, False)
        self.current = item
        item.setData(Qt.UserRole, True)
        self.queue.setCurrentItem(item)
        self.host.setEnabled(not self.send.isChecked())
        self.first.setEnabled(not self.send.isChecked())
        self.tick.start(100)
        self.title.setToolTip(item.text())
        self.status.clear()
        self.engine.load(Path(item.text()))
        self.play.setIcon(icon("pause", "#101b20"))
        self.buttons()

    def toggle(self):
        if self.current:
            self.engine.pause()
            self.play.setIcon(icon("play" if self.engine.paused else "pause", "#101b20"))
        elif self.queue.count():
            self.start(self.queue.currentItem() or self.queue.item(0))
        else:
            self.choose()

    def skip(self, step):
        n = self.queue.count()
        if not n:
            return
        i = self.queue.row(self.current) if self.current else self.queue.currentRow()
        self.start(self.queue.item((i + step) % n))

    def advance(self):
        if self.current and self.queue.row(self.current) == self.queue.count()-1 and not self.loop.isChecked():
            self.stop()
            self.queue.setCurrentRow(0)
        else:
            self.skip(1)

    def stop(self):
        self.tick.stop()
        self.engine.stop()
        self.update_preview()
        if self.current:
            self.current.setData(Qt.UserRole, False)
        self.current = None
        self.host.setEnabled(True)
        self.first.setEnabled(True)
        self.play.setIcon(icon("play", "#101b20"))
        self.title.setToolTip("")
        self.refresh()
        self.status.setText("Ready")
        self.buttons()

    def failure(self, error):
        self.stop()
        self.status.setText(error)

    def seek_to(self):
        self.engine.seek(self.duration * self.seek.sliderPosition() / self.seek.maximum())

    def seek_step(self, action):
        if action != self.seek.SliderMove and not self.seek.isSliderDown():
            self.seek_to()

    def update_preview(self):
        out = self.engine.output
        if self.preview.frame is not out.frame:
            self.preview.frame = out.frame
            self.preview.update()

    def refresh(self):
        out = self.engine.output
        pos, self.duration = self.engine.position()
        self.seek.setEnabled(self.duration > 0)
        if self.seek.isSliderDown():
            pos = self.duration * self.seek.sliderPosition() / self.seek.maximum()
        else:
            self.seek.setValue(round(self.seek.maximum()*pos/self.duration) if self.duration else 0)
        self.elapsed.setText(clock(pos))
        self.total.setText(clock(self.duration))
        if self.current:
            name = Path(self.current.text()).name
            self.title.setText(self.title.fontMetrics().elidedText(name, Qt.ElideMiddle, self.title.width()))
            self.details.setText(f"64 × 32    {self.engine.fps:g} fps")
            state = "Paused" if self.engine.paused else "Playing"
            dest = f"sACN   ·   Universes {self.first.value()}–{self.first.value()+12}" if out.target else "Local preview"
            self.status.setText(out.error or f"{state}    /    {dest}")
        else:
            self.details.setText("64 × 32")

    def closeEvent(self, event):
        self.tick.stop()
        self.engine.close()
        super().closeEvent(event)


STYLE = """
QWidget { color: #ecf1f6; }
Player { background: #10151d; }
QFrame#side { background: #19212c; border-radius: 10px; }
QLabel#heading { font-size: 18px; font-weight: bold; }
QLabel#brand { font-size: 19px; font-weight: bold; color: #64e1bb; }
QLabel#dim { color: #99a9bb; }
QLabel#time { font: 13px monospace; }
QComboBox QAbstractItemView { background: #293443; selection-background-color: #246655; }
QPushButton, QLineEdit, QSpinBox, QComboBox {
 background: #293443; border: none; border-radius: 6px;
 min-height: 34px; min-width: 22px; padding: 0 8px;
}
QLineEdit, QSpinBox { background: #1c2632; selection-background-color: #247761; }
QPushButton:hover { background: #3a4b60; }
QPushButton:checked, QPushButton:pressed { background: #246655; }
QPushButton:disabled { color: #728193; background: #202934; }
QPushButton#primary { background: #64e1bb; color: #101b20; font-weight: bold; }
QPushButton#primary:hover { background: #95f6d8; }
QPushButton#primary:pressed { background: #3db38e; }
QListWidget { background: transparent; border: none; outline: none; }
QSplitter::handle { background: transparent; }
QSlider { min-height: 20px; }
QSlider::groove:horizontal { background: #354458; height: 4px; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #64e1bb; border-radius: 2px; }
QSlider::handle:horizontal { background: #ecf1f6; width: 12px; margin: -4px 0; border-radius: 6px; }
QSlider::handle:horizontal:disabled { background: #354458; }
QScrollBar:vertical { width: 8px; background: transparent; }
QScrollBar::handle:vertical { background: #455569; border-radius: 4px; min-height: 22px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
"""


if __name__ == "__main__":
    app = QApplication(sys.argv[:1])
    app.setStyle("Fusion")
    app.setFont(QFont("Lato", 11))
    app.setStyleSheet(STYLE)
    app.setWindowIcon(icon("play", GREEN))
    window = Player()
    window.add(sys.argv[1:])
    window.show()
    sys.exit(app.exec_())
