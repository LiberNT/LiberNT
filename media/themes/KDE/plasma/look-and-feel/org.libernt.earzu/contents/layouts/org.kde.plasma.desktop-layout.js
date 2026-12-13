var dock = new Panel
dock.location = "bottom"
dock.alignment = "center"
dock.lengthMode = "fit"
dock.height = 60
dock.hiding = "none"
dock.addWidget("org.libernt.earzu.start")
dock.addWidget("org.kde.plasma.icontasks")

var tray = new Panel
tray.location = "bottom"
tray.alignment = "right"
tray.lengthMode = "fit"
tray.height = 60
tray.addWidget("org.kde.plasma.systemtray")
tray.addWidget("org.kde.plasma.digitalclock")
