#!/usr/bin/env python3
"""Desktop test player for a HUB75 receiver. Queue and controls are session-only."""
import json
import sys
from ipaddress import IPv4Address
from pathlib import Path

from PyQt5.QtCore import Qt, QSize, QTimer, QRect, QStandardPaths, QUrl, pyqtSignal
from PyQt5.QtNetwork import QNetworkAccessManager, QNetworkRequest
from PyQt5.QtGui import QColor, QFont, QIcon, QImage, QPainter, QPixmap, QKeySequence, QPen, QRegion, QTransform
from PyQt5.QtWidgets import (
    QApplication, QAbstractItemView, QCheckBox, QComboBox, QFileDialog, QFrame, QHBoxLayout,
    QLabel, QLineEdit, QListWidget, QListWidgetItem, QPushButton, QShortcut, QSlider,
    QSpinBox, QSplitter, QStyle, QStyledItemDelegate, QVBoxLayout, QWidget,
)

from animate import SIZE, STACK, receiver_layout, universe_count
from player_engine import MODES, NO_CROP, Playback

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


class CropView(QWidget):
    """Select a new region, or drag inside the current selection to move it."""
    changed = pyqtSignal(tuple)

    def __init__(self, engine):
        super().__init__()
        self.engine = engine
        self.setMinimumSize(170, 140)
        self.setCursor(Qt.CrossCursor)
        self.drag = None
        self.bounds = QRect()
        self.setToolTip("Drag to crop. Drag inside the crop to move it. Double-click to reset.")

    def paintEvent(self, event):
        p = QPainter(self)
        p.fillRect(self.rect(), QColor("#070a0e"))
        source = self.engine.source
        if not source:
            self.bounds = QRect()
            p.setPen(QColor(DIM))
            p.drawText(self.rect(), Qt.AlignCenter, "Play a video to crop")
            return
        image, ratio = source
        aspect = image.width * ratio / image.height
        w = min(self.width(), round(self.height() * aspect))
        h = round(w / aspect)
        r = self.bounds = QRect((self.width()-w)//2, (self.height()-h)//2, w, h)
        rgb = image.tobytes()
        p.drawImage(r, QImage(rgb, image.width, image.height, image.width * 3, QImage.Format_RGB888))
        left, top, right, bottom = self.engine.crop
        box = r.adjusted(round(left*w/100), round(top*h/100), -round(right*w/100), -round(bottom*h/100))
        p.setClipRegion(QRegion(r).subtracted(QRegion(box)))
        p.fillRect(r, QColor(0, 0, 0, 165))
        p.setClipping(False)
        p.setPen(QPen(QColor(GREEN), 2))
        p.drawRect(box.adjusted(1, 1, -1, -1))

    def point(self, event):
        r = self.bounds
        return tuple(max(0, min(100, round(100 * d / n))) for d, n in
                     ((event.x()-r.x(), r.width()), (event.y()-r.y(), r.height())))

    def mousePressEvent(self, event):
        if event.button() != Qt.LeftButton or not self.bounds.contains(event.pos()):
            return
        x, y = self.point(event)
        crop = self.engine.crop
        l, t, r, b = crop
        move = crop != NO_CROP and l < x < 100-r and t < y < 100-b
        self.drag = x, y, crop, move

    def mouseMoveEvent(self, event):
        if not self.drag or self.bounds.isEmpty():
            return
        x, y = self.point(event)
        x0, y0, (l, t, r, b), move = self.drag
        if move:
            dx, dy = max(-l, min(r, x-x0)), max(-t, min(b, y-y0))
            self.changed.emit((l+dx, t+dy, r-dx, b-dy))
        elif abs(x-x0) >= 5 and abs(y-y0) >= 5:
            self.changed.emit((min(x, x0), min(y, y0), 100-max(x, x0), 100-max(y, y0)))

    def mouseReleaseEvent(self, event):
        self.mouseMoveEvent(event)
        self.drag = None

    def mouseDoubleClickEvent(self, event):
        self.drag = None
        self.changed.emit(NO_CROP)


def panel_order(wiring):
    """Physical chain order only. The receiver rotates and packs the tiles."""
    if type(wiring) is not int or not 0 <= wiring <= 15:
        return ()
    positions = ("Left", "Right") if wiring & 8 else ("Top", "Bottom")
    return positions[::-1] if wiring & 1 else positions


class Preview(QWidget):
    def __init__(self):
        super().__init__()
        self.setMinimumSize(150, 192)
        self.rotation = 0
        self.panel_size = SIZE
        self.order = ()
        self.frame = None
        self.prompt = "Drop videos here or add files"

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor("#070a0e"))
        w, h = self.panel_size[::-1] if self.rotation else self.panel_size
        scale = min(self.width() / w, self.height() / h)
        width, height = round(w * scale), round(h * scale)
        r = QRect((self.width()-width)//2, (self.height()-height)//2, width, height)
        if self.frame and len(self.frame) == w * h * 3:
            image = QImage(self.frame, *self.panel_size, self.panel_size[0] * 3, QImage.Format_RGB888)
            if self.rotation:
                image = image.transformed(QTransform().rotate(self.rotation))
            painter.drawImage(r, image)
        else:
            painter.setPen(QColor("#233039"))
            for y in range(h):
                for x in range(w):
                    painter.drawPoint(round(r.x()+(x+.5)*scale), round(r.y()+(y+.5)*scale))
            if self.panel_size == STACK and self.order and width >= 190:
                # Draw guides only on the empty preview, never over video.
                for number, position in enumerate(self.order, 1):
                    tile = QRect(r)
                    if position in ("Left", "Right"):
                        tile.setWidth(width // 2)
                        if position == "Right":
                            tile.moveRight(r.right())
                    else:
                        tile.setHeight(height // 2)
                        if position == "Bottom":
                            tile.moveBottom(r.bottom())
                    painter.setPen(QColor("#34564f"))
                    painter.drawRoundedRect(tile.adjusted(2, 2, -3, -3), 6, 6)
                    painter.setPen(QColor(GREEN))
                    painter.drawText(tile.adjusted(12, 10, -6, -6), Qt.AlignLeft | Qt.AlignTop,
                                     f"{number}  {position}")
                prompt = painter.fontMetrics().boundingRect(self.rect(), Qt.AlignCenter | Qt.TextWordWrap, self.prompt)
                painter.fillRect(prompt.adjusted(-10, -6, 10, 6), QColor("#070a0e"))
            painter.setPen(QColor(DIM))
            painter.drawText(self.rect(), Qt.AlignCenter | Qt.TextWordWrap, self.prompt)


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
        self.resize(1080, 730)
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
        self.network = QNetworkAccessManager(self)
        self.lookup = None
        self.host.textChanged.connect(self.clear_order)
        self.detect = button(None, "Read the receiver's size, panel order and first universe", self.detect_panel, "Detect")
        header.addWidget(self.detect)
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
        views = QHBoxLayout()
        left.addLayout(views, 1)
        self.crop_view = CropView(self.engine)
        self.crop_view.changed.connect(self.set_crop)
        self.crop_view.hide()
        views.addWidget(self.crop_view, 3)
        self.preview = Preview()
        views.addWidget(self.preview, 2)
        self.crop_controls = QWidget()
        edges = QHBoxLayout(self.crop_controls)
        edges.setContentsMargins(0, 0, 0, 0)
        edges.setSpacing(6)
        self.edges = []
        for name in ("Left", "Top", "Right", "Bottom"):
            field = QSpinBox()
            field.setAccessibleName(name + " crop")
            field.setRange(0, 95)
            field.setSuffix("%")
            field.setFixedWidth(70)
            field.valueChanged.connect(self.framing)
            self.edges.append(field)
            edges.addWidget(label(name, "dim"))
            edges.addWidget(field)
        edges.addStretch()
        edges.addWidget(button(None, "Remove all cropping", lambda: self.set_crop(NO_CROP), "Reset"))
        left.addWidget(self.crop_controls)
        self.crop_controls.hide()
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
        levels.addStretch()
        levels.addWidget(label("Panel", "dim"))
        self.orientation = QComboBox()
        for text, degrees in (("Landscape", 0), ("Portrait CW", 90), ("Portrait CCW", -90)):
            self.orientation.addItem(text, degrees)
        self.orientation.addItem("64 × 64 dual", 0)
        self.orientation.setToolTip("Match the physical orientation or select two 64 × 32 panels in a square")
        self.orientation.currentIndexChanged.connect(self.framing)
        levels.addWidget(self.orientation)
        self.crop_button = button(None, "Show or hide the source crop editor", self.edit_crop, "Crop")
        self.crop_button.setCheckable(True)
        levels.addWidget(self.crop_button)
        levels = row(left, 12)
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
        self.play.setFocus()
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

    def clear_order(self):
        self.preview.order = ()
        self.preview.update()
        self.refresh()

    def detect_panel(self):
        try:
            host = IPv4Address(self.host.text().strip())
            if host.is_multicast or host.is_unspecified or int(host) == 0xffffffff:
                raise ValueError()
        except ValueError:
            self.status.setText("Enter a unicast IPv4 address.")
            return
        request = QNetworkRequest(QUrl(f"http://{host}/json/config/e131"))
        request.setTransferTimeout(1500)
        self.lookup = self.network.get(request)
        self.lookup.finished.connect(self.layout_ready)
        self.detect.setText("Reading…")
        self.lock_destination()

    def layout_ready(self):
        reply, self.lookup = self.lookup, None
        reply.deleteLater()
        self.detect.setText("Detect")
        try:
            if reply.error():
                raise ValueError()
            config = json.loads(bytes(reply.readAll()))
            size, start = receiver_layout(config)
            self.apply_layout(size, start, config)
            end = start + universe_count(size) - 1
            note = " · Receiver reboot pending" if config.get("reboot_required") else ""
            self.status.setText(f"Detected {size[0]} × {size[1]}  ·  Universes {start}–{end}{note}")
        except ValueError:
            self.clear_order()
            self.status.setText("Could not detect receiver. Using the selected panel and universe.")
        self.lock_destination()
        if self.current:
            self.configure()

    def apply_layout(self, size, start, config):
        self.preview.order = (panel_order(config.get("panel_wiring"))
                              if size == STACK and not config.get("reboot_required") else ())
        self.first.setMaximum(64000 - universe_count(size))
        self.first.setValue(start)
        if size != self.preview.panel_size:
            self.orientation.setCurrentIndex(3 if size == STACK else 0)
        self.preview.update()
        self.refresh()

    def lock_destination(self):
        editable = self.lookup is None and not (self.current and self.send.isChecked())
        for field in (self.host, self.first, self.detect):
            field.setEnabled(editable)
        self.orientation.setEnabled(self.lookup is None)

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
            out.target = (str(host), self.first.value()) if self.lookup is None else None
        else:
            out.target = None
        out.wake.set()
        self.lock_destination()
        return True

    def audio(self):
        self.engine.set_audio(self.volume.value()/100, self.mute.isChecked())
        self.percent.setText(f"{self.volume.value()}%")
        self.mute.setIcon(icon("mute" if self.mute.isChecked() else "volume"))

    def edit_crop(self, visible):
        self.crop_view.setVisible(visible)
        self.crop_controls.setVisible(visible)

    def set_crop(self, crop):
        for field, value in zip(self.edges, crop):
            field.blockSignals(True)
            field.setMaximum(95)
            field.setValue(value)
            field.blockSignals(False)
        self.framing()

    def framing(self):
        mode = self.aspect.currentText()
        self.scale.setVisible(mode == "Scale")
        crop = tuple(field.value() for field in self.edges)
        for i, field in enumerate(self.edges):
            field.setMaximum(95 - crop[(i + 2) % 4])
        self.crop_button.setText("Crop •" if crop != NO_CROP else "Crop")
        self.preview.rotation = self.orientation.currentData()
        size = STACK if self.orientation.currentIndex() == 3 else SIZE
        if self.first.value() > 64000 - universe_count(size) and self.send.isChecked():
            self.send.setChecked(False)
        self.first.setMaximum(64000 - universe_count(size))
        self.preview.panel_size = size
        self.engine.set_framing(mode, self.scale.value(), crop, self.preview.rotation, size)
        self.preview.update()
        self.refresh()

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
        self.lock_destination()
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
        self.lock_destination()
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
        if self.crop_view.isVisible():
            self.crop_view.update()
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
        size = self.preview.panel_size
        dimensions = "32 × 64" if self.preview.rotation else f"{size[0]} × {size[1]}"
        if size == STACK and self.preview.order:
            dimensions += "  ·  " + " → ".join(self.preview.order)
        if self.current:
            name = Path(self.current.text()).name
            self.title.setText(self.title.fontMetrics().elidedText(name, Qt.ElideMiddle, self.title.width()))
            self.details.setText(f"{dimensions}    {self.engine.fps:g} fps")
            state = "Paused" if self.engine.paused else "Playing"
            dest = f"sACN   ·   Universes {self.first.value()}–{self.first.value()+universe_count(size)-1}" if out.target else "Local preview"
            self.status.setText(out.error or f"{state}    /    {dest}")
        else:
            self.details.setText(dimensions)

    def closeEvent(self, event):
        self.tick.stop()
        if self.lookup is not None:
            self.lookup.finished.disconnect(self.layout_ready)
            self.lookup.abort()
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
    window.detect_panel()
    sys.exit(app.exec_())
