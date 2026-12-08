# VPaintExt.pro -- top-level project: same as VPaint.pro, but builds
# Gui/VPaintExt.pro (Gui.pro + InbetweenFaceExt.cpp) instead of Gui/Gui.pro.
# Open THIS file in Qt Creator (Qt 5.15 / MSVC2019 64-bit kit).

TEMPLATE = subdirs

SUBDIRS += \
    Third/GLEW \
    GuiExt

GuiExt.file = Gui/VPaintExt.pro
GuiExt.depends = Third/GLEW
